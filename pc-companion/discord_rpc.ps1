# DeskHub — Modulo Oficial Discord Local RPC + Renderizador de Avatares RGB565
# Usa o protocolo oficial local do Discord (\\.\pipe\discord-ipc-0), o mesmo do Elgato Stream Deck:
#   - Nome exato da call (canal de voz) e do servidor
#   - Status real do microfone (mutado/ativo) e do fone (ensurdecido/ativo)
#   - Lista + Avatares REAIS das pessoas na call com anel verde em quem esta falando!
#   - Toggle real de Mute / Deafen (SET_VOICE_SETTINGS) para botoes Touch v3.0
#   - Fallback automatico via UDP/ConsentStore/EnumWindows caso o RPC ainda nao esteja configurado

Add-Type -AssemblyName System.Core
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

if (-not ("DeskHubDiscordIpc" -as [type])) {
Add-Type @"
using System;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public class DeskHubDiscordIpc : IDisposable {
    private NamedPipeClientStream _pipe;
    private int _nonce = 1;
    public bool IsConnected { get { return _pipe != null && _pipe.IsConnected; } }

    public bool Connect() {
        Close();
        for (int i = 0; i < 10; i++) {
            try {
                var p = new NamedPipeClientStream(".", "discord-ipc-" + i, PipeDirection.InOut, PipeOptions.None);
                p.Connect(300);
                _pipe = p;
                return true;
            } catch {}
        }
        return false;
    }

    public void Close() {
        if (_pipe != null) {
            try { _pipe.Close(); _pipe.Dispose(); } catch {}
            _pipe = null;
        }
    }

    public string NextNonce() {
        return "dh_" + (_nonce++).ToString();
    }

    public bool SendFrame(int opcode, string json) {
        if (!IsConnected) return false;
        try {
            byte[] data = Encoding.UTF8.GetBytes(json);
            byte[] header = new byte[8];
            BitConverter.GetBytes(opcode).CopyTo(header, 0);
            BitConverter.GetBytes(data.Length).CopyTo(header, 4);
            _pipe.Write(header, 0, 8);
            _pipe.Write(data, 0, data.Length);
            _pipe.Flush();
            return true;
        } catch {
            Close();
            return false;
        }
    }

    private bool ReadExact(byte[] buf, int count) {
        int off = 0;
        while (off < count) {
            int n = _pipe.Read(buf, off, count - off);
            if (n <= 0) return false;
            off += n;
        }
        return true;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool PeekNamedPipe(IntPtr hNamedPipe, IntPtr lpBuffer, uint nBufferSize,
        IntPtr lpBytesRead, out uint lpTotalBytesAvail, IntPtr lpBytesLeftThisMessage);

    public uint AvailableBytes() {
        if (!IsConnected) return 0;
        try {
            uint avail = 0;
            if (PeekNamedPipe(_pipe.SafePipeHandle.DangerousGetHandle(), IntPtr.Zero, 0, IntPtr.Zero, out avail, IntPtr.Zero)) {
                return avail;
            }
        } catch {}
        return 0;
    }

    public string ReadFrame(int timeoutMs) {
        if (!IsConnected) return null;
        try {
            var sw = System.Diagnostics.Stopwatch.StartNew();
            while (AvailableBytes() < 8) {
                if (sw.ElapsedMilliseconds >= timeoutMs) return null;
                System.Threading.Thread.Sleep(15);
            }
            byte[] header = new byte[8];
            if (!ReadExact(header, 8)) { Close(); return null; }
            int opcode = BitConverter.ToInt32(header, 0);
            int len = BitConverter.ToInt32(header, 4);
            if (len <= 0 || len > 524288) { Close(); return null; }
            byte[] payload = new byte[len];
            if (!ReadExact(payload, len)) { Close(); return null; }
            if (opcode == 2) { Close(); return null; }
            return Encoding.UTF8.GetString(payload);
        } catch {
            Close();
            return null;
        }
    }

    public List<string> DrainEvents() {
        var list = new List<string>();
        while (IsConnected && AvailableBytes() >= 8) {
            string frame = ReadFrame(100);
            if (frame == null) break;
            list.Add(frame);
        }
        return list;
    }

    public void Dispose() { Close(); }
}

public class DeskHubWinFinder {
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    public static string FindTitleForPids(uint[] pids) {
        var set = new HashSet<uint>(pids);
        string found = "";
        EnumWindows((h, l) => {
            uint pid; GetWindowThreadProcessId(h, out pid);
            if (set.Contains(pid)) {
                var sb = new StringBuilder(256);
                GetWindowText(h, sb, 256);
                string s = sb.ToString().Trim();
                if (s.Length > 0 && s.IndexOf("Discord", StringComparison.OrdinalIgnoreCase) >= 0) {
                    found = s;
                    return false;
                }
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }
}
"@ -ReferencedAssemblies System.Core
}

$script:DiscordIpc = New-Object DeskHubDiscordIpc
$script:DiscordRpcAuthed = $false
$script:DiscordGuildCache = @{}
$script:DiscordAvatarImgCache = @{}
$script:DiscordSpeakingMap = @{}
$script:DiscordSubscribedChannel = ""
$script:DiscordLastRpcTry = [DateTime]::MinValue
$script:DiscordRpcCallStart = $null
$script:DiscordLastStripHash = ""
$script:DiscordLastStripBytes = $null

function Invoke-DiscordIpcCmd([string]$cmd, [hashtable]$argsMap, [string]$evtName = $null, [int]$timeoutMs = 1500) {
    if (-not $script:DiscordIpc.IsConnected) { return $null }
    $nonce = $script:DiscordIpc.NextNonce()
    $req = @{ cmd = $cmd; args = $argsMap; nonce = $nonce }
    if ($evtName) { $req.evt = $evtName }
    $json = $req | ConvertTo-Json -Compress -Depth 6
    if (-not $script:DiscordIpc.SendFrame(1, $json)) {
        $script:DiscordRpcAuthed = $false
        return $null
    }
    $deadline = (Get-Date).AddMilliseconds($timeoutMs)
    while ((Get-Date) -lt $deadline) {
        $raw = $script:DiscordIpc.ReadFrame(150)
        if (-not $raw) { continue }
        try {
            $msg = $raw | ConvertFrom-Json
            if ($msg.nonce -eq $nonce) {
                return $msg
            }
            # Processa eventos assincronos que chegarem no meio
            Handle-DiscordAsyncEvent $msg
        } catch {}
    }
    return $null
}

function Handle-DiscordAsyncEvent([object]$msg) {
    if (-not $msg -or -not $msg.evt) { return }
    switch ([string]$msg.evt) {
        "SPEAKING_START" {
            if ($msg.data.user_id) { $script:DiscordSpeakingMap[[string]$msg.data.user_id] = $true }
        }
        "SPEAKING_STOP" {
            if ($msg.data.user_id) { $script:DiscordSpeakingMap.Remove([string]$msg.data.user_id) }
        }
    }
}

function Exchange-DiscordOAuthCode([string]$clientId, [string]$clientSecret, [string]$code) {
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $body = @{
            client_id     = $clientId
            client_secret = $clientSecret
            grant_type    = "authorization_code"
            code          = $code
            redirect_uri  = "http://127.0.0.1"
        }
        return Invoke-RestMethod -Method Post -Uri "https://discord.com/api/oauth2/token" -Body $body -ContentType "application/x-www-form-urlencoded" -TimeoutSec 8
    } catch {
        return $null
    }
}

function Refresh-DiscordOAuthToken([string]$clientId, [string]$clientSecret, [string]$refreshToken) {
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $body = @{
            client_id     = $clientId
            client_secret = $clientSecret
            grant_type    = "refresh_token"
            refresh_token = $refreshToken
        }
        return Invoke-RestMethod -Method Post -Uri "https://discord.com/api/oauth2/token" -Body $body -ContentType "application/x-www-form-urlencoded" -TimeoutSec 8
    } catch {
        return $null
    }
}

function Ensure-DiscordRpcConnected([bool]$interactiveAuth = $false) {
    if (-not $Config.discordClientId -or -not $Config.discordClientSecret) { return $false }

    if ($script:DiscordIpc.IsConnected -and $script:DiscordRpcAuthed) {
        foreach ($evRaw in $script:DiscordIpc.DrainEvents()) {
            try { Handle-DiscordAsyncEvent ($evRaw | ConvertFrom-Json) } catch {}
        }
        return $true
    }

    if (-not $interactiveAuth -and ((Get-Date) - $script:DiscordLastRpcTry).TotalSeconds -lt 12) {
        return $false
    }
    $script:DiscordLastRpcTry = Get-Date
    $script:DiscordRpcAuthed = $false
    $script:DiscordSubscribedChannel = ""

    if (-not $script:DiscordIpc.Connect()) { return $false }

    # 1. Handshake
    $hs = @{ v = 1; client_id = [string]$Config.discordClientId } | ConvertTo-Json -Compress
    if (-not $script:DiscordIpc.SendFrame(0, $hs)) { return $false }
    $readyRaw = $script:DiscordIpc.ReadFrame(1500)
    if (-not $readyRaw) { $script:DiscordIpc.Close(); return $false }

    # 2. Tenta autenticar com access_token salvo (ou refresh_token)
    $token = [string]$Config.discordAccessToken
    if ($token) {
        $authResp = Invoke-DiscordIpcCmd -cmd "AUTHENTICATE" -argsMap @{ access_token = $token } -timeoutMs 2000
        if ($authResp -and $authResp.evt -ne "ERROR") {
            $script:DiscordRpcAuthed = $true
            return $true
        }
    }

    if ($Config.discordRefreshToken) {
        $ref = Refresh-DiscordOAuthToken $Config.discordClientId $Config.discordClientSecret $Config.discordRefreshToken
        if ($ref -and $ref.access_token) {
            $Config.discordAccessToken  = [string]$ref.access_token
            if ($ref.refresh_token) { $Config.discordRefreshToken = [string]$ref.refresh_token }
            Save-Config
            $authResp = Invoke-DiscordIpcCmd -cmd "AUTHENTICATE" -argsMap @{ access_token = $Config.discordAccessToken } -timeoutMs 2000
            if ($authResp -and $authResp.evt -ne "ERROR") {
                $script:DiscordRpcAuthed = $true
                return $true
            }
        }
    }

    # 3. Se chamado interativamente pelo usuario, abre o prompt oficial "Autorizar" dentro do Discord!
    if ($interactiveAuth) {
        $authReq = Invoke-DiscordIpcCmd -cmd "AUTHORIZE" -argsMap @{
            client_id = [string]$Config.discordClientId
            scopes    = @("rpc", "rpc.voice.read", "rpc.voice.write")
        } -timeoutMs 45000
        if ($authReq -and $authReq.data -and $authReq.data.code) {
            $tok = Exchange-DiscordOAuthCode $Config.discordClientId $Config.discordClientSecret ([string]$authReq.data.code)
            if ($tok -and $tok.access_token) {
                $Config.discordAccessToken  = [string]$tok.access_token
                $Config.discordRefreshToken = [string]$tok.refresh_token
                Save-Config
                $authResp = Invoke-DiscordIpcCmd -cmd "AUTHENTICATE" -argsMap @{ access_token = $Config.discordAccessToken } -timeoutMs 2000
                if ($authResp -and $authResp.evt -ne "ERROR") {
                    $script:DiscordRpcAuthed = $true
                    return $true
                }
            }
        }
    }

    $script:DiscordIpc.Close()
    return $false
}

function Invoke-DiscordRpcSetVoice([string]$action) {
    if (-not (Ensure-DiscordRpcConnected $false)) { return $false }
    $cur = Invoke-DiscordIpcCmd -cmd "GET_VOICE_SETTINGS" -argsMap @{} -timeoutMs 1200
    if (-not $cur -or -not $cur.data) { return $false }
    if ($action -eq "mute") {
        $newMute = -not [bool]$cur.data.mute
        $null = Invoke-DiscordIpcCmd -cmd "SET_VOICE_SETTINGS" -argsMap @{ mute = $newMute } -timeoutMs 1200
        return $true
    } elseif ($action -eq "deafen") {
        $newDeaf = -not [bool]$cur.data.deaf
        $null = Invoke-DiscordIpcCmd -cmd "SET_VOICE_SETTINGS" -argsMap @{ deaf = $newDeaf } -timeoutMs 1200
        return $true
    }
    return $false
}

function Get-DiscordAvatarBitmap([string]$userId, [string]$avatarHash, [string]$displayName) {
    $cacheKey = "$userId|$avatarHash"
    if ($script:DiscordAvatarImgCache.ContainsKey($cacheKey)) {
        return $script:DiscordAvatarImgCache[$cacheKey]
    }
    $url = if ($avatarHash) {
        "https://cdn.discordapp.com/avatars/$userId/$avatarHash.png?size=64"
    } else {
        $idx = 0
        try { $idx = [int]([uint64]$userId % 5) } catch {}
        "https://cdn.discordapp.com/embed/avatars/$idx.png"
    }
    $dl = New-Object System.Net.Http.HttpClient
    $dl.Timeout = [TimeSpan]::FromSeconds(4)
    try {
        $bytes = $dl.GetByteArrayAsync($url).GetAwaiter().GetResult()
        if ($bytes -and $bytes.Length -gt 64) {
            $ms = New-Object System.IO.MemoryStream(,$bytes)
            $bmp = New-Object System.Drawing.Bitmap($ms)
            # Clona para poder fechar o MemoryStream
            $clone = New-Object System.Drawing.Bitmap($bmp)
            $bmp.Dispose(); $ms.Dispose()
            $script:DiscordAvatarImgCache[$cacheKey] = $clone
            return $clone
        }
    } catch {} finally { $dl.Dispose() }
    return $null
}

function Build-DiscordAvatarStripRgb565([array]$members, [int]$stripW = 152, [int]$stripH = 38) {
    if (-not $members -or $members.Count -eq 0) { return $null }
    $maxSlots = if ($stripW -ge 190) { 5 } else { 4 }
    $shown = @($members | Select-Object -First $maxSlots)
    $n = $shown.Count

    # Hash deterministico do estado atual dos participantes (id + avatar + speaking + muted)
    $sigParts = @()
    foreach ($m in $shown) {
        $sigParts += "$($m.id)_$($m.avatar)_$(if($m.speaking){1}else{0})$(if($m.muted){1}else{0})$(if($m.deafened){1}else{0})"
    }
    $rawSig = "$stripW`x$stripH|" + ($sigParts -join "|")
    $sha = [System.Security.Cryptography.MD5]::Create()
    $hashBytes = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($rawSig))
    $sha.Dispose()
    $hex = -join ($hashBytes[0..4] | ForEach-Object { $_.ToString("x2") })
    $hash = "dc_$hex"

    if ($hash -eq $script:DiscordLastStripHash -and $script:DiscordLastStripBytes) {
        return @{ hash = $hash; w = $stripW; h = $stripH; rgb565 = $script:DiscordLastStripBytes }
    }

    $bmp = New-Object System.Drawing.Bitmap($stripW, $stripH, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.Clear([System.Drawing.Color]::Black)

        $avSize = $stripH - 6
        $gap = 6
        $totalW = ($n * $avSize) + (($n - 1) * $gap)
        $startX = [int](($stripW - $totalW) / 2)
        $y0 = 3

        for ($i = 0; $i -lt $n; $i++) {
            $m = $shown[$i]
            $x = $startX + $i * ($avSize + $gap)
            $avBmp = Get-DiscordAvatarBitmap -userId $m.id -avatarHash $m.avatar -displayName $m.name

            # Recorte circular do avatar
            $path = New-Object System.Drawing.Drawing2D.GraphicsPath
            $path.AddEllipse($x + 2, $y0 + 2, $avSize - 4, $avSize - 4)
            $state = $g.Save()
            $g.SetClip($path)
            if ($avBmp) {
                $g.DrawImage($avBmp, $x + 2, $y0 + 2, $avSize - 4, $avSize - 4)
            } else {
                $g.FillRectangle((New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(88, 101, 242))), $x, $y0, $avSize, $avSize)
                $init = if ($m.name) { $m.name.Substring(0, 1).ToUpper() } else { "?" }
                $font = New-Object System.Drawing.Font("Segoe UI", [int]($avSize * 0.36), [System.Drawing.FontStyle]::Bold)
                $sf = New-Object System.Drawing.StringFormat
                $sf.Alignment = [System.Drawing.StringAlignment]::Center
                $sf.LineAlignment = [System.Drawing.StringAlignment]::Center
                $g.DrawString($init, $font, [System.Drawing.Brushes]::White, (New-Object System.Drawing.RectangleF($x, $y0, $avSize, $avSize)), $sf)
                $font.Dispose(); $sf.Dispose()
            }
            $g.Restore($state)
            $path.Dispose()

            # Anel externo: Verde brilhante (falando) | Vermelho (mutado) | Roxo Discord (normal)
            $ringColor = if ($m.speaking) {
                [System.Drawing.Color]::FromArgb(30, 215, 96)
            } elseif ($m.deafened -or $m.muted) {
                [System.Drawing.Color]::FromArgb(239, 68, 68)
            } else {
                [System.Drawing.Color]::FromArgb(88, 101, 242)
            }
            $penW = if ($m.speaking) { 2.4 } else { 1.6 }
            $pen = New-Object System.Drawing.Pen($ringColor, $penW)
            $g.DrawEllipse($pen, $x + 1, $y0 + 1, $avSize - 2, $avSize - 2)
            $pen.Dispose()

            # Mini badge vermelho no canto inferior direito se mutado/ensurdecido
            if ($m.muted -or $m.deafened) {
                $bx = $x + $avSize - 9
                $by = $y0 + $avSize - 9
                $g.FillEllipse([System.Drawing.Brushes]::Black, $bx - 1, $by - 1, 10, 10)
                $g.FillEllipse((New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(239, 68, 68))), $bx, $by, 8, 8)
                $g.DrawLine([System.Drawing.Pens]::White, $bx + 2, $by + 2, $bx + 6, $by + 6)
            }
        }
    } finally {
        $g.Dispose()
    }

    $out = New-Object byte[] ($stripW * $stripH * 2)
    $idx = 0
    for ($y = 0; $y -lt $stripH; $y++) {
        for ($x = 0; $x -lt $stripW; $x++) {
            $px = $bmp.GetPixel($x, $y)
            $rgb565 = (([int]$px.R -band 0xF8) -shl 8) -bor (([int]$px.G -band 0xFC) -shl 3) -bor ([int]$px.B -shr 3)
            $out[$idx++] = [byte](($rgb565 -shr 8) -band 0xFF)
            $out[$idx++] = [byte]($rgb565 -band 0xFF)
        }
    }
    $bmp.Dispose()

    $script:DiscordLastStripHash = $hash
    $script:DiscordLastStripBytes = $out
    return @{ hash = $hash; w = $stripW; h = $stripH; rgb565 = $out }
}

