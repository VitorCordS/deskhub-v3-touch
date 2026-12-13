# DeskHub v3.0 — Conversor de Wallpapers para Cartao SD (320x240 RGB565 .raw)
# Uso:
#   Clique com o botao direito -> "Executar com o PowerShell"
#   Escolha 1 ou mais imagens (.jpg / .png / .bmp) e salve os arquivos .raw gerados
#   na pasta "/wallpapers/" do seu cartao SD FAT32!

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

$dlg = New-Object System.Windows.Forms.OpenFileDialog
$dlg.Title = "DeskHub v3.0 - Escolha imagens para converter em Wallpaper 320x240 (.raw)"
$dlg.Filter = "Imagens|*.jpg;*.jpeg;*.png;*.bmp;*.webp|Todos|*.*"
$dlg.Multiselect = $true

if ($dlg.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { exit 0 }

$outDir = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "wallpapers_sd"
if (-not (Test-Path $outDir)) { New-Item -ItemType Directory -Path $outDir -Force | Out-Null }

$W = 320
$H = 240
$count = 0

foreach ($file in $dlg.FileNames) {
    try {
        $src = New-Object System.Drawing.Bitmap($file)
        $dst = New-Object System.Drawing.Bitmap($W, $H, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [System.Drawing.Graphics]::FromImage($dst)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.Clear([System.Drawing.Color]::Black)

        # Center-crop proporcional para 320x240 (4:3) sem distorcer a imagem!
        $targetRatio = [double]$W / [double]$H
        $srcRatio = [double]$src.Width / [double]$src.Height
        if ($srcRatio -gt $targetRatio) {
            $cropH = $src.Height
            $cropW = [int][Math]::Round($cropH * $targetRatio)
            $sx = [int](($src.Width - $cropW) / 2)
            $sy = 0
        } else {
            $cropW = $src.Width
            $cropH = [int][Math]::Round($cropW / $targetRatio)
            $sx = 0
            $sy = [int](($src.Height - $cropH) / 2)
        }
        $g.DrawImage($src, (New-Object System.Drawing.Rectangle(0, 0, $W, $H)), (New-Object System.Drawing.Rectangle($sx, $sy, $cropW, $cropH)), [System.Drawing.GraphicsUnit]::Pixel)
        $g.Dispose()

        # Little-endian uint16_t RGB565 (ordem nativa do ESP8266 drawRGBBitmap!)
        $bytes = New-Object byte[] ($W * $H * 2)
        $idx = 0
        for ($y = 0; $y -lt $H; $y++) {
            for ($x = 0; $x -lt $W; $x++) {
                $px = $dst.GetPixel($x, $y)
                $rgb565 = (([int]$px.R -band 0xF8) -shl 8) -bor (([int]$px.G -band 0xFC) -shl 3) -bor ([int]$px.B -shr 3)
                $bytes[$idx++] = [byte]($rgb565 -band 0xFF)
                $bytes[$idx++] = [byte](($rgb565 -shr 8) -band 0xFF)
            }
        }
        $dst.Dispose()
        $src.Dispose()

        $base = [System.IO.Path]::GetFileNameWithoutExtension($file)
        $safe = [regex]::Replace($base.ToLower(), "[^a-z0-9_-]", "_")
        if ($safe.Length -gt 20) { $safe = $safe.Substring(0, 20) }
        $outPath = Join-Path $outDir "$safe.raw"
        [System.IO.File]::WriteAllBytes($outPath, $bytes)
        $count++
    } catch {
        Write-Warning "Erro ao converter $file : $_"
    }
}

[System.Windows.Forms.MessageBox]::Show("Convertido(s) $count wallpaper(s) em:`n$outDir`n`nCopie os arquivos .raw para a pasta /wallpapers/ do cartao SD!", "DeskHub v3.0 - Conversor SD") | Out-Null
Start-Process explorer.exe $outDir
