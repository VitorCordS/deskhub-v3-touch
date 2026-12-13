# DeskHub v3.0 — Touch Smart Display (ESP8266 + 2.4" ILI9341 320×240 + XPT2046)

Evolução **Touch Screen Widescreen (320×240 — 4× mais pixels!)** rodando no **mesmo ESP8266 NodeMCU V3**!

---

## ATENÇÃO ANTES DE COMPRAR A TELA 2.4"

Existem **DOIS tipos** de tela 2.4" ILI9341 à venda com nomes muito parecidos:

| Tipo do Módulo 2.4" | Compatível com ESP8266 NodeMCU V3? | Como identificar na foto do anúncio |
| :--- | :---: | :--- |
| **Versão SPI (14 pinos em linha + Touch `XPT2046`)** | **SIM — 100% compatível!** | Placa **vermelha** com **1 fileira de 14 pinos** na ponta (`VCC, GND, CS, RESET, DC, SDI(MOSI), SCK, LED, SDO(MISO), T_CLK, T_CS, T_DIN, T_DO, T_IRQ`) + slot SD atrás. |
| **Versão Shield Arduino Uno (Paralelo 8-bit)** | **NÃO serve no NodeMCU V3!** | Tem pinos nas **duas laterais** para encaixar em cima do Arduino Uno (`LCD_D0..D7`, `LCD_RD`, `LCD_WR`, `LCD_RS`). Precisa de 13+ GPIOs que o ESP8266 não tem. |

---

## Pinagem — NodeMCU V3 + 2.4" SPI ILI9341 + Touch XPT2046

O barramento SPI (`SCK`, `MOSI`, `MISO`) é **compartilhado** entre a tela e o touch — basta unir cada par no mesmo pino do NodeMCU:

| Pino na Tela 2.4" SPI `V1.2` | Pino no NodeMCU V3 (ESP8266) | Função |
| :--- | :--- | :--- |
| `VCC` | **`VU` / `VIN` (5V)** *(J1 aberto de fábrica)* | Alimentação (regulador `U2` 3.3V na placa) |
| `GND` | **`GND`** | Terra |
| `LED` | **`3V3`** | Luz de fundo (aciona transistor `Q1`) |
| `SCK` **+** `T_CLK` **+** `SD_SCK`* | **`D5`** (GPIO14) | Clock SPI compartilhado (TFT + Touch + SD) |
| `SDI(MOSI)` **+** `T_DIN` **+** `SD_MOSI`* | **`D7`** (GPIO13) | MOSI SPI compartilhado (TFT + Touch + SD) |
| `SDO(MISO)` **+** `T_DO` **+** `SD_MISO`* | **`D6`** (GPIO12) | MISO SPI compartilhado (TFT + Touch + SD) |
| `CS` | **`D8`** (GPIO15) | Chip Select do Display |
| `DC` | **`D2`** (GPIO4) | Data/Command do Display |
| `RESET` | **`D1`** (GPIO5) | Reset do Display |
| `T_CS` | **`D0`** (GPIO16) | Chip Select do Touch `XPT2046` |
| `SD_CS`* *(opcional)* | **`D4`** (GPIO2 — pull-up 10k na placa!) | Chip Select do Cartão SD FAT32 |
| `T_IRQ` | *(Não precisa ligar)* | Polling automático de 35 ms no firmware |

> **\*Nota sobre o Cartão SD na placa `V1.2`:** os 4 contatos `SD_SCK`, `SD_MISO`, `SD_MOSI`, `SD_CS` ficam na lateral direita da placa (sem barra de pinos soldada de fábrica). Se você soldar 4 pinos/fios ali e ligar como na tabela acima, o DeskHub v3.0 ativa automaticamente o **SD Card**; se não ligar ou não inserir cartão, ele continua funcionando 100% normalmente sem SD!

---

## Recursos Extras com Cartão SD (`FAT32`)

1. **Cache Permanente de Capas (`/cache/<hash>.raw`):** toda capa de música ou jogo enviada uma vez fica salva no SD. Nas próximas vezes, o ESP carrega direto do cartão em ~15 ms sem gastar Wi-Fi (`needCover: false`)!
2. **Galeria / Porta-Retratos 320×240 (`/wallpapers/*.raw`):** use o script `pc-companion/Converter_Wallpaper_SD.ps1` para converter qualquer foto `.jpg`/`.png` em `.raw` 320×240, copie para `/wallpapers/` no SD e navegue tocando esquerda/direita na tela `GALERIA SD` (com relógio discreto no canto!).
3. **Backup de Calibração Touch + Estatísticas (`/deskhub.json`)** e **Logs de Diagnóstico (`/logs.txt`)**.

---

## Gestos & Interações Touch no DeskHub v3.0

* **Arrastar para Esquerda / Direita (Swipe):** Troca entre as telas ativas (**Música · Discord · Jogo · Monitor PC · Pomodoro · Relógio+Gato**).
* **Arrastar do Topo para Baixo (Swipe Down):** Abre o **Menu Rápido** (`AUTO`, `Monitor PC`, `Relógio+Gato`, `Pomodoro`, `Calibrar Touch`).
* **Na Tela de Música (320×240):**
  * **Botões Touch reais:** `⏮ Anterior` · `⏯ Play/Pause` · `⏭ Próxima` (executam teclas de mídia nativas no Windows pelo PC Companion!).
  * **Toque na capa do álbum:** Alterna entre os 6 estilos visuais (`Card Widescreen 156×156` → `Spin Ø188` → `Vinil Ø133` → `Art Cinema 196×196` → `EQ 24 Bandas` → `Letras HD`).
* **Na Tela do Discord (Prioridade 2):**
  * Emblema + ondas de voz 12 bandas + canal/servidor + cronômetro + **botões Touch `MUTAR MIC` (`Ctrl+Shift+M`) e `ENSURDECER` (`Ctrl+Shift+D`)**.
* **Na Tela de Jogo (Prioridade 3):**
  * Capa **150×150** à esquerda (Steam ou ícone `.exe` de 30+ jogos PC) + tempo de sessão + **3 cards ao vivo de `CPU %`, `GPU %` e `Temp GPU °C`** à direita.
* **Na Tela de Descanso (Relógio Gigante + Clima HD + Gato Touch 4×):**
  * **Toque ou esfregue o dedo NO GATO:** Carinho contínuo (`prrr~` + corações!).
  * **Toque no CHÃO:** Joga a bolinha de lã exatamente onde você tocou!
  * **Toque no CÉU (acima do gato):** Solta uma borboleta lá em cima para ele caçar!
  * **Mini-botões Pet Care** na direita: `PET`, `PEIXE` (ele come feliz!), `BOLA` e `ZZZ`.
* **No Monitor de PC:** Barras largas **zero-flicker** + **gráfico Sparkline em tempo real** de CPU/GPU + botões touch no rodapé para pular direto pra qualquer tela.
* **Timer Pomodoro Integrado:** Funciona até offline (`25m Foco` / `5m Pausa`), com anel circular e botões Touch.
* **Notificações Pop-up (~5s):** Toque em qualquer lugar da notificação para dispensar na hora.

---

## Ordem de Prioridade Automática (`AUTO`)
`0. Notificações (~5s)` → **`1. Música`** → **`2. Discord`** → **`3. Jogo`** → `4. Standby (Relógio + Clima + Gato Touch)`