function Get-DiscordRichCallState([int]$stripW = 152, [int]$stripH = 38) {
    $discordProcs = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(Discord|Vesktop|Legcord)' })
    if ($discordProcs.Count -eq 0) {
        $script:DiscordRpcCallStart = $null
        $script:DiscordRpcAuthed = $false
        $script:DiscordIpc.Close()
        return $null
    }

    # ---- Caminho 1 (Completo): Discord Official Local RPC ----
    if (Ensure-DiscordRpcConnected $false) {
        $vcResp = Invoke-DiscordIpcCmd -cmd "GET_SELECTED_VOICE_CHANNEL" -argsMap @{} -timeoutMs 1200
        if ($vcResp -and $vcResp.data -and $vcResp.data.id) {
            $chId = [string]$vcResp.data.id
            $chName = if ($vcResp.data.name) { [string]$vcResp.data.name } else { "Canal de Voz" }
            $guildId = [string]$vcResp.data.guild_id

            # Subscreve eventos de fala (SPEAKING_START / SPEAKING_STOP) quando entra num canal novo
            if ($script:DiscordSubscribedChannel -ne $chId) {
                $script:DiscordSpeakingMap.Clear()
                $null = Invoke-DiscordIpcCmd -cmd "SUBSCRIBE" -argsMap @{ channel_id = $chId } -evtName "SPEAKING_START" -timeoutMs 800
                $null = Invoke-DiscordIpcCmd -cmd "SUBSCRIBE" -argsMap @{ channel_id = $chId } -evtName "SPEAKING_STOP"  -timeoutMs 800
                $script:DiscordSubscribedChannel = $chId
            }

            $srvName = "Chamada Privada"
            if ($guildId) {
                if (-not $script:DiscordGuildCache.ContainsKey($guildId)) {
                    $gResp = Invoke-DiscordIpcCmd -cmd "GET_GUILD" -argsMap @{ guild_id = $guildId } -timeoutMs 1200
                    if ($gResp -and $gResp.data -and $gResp.data.name) {
                        $script:DiscordGuildCache[$guildId] = [string]$gResp.data.name
                    }
                }
                if ($script:DiscordGuildCache.ContainsKey($guildId)) {
                    $srvName = $script:DiscordGuildCache[$guildId]
                } else {
                    $srvName = "Servidor Discord"
                }
            }

            # Status exato do MEU microfone e do MEU fone
            $myMuted = $false; $myDeaf = $false
            $vsResp = Invoke-DiscordIpcCmd -cmd "GET_VOICE_SETTINGS" -argsMap @{} -timeoutMs 1000
            if ($vsResp -and $vsResp.data) {
                $myMuted = [bool]$vsResp.data.mute
                $myDeaf  = [bool]$vsResp.data.deaf
            }

            # Participantes na call (avatares reais + nomes + quem esta falando!)
            $members = @()
            $names = @()
            if ($vcResp.data.voice_states) {
                foreach ($st in @($vcResp.data.voice_states)) {
                    $u = $st.user
                    if (-not $u) { continue }
                    $uid = [string]$u.id
                    $uname = if ($st.nick) { [string]$st.nick } elseif ($u.global_name) { [string]$u.global_name } else { [string]$u.username }
                    $uMuted = [bool]($st.voice_state.self_mute -or $st.voice_state.mute)
                    $uDeaf  = [bool]($st.voice_state.self_deaf -or $st.voice_state.deaf)
                    $uSpeak = [bool]$script:DiscordSpeakingMap.ContainsKey($uid)
                    $members += @{
                        id       = $uid
                        name     = $uname
                        avatar   = [string]$u.avatar
                        muted    = $uMuted
                        deafened = $uDeaf
                        speaking = $uSpeak
                    }
                    $names += (To-AsciiSafe $uname)
                }
            }

            if (-not $script:DiscordRpcCallStart) { $script:DiscordRpcCallStart = Get-Date }
            $elapsed = [int]((Get-Date) - $script:DiscordRpcCallStart).TotalSeconds
            $strip = Build-DiscordAvatarStripRgb565 -members $members -stripW $stripW -stripH $stripH

            $camActive = Test-CapabilityActive -capName "webcam" -regexFilter 'Discord|Vesktop|Legcord'
            $speakingNames = @($members | Where-Object { $_.speaking } | ForEach-Object { To-AsciiSafe $_.name })
            $membersLine = if ($speakingNames.Count -gt 0) {
                "Falando: " + ($speakingNames -join ", ")
            } else {
                ($names -join ", ")
            }

            return @{
                active       = $true
                rpc          = $true
                channel      = To-AsciiSafe $chName
                server       = To-AsciiSafe $srvName
                muted        = $myMuted
                deafened     = $myDeaf
                cam          = $camActive
                elapsed      = $elapsed
                memberCount  = $members.Count
                membersText  = $membersLine
                avatarStrip  = $strip
            }
        } else {
            # Conectado ao RPC e NAO esta em call
            $script:DiscordRpcCallStart = $null
            $script:DiscordSubscribedChannel = ""
            return $null
        }
    }

    # ---- Caminho 2 (Fallback sem RPC): ConsentStore + Sockets UDP de Voz do Discord ----
    $inCall = Test-CapabilityActive -capName "microphone" -regexFilter 'Discord|Vesktop|Legcord'
    if (-not $inCall) {
        try {
            $pids = @($discordProcs | ForEach-Object { [int]$_.Id })
            # Discord abre sockets UDP em portas efemeras altas (>= 50000) quando conectado a um servidor de voz WebRTC
            $udp = @(Get-NetUDPEndpoint -ErrorAction SilentlyContinue | Where-Object { $pids -contains $_.OwningProcess -and $_.LocalPort -ge 49152 })
            if ($udp.Count -ge 2) { $inCall = $true }
        } catch {}
    }

    if (-not $inCall) {
        $script:DiscordRpcCallStart = $null
        return $null
    }

    if (-not $script:DiscordRpcCallStart) { $script:DiscordRpcCallStart = Get-Date }
    $elapsed = [int]((Get-Date) - $script:DiscordRpcCallStart).TotalSeconds
    $camActive = Test-CapabilityActive -capName "webcam" -regexFilter 'Discord|Vesktop|Legcord'

    $ch = "Canal de Voz"; $srv = "Discord (ative RPC)"
    try {
        $uPids = [uint32[]]@($discordProcs | ForEach-Object { [uint32]$_.Id })
        $rawTitle = [DeskHubWinFinder]::FindTitleForPids($uPids)
        if ($rawTitle) {
            $clean = [regex]::Replace($rawTitle, '^(\(\d+\)\s*|•\s*)', '').Trim()
            $clean = [regex]::Replace($clean, '\s*-\s*(Discord|Vesktop|Legcord)\s*$', '').Trim()
            if ($clean -match '^(.+?)\s*\|\s*(.+)$') { $ch = $Matches[1].Trim(); $srv = $Matches[2].Trim() }
            elseif ($clean -and $clean -notmatch '^Discord$') { $ch = $clean }
        }
    } catch {}

    return @{
        active      = $true
        rpc         = $false
        channel     = To-AsciiSafe $ch
        server      = To-AsciiSafe $srv
        muted       = $false
        deafened    = $false
        cam         = $camActive
        elapsed     = $elapsed
        memberCount = 0
        membersText = "Configure Discord RPC na bandeja"
        avatarStrip = $null
    }
}

function Show-DiscordRpcSetupDialog {
    $form = New-Object System.Windows.Forms.Form
    $form.Text = "DeskHub - Configurar Discord (Call, Fone e Avatares)"
    $form.Size = New-Object System.Drawing.Size(470, 310)
    $form.StartPosition = "CenterScreen"
    $form.FormBorderStyle = "FixedDialog"
    $form.MaximizeBox = $false
    $form.BackColor = [System.Drawing.Color]::FromArgb(24, 27, 36)
    $form.ForeColor = [System.Drawing.Color]::White

    $lblInfo = New-Object System.Windows.Forms.Label
    $lblInfo.Text = "Para mostrar Nome da Call, Servidor, Status do Fone/Mic e Avatares REAIS das pessoas na call (mesmo minimizado):`n1) Clique em 'Abrir Discord Developers' e crie 1 App (ex: DeskHub)`n2) Em OAuth2 -> Redirects, adicione:  http://127.0.0.1`n3) Cole abaixo o Client ID e Client Secret e clique Autorizar!"
    $lblInfo.Location = New-Object System.Drawing.Point(16, 12)
    $lblInfo.Size = New-Object System.Drawing.Size(425, 86)
    $form.Controls.Add($lblInfo)

    $btnOpen = New-Object System.Windows.Forms.Button
    $btnOpen.Text = "Abrir Discord Developers"
    $btnOpen.Location = New-Object System.Drawing.Point(16, 102)
    $btnOpen.Size = New-Object System.Drawing.Size(180, 28)
    $btnOpen.BackColor = [System.Drawing.Color]::FromArgb(88, 101, 242)
    $btnOpen.FlatStyle = "Flat"
    $btnOpen.Add_Click({ Start-Process "https://discord.com/developers/applications" })
    $form.Controls.Add($btnOpen)

    $lblId = New-Object System.Windows.Forms.Label
    $lblId.Text = "Client ID:"
    $lblId.Location = New-Object System.Drawing.Point(16, 144)
    $lblId.Size = New-Object System.Drawing.Size(100, 20)
    $form.Controls.Add($lblId)

    $txtId = New-Object System.Windows.Forms.TextBox
    $txtId.Text = [string]$Config.discordClientId
    $txtId.Location = New-Object System.Drawing.Point(120, 142)
    $txtId.Size = New-Object System.Drawing.Size(318, 24)
    $form.Controls.Add($txtId)

    $lblSec = New-Object System.Windows.Forms.Label
    $lblSec.Text = "Client Secret:"
    $lblSec.Location = New-Object System.Drawing.Point(16, 178)
    $lblSec.Size = New-Object System.Drawing.Size(100, 20)
    $form.Controls.Add($lblSec)

    $txtSec = New-Object System.Windows.Forms.TextBox
    $txtSec.Text = [string]$Config.discordClientSecret
    $txtSec.UseSystemPasswordChar = $true
    $txtSec.Location = New-Object System.Drawing.Point(120, 176)
    $txtSec.Size = New-Object System.Drawing.Size(318, 24)
    $form.Controls.Add($txtSec)

    $btnSave = New-Object System.Windows.Forms.Button
    $btnSave.Text = "Salvar e Autorizar no Discord"
    $btnSave.Location = New-Object System.Drawing.Point(120, 218)
    $btnSave.Size = New-Object System.Drawing.Size(210, 34)
    $btnSave.BackColor = [System.Drawing.Color]::FromArgb(30, 215, 96)
    $btnSave.ForeColor = [System.Drawing.Color]::Black
    $btnSave.FlatStyle = "Flat"
    $btnSave.Add_Click({
        $Config.discordClientId     = $txtId.Text.Trim()
        $Config.discordClientSecret = $txtSec.Text.Trim()
        $Config.discordAccessToken  = ""
        $Config.discordRefreshToken = ""
        Save-Config
        $btnSave.Text = "Aguardando Discord..."
        $btnSave.Enabled = $false
        $form.Refresh()
        $ok = Ensure-DiscordRpcConnected $true
        if ($ok) {
            [System.Windows.Forms.MessageBox]::Show("Discord autorizado com sucesso! Call, servidor, status do fone e avatares ao vivo ativados!", "DeskHub Discord") | Out-Null
            $form.Close()
        } else {
            $btnSave.Text = "Salvar e Autorizar no Discord"
            $btnSave.Enabled = $true
            [System.Windows.Forms.MessageBox]::Show("Nao foi possivel autorizar. Confira se o Discord Desktop esta aberto, se Client ID/Secret estao corretos e se adicionou http://127.0.0.1 em OAuth2 -> Redirects.", "DeskHub Discord") | Out-Null
        }
    })
    $form.Controls.Add($btnSave)

    $null = $form.ShowDialog()
    $form.Dispose()
}
