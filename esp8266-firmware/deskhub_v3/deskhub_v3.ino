/*
 * DeskHub Pro Touch v3.1.3 — Touch Smart Display Edition
 * Hardware: ESP8266 (NodeMCU V3) @ 160 MHz + Display 2.4" SPI TFT 320x240 (ST7789V ou ILI9341) + Touch XPT2046 + SD
 *
 * IMPORTANTE — Compatibilidade da tela 2.4":
 *   Use a versao SPI (placa vermelha com 14 pinos em linha + chip touch XPT2046 — driver ST7789V ou ILI9341).
 *   (Versoes "Shield Arduino Uno" paralelas 8-bit NAO servem no ESP8266.)
 *
 * Pinagem SPI compartilhada (Display + Touch + SD Card no mesmo NodeMCU V3):
 *   SCK  (TFT) + T_CLK (Touch) + SD_SCK  -> D5 (GPIO14)
 *   MOSI (TFT) + T_DIN (Touch) + SD_MOSI -> D7 (GPIO13)
 *   MISO (TFT) + T_DO  (Touch) + SD_MISO -> D6 (GPIO12)
 *   CS   (TFT)                           -> D8 (GPIO15)
 *   DC   (TFT)                           -> D2 (GPIO4)
 *   RST  (TFT)                           -> D1 (GPIO5)
 *   T_CS (Touch)                         -> D0 (GPIO16)
 *   SD_CS (Cartao SD — opcional)         -> D4 (GPIO2, pull-up nativo na placa!)
 *   LED  (Backlight)                     -> 3V3
 *   VCC                                  -> VU / VIN (5V se jumper J1 aberto) ou 3V3 (se J1 fechado)
 *   GND                                  -> GND
 *
 * Ordem de prioridade automatica (Modo AUTO):
 *   0. Notificacoes pop-up (~5s) — toque dispensa na hora
 *   1. Musica (YTM vermelho / Spotify verde — 6 modos + botoes touch Prev / Play-Pause / Next)
 *   2. Discord (Call voz/cam — ondas 12 bandas + botoes touch Mute / Deafen)
 *   3. Jogo (Steam + 30+ PC Games — capa 150x150 + tempo + CPU/GPU/Temp ao vivo)
 *   4. Standby (Relogio 24h gigante + Clima + Gato Touch Interativo 4x)
 *   + Monitor PC (barras + grafico sparkline tempo real) + Timer Pomodoro Touch + Menu Swipe-Down
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266mDNS.h>
#include <SPI.h>
#include <SD.h>
#include <EEPROM.h>
#include <time.h>
#include <math.h>
#include <Adafruit_GFX.h>
// Driver da tela 2.4" SPI 240x320:
//   1 = ST7789V (padrao — paineis 2.4" SPI ST7789V modernos)
//   0 = ILI9341 (paineis 2.4" SPI ILI9341 classicos)
#define USE_ST7789V_DRIVER  1
#define ST7789_INVERT_DEF   false // Se as cores ficarem invertidas, use /view?mode=invert (salva na EEPROM!)
#if USE_ST7789V_DRIVER
  #include <Adafruit_ST7789.h>
#else
  #include <Adafruit_ILI9341.h>
#endif
#include <XPT2046_Touchscreen.h>
#include <ArduinoJson.h>
#include "secrets.h"
#include "wifi_portal.h"

// ======================== Pinagem Hardware ========================
#define TFT_CS           D8   // GPIO15
#define TFT_DC           D2   // GPIO4
#define TFT_RST          D1   // GPIO5
#define TOUCH_CS         D0   // GPIO16 (sem conflito de boot!)
#define SD_CS            D4   // GPIO2  (pull-up 10k na placa -> perfeito para SD_CS!)
#define DISPLAY_ROTATION 1    // 1 = Horizontal 320x240 | 3 = Invertido 180°

constexpr int16_t SCREEN_W = 320;
constexpr int16_t SCREEN_H = 240;

// ======================== Paleta RGB565 ========================
constexpr uint16_t COL_BG        = 0x0000; // Preto OLED
constexpr uint16_t COL_CARD      = 0x10A2; // Card cinza-azulado escuro
constexpr uint16_t COL_CARD_HI   = 0x18E4; // Card destaque sutil
constexpr uint16_t COL_TEXT      = 0xFFFF; // Branco
constexpr uint16_t COL_MUTED     = 0xAD55; // Cinza claro
constexpr uint16_t COL_TIME      = 0x8C71; // Cinza medio
constexpr uint16_t COL_FRAME     = 0x3186; // Moldura / divisoria
constexpr uint16_t COL_BAR_BG    = 0x2965; // Trilha escura
constexpr uint16_t COL_ACCENT    = 0xF949; // Vermelho YTM (#FF2E4C)
constexpr uint16_t COL_ACCENT2   = 0xFB8C; // Coral YTM
constexpr uint16_t COL_SPOTIFY   = 0x1EAC; // Verde Spotify (#1ED760)
constexpr uint16_t COL_SPOTIFY2  = 0x5F51; // Verde menta Spotify
constexpr uint16_t COL_DISCORD   = 0x5B3E; // Roxo Discord (#5865F2)
constexpr uint16_t COL_DISCORD2  = 0x9C9F; // Lavanda Discord
constexpr uint16_t COL_STEAM     = 0x1CB8; // Azul Steam / Gaming (#1B98E0)
constexpr uint16_t COL_CYAN      = 0x06FF; // Ciano DeskHub / Monitor PC
constexpr uint16_t COL_WHATSAPP  = 0x268C; // Verde WhatsApp
constexpr uint16_t COL_SUN       = 0xFEA0; // Amarelo ouro
constexpr uint16_t COL_MOON      = 0xFFE8; // Lua suave
constexpr uint16_t COL_CLOUD     = 0xE71C; // Nuvem clara
constexpr uint16_t COL_CLOUD_DK  = 0x9CF3; // Nuvem escura
constexpr uint16_t COL_RAIN      = 0x3DDF; // Chuva azul
constexpr uint16_t COL_BOLT      = 0xFFE0; // Raio
constexpr uint16_t COL_CAT_FUR   = 0x31AA; // Pelo gato frajola
constexpr uint16_t COL_CAT_EAR   = 0x6B6D; // Orelha gato
constexpr uint16_t COL_CAT_PINK  = 0xFB56; // Rosa miau / coracao
constexpr uint16_t COL_FLOOR     = 0xDD4E; // Chao pontilhado bege
constexpr uint16_t COL_POMO      = 0xFC60; // Laranja Pomodoro

// ======================== Geometria & Buffers (Alinhados 4 bytes) ========================
constexpr int16_t MAX_COVER_DIM  = 100; // 100x100 RGB565 = 20.000 bytes (RAM super folgada no ESP8266!)
constexpr int16_t SPIN_D         = 188; // Disco giratorio gigante 188 px!
constexpr float   SPIN_HALF      = (SPIN_D - 1) * 0.5f;
constexpr int16_t SPIN_CX        = 160;
constexpr int16_t SPIN_CY        = 118;
constexpr int16_t SPIN_RING_IN   = 96;
constexpr int16_t SPIN_RING_OUT  = 100;

constexpr int16_t VINYL_CX       = 160;
constexpr int16_t VINYL_CY       = 84;
constexpr int16_t VINYL_R        = 66;  // Vinil grafico 133 px
constexpr int16_t VINYL_RING_IN  = 70;
constexpr int16_t VINYL_RING_OUT = 73;

constexpr uint8_t EQ_BANDS       = 24;
constexpr int     HIST_LEN       = 40;

constexpr unsigned long PLAYING_DISCONNECT_MS    = 25000;
constexpr unsigned long PAUSED_IDLE_MS           = 45000;
constexpr unsigned long PAUSED_YIELD_ACTIVITY_MS = 6000;
constexpr unsigned long ACTIVITY_TIMEOUT_MS      = 35000;
constexpr unsigned long WEATHER_REFRESH_MS       = 900000;
constexpr unsigned long WEATHER_RETRY_MS         = 60000;

#if USE_ST7789V_DRIVER
Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
#else
Adafruit_ILI9341 tft(TFT_CS, TFT_DC, TFT_RST);
#endif
XPT2046_Touchscreen ts(TOUCH_CS);
ESP8266WebServer server(80);

// ======================== Calibracao Touch + Inversao ST7789V (EEPROM) ========================
struct TouchCalData {
  uint16_t magic;
  int16_t minX;
  int16_t maxX;
  int16_t minY;
  int16_t maxY;
  uint8_t invertColors;
};

constexpr uint16_t TOUCH_CAL_MAGIC = 0xD35E;
TouchCalData touchCal = { TOUCH_CAL_MAGIC, 260, 3850, 280, 3800, ST7789_INVERT_DEF ? 1 : 0 };

// ======================== Estados Principais ========================
enum DisplayMode {
  MODE_FULL = 0,
  MODE_SPIN,
  MODE_VINYL,
  MODE_ART,
  MODE_EQ,
  MODE_LYRICS,
  MODE_SYS
};

enum ActiveScreen {
  SCR_CLOCK = 0,
  SCR_MUSIC,
  SCR_DISCORD,
  SCR_GAME,
  SCR_SYS,
  SCR_GEAR,
  SCR_DECK,
  SCR_AUDIO,
  SCR_RADAR,
  SCR_POMODORO,
  SCR_GALLERY,
  SCR_MENU,
  SCR_CALIBRATE,
  SCR_NOTIFY,
  SCR_VOLUME,
  SCR_WIFI_LIST,
  SCR_WIFI_KB
};

enum ViewOverride {
  VIEW_AUTO = 0,
  VIEW_SYS,
  VIEW_GEAR,
  VIEW_DECK,
  VIEW_AUDIO,
  VIEW_RADAR,
  VIEW_CLOCK,
  VIEW_MUSIC,
  VIEW_DISCORD,
  VIEW_GAME,
  VIEW_POMODORO,
  VIEW_GALLERY
};

struct TrackState {
  bool active = false;
  bool playing = false;
  bool isSpotify = false;
  String title = "";
  String artist = "";
  String lyricCurrent = "";
  String lyricNext = "";
  int position = 0;
  int duration = 0;
  String coverHash = "";
  int coverSize = MAX_COVER_DIM;
  DisplayMode mode = MODE_FULL;
};

struct DiscordState {
  bool active = false;
  String channel = "";
  String server = "";
  bool camActive = false;
  bool mutedUi = false;
  bool deafenedUi = false;
  int elapsed = 0;
  int memberCount = 0;
  String membersText = "";
  String avatarHash = "";
  int avatarW = 200;
  int avatarH = 48;
  unsigned long lastUpdateMs = 0;
  unsigned long lastTickMs = 0;
};

struct GameState {
  bool active = false;
  String title = "";
  String platform = "Steam";
  int elapsed = 0;
  int totalHours = 0;
  int achUnlocked = 0;
  int achTotal = 0;
  String coverHash = "";
  int coverSize = MAX_COVER_DIM;
  unsigned long lastUpdateMs = 0;
  unsigned long lastTickMs = 0;
};

struct VolumeHudState {
  bool active = false;
  uint8_t level = 50;
  bool muted = false;
  unsigned long startedMs = 0;
  unsigned long durationMs = 1800;
};

struct NotifyState {
  bool active = false;
  String app = "windows";
  String appName = "PC";
  String title = "";
  String body = "";
  unsigned long startedMs = 0;
  unsigned long durationMs = 5500;
  int lastBarW = -1;
};

struct SysStatsState {
  bool valid = false;
  uint8_t cpu = 0;
  uint8_t ram = 0;
  uint8_t gpu = 0;
  int gpuTemp = 0;
  unsigned long lastUpdateMs = 0;
  uint8_t cpuHist[HIST_LEN] = {0};
  uint8_t gpuHist[HIST_LEN] = {0};
  uint8_t histHead = 0;
  uint8_t histCount = 0;
};

struct PomodoroState {
  bool running = false;
  bool isBreak = false;
  int totalSec = 25 * 60;
  int remSec = 25 * 60;
  unsigned long lastTickMs = 0;
  int lastRingDeg = -1;
};

struct GearState {
  bool valid = false;
  bool btOn = false;
  bool prevBtOn = false;
  bool hasPrevBt = false;
  String btName = "Fone BT";
  int btBat = -1;
  bool micMuted = false;
  String micName = "Microfone";
  String outName = "Alto-falantes";
  int vol = 50;
  bool volMuted = false;
  bool mOn = false;
  String mName = "8BitDo Mouse";
  int mBat = -1;
  String mInfo = "2.4G";
  bool kOn = false;
  String kName = "8BitDo Teclado";
  int kBat = -1;
  String kInfo = "2.4G";
  bool cOn = false;
  String cName = "8BitDo Controle";
  int cBat = -1;
  String cInfo = "XInput";
  String usd = "--";
  String usdPct = "0.0%";
  String btc = "--";
  String btcPct = "0.0%";
  String netDown = "0.0M";
  String netUp = "0.0M";
  unsigned long lastUpdateMs = 0;
};

struct DeckSlot {
  String label;
  String icon;
  String color;
  String action;
};

DeckSlot deckSlots[6] = {
  { "MIC",      "mic",     "green",  "mic_mute" },
  { "SOM",      "vol",     "cyan",   "vol_mute" },
  { "CLIP",     "cam",     "yellow", "deck_clip" },
  { "DISCORD",  "discord", "purple", "deck_discord" },
  { "TRAVAR",   "lock",    "orange", "deck_lock" },
  { "TELA OFF", "moon",    "blue",   "deck_screen_off" }
};

TrackState track;
DiscordState discord;
GameState game;
NotifyState notify;
SysStatsState sysStats;
PomodoroState pomo;
VolumeHudState volHud;
GearState gear;

ActiveScreen currentScreen = SCR_CLOCK;
ViewOverride viewOverride = VIEW_AUTO;
bool menuOpen = false;
bool calActive = false;
bool wifiUiActive = false;
bool wifiKbOpen = false;
uint8_t wifiListPage = 0;
uint8_t wifiKbMode = 0; // 0=abc, 1=ABC, 2=123/!@#
bool wifiKbShowPass = true;
String wifiKbSsid = "";
String wifiKbPass = "";
String wifiUiStatusMsg = "";
uint8_t calStage = 0;
int16_t calRawX1 = 0, calRawY1 = 0;
unsigned long lastViewChangeMs = 0;

// Flags de renderizacao diferida
bool needModeReset    = false;
bool needHeaderRedraw = false;
bool needTitleRedraw  = false;
bool needArtistRedraw = false;
bool needCoverRedraw  = false;
bool needLyricsRedraw = false;
bool needSpinFrame    = false;
bool needRingRedraw   = false;
bool needDiscordReset = false;
bool needGameReset    = false;
bool needSysRedraw    = false;
bool needNotifyDraw   = false;
bool needPomoRedraw   = false;
bool needGalleryDraw  = false;
bool needVolDraw      = false;
bool needWifiUiRedraw = false;
bool needGearRedraw   = false;
bool needDeckRedraw   = false;
bool needAudioRedraw  = false;
bool needRadarRedraw  = false;
bool needBadgeRedraw  = false;
unsigned long lastAudioDragCmdMs = 0;

// ======================== Estado do Cartao SD (Cache de Capas + Galeria + Config) ========================
bool sdReady = false;
uint32_t sdCacheHits = 0;
uint16_t pomoCompletedCount = 0;
uint16_t catTotalPets = 0;
constexpr uint8_t MAX_WALLPAPERS = 12;
String sdWallpapers[MAX_WALLPAPERS];
uint8_t sdWallpaperCount = 0;
uint8_t sdWallpaperIdx = 0;
int lastGalleryMinute = -1;

unsigned long lastHttpActivityMs = 0;
unsigned long pausedSinceMs = 0;
unsigned long lastTickMs = 0;

// Marquee
int titleScrollOffset = 0;
int artistScrollOffset = 0;
unsigned long lastScrollMs = 0;
unsigned long titlePauseUntilMs = 0;
unsigned long artistPauseUntilMs = 0;

// Buffer de capa (100x100 RGB565 = 20 KB, alinhado em 4 bytes)
alignas(4) uint16_t coverBuf[MAX_COVER_DIM * MAX_COVER_DIM];
bool hasCoverData = false;
int storedCoverW = 0;
int storedCoverH = 0;
String storedCoverHash = "";

// Spin / Vinyl / EQ
int8_t spinHalfW[SPIN_D];
float spinAngleRad = 0.0f;
unsigned long lastSpinMs = 0;
int lastRingDeg = -1;
uint8_t eqCur[EQ_BANDS];
uint8_t eqTarget[EQ_BANDS];
uint8_t eqPeak[EQ_BANDS];
unsigned long lastEqMs = 0;

// Upload /cover
int uploadW = MAX_COVER_DIM;
int uploadH = MAX_COVER_DIM;
int uploadRow = 0;
int uploadCol = 0;
bool uploadHasHiByte = false;
uint8_t uploadHiByte = 0;
bool coverUploadActive = false;

// Cache incremental zero-flicker
int lastSysCpu = -1, lastSysRam = -1, lastSysGpu = -1, lastSysTemp = -999;
bool lastSysValid = false;
uint8_t lastSysDotMask = 0xFF;
int lastGameCpu = -1, lastGameGpu = -1, lastGameTemp = -999;
unsigned long lastDiscordWaveMs = 0;
uint8_t discordWavePhase = 0;
uint8_t discordBarPrev[12] = {0};

// Fila de comandos reversos (Touch no ESP -> executa no PC / Firefox!)
constexpr uint8_t CMD_QUEUE_MAX = 8;
String cmdQueue[CMD_QUEUE_MAX];
uint8_t cmdHead = 0;
uint8_t cmdTail = 0;

// ======================== Relogio & Clima ========================
struct WeatherState {
  bool hasLocation = false;
  bool hasWeather = false;
  float lat = -23.55f;
  float lon = -46.63f;
  long utcOffsetSec = -10800;
  float tempC = 0.0f;
  int weatherCode = -1;
  bool isDay = true;
  unsigned long lastFetchMs = 0;
};

WeatherState weather;
String lastClockStr = "";
int lastClockSec = -1;
int lastRenderedMday = -1;
bool weatherDirty = true;
const char* const WEEKDAYS_EN[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };

// ======================== Gato Pixel-Art Touch Interativo (Escala 4x -> 64x44 px!) ========================
constexpr int16_t CAT_GRID_W = 16;
constexpr int16_t CAT_GRID_H = 11;
constexpr int16_t CAT_SCALE  = 4;
constexpr int16_t CAT_W      = CAT_GRID_W * CAT_SCALE; // 64 px
constexpr int16_t CAT_H      = CAT_GRID_H * CAT_SCALE; // 44 px
constexpr int16_t FLOOR_Y    = 222;
constexpr int16_t CAT_BASE_Y = FLOOR_Y - CAT_H;       // y = 178..221
constexpr int16_t CAT_ZONE_Y = 114;                    // Zona blindada abaixo do relogio/clima!

const char SPR_SIT_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....","......#g###g....",
  "..#..#######.#..",".#....##y##y#...",".#...#######.#..",".#.....wwww.....",
  "..#...#wwww.....","...####www#.....","...####w###w...."
};
const char SPR_SIT_WAG[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....","......#g###g....",
  ".#...#######.#..",".#....##y##y#...","..#..#######.#..","..#....wwww.....",
  "..#...#wwww.....","...####www#.....","...####w###w...."
};
const char SPR_SIT_BLINK[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....","......#g###g....",
  "..#..#######.#..",".#....#######...",".#...#######.#..",".#.....wwww.....",
  "..#...#wwww.....","...####www#.....","...####w###w...."
};
const char SPR_MEOW[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","......##...#....","..#...#g###g....",".#...#######.#..",
  ".#....##y##y#...",".#...####p##.#..","..#....wwww.....","..#...#wwww.....",
  "...####www#.....","...####www#.....","...####w###w...."
};
const char SPR_STAND[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","......##...#....",".#....#g###g....",".#...#######.#..",
  ".#....##y##y#...","..#..#######.#..","..#...#wwww.....","...#####www#....",
  "...#########....","...#.#...#.#....","...w.w...w.w...."
};
const char SPR_WALK_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","......##...#....","..#...#g###g....",".#...#######.#..",
  ".#....##y##y#...","..#..#######.#..","..#...#wwww.....","...#####www#....",
  "...#########....","..#...#.#...#...","..w...w.w...w..."
};
const char SPR_WALK_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","......##...#....",".#....#g###g....",".#...#######.#..",
  "..#...##y##y#...","..#..#######.#..","..#...#wwww.....","...#####www#....",
  "...#########....","....#.#..#.#....","....w.w..w.w...."
};
const char SPR_FRONT[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","....##....##....","....#g####g#....",
  "...##########...","....#y####y#....","...##########...",".....#wwww#.....",
  ".....#wwww#.....",".....#w##w#.....",".....ww##ww....."
};
const char SPR_BACK[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","....##....##....","....########....",
  "....########....","....###..###....","....###..###....","....###..###....",
  "....###..###....","....###..###....","....w######w...."
};
const char SPR_SLEEP_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","................","................",
  "................","........#..#....",".......#g##g#...","...##########...",
  "..###########...",".####www#####...","..###wwwwww##..."
};
const char SPR_SLEEP_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","................","................",
  "................","................","........#..#....","...####g##g##...",
  "..###########...",".####www#####...","..###wwwwww##..."
};
const char SPR_PLAY_PAW[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....",".#....#g###g....",
  ".#...#######.#..","..#...##y##y#...","..#..#######.#..","..#....wwww..w..",
  "...#####www#w...","...####www#.....","...w##w###......"
};
const char SPR_STRETCH[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","..#.............",".#..............",".#..............",
  "..#.............","..###...##..#...","..####..#g##g...","..#########.#...",
  "..###..#y#y##...","..#.#...wwww....","..w.w....wwww..."
};
const char SPR_GROOM_1[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....","......#g###g....",
  "..#..#######.#..",".#....#####w#...",".#...####pww.#..",".#.....wwww.....",
  "..#...#wwww.....","...####www#.....","...####w###w...."
};
const char SPR_GROOM_2[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "................","................","......##...#....","......#g###g....",
  "..#..#######.#..",".#....##y##y#...",".#...#####ww.#..",".#.....wwww.....",
  "..#...#wwww.....","...####www#.....","...####w###w...."
};
const char SPR_JUMP[CAT_GRID_H][CAT_GRID_W + 1] PROGMEM = {
  "......##...#....","......#g###g....",".#...#######.#..",".#....##y##y#...",
  "..#..#######.#..","..#....wwww.....","...#####www#....","...#########....",
  "..#.#.....#.#...","..w.w.....w.w...","................"
};

enum CatAction {
  CAT_SIT = 0, CAT_STAND, CAT_WALK, CAT_MEOW, CAT_SPIN,
  CAT_PLAY, CAT_SLEEP, CAT_STRETCH, CAT_GROOM, CAT_JUMP,
  CAT_BUTTERFLY, CAT_PET, CAT_EAT
};

struct CatState {
  CatAction action = CAT_SIT;
  int16_t x = 112;
  int16_t yOffset = 0;
  int16_t prevX = 112;
  int16_t prevYOffset = 0;
  bool facingLeft = false;
  uint8_t step = 0;
  uint8_t happiness = 3; // 0..5 coracoes
  unsigned long lastFrameMs = 0;
  unsigned long actionEndMs = 0;
  int8_t walkDir = 1;
  int16_t ballX = 210;
  int16_t ballY = FLOOR_Y - 7;
  int8_t ballVx = 6;
  int8_t ballVy = -5;
  bool ballVisible = false;
  int16_t prevBallX = -20;
  int16_t prevBallY = -20;
};

CatState cat;

// ======================== Utilitarios ========================
void enqueuePcCommand(const String& cmd) {
  uint8_t nextTail = (cmdTail + 1) % CMD_QUEUE_MAX;
  if (nextTail == cmdHead) {
    cmdHead = (cmdHead + 1) % CMD_QUEUE_MAX;
  }
  cmdQueue[cmdTail] = cmd;
  cmdTail = nextTail;
}

String drainCommandsJsonArray() {
  String out = "[";
  bool first = true;
  while (cmdHead != cmdTail) {
    if (!first) out += ",";
    out += "\"" + cmdQueue[cmdHead] + "\"";
    cmdHead = (cmdHead + 1) % CMD_QUEUE_MAX;
    first = false;
  }
  out += "]";
  return out;
}

inline uint16_t themeAccent()  { return track.isSpotify ? COL_SPOTIFY  : COL_ACCENT;  }
inline uint16_t themeAccent2() { return track.isSpotify ? COL_SPOTIFY2 : COL_ACCENT2; }
inline bool hasMusicCoverReady() {
  return hasCoverData && storedCoverW > 0 && storedCoverH > 0 &&
    storedCoverW <= MAX_COVER_DIM && storedCoverH <= MAX_COVER_DIM &&
    !storedCoverHash.startsWith("steam_") && !storedCoverHash.startsWith("game_") && !storedCoverHash.startsWith("dc_");
}

inline bool hasDiscordAvatarsReady() {
  return hasCoverData && storedCoverW > 0 && storedCoverH > 0 &&
    discord.avatarHash.length() > 0 && storedCoverHash == discord.avatarHash;
}

void initSpinMask() {
  const float r2 = SPIN_HALF * SPIN_HALF;
  for (int i = 0; i < SPIN_D; i++) {
    float dy = (float)i - SPIN_HALF;
    float rem = r2 - dy * dy;
    spinHalfW[i] = (rem > 0.0f) ? (int8_t)floorf(sqrtf(rem)) : 0;
  }
}

void loadTouchCalibration() {
  EEPROM.begin(DH_EEPROM_TOTAL_SIZE);
  TouchCalData saved;
  EEPROM.get(0, saved);
  if (saved.magic == TOUCH_CAL_MAGIC &&
      abs(saved.maxX - saved.minX) > 1000 &&
      abs(saved.maxY - saved.minY) > 1000) {
    touchCal = saved;
  }
}

void saveTouchCalibration() {
  touchCal.magic = TOUCH_CAL_MAGIC;
  EEPROM.put(0, touchCal);
  EEPROM.commit();
}

// ======================== Funcoes do Cartao SD (FAT32 — Cache + Galeria + Config) ========================
String sanitizeHashForSd(const String& hash) {
  String out = "";
  for (size_t i = 0; i < hash.length() && out.length() < 24; i++) {
    char c = hash[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
      out += c;
    }
  }
  return out;
}

void sdLogLine(const String& msg) {
  if (!sdReady) return;
  File f = SD.open("/logs.txt", FILE_WRITE);
  if (f) {
    f.print("["); f.print(millis() / 1000); f.print("s] ");
    f.println(msg);
    f.close();
  }
}

void saveSdConfig() {
  if (!sdReady) return;
  SD.remove("/deskhub.json");
  File f = SD.open("/deskhub.json", FILE_WRITE);
  if (!f) return;
  JsonDocument doc;
  doc["minX"] = touchCal.minX;
  doc["maxX"] = touchCal.maxX;
  doc["minY"] = touchCal.minY;
  doc["maxY"] = touchCal.maxY;
  doc["catHappiness"] = cat.happiness;
  doc["catTotalPets"] = catTotalPets;
  doc["pomoCompleted"] = pomoCompletedCount;
  serializeJson(doc, f);
  f.close();
}

void loadSdConfig() {
  if (!sdReady || !SD.exists("/deskhub.json")) return;
  File f = SD.open("/deskhub.json", FILE_READ);
  if (!f) return;
  JsonDocument doc;
  if (!deserializeJson(doc, f)) {
    if (doc["minX"].is<int>() && doc["maxX"].is<int>()) {
      int16_t mnX = doc["minX"], mxX = doc["maxX"], mnY = doc["minY"], mxY = doc["maxY"];
      if (abs(mxX - mnX) > 1000 && abs(mxY - mnY) > 1000) {
        touchCal.minX = mnX; touchCal.maxX = mxX; touchCal.minY = mnY; touchCal.maxY = mxY;
      }
    }
    cat.happiness = constrain((int)(doc["catHappiness"] | 3), 0, 5);
    catTotalPets = doc["catTotalPets"] | 0;
    pomoCompletedCount = doc["pomoCompleted"] | 0;
  }
  f.close();
}

void scanSdWallpapers() {
  sdWallpaperCount = 0;
  if (!sdReady || !SD.exists("/wallpapers")) return;
  File dir = SD.open("/wallpapers");
  if (!dir) return;
  while (sdWallpaperCount < MAX_WALLPAPERS) {
    File entry = dir.openNextFile();
    if (!entry) break;
    if (!entry.isDirectory()) {
      String nm = String(entry.name());
      int slash = nm.lastIndexOf('/');
      if (slash >= 0) nm = nm.substring(slash + 1);
      String low = nm; low.toLowerCase();
      if (low.endsWith(".raw") && entry.size() >= (uint32_t)SCREEN_W * SCREEN_H * 2) {
        sdWallpapers[sdWallpaperCount++] = "/wallpapers/" + nm;
      }
    }
    entry.close();
  }
  dir.close();
}

bool saveCoverToSd(const String& hash, int w, int h) {
  if (!sdReady || hash.length() == 0 || w <= 0 || h <= 0) return false;
  String safe = sanitizeHashForSd(hash);
  if (safe.length() == 0) return false;
  String path = "/cache/" + safe + ".raw";
  if (SD.exists(path)) SD.remove(path);
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  uint16_t hdr[2] = { (uint16_t)w, (uint16_t)h };
  f.write((const uint8_t*)hdr, 4);
  f.write((const uint8_t*)coverBuf, (size_t)w * h * 2);
  f.close();
  return true;
}

bool loadCoverFromSd(const String& hash, int reqSize) {
  if (!sdReady || hash.length() == 0) return false;
  String safe = sanitizeHashForSd(hash);
  if (safe.length() == 0) return false;
  String path = "/cache/" + safe + ".raw";
  if (!SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  uint16_t hdr[2] = { 0, 0 };
  if (f.read((uint8_t*)hdr, 4) != 4) { f.close(); return false; }
  int w = hdr[0], h = hdr[1];
  if (w < 16 || w > MAX_COVER_DIM || h < 16 || h > MAX_COVER_DIM || w != reqSize) {
    f.close(); return false;
  }
  size_t needBytes = (size_t)w * h * 2;
  size_t got = f.read((uint8_t*)coverBuf, needBytes);
  f.close();
  if (got != needBytes) return false;

  storedCoverW = w;
  storedCoverH = h;
  storedCoverHash = hash;
  hasCoverData = true;
  sdCacheHits++;
  return true;
}

void initSdCard() {
  sdReady = SD.begin(SD_CS);
  if (!sdReady) {
    Serial.println("SD Card nao detectado (modo normal sem SD).");
    return;
  }
  if (!SD.exists("/cache"))      SD.mkdir("/cache");
  if (!SD.exists("/wallpapers")) SD.mkdir("/wallpapers");
  loadSdConfig();
  scanSdWallpapers();
  sdLogLine("DeskHub v3.0 boot OK | wallpapers=" + String(sdWallpaperCount));
  Serial.printf("SD Card OK! Wallpapers encontrados: %u\n", sdWallpaperCount);
}

DisplayMode parseDisplayMode(const char* modeStr) {
  if (!modeStr) return MODE_FULL;
  if (strcmp(modeStr, "spin") == 0)   return MODE_SPIN;
  if (strcmp(modeStr, "vinyl") == 0)  return MODE_VINYL;
  if (strcmp(modeStr, "art") == 0)    return MODE_ART;
  if (strcmp(modeStr, "eq") == 0)     return MODE_EQ;
  if (strcmp(modeStr, "lyrics") == 0) return MODE_LYRICS;
  if (strcmp(modeStr, "sys") == 0)    return MODE_SYS;
  return MODE_FULL;
}

String formatTime(int totalSeconds) {
  if (totalSeconds < 0) totalSeconds = 0;
  char buf[12];
  snprintf(buf, sizeof(buf), "%d:%02d", totalSeconds / 60, totalSeconds % 60);
  return String(buf);
}

String formatDurationLong(int secs) {
  if (secs < 0) secs = 0;
  int h = secs / 3600;
  int m = (secs % 3600) / 60;
  int s = secs % 60;
  char buf[16];
  if (h > 0) snprintf(buf, sizeof(buf), "%dh%02d", h, m);
  else snprintf(buf, sizeof(buf), "%d:%02d", m, s);
  return String(buf);
}

void drawTextBoxLine(const String& text, int scrollOffset, int16_t boxX, int16_t boxW, int16_t y, uint16_t color, uint8_t size, uint16_t bgCol = COL_BG, bool centered = true) {
  int16_t charW = 6 * size;
  int16_t charH = 8 * size;
  int maxChars = max(4, (int)(boxW / charW));
  tft.fillRect(boxX, y, boxW, charH + 1, bgCol);
  tft.setTextSize(size);
  tft.setTextColor(color, bgCol);

  if ((int)text.length() <= maxChars) {
    int16_t x = centered ? (boxX + (boxW - (int)text.length() * charW) / 2) : boxX;
    if (x < boxX) x = boxX;
    tft.setCursor(x, y);
    tft.print(text);
    return;
  }

  String looped = text + "   -   " + text;
  int cycle = text.length() + 7;
  int start = scrollOffset % cycle;
  String slice = looped.substring(start, start + maxChars);
  int16_t x = centered ? (boxX + (boxW - maxChars * charW) / 2) : boxX;
  tft.setCursor(x, y);
  tft.print(slice);
}

void drawWrappedBox(const String& text, int16_t boxX, int16_t boxW, int16_t startY, int maxLines, uint8_t size, uint16_t color, int16_t boxHeight = 0, uint16_t bgCol = COL_BG) {
  int16_t charW = 6 * size;
  int16_t lineH = 8 * size + 4;
  int maxCols = max(6, (int)((boxW - 4) / charW));

  String lines[6];
  int lineCount = 0;
  String remaining = text;
  remaining.trim();

  while (remaining.length() > 0 && lineCount < maxLines && lineCount < 6) {
    if ((int)remaining.length() <= maxCols) {
      lines[lineCount++] = remaining;
      break;
    }
    int cut = remaining.lastIndexOf(' ', maxCols);
    if (cut <= 0) cut = maxCols;
    lines[lineCount] = remaining.substring(0, cut);
    lines[lineCount].trim();
    lineCount++;
    remaining = remaining.substring(cut);
    remaining.trim();
  }
  if (lineCount == 0) return;

  int16_t totalH = (lineCount - 1) * lineH + (8 * size);
  int16_t y0 = (boxHeight > totalH) ? (startY + (boxHeight - totalH) / 2) : startY;

  tft.setTextSize(size);
  tft.setTextColor(color, bgCol);
  for (int i = 0; i < lineCount; i++) {
    int16_t tw = lines[i].length() * charW;
    int16_t x = boxX + (boxW - tw) / 2;
    if (x < boxX) x = boxX;
    tft.setCursor(x, y0 + i * lineH);
    tft.print(lines[i]);
  }
}

void drawScaledCover(int16_t dx0, int16_t dy0, int16_t targetDim, uint16_t borderCol, bool isGame) {
  tft.drawRect(dx0 - 1, dy0 - 1, targetDim + 2, targetDim + 2, borderCol);
  bool ready = isGame
    ? (hasCoverData && storedCoverW > 0 && storedCoverH > 0 && storedCoverHash == game.coverHash && game.coverHash.length() > 0)
    : hasMusicCoverReady();

  if (!ready) {
    tft.fillRect(dx0, dy0, targetDim, targetDim, COL_CARD);
    int16_t cx = dx0 + targetDim / 2;
    int16_t cy = dy0 + targetDim / 2;
    if (isGame) {
      tft.fillCircle(cx, cy, 24, COL_STEAM);
      tft.fillRoundRect(cx - 14, cy - 8, 28, 16, 5, COL_TEXT);
      tft.fillCircle(cx - 6, cy, 2, COL_STEAM);
      tft.fillCircle(cx + 6, cy - 2, 2, COL_STEAM);
      tft.fillCircle(cx + 9, cy + 2, 2, COL_STEAM);
    } else {
      tft.fillCircle(cx, cy, 24, themeAccent());
      tft.fillTriangle(cx - 6, cy - 11, cx - 6, cy + 11, cx + 13, cy, COL_TEXT);
    }
    return;
  }

  alignas(4) uint16_t rowBuf[210];
  int16_t drawW = min(targetDim, (int16_t)208);
  for (int dy = 0; dy < drawW; dy++) {
    int sy = (dy * storedCoverH) / drawW;
    const uint16_t* srcLine = &coverBuf[sy * storedCoverW];
    for (int dx = 0; dx < drawW; dx++) {
      int sx = (dx * storedCoverW) / drawW;
      rowBuf[dx] = srcLine[sx];
    }
    tft.drawRGBBitmap(dx0, dy0 + dy, rowBuf, drawW, 1);
    if ((dy & 15) == 15) yield();
  }
}

void drawTouchButton(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, uint16_t fillCol, uint16_t borderCol, uint16_t txtCol, uint8_t txtSz = 1) {
  tft.fillRoundRect(x, y, w, h, 6, fillCol);
  tft.drawRoundRect(x, y, w, h, 6, borderCol);
  tft.setTextSize(txtSz);
  tft.setTextColor(txtCol, fillCol);
  int16_t tw = strlen(label) * 6 * txtSz;
  int16_t th = 8 * txtSz;
  tft.setCursor(x + (w - tw) / 2, y + (h - th) / 2);
  tft.print(label);
}

// ======================== Logos de Apps e Players ========================
uint16_t colorForApp(const String& app) {
  if (app == "discord")  return COL_DISCORD;
  if (app == "steam" || app == "game") return COL_STEAM;
  if (app == "whatsapp") return COL_WHATSAPP;
  if (app == "bt")       return 0x1DDF; // Azul Bluetooth brilhante
  if (app == "deck")     return COL_POMO;
  if (app == "pc")       return COL_CYAN;
  return COL_TEXT;
}

void drawPlayerLogo(int16_t cx, int16_t cy, int16_t r = 9) {
  if (track.isSpotify) {
    tft.fillCircle(cx, cy, r, COL_SPOTIFY);
    tft.drawFastHLine(cx - 5, cy - 3, 11, COL_BG);
    tft.drawFastHLine(cx - 4, cy,     9,  COL_BG);
    tft.drawFastHLine(cx - 3, cy + 3, 7,  COL_BG);
  } else {
    tft.fillCircle(cx, cy, r, COL_ACCENT);
    tft.drawCircle(cx, cy, r - 3, COL_TEXT);
    tft.fillTriangle(cx - 2, cy - 3, cx - 2, cy + 3, cx + 4, cy, COL_TEXT);
  }
}

void drawAppLogo(const String& app, int16_t cx, int16_t cy, int16_t r = 9) {
  if (app == "discord") {
    tft.fillCircle(cx, cy, r, COL_DISCORD);
    tft.fillRoundRect(cx - 5, cy - 3, 11, 7, 2, COL_TEXT);
    tft.fillCircle(cx - 2, cy, 1, COL_DISCORD);
    tft.fillCircle(cx + 2, cy, 1, COL_DISCORD);
  } else if (app == "steam") {
    tft.fillCircle(cx, cy, r, COL_STEAM);
    tft.drawCircle(cx + 3, cy - 2, 3, COL_TEXT);
    tft.drawLine(cx - 4, cy + 3, cx + 1, cy - 1, COL_TEXT);
    tft.fillCircle(cx - 3, cy + 3, 2, COL_TEXT);
  } else if (app == "game") {
    tft.fillCircle(cx, cy, r, COL_STEAM);
    tft.fillRoundRect(cx - 5, cy - 3, 11, 6, 2, COL_TEXT);
    tft.drawPixel(cx - 3, cy, COL_STEAM);
    tft.drawPixel(cx + 2, cy - 1, COL_STEAM);
    tft.drawPixel(cx + 4, cy + 1, COL_STEAM);
  } else if (app == "bt") {
    tft.fillCircle(cx, cy, r, 0x1DDF);
    // Arco de fone de ouvido em branco
    tft.drawCircle(cx, cy, r - 4, COL_TEXT);
    tft.fillRect(cx - r + 2, cy + 1, (r - 2) * 2, r - 2, 0x1DDF);
    tft.fillRoundRect(cx - (r - 3), cy - 1, 3, 6, 1, COL_TEXT);
    tft.fillRoundRect(cx + (r - 5), cy - 1, 3, 6, 1, COL_TEXT);
  } else if (app == "whatsapp") {
    tft.fillCircle(cx, cy, r, COL_WHATSAPP);
    tft.drawCircle(cx, cy, r - 3, COL_TEXT);
    tft.drawLine(cx - 2, cy - 2, cx + 2, cy + 2, COL_TEXT);
  } else {
    tft.fillCircle(cx, cy, r, COL_CYAN);
    tft.fillRect(cx - 4, cy - 3, 9, 6, COL_TEXT);
    tft.drawFastHLine(cx - 3, cy + 5, 7, COL_BG);
  }
}

// ======================== Indicador de Paginacao Touch (Rodape Discreto) ========================
void drawSwipeIndicator(int activeIdx, int totalDots) {
  if (totalDots < 2) return;
  int16_t spacing = 12;
  int16_t startX = (SCREEN_W - (totalDots - 1) * spacing) / 2;
  for (int i = 0; i < totalDots; i++) {
    uint16_t col = (i == activeIdx) ? COL_CYAN : COL_FRAME;
    tft.fillCircle(startX + i * spacing, SCREEN_H - 5, (i == activeIdx) ? 3 : 2, col);
  }
}

// ======================== MODO MUSICA (320x240 Widescreen + Controles Touch!) ========================
void drawMediaTouchButtons(int16_t x0, int16_t y0, int16_t totalW, int16_t h) {
  int16_t gap = 6;
  int16_t bw = (totalW - gap * 2) / 3;
  // Prev
  tft.fillRoundRect(x0, y0, bw, h, 6, COL_CARD);
  tft.drawRoundRect(x0, y0, bw, h, 6, COL_FRAME);
  int16_t cx1 = x0 + bw / 2;
  int16_t cy  = y0 + h / 2;
  tft.fillRect(cx1 - 7, cy - 5, 2, 10, COL_TEXT);
  tft.fillTriangle(cx1 - 4, cy, cx1 + 5, cy - 5, cx1 + 5, cy + 5, COL_TEXT);

  // Play / Pause (destaque na cor do player!)
  int16_t x2 = x0 + bw + gap;
  tft.fillRoundRect(x2, y0, bw, h, 6, themeAccent());
  int16_t cx2 = x2 + bw / 2;
  if (track.playing) {
    tft.fillRect(cx2 - 5, cy - 6, 3, 12, COL_TEXT);
    tft.fillRect(cx2 + 2, cy - 6, 3, 12, COL_TEXT);
  } else {
    tft.fillTriangle(cx2 - 4, cy - 6, cx2 - 4, cy + 6, cx2 + 6, cy, COL_TEXT);
  }

  // Next
  int16_t x3 = x2 + bw + gap;
  tft.fillRoundRect(x3, y0, bw, h, 6, COL_CARD);
  tft.drawRoundRect(x3, y0, bw, h, 6, COL_FRAME);
  int16_t cx3 = x3 + bw / 2;
  tft.fillTriangle(cx3 - 5, cy - 5, cx3 - 5, cy + 5, cx3 + 4, cy, COL_TEXT);
  tft.fillRect(cx3 + 5, cy - 5, 2, 10, COL_TEXT);
}

void drawMusicProgressBar(int16_t x, int16_t y, int16_t w, int16_t h) {
  int fillW = 0;
  if (track.duration > 0) {
    fillW = constrain((int)((long)track.position * w / track.duration), 0, w);
  }
  if (fillW > 0) tft.fillRect(x, y, fillW, h, themeAccent());
  if (fillW < w) tft.fillRect(x + fillW, y, w - fillW, h, COL_BAR_BG);
}

// 1. FULL Widescreen Card Studio: Capa 156x156 com moldura neon + Pill do Player + Progresso com Thumb brilhante!
void drawFullHeaderAndTime() {
  drawMusicProgressBar(0, 0, SCREEN_W, 4);

  // Barra de progresso arredondada com bolinha brilhante (thumb) na ponta
  int16_t bx = 176, by = 152, bw = 134, bh = 6;
  int fillW = (track.duration > 0) ? constrain((int)((long)track.position * bw / track.duration), 0, bw) : 0;
  tft.fillRect(bx - 3, by - 3, bw + 6, bh + 6, COL_BG);
  tft.fillRoundRect(bx, by, bw, bh, 3, COL_BAR_BG);
  if (fillW > 2) tft.fillRoundRect(bx, by, fillW, bh, 3, themeAccent());
  tft.fillCircle(bx + fillW, by + 3, 4, COL_TEXT);
  tft.drawCircle(bx + fillW, by + 3, 5, themeAccent());

  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  char pBuf[10];
  snprintf(pBuf, sizeof(pBuf), "%-6s", formatTime(track.position).c_str());
  tft.setCursor(176, 165);
  tft.print(pBuf);

  String dStr = formatTime(track.duration);
  char dBuf[10];
  snprintf(dBuf, sizeof(dBuf), "%6s", dStr.c_str());
  tft.setTextColor(COL_TIME, COL_BG);
  tft.setCursor(310 - 36, 165);
  tft.print(dBuf);

  drawMediaTouchButtons(176, 184, 134, 34);
}

void drawNeonCornerBrackets(int16_t x, int16_t y, int16_t w, int16_t h, int16_t len, uint16_t col) {
  // 4 cantoneiras graficas futuristas em volta da capa!
  tft.drawFastHLine(x, y, len, col); tft.drawFastVLine(x, y, len, col);
  tft.drawFastHLine(x + w - len, y, len, col); tft.drawFastVLine(x + w - 1, y, len, col);
  tft.drawFastHLine(x, y + h - 1, len, col); tft.drawFastVLine(x, y + h - len, len, col);
  tft.drawFastHLine(x + w - len, y + h - 1, len, col); tft.drawFastVLine(x + w - 1, y + h - len, len, col);
}

void renderFullLayout() {
  tft.fillScreen(COL_BG);
  // Card escuro de profundidade + cantoneiras neon na cor do player
  tft.fillRoundRect(6, 14, 164, 164, 6, COL_CARD);
  drawScaledCover(10, 18, 156, COL_FRAME, false);
  drawNeonCornerBrackets(5, 13, 166, 166, 14, themeAccent());

  // Pill estilizada do servico (Spotify Verde / YT Music Vermelho)
  tft.fillRoundRect(176, 16, 134, 24, 12, COL_CARD);
  tft.drawRoundRect(176, 16, 134, 24, 12, themeAccent());
  drawPlayerLogo(190, 28, 8);
  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(204, 24);
  tft.print(track.isSpotify ? "SPOTIFY HD" : "YT MUSIC HD");

  // Card de informacoes da musica
  drawTextBoxLine(track.title, titleScrollOffset, 174, 140, 56, COL_TEXT, 2, COL_BG, false);
  drawTextBoxLine(track.artist, artistScrollOffset, 174, 140, 82, COL_MUTED, 1, COL_BG, false);

  // Badges visuais sutis de gesto abaixo da capa
  tft.fillRoundRect(8, 188, 160, 30, 6, COL_CARD);
  tft.drawRoundRect(8, 188, 160, 30, 6, 0x2124);
  tft.setTextSize(1);
  tft.setTextColor(COL_CYAN, COL_CARD);   tft.setCursor(16, 193); tft.print("TOQUE CAPA");
  tft.setTextColor(COL_MUTED, COL_CARD);  tft.setCursor(82, 193); tft.print("mudar estilo");
  tft.setTextColor(COL_SUN, COL_CARD);    tft.setCursor(16, 205); tft.print("ARRASTE");
  tft.setTextColor(COL_MUTED, COL_CARD);  tft.setCursor(66, 205); tft.print("trocar tela");

  drawFullHeaderAndTime();
}

// 2. SPIN Gigante (Ø188 px + Anel circular + botoes nos cantos!)
void drawCircularRing(int16_t cx, int16_t cy, int16_t rIn, int16_t rOut, bool forceFull) {
  int targetDeg = 0;
  if (track.duration > 0) {
    targetDeg = constrain((int)((long)track.position * 360 / track.duration), 0, 360);
  }
  if (!forceFull && targetDeg == lastRingDeg) return;

  int startDeg = forceFull ? 0 : min(lastRingDeg, targetDeg);
  int endDeg   = forceFull ? 360 : max(lastRingDeg, targetDeg);
  if (startDeg < 0) startDeg = 0;

  const uint16_t ringCol = themeAccent();
  for (int deg = startDeg; deg < endDeg; deg++) {
    uint16_t col = (deg < targetDeg) ? ringCol : COL_BAR_BG;
    float rad = (deg - 90) * 0.0174532925f;
    float cs = cosf(rad);
    float sn = sinf(rad);
    for (int r = rIn; r <= rOut; r++) {
      int16_t px = cx + (int16_t)roundf(cs * r);
      int16_t py = cy + (int16_t)roundf(sn * r);
      if (px >= 0 && px < SCREEN_W && py >= 0 && py < SCREEN_H) tft.drawPixel(px, py, col);
    }
    if ((deg & 31) == 31) yield();
  }
  lastRingDeg = targetDeg;
}

void renderSpinFrame() {
  if (!hasMusicCoverReady()) return;
  alignas(4) uint16_t spinRow[SPIN_D + 4];
  const float scale = (storedCoverW * 0.5f) / SPIN_HALF;
  const int32_t cosFixed = (int32_t)(cosf(spinAngleRad) * scale * 1024.0f);
  const int32_t sinFixed = (int32_t)(sinf(spinAngleRad) * scale * 1024.0f);
  const int32_t srcCX = ((int32_t)storedCoverW << 9);
  const int32_t srcCY = ((int32_t)storedCoverH << 9);
  const int16_t topY = SPIN_CY - (SPIN_D / 2);

  for (int ry = 0; ry < SPIN_D; ry++) {
    int hw = spinHalfW[ry];
    if (hw <= 0) continue;
    int dy = (int)roundf((float)ry - SPIN_HALF);
    int spanW = min((hw * 2) + 1, (int)SPIN_D);

    int32_t u = srcCX + (-hw) * cosFixed - dy * sinFixed;
    int32_t v = srcCY + (-hw) * sinFixed + dy * cosFixed;
    for (int k = 0; k < spanW; k++) {
      int sx = u >> 10;
      int sy = v >> 10;
      spinRow[k] = ((unsigned)sx < (unsigned)storedCoverW && (unsigned)sy < (unsigned)storedCoverH)
        ? coverBuf[sy * storedCoverW + sx] : COL_BG;
      u += cosFixed;
      v += sinFixed;
    }
    tft.drawRGBBitmap(SPIN_CX - hw, topY + ry, spinRow, spanW, 1);
    if ((ry & 7) == 7) yield();
  }
}

void renderSpinLayout() {
  tft.fillScreen(COL_BG);
  lastRingDeg = -1;
  drawCircularRing(SPIN_CX, SPIN_CY, SPIN_RING_IN, SPIN_RING_OUT, true);
  drawPlayerLogo(20, 20, 10);
  // Mini botoes laterais discretos para Prev / Next
  drawTouchButton(8,   194, 42, 34, "<<", COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(270, 194, 42, 34, ">>", COL_CARD, COL_FRAME, COL_TEXT, 1);
  if (hasMusicCoverReady()) renderSpinFrame();
}

// 3. VINYL Grafico Gigante (Ø133 px + titulo/artista + controles touch!)
void renderGraphicVinylFrame() {
  constexpr int16_t d = VINYL_R * 2 + 1;
  alignas(4) uint16_t vRow[d + 4];
  const int32_t cs = (int32_t)(cosf(spinAngleRad) * 256.0f);
  const int32_t sn = (int32_t)(sinf(spinAngleRad) * 256.0f);
  const int32_t r2Max = (int32_t)VINYL_R * VINYL_R;

  for (int dy = -VINYL_R; dy <= VINYL_R; dy++) {
    int32_t dy2 = (int32_t)dy * dy;
    int hw = (int)floorf(sqrtf((float)(r2Max - dy2)));
    if (hw <= 0) continue;
    int spanW = (hw * 2) + 1;
    for (int k = 0; k < spanW; k++) {
      int dx = k - hw;
      int32_t dist2 = (int32_t)dx * dx + dy2;
      uint16_t pix = 0x10A2;
      if (dist2 <= 36) pix = COL_BG;
      else if (dist2 <= 64) pix = COL_MUTED;
      else if (dist2 <= 520) {
        int32_t rx = (dx * cs + dy * sn) >> 8;
        int32_t ry = (-dx * sn + dy * cs) >> 8;
        if (rx > 7 && abs(ry) <= 2) pix = COL_TEXT;
        else if (dist2 >= 440) pix = themeAccent2();
        else pix = themeAccent();
      } else if (dist2 >= 4020) {
        pix = 0x4228;
      } else {
        int32_t rx = (dx * cs + dy * sn) >> 8;
        int32_t ry = (-dx * sn + dy * cs) >> 8;
        bool inSheen = (abs(rx - ry) <= 8) && ((rx > 14 && ry > 14) || (rx < -14 && ry < -14));
        bool inGroove =
          (dist2 >= 3300 && dist2 <= 3450) || (dist2 >= 2450 && dist2 <= 2580) ||
          (dist2 >= 1700 && dist2 <= 1810) || (dist2 >= 1050 && dist2 <= 1140);
        if (inSheen) pix = 0x5AEB;
        else if (inGroove) pix = 0x2945;
      }
      vRow[k] = pix;
    }
    tft.drawRGBBitmap(VINYL_CX - hw, VINYL_CY + dy, vRow, spanW, 1);
    if ((dy & 15) == 15) yield();
  }
}

void renderVinylLayout() {
  tft.fillScreen(COL_BG);
  lastRingDeg = -1;
  drawCircularRing(VINYL_CX, VINYL_CY, VINYL_RING_IN, VINYL_RING_OUT, true);
  renderGraphicVinylFrame();
  drawPlayerLogo(22, 22, 10);
  drawTextBoxLine(track.title, titleScrollOffset, 10, 300, 168, COL_TEXT, 2, COL_BG, true);
  drawTextBoxLine(track.artist, artistScrollOffset, 10, 300, 190, COL_MUTED, 1, COL_BG, true);
  drawMediaTouchButtons(86, 206, 148, 28);
}

// 4. ART Cinema (Capa 196x196 + barra minimalista)
void renderArtLayout() {
  tft.fillScreen(COL_BG);
  drawScaledCover(62, 6, 196, COL_FRAME, false);
  drawPlayerLogo(24, 24, 10);
  drawTextBoxLine(track.title, titleScrollOffset, 12, 296, 208, COL_TEXT, 1, COL_BG, true);
  drawMusicProgressBar(20, 226, 280, 5);
}

// 5. EQ 24 Bandas HD
void drawEqFooter() {
  drawMusicProgressBar(16, 196, 288, 5);
  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  char pBuf[10]; snprintf(pBuf, sizeof(pBuf), "%-6s", formatTime(track.position).c_str());
  tft.setCursor(16, 208); tft.print(pBuf);
  drawPlayerLogo(160, 214, 8);
  String dStr = formatTime(track.duration);
  char dBuf[10]; snprintf(dBuf, sizeof(dBuf), "%6s", dStr.c_str());
  tft.setTextColor(COL_TIME, COL_BG);
  tft.setCursor(304 - 36, 208); tft.print(dBuf);
}

void renderEqLayout() {
  tft.fillScreen(COL_BG);
  drawTextBoxLine(track.title, titleScrollOffset, 10, 300, 10, COL_TEXT, 2, COL_BG, true);
  drawTextBoxLine(track.artist, artistScrollOffset, 10, 300, 34, COL_MUTED, 1, COL_BG, true);
  for (uint8_t i = 0; i < EQ_BANDS; i++) {
    eqCur[i] = 4; eqTarget[i] = track.playing ? random(20, 110) : 4; eqPeak[i] = 4;
  }
  drawEqFooter();
}

void updateEqAnimation() {
  unsigned long now = millis();
  if (now - lastEqMs < 55) return;
  lastEqMs = now;
  constexpr int16_t eqBaseY = 184;
  constexpr int16_t eqMaxH  = 124;
  constexpr int16_t barW    = 9;
  constexpr int16_t gap     = 3;
  constexpr int16_t startX  = 17; // 24*12 - 3 = 285 px -> centralizado!

  const uint16_t eqLow = themeAccent();
  const uint16_t eqMid = themeAccent2();
  const uint16_t eqTop = track.isSpotify ? COL_TEXT : COL_SUN;

  for (uint8_t i = 0; i < EQ_BANDS; i++) {
    if (track.playing) {
      if (abs((int)eqCur[i] - (int)eqTarget[i]) <= 8) {
        int boost = (i < 14) ? 18 : 0;
        eqTarget[i] = constrain(random(14, 104) + boost, 8, eqMaxH);
      }
      if (eqCur[i] < eqTarget[i]) eqCur[i] = min((int)eqTarget[i], (int)eqCur[i] + 10);
      else eqCur[i] = max((int)eqTarget[i], (int)eqCur[i] - 7);
    } else if (eqCur[i] > 4) eqCur[i] -= 4;

    if (eqCur[i] >= eqPeak[i]) eqPeak[i] = eqCur[i];
    else if (eqPeak[i] > 4) eqPeak[i] -= 2;

    int16_t x = startX + i * (barW + gap);
    int16_t topY = eqBaseY - eqCur[i];
    tft.fillRect(x, eqBaseY - eqMaxH - 4, barW, eqMaxH - eqCur[i] + 4, COL_BG);

    for (int16_t y = eqBaseY - 4; y >= topY; y -= 6) {
      int hFromBase = eqBaseY - y;
      uint16_t segCol = (hFromBase > 86) ? eqTop : ((hFromBase > 48) ? eqMid : eqLow);
      tft.fillRect(x, y - 4, barW, 4, segCol);
    }
    if (eqPeak[i] > eqCur[i] + 4) {
      tft.fillRect(x, eqBaseY - eqPeak[i] - 3, barW, 3, COL_TEXT);
    }
  }
}

// 6. LYRICS HD (Texto grande nitido + botoes touch no rodape!)
void drawLyricsHeader(bool drawTitle) {
  drawMusicProgressBar(0, 0, SCREEN_W, 4);
  if (drawTitle) {
    tft.fillRect(0, 6, 250, 22, COL_BG);
    drawPlayerLogo(16, 17, 8);
    tft.setTextSize(1);
    tft.setTextColor(COL_MUTED, COL_BG);
    String st = track.title;
    if (st.length() > 34) st = st.substring(0, 33) + ".";
    tft.setCursor(30, 14);
    tft.print(st);
    tft.drawFastHLine(10, 31, 300, COL_FRAME);
  }
  char pBuf[10]; snprintf(pBuf, sizeof(pBuf), "%6s", formatTime(track.position).c_str());
  tft.setTextSize(1);
  tft.setTextColor(themeAccent(), COL_BG);
  tft.setCursor(310 - 36, 14);
  tft.print(pBuf);
}

void drawLyricsBodyOnly() {
  tft.fillRect(0, 34, SCREEN_W, 162, COL_BG);
  if (track.lyricCurrent.length() > 0) {
    uint8_t sz = (track.lyricCurrent.length() <= 64) ? 2 : 1;
    drawWrappedBox(track.lyricCurrent, 12, 296, 40, 4, sz, COL_TEXT, 96);
    tft.drawFastHLine(120, 142, 80, COL_FRAME);
    if (track.lyricNext.length() > 0) {
      drawWrappedBox(track.lyricNext, 16, 288, 150, 3, 1, COL_MUTED, 42);
    }
  } else {
    drawWrappedBox(track.title, 16, 288, 48, 3, 2, COL_TEXT, 78);
    tft.drawFastHLine(110, 134, 100, themeAccent());
    drawWrappedBox(track.artist, 16, 288, 146, 2, 1, COL_MUTED, 36);
  }
}

void renderLyricsLayout() {
  tft.fillScreen(COL_BG);
  drawLyricsHeader(true);
  drawLyricsBodyOnly();
  drawMediaTouchButtons(86, 200, 148, 30);
}

// ======================== Tela Prioridade 2: DISCORD Studio Widescreen (Mic/Fone Vetorial + Avatares Reais 200x48!) ========================
void drawVectorMicIcon(int16_t x, int16_t y, bool muted) {
  uint16_t col = muted ? COL_ACCENT : COL_SPOTIFY;
  tft.fillRoundRect(x, y, 24, 24, 6, COL_CARD);
  tft.drawRoundRect(x, y, 24, 24, 6, col);
  tft.fillRoundRect(x + 9, y + 4, 6, 9, 3, col);
  tft.drawFastHLine(x + 7, y + 15, 10, col);
  tft.drawFastVLine(x + 6, y + 11, 4, col);
  tft.drawFastVLine(x + 17, y + 11, 4, col);
  tft.drawFastVLine(x + 12, y + 16, 3, col);
  tft.drawFastHLine(x + 8, y + 19, 8, col);
  if (muted) {
    tft.drawLine(x + 3, y + 20, x + 20, y + 3, COL_ACCENT);
    tft.drawLine(x + 4, y + 20, x + 21, y + 3, COL_TEXT);
  }
}

void drawVectorHeadphoneIcon(int16_t x, int16_t y, bool deafened) {
  uint16_t col = deafened ? COL_ACCENT : COL_SPOTIFY;
  tft.fillRoundRect(x, y, 24, 24, 6, COL_CARD);
  tft.drawRoundRect(x, y, 24, 24, 6, col);
  tft.drawFastHLine(x + 7, y + 5, 10, col);
  tft.drawPixel(x + 6, y + 6, col); tft.drawPixel(x + 17, y + 6, col);
  tft.drawFastVLine(x + 5, y + 7, 7, col);
  tft.drawFastVLine(x + 18, y + 7, 7, col);
  tft.fillRoundRect(x + 5, y + 12, 4, 7, 1, col);
  tft.fillRoundRect(x + 15, y + 12, 4, 7, 1, col);
  if (deafened) {
    tft.drawLine(x + 3, y + 20, x + 20, y + 3, COL_ACCENT);
    tft.drawLine(x + 4, y + 20, x + 21, y + 3, COL_TEXT);
  }
}

void drawDiscordAvatarCardV3() {
  tft.fillRoundRect(12, 92, 296, 70, 8, COL_CARD);
  tft.drawRoundRect(12, 92, 296, 70, 8, COL_FRAME);

  if (hasDiscordAvatarsReady()) {
    int16_t drawW = min(storedCoverW, 280);
    int16_t drawH = min(storedCoverH, 52);
    int16_t x0 = (SCREEN_W - drawW) / 2;
    int16_t y0 = 96 + (50 - drawH) / 2;
    alignas(4) uint16_t rowCopy[284];
    for (int row = 0; row < drawH; row++) {
      memcpy(rowCopy, &coverBuf[row * storedCoverW], drawW * sizeof(uint16_t));
      tft.drawRGBBitmap(x0, y0 + row, rowCopy, drawW, 1);
      if ((row & 15) == 15) yield();
    }
    if (discord.membersText.length() > 0) {
      bool spk = discord.membersText.startsWith("Falando:");
      drawTextBoxLine(discord.membersText, 0, 18, 284, 148, spk ? COL_SPOTIFY : COL_MUTED, 1, COL_CARD, true);
    }
    return;
  }

  // Visual grafico rico quando sem avatares RPC: Emblema Clyde central + ondas 12 bandas!
  tft.drawCircle(160, 126, 26, COL_FRAME);
  tft.fillCircle(160, 126, 23, COL_DISCORD);
  tft.fillRoundRect(146, 117, 28, 18, 6, COL_TEXT);
  tft.fillCircle(154, 126, 3, COL_DISCORD);
  tft.fillCircle(166, 126, 3, COL_DISCORD);
}

void drawDiscordTimerOnly() {
  String tStr = formatDurationLong(discord.elapsed);
  char padded[10];
  snprintf(padded, sizeof(padded), "%6s", tStr.c_str());
  tft.setTextSize(2);
  tft.setTextColor(COL_SPOTIFY, COL_BG);
  tft.setCursor(SCREEN_W - 12 - 72, 14);
  tft.print(padded);

  bool pulse = (discord.elapsed & 1) == 0;
  tft.fillCircle(SCREEN_W - 92, 21, 4, pulse ? COL_SPOTIFY : 0x13A4);
}

void updateDiscordVoiceWave(bool force) {
  if (hasDiscordAvatarsReady()) return;
  unsigned long now = millis();
  if (!force && (now - lastDiscordWaveMs < 105)) return;
  lastDiscordWaveMs = now;
  discordWavePhase++;

  static const uint8_t pat[8][6] = {
    { 5, 12, 20, 24, 14,  8 }, { 8, 18, 14, 22, 24, 10 },
    { 6, 14, 24, 16, 10,  5 }, { 10, 22, 18, 26, 18, 12 },
    { 5, 16, 26, 20, 14,  6 }, { 12, 20, 16, 24, 22,  8 },
    { 6, 12, 18, 14, 12,  6 }, { 8, 22, 24, 16, 14, 10 }
  };
  constexpr int16_t cy = 126;
  for (int i = 0; i < 6; i++) {
    uint8_t hL = pat[(discordWavePhase + i) & 7][i];
    uint8_t hR = pat[(discordWavePhase + 3 + (5 - i)) & 7][5 - i];
    int16_t xL = 24 + i * 16;
    int16_t xR = 204 + i * 16;
    uint16_t colL = (i >= 4) ? COL_SPOTIFY : COL_DISCORD2;
    uint16_t colR = (i <= 1) ? COL_SPOTIFY : COL_DISCORD2;

    if (force || hL != discordBarPrev[i]) {
      if (discordBarPrev[i] > hL) {
        int d = discordBarPrev[i] - hL;
        tft.fillRect(xL, cy - discordBarPrev[i], 8, d, COL_CARD);
        tft.fillRect(xL, cy + hL, 8, d, COL_CARD);
      }
      tft.fillRect(xL, cy - hL, 8, hL * 2, colL);
      discordBarPrev[i] = hL;
    }
    if (force || hR != discordBarPrev[6 + i]) {
      if (discordBarPrev[6 + i] > hR) {
        int d = discordBarPrev[6 + i] - hR;
        tft.fillRect(xR, cy - discordBarPrev[6 + i], 8, d, COL_CARD);
        tft.fillRect(xR, cy + hR, 8, d, COL_CARD);
      }
      tft.fillRect(xR, cy - hR, 8, hR * 2, colR);
      discordBarPrev[6 + i] = hR;
    }
  }
}

void drawDiscordTouchControls() {
  drawTouchButton(16,  194, 138, 34, discord.mutedUi ? "MIC: MUTADO" : "MUTAR MIC",
    discord.mutedUi ? COL_ACCENT : COL_CARD, discord.mutedUi ? COL_ACCENT : COL_DISCORD, COL_TEXT, 1);
  drawTouchButton(166, 194, 138, 34, discord.deafenedUi ? "FONE: OFF" : "ENSURDECER",
    discord.deafenedUi ? COL_ACCENT : COL_CARD, discord.deafenedUi ? COL_ACCENT : COL_DISCORD, COL_TEXT, 1);
}

void renderDiscordScreen() {
  tft.fillScreen(COL_BG);
  memset(discordBarPrev, 0, sizeof(discordBarPrev));
  tft.fillRect(0, 0, SCREEN_W, 4, (discord.mutedUi || discord.deafenedUi) ? COL_ACCENT : COL_DISCORD);

  // Barra superior: Mic vetorial + Fone vetorial + Badge contador + Timer!
  drawVectorMicIcon(12, 10, discord.mutedUi);
  drawVectorHeadphoneIcon(42, 10, discord.deafenedUi);

  if (discord.memberCount > 0) {
    char cBuf[16];
    snprintf(cBuf, sizeof(cBuf), "%d NA CALL", discord.memberCount);
    tft.fillRoundRect(74, 12, 86, 20, 10, COL_CARD);
    tft.drawRoundRect(74, 12, 86, 20, 10, COL_DISCORD);
    tft.setTextSize(1); tft.setTextColor(COL_DISCORD2, COL_CARD);
    tft.setCursor(86, 18); tft.print(cBuf);
  } else {
    tft.setTextSize(1); tft.setTextColor(COL_DISCORD2, COL_BG);
    tft.setCursor(74, 18); tft.print(discord.camActive ? "DISCORD CAM" : "DISCORD VOZ");
  }
  drawDiscordTimerOnly();

  // Nome da call (grande branco) + Pill do servidor
  String ch = discord.channel.length() > 0 ? discord.channel : String("Canal de Voz");
  String srv = discord.server.length() > 0 ? discord.server : String("Discord");
  drawTextBoxLine(ch, titleScrollOffset, 12, 296, 44, COL_TEXT, 2, COL_BG, true);
  drawTextBoxLine(srv, artistScrollOffset, 12, 296, 68, COL_DISCORD2, 1, COL_BG, true);

  // Card central de avatares reais (ou Clyde + ondas)
  drawDiscordAvatarCardV3();
  updateDiscordVoiceWave(true);

  if (game.active && game.title.length() > 0) {
    drawTextBoxLine("JOGO EM 2o PLANO: " + game.title, 0, 12, 296, 172, COL_STEAM, 1, COL_BG, true);
  }
  drawDiscordTouchControls();
}

// ======================== Tela Prioridade 3: JOGO Widescreen Gamer (Capa 150x150 + Live Stats) ========================
uint16_t colorForLoad(uint8_t pct) {
  if (pct >= 85) return COL_ACCENT;
  if (pct >= 60) return COL_SUN;
  return COL_SPOTIFY;
}

void drawGameLiveMetrics(bool force) {
  // Tempo jogando grande
  String tStr = formatDurationLong(game.elapsed);
  char tBuf[12]; snprintf(tBuf, sizeof(tBuf), "%-8s", tStr.c_str());
  tft.setTextSize(2);
  tft.setTextColor(COL_STEAM, COL_BG);
  tft.setCursor(174, 108);
  tft.print(tBuf);

  int c = sysStats.valid ? (int)sysStats.cpu : -1;
  int g = sysStats.valid ? (int)sysStats.gpu : -1;
  int t = (sysStats.valid && sysStats.gpuTemp > 0) ? sysStats.gpuTemp : 0;

  if (!force && c == lastGameCpu && g == lastGameGpu && t == lastGameTemp) return;
  lastGameCpu = c; lastGameGpu = g; lastGameTemp = t;

  // 3 mini-cards graficos com barra de nivel interna ao vivo!
  int16_t cy = 144;
  int16_t cw = 42;
  int16_t ch = 50;
  const char* labels[3] = { "CPU", "GPU", "TEMP" };
  char vals[3][8];
  uint16_t cols[3];
  int pcts[3] = {
    (c >= 0) ? c : 0,
    (g >= 0) ? g : 0,
    (t > 0) ? constrain((t - 30) * 100 / 60, 5, 100) : 0
  };

  if (c >= 0) { snprintf(vals[0], 8, "%d%%", c); cols[0] = colorForLoad(c); }
  else        { strcpy(vals[0], "--"); cols[0] = COL_TIME; }
  if (g >= 0) { snprintf(vals[1], 8, "%d%%", g); cols[1] = colorForLoad(g); }
  else        { strcpy(vals[1], "--"); cols[1] = COL_TIME; }
  if (t > 0)  { snprintf(vals[2], 8, "%dC", t); cols[2] = (t >= 80) ? COL_ACCENT : ((t >= 68) ? COL_SUN : COL_CYAN); }
  else        { strcpy(vals[2], "--"); cols[2] = COL_TIME; }

  for (int i = 0; i < 3; i++) {
    int16_t bx = 174 + i * (cw + 5);
    tft.fillRoundRect(bx, cy, cw, ch, 6, COL_CARD);
    tft.drawRoundRect(bx, cy, cw, ch, 6, cols[i]);
    tft.setTextSize(1);
    tft.setTextColor(COL_MUTED, COL_CARD);
    tft.setCursor(bx + (cw - strlen(labels[i]) * 6) / 2, cy + 6);
    tft.print(labels[i]);
    tft.setTextColor(cols[i], COL_CARD);
    tft.setCursor(bx + (cw - strlen(vals[i]) * 6) / 2, cy + 20);
    tft.print(vals[i]);
    // Mini-barra de carga grafica no rodape do card
    int16_t mbW = cw - 10;
    int16_t fill = constrain(pcts[i] * mbW / 100, 0, mbW);
    tft.fillRect(bx + 5, cy + 38, mbW, 5, COL_BAR_BG);
    if (fill > 0) tft.fillRect(bx + 5, cy + 38, fill, 5, cols[i]);
  }
}

void renderGameScreen() {
  tft.fillScreen(COL_BG);
  lastGameCpu = lastGameGpu = -1; lastGameTemp = -999;
  tft.fillRect(0, 0, SCREEN_W, 4, COL_STEAM);

  // Moldura Gamer com cantoneiras HUD neon em volta da capa 150x150
  tft.fillRoundRect(8, 18, 158, 158, 6, COL_CARD);
  drawScaledCover(12, 22, 150, COL_STEAM, true);
  drawNeonCornerBrackets(7, 17, 160, 160, 14, COL_CYAN);

  // Pill estilizada da plataforma (Steam / Riot / Epic / PC Game)
  tft.fillRoundRect(174, 18, 136, 24, 12, COL_CARD);
  tft.drawRoundRect(174, 18, 136, 24, 12, COL_STEAM);
  String iconKey = (game.platform == "Steam") ? String("steam") : String("game");
  drawAppLogo(iconKey, 188, 30, 8);
  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(202, 26);
  String platStr = game.platform.length() > 0 ? game.platform : String("PC Game");
  if (platStr.length() > 16) platStr = platStr.substring(0, 16);
  tft.print(platStr);

  drawWrappedBox(game.title, 174, 138, 52, 2, 2, COL_TEXT, 44);
  drawGameLiveMetrics(true);

  tft.fillRoundRect(10, 182, 154, 42, 6, COL_CARD);
  tft.drawRoundRect(10, 182, 154, 42, 6, (game.achTotal > 0 || game.totalHours > 0) ? COL_STEAM : 0x2124);
  if (game.achTotal > 0) {
    int pct = constrain((game.achUnlocked * 100) / game.achTotal, 0, 100);
    tft.setTextSize(1);
    char lBuf[18];
    if (game.totalHours > 0) snprintf(lBuf, sizeof(lBuf), "%dh STEAM", game.totalHours);
    else strcpy(lBuf, "CONQUISTAS");
    tft.setTextColor(COL_SUN, COL_CARD);
    tft.setCursor(16, 188);
    tft.print(lBuf);

    char rBuf[14];
    snprintf(rBuf, sizeof(rBuf), "%d/%d", game.achUnlocked, game.achTotal);
    tft.setTextColor(COL_SPOTIFY, COL_CARD);
    tft.setCursor(158 - strlen(rBuf) * 6, 188);
    tft.print(rBuf);

    int16_t bx = 16, by = 204, bw = 114, bh = 10;
    int fillW = constrain(pct * bw / 100, 0, bw);
    tft.fillRoundRect(bx, by, bw, bh, 3, COL_BAR_BG);
    if (fillW > 2) tft.fillRoundRect(bx, by, fillW, bh, 3, (pct >= 100) ? COL_SUN : COL_SPOTIFY);
    char pBuf[6]; snprintf(pBuf, sizeof(pBuf), "%d%%", pct);
    tft.setTextColor(COL_TEXT, COL_CARD);
    tft.setCursor(134, 205);
    tft.print(pBuf);
  } else if (game.totalHours > 0) {
    tft.fillCircle(22, 195, 4, COL_SUN);
    tft.setTextSize(1);
    char hBuf[24]; snprintf(hBuf, sizeof(hBuf), "TOTAL: %dh STEAM", game.totalHours);
    tft.setTextColor(COL_SUN, COL_CARD);   tft.setCursor(32, 191); tft.print(hBuf);
    tft.setTextColor(COL_MUTED, COL_CARD); tft.setCursor(22, 207); tft.print("Steam Web API oficial");
  } else {
    tft.fillCircle(22, 195, 4, COL_STEAM);
    tft.setTextSize(1);
    tft.setTextColor(COL_STEAM, COL_CARD); tft.setCursor(32, 191); tft.print("MODO GAMER ATIVO");
    tft.setTextColor(COL_TIME, COL_CARD);  tft.setCursor(22, 207); tft.print("Arraste p/ trocar tela");
  }
}

// ======================== Tela Monitor de PC (Barras + Sparkline Tempo Real — Zero Flicker!) ========================
void drawSysSparkline() {
  int16_t gx = 186, gy = 48, gw = 122, gh = 114;
  tft.fillRect(gx, gy, gw, gh, COL_CARD);
  tft.drawRect(gx - 1, gy - 1, gw + 2, gh + 2, COL_FRAME);
  // Grade sutil 25/50/75%
  for (int p = 25; p <= 75; p += 25) {
    int16_t ly = gy + gh - (p * gh / 100);
    tft.drawFastHLine(gx + 1, ly, gw - 2, 0x18E4);
  }
  if (sysStats.histCount < 2) return;

  int n = sysStats.histCount;
  int startIdx = (sysStats.histHead + HIST_LEN - n) % HIST_LEN;
  for (int i = 1; i < n; i++) {
    int idx0 = (startIdx + i - 1) % HIST_LEN;
    int idx1 = (startIdx + i) % HIST_LEN;
    int16_t x0 = gx + ((i - 1) * (gw - 4)) / (HIST_LEN - 1) + 2;
    int16_t x1 = gx + (i * (gw - 4)) / (HIST_LEN - 1) + 2;

    int16_t cy0 = gy + gh - 2 - (sysStats.cpuHist[idx0] * (gh - 4) / 100);
    int16_t cy1 = gy + gh - 2 - (sysStats.cpuHist[idx1] * (gh - 4) / 100);
    // Sombreamento sutil abaixo da curva de CPU para efeito grafico de area!
    tft.drawFastVLine(x1, cy1 + 1, (gy + gh - 2) - cy1, 0x0210);
    tft.drawLine(x0, cy0, x1, cy1, COL_CYAN);
    tft.drawLine(x0, cy0 + 1, x1, cy1 + 1, COL_CYAN);

    int16_t gy0 = gy + gh - 2 - (sysStats.gpuHist[idx0] * (gh - 4) / 100);
    int16_t gy1 = gy + gh - 2 - (sysStats.gpuHist[idx1] * (gh - 4) / 100);
    tft.drawLine(x0, gy0, x1, gy1, COL_SPOTIFY);
  }
}

void drawStatRowV3(const char* label, uint8_t pct, int& cachedPct, int16_t y, bool force) {
  if (!force && cachedPct == (int)pct) return;
  cachedPct = (int)pct;
  uint16_t col = colorForLoad(pct);
  if (force) {
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, COL_BG);
    tft.setCursor(12, y);
    tft.print(label);
    tft.drawRoundRect(10, y + 11, 164, 18, 4, COL_FRAME);
  }
  char buf[8]; snprintf(buf, sizeof(buf), "%3u%%", pct);
  tft.setTextSize(1);
  tft.setTextColor(col, COL_BG);
  tft.setCursor(172 - 24, y);
  tft.print(buf);

  // Barra segmentada estilo LED (20 segmentos de 6px + 2px espaco) -> visual de painel gamer, zero flicker!
  int activeSegs = constrain((int)pct * 20 / 100, 0, 20);
  for (int s = 0; s < 20; s++) {
    int16_t sx = 13 + s * 8;
    uint16_t sc = (s < activeSegs) ? ((s >= 17) ? COL_ACCENT : ((s >= 12) ? COL_SUN : col)) : COL_BAR_BG;
    tft.fillRect(sx, y + 14, 6, 12, sc);
  }
}

void drawSysBottomTouchBar(bool force) {
  unsigned long now = millis();
  uint8_t mask = 0;
  if (track.active && track.playing) mask |= 1;
  if (discord.active && (now - discord.lastUpdateMs <= ACTIVITY_TIMEOUT_MS)) mask |= 2;
  if (game.active && (now - game.lastUpdateMs <= ACTIVITY_TIMEOUT_MS)) mask |= 4;
  if (!force && mask == lastSysDotMask) return;
  lastSysDotMask = mask;

  drawTouchButton(12,  198, 56, 30, "AUTO", COL_CARD, COL_CYAN, COL_CYAN, 1);
  drawTouchButton(74,  198, 56, 30, "MUS",  COL_CARD, (mask & 1) ? themeAccent() : COL_FRAME, (mask & 1) ? COL_TEXT : COL_TIME, 1);
  drawTouchButton(136, 198, 56, 30, "DC",   COL_CARD, (mask & 2) ? COL_DISCORD   : COL_FRAME, (mask & 2) ? COL_DISCORD2 : COL_TIME, 1);
  drawTouchButton(198, 198, 56, 30, "JOGO", COL_CARD, (mask & 4) ? COL_STEAM     : COL_FRAME, (mask & 4) ? COL_STEAM : COL_TIME, 1);
  drawTouchButton(260, 198, 48, 30, "POMO", COL_CARD, COL_POMO, COL_POMO, 1);
}

void renderSysMonitorScreen(bool clearAll) {
  if (clearAll || (sysStats.valid != lastSysValid)) {
    clearAll = true;
    lastSysValid = sysStats.valid;
    lastSysCpu = lastSysRam = lastSysGpu = -1;
    lastSysTemp = -999;
    lastSysDotMask = 0xFF;

    tft.fillScreen(COL_BG);
    tft.fillRect(0, 0, SCREEN_W, 4, COL_CYAN);
    tft.setTextSize(2);
    tft.setTextColor(COL_CYAN, COL_BG);
    tft.setCursor(12, 12);
    tft.print("DESKHUB PC");
    tft.drawFastHLine(12, 34, 296, COL_FRAME);

    tft.setTextSize(1);
    tft.setTextColor(COL_CYAN, COL_BG);    tft.setCursor(186, 170); tft.print("- CPU");
    tft.setTextColor(COL_SPOTIFY, COL_BG); tft.setCursor(240, 170); tft.print("- GPU");
  }

  if (clearAll || sysStats.gpuTemp != lastSysTemp) {
    lastSysTemp = sysStats.gpuTemp;
    tft.fillRect(216, 10, 96, 20, COL_BG);
    if (sysStats.gpuTemp > 0) {
      uint16_t tCol = (sysStats.gpuTemp >= 80) ? COL_ACCENT : ((sysStats.gpuTemp >= 68) ? COL_SUN : COL_CYAN);
      char tBuf[12]; snprintf(tBuf, sizeof(tBuf), "GPU %dC", sysStats.gpuTemp);
      tft.setTextSize(2);
      tft.setTextColor(tCol, COL_BG);
      tft.setCursor(308 - strlen(tBuf) * 12, 12);
      tft.print(tBuf);
    }
  }

  if (!sysStats.valid) {
    if (clearAll) {
      drawWrappedBox("Inicie o DeskHub Companion v3 no PC para CPU / RAM / GPU ao vivo", 20, 280, 74, 3, 2, COL_TIME, 84);
    }
    drawSysBottomTouchBar(clearAll);
    return;
  }

  drawStatRowV3("CPU", sysStats.cpu, lastSysCpu, 46, clearAll);
  drawStatRowV3("RAM", sysStats.ram, lastSysRam, 92, clearAll);
  drawStatRowV3("GPU", sysStats.gpu, lastSysGpu, 138, clearAll);
  drawSysSparkline();
  drawSysBottomTouchBar(clearAll);
}

// ======================== Tela Bonus: Timer Pomodoro Touch (Funciona ate Offline!) ========================
void drawPomoRing(bool force) {
  int targetDeg = (pomo.totalSec > 0)
    ? constrain((int)((long)(pomo.totalSec - pomo.remSec) * 360 / pomo.totalSec), 0, 360)
    : 0;
  if (!force && targetDeg == pomo.lastRingDeg) return;

  int startDeg = force ? 0 : min(pomo.lastRingDeg, targetDeg);
  int endDeg   = force ? 360 : max(pomo.lastRingDeg, targetDeg);
  if (startDeg < 0) startDeg = 0;

  uint16_t ringCol = pomo.isBreak ? COL_SPOTIFY : COL_POMO;
  for (int deg = startDeg; deg < endDeg; deg++) {
    uint16_t col = (deg < targetDeg) ? ringCol : COL_BAR_BG;
    float rad = (deg - 90) * 0.0174532925f;
    float cs = cosf(rad), sn = sinf(rad);
    for (int r = 64; r <= 70; r++) {
      tft.drawPixel(104 + (int16_t)roundf(cs * r), 120 + (int16_t)roundf(sn * r), col);
    }
    if ((deg & 31) == 31) yield();
  }
  pomo.lastRingDeg = targetDeg;
}

void drawPomoDigits() {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", pomo.remSec / 60, pomo.remSec % 60);
  tft.setTextSize(3);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(104 - (5 * 18) / 2, 106);
  tft.print(buf);

  tft.setTextSize(1);
  tft.setTextColor(pomo.isBreak ? COL_SPOTIFY : COL_POMO, COL_BG);
  const char* st = pomo.isBreak ? " PAUSA " : " FOCO  ";
  tft.setCursor(104 - 21, 138);
  tft.print(st);
}

void renderPomodoroScreen() {
  tft.fillScreen(COL_BG);
  uint16_t ac = pomo.isBreak ? COL_SPOTIFY : COL_POMO;
  tft.fillRect(0, 0, SCREEN_W, 4, ac);
  tft.setTextSize(2);
  tft.setTextColor(ac, COL_BG);
  tft.setCursor(14, 12);
  tft.print("POMODORO FOCUS");

  pomo.lastRingDeg = -1;
  drawPomoRing(true);
  drawPomoDigits();

  drawTouchButton(196, 56,  110, 42, pomo.running ? "PAUSAR" : "INICIAR", ac, ac, COL_TEXT, 2);
  drawTouchButton(196, 108, 110, 38, "RESETAR", COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(196, 156, 110, 38, pomo.isBreak ? "MODO 25m" : "PAUSA 5m", COL_CARD, ac, ac, 1);
  drawTouchButton(196, 202, 110, 28, "VOLTAR AUTO", COL_CARD, COL_CYAN, COL_CYAN, 1);
}

// ======================== Tela Galeria / Porta-Retratos SD (/wallpapers/*.raw) ========================
void drawGalleryClockPill(bool force) {
  time_t now = time(nullptr);
  if (now <= 1700000000L) return;
  struct tm* t = localtime(&now);
  if (!force && t->tm_min == lastGalleryMinute) return;
  lastGalleryMinute = t->tm_min;

  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", t->tm_hour, t->tm_min);
  tft.fillRoundRect(SCREEN_W - 86, 10, 74, 24, 6, COL_BG);
  tft.drawRoundRect(SCREEN_W - 86, 10, 74, 24, 6, COL_FRAME);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(SCREEN_W - 78, 15);
  tft.print(buf);
}

void renderGalleryScreen() {
  lastGalleryMinute = -1;
  if (!sdReady || sdWallpaperCount == 0) {
    tft.fillScreen(COL_BG);
    tft.fillRect(0, 0, SCREEN_W, 4, COL_CYAN);
    tft.setTextSize(2);
    tft.setTextColor(COL_CYAN, COL_BG);
    tft.setCursor(14, 14);
    tft.print("GALERIA SD");
    if (!sdReady) {
      drawWrappedBox("Cartao SD nao detectado no slot (SD_CS = D4).", 20, 280, 68, 3, 2, COL_MUTED);
      drawWrappedBox("Insira um cartao FAT32 para cache de capas e wallpapers 320x240.", 20, 280, 140, 3, 1, COL_TIME);
    } else {
      drawWrappedBox("SD OK! Nenhum wallpaper em /wallpapers/", 20, 280, 68, 2, 2, COL_SPOTIFY);
      drawWrappedBox("Use Converter_Wallpaper_SD.ps1 no PC e copie os .raw para /wallpapers/", 20, 280, 134, 3, 1, COL_MUTED);
    }
    drawTouchButton(90, 196, 140, 32, "VOLTAR AUTO", COL_CARD, COL_CYAN, COL_CYAN, 1);
    return;
  }

  if (sdWallpaperIdx >= sdWallpaperCount) sdWallpaperIdx = 0;
  File f = SD.open(sdWallpapers[sdWallpaperIdx], FILE_READ);
  if (!f) {
    tft.fillScreen(COL_BG);
    drawWrappedBox("Erro ao ler wallpaper no SD", 20, 280, 100, 2, 2, COL_ACCENT);
    return;
  }

  // Streaming linha a linha 320px RGB565 (zero impacto na RAM global!)
  alignas(4) uint16_t lineBuf[SCREEN_W];
  for (int y = 0; y < SCREEN_H; y++) {
    if (f.read((uint8_t*)lineBuf, SCREEN_W * 2) != (size_t)(SCREEN_W * 2)) break;
    tft.drawRGBBitmap(0, y, lineBuf, SCREEN_W, 1);
    if ((y & 15) == 15) yield();
  }
  f.close();

  // Indicador discreto de pagina + relogio no canto
  drawGalleryClockPill(true);
  char idxBuf[12];
  snprintf(idxBuf, sizeof(idxBuf), "%u/%u", sdWallpaperIdx + 1, sdWallpaperCount);
  tft.fillRoundRect(10, 10, 44, 18, 5, COL_BG);
  tft.setTextSize(1);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.setCursor(18, 15);
  tft.print(idxBuf);
}

// ======================== Mini Icones Globais: Fone Bluetooth + Mic Mute (v3.5) ========================
void drawMiniBtHeadphone(int16_t x, int16_t y, uint16_t col) {
  // Icone 11x10 nitido de fone de ouvido Bluetooth
  tft.drawFastHLine(x + 3, y,     5, col);
  tft.drawPixel(x + 2, y + 1, col); tft.drawPixel(x + 8, y + 1, col);
  tft.drawFastVLine(x + 1, y + 2, 4, col);
  tft.drawFastVLine(x + 9, y + 2, 4, col);
  tft.fillRect(x,     y + 5, 3, 5, col);
  tft.fillRect(x + 8, y + 5, 3, 5, col);
}

void drawMiniMicMuted(int16_t x, int16_t y, uint16_t col) {
  // Icone 9x10 de microfone riscado
  tft.fillRoundRect(x + 3, y, 3, 5, 1, col);
  tft.drawFastHLine(x + 2, y + 6, 5, col);
  tft.drawFastVLine(x + 4, y + 7, 2, col);
  tft.drawFastHLine(x + 2, y + 9, 5, col);
  tft.drawLine(x, y + 9, x + 8, y + 1, COL_TEXT);
}

void drawGlobalTopBadges(int16_t rightX, int16_t y, uint16_t bgCol) {
  // Limpa area compacta de badges no canto superior direito (58x13 px)
  tft.fillRect(rightX - 58, y - 1, 58, 13, bgCol);
  int16_t curX = rightX - 2;
  if (gear.btOn) {
    uint16_t btCol = (gear.btBat >= 0 && gear.btBat <= 20) ? COL_ACCENT : 0x1DDF;
    if (gear.btBat >= 0) {
      String bStr = String(gear.btBat) + "%";
      int16_t tw = bStr.length() * 6;
      curX -= tw;
      tft.setTextSize(1);
      tft.setTextColor(btCol, bgCol);
      tft.setCursor(curX, y + 2);
      tft.print(bStr);
      curX -= 13;
    } else {
      curX -= 12;
    }
    drawMiniBtHeadphone(curX, y, btCol);
    curX -= 5;
  }
  if (gear.micMuted) {
    curX -= 10;
    drawMiniMicMuted(curX, y, COL_ACCENT);
  }
}

void drawClockGearBadgeArea() {
  // Area dedicada no lado direito da barra de clima (x=254..316, y=64..104)
  tft.fillRect(254, 64, 64, 42, COL_BG);
  if (!gear.btOn && !gear.micMuted) return;
  if (gear.btOn) {
    uint16_t btCol = (gear.btBat >= 0 && gear.btBat <= 20) ? COL_ACCENT : 0x1DDF;
    tft.fillRoundRect(256, 66, 60, 20, 5, COL_CARD);
    tft.drawRoundRect(256, 66, 60, 20, 5, btCol);
    drawMiniBtHeadphone(261, 71, btCol);
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, COL_CARD);
    tft.setCursor(276, 73);
    if (gear.btBat >= 0) tft.print(String(gear.btBat) + "%");
    else tft.print("BT ON");
  }
  if (gear.micMuted) {
    int16_t my = gear.btOn ? 89 : 74;
    tft.fillRoundRect(256, my, 60, 15, 4, 0x3800);
    tft.drawRoundRect(256, my, 60, 15, 4, COL_ACCENT);
    drawMiniMicMuted(261, my + 2, COL_ACCENT);
    tft.setTextSize(1);
    tft.setTextColor(COL_TEXT, 0x3800);
    tft.setCursor(274, my + 4);
    tft.print("MUTE");
  }
}

// ======================== Tela Hub de Perifericos 8BitDo + Bluetooth (SCR_GEAR) ========================
void drawBatteryBarMini(int16_t x, int16_t y, int16_t w, int16_t h, int pct, bool online, uint16_t accent) {
  tft.fillRoundRect(x, y, w, h, 3, COL_BAR_BG);
  if (!online) return;
  if (pct < 0) {
    // Online sem leitura de % -> barra elegante pulsante/solida
    tft.fillRoundRect(x, y, w, h, 3, accent);
    return;
  }
  int16_t fillW = constrain(w * pct / 100, 3, w);
  uint16_t col = (pct <= 20) ? COL_ACCENT : ((pct <= 45) ? COL_SUN : COL_SPOTIFY);
  tft.fillRoundRect(x, y, fillW, h, 3, col);
}

void drawGearCard(int16_t x, int16_t y, int16_t w, int16_t h, const char* kind,
                  const String& name, bool online, int bat, const String& info, uint16_t accent) {
  uint16_t border = online ? accent : COL_FRAME;
  tft.fillRoundRect(x, y, w, h, 7, COL_CARD);
  tft.drawRoundRect(x, y, w, h, 7, border);

  // Icone vetorial compacto
  uint16_t ic = online ? accent : COL_TIME;
  if (strcmp(kind, "mouse") == 0) {
    tft.drawRoundRect(x + 10, y + 10, 12, 18, 5, ic);
    tft.drawFastVLine(x + 16, y + 11, 6, ic);
    tft.drawFastHLine(x + 10, y + 17, 12, ic);
  } else if (strcmp(kind, "kb") == 0) {
    tft.drawRoundRect(x + 8, y + 12, 18, 12, 2, ic);
    for (int i = 0; i < 4; i++) tft.fillRect(x + 10 + i * 4, y + 15, 2, 2, ic);
    tft.fillRect(x + 11, y + 19, 12, 2, ic);
  } else if (strcmp(kind, "pad") == 0) {
    tft.fillRoundRect(x + 8, y + 13, 18, 10, 4, ic);
    tft.drawPixel(x + 12, y + 18, COL_CARD);
    tft.drawPixel(x + 21, y + 16, COL_CARD);
    tft.drawPixel(x + 23, y + 19, COL_CARD);
  } else {
    drawMiniBtHeadphone(x + 11, y + 13, ic);
  }

  // Titulo + Badge Online/Off
  tft.setTextSize(1);
  tft.setTextColor(online ? COL_TEXT : COL_MUTED, COL_CARD);
  String nm = name;
  if (nm.length() > 15) nm = nm.substring(0, 15);
  tft.setCursor(x + 30, y + 10);
  tft.print(nm);

  tft.setTextColor(online ? accent : COL_TIME, COL_CARD);
  tft.setCursor(x + 30, y + 22);
  if (online) {
    String sub = info.length() > 0 ? info : String("ONLINE");
    if (sub.length() > 14) sub = sub.substring(0, 14);
    tft.print(sub);
  } else {
    tft.print("Desconectado");
  }

  // Bateria % + Barra
  tft.setTextColor(online ? COL_TEXT : COL_TIME, COL_CARD);
  tft.setCursor(x + 10, y + 40);
  if (!online) tft.print("OFFLINE");
  else if (bat >= 0) tft.print("BAT " + String(bat) + "%");
  else tft.print("2.4G ATIVO");

  drawBatteryBarMini(x + 10, y + 53, w - 20, 8, bat, online, accent);
}

void renderGearScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COL_CYAN);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(10, 8);
  tft.print("PERIFERICOS");
  drawGlobalTopBadges(314, 10, COL_BG);

  drawGearCard(10,  34, 146, 70, "mouse", gear.mName, gear.mOn, gear.mBat, gear.mInfo, COL_CYAN);
  drawGearCard(164, 34, 146, 70, "kb",    gear.kName, gear.kOn, gear.kBat, gear.kInfo, COL_SUN);
  drawGearCard(10,  110, 146, 70, "pad",  gear.cName, gear.cOn, gear.cBat, gear.cInfo, COL_SPOTIFY);
  drawGearCard(164, 110, 146, 70, "bt",   gear.btName, gear.btOn, gear.btBat, gear.btOn ? "BT Audio" : "", 0x1DDF);

  // Barra inferior Touch interativa: Mute Microfone + Voltar Auto
  uint16_t micBg = gear.micMuted ? 0x5800 : COL_CARD;
  uint16_t micBd = gear.micMuted ? COL_ACCENT : COL_SPOTIFY;
  String micTxt = String("MIC: ") + (gear.micMuted ? "MUTADO (TOQUE)" : "ATIVO (MUTAR)");
  drawTouchButton(10, 188, 224, 36, micTxt.c_str(), micBg, micBd, COL_TEXT, 1);
  drawTouchButton(240, 188, 70, 36, "DECK >", COL_CARD, COL_POMO, COL_POMO, 1);
  drawSwipeIndicator(2, 6);
}

// ======================== Tela Touch Stream Deck Customizavel (SCR_DECK — 6 Slots 3x2 + 16 Icones!) ========================
uint16_t deckColorFromName(const String& c) {
  if (c == "green")  return COL_SPOTIFY;
  if (c == "red")    return COL_ACCENT;
  if (c == "orange") return COL_POMO;
  if (c == "purple") return COL_DISCORD;
  if (c == "blue")   return COL_STEAM;
  if (c == "yellow") return COL_SUN;
  if (c == "pink")   return COL_CAT_PINK;
  return COL_CYAN;
}

void drawDeckVectorIcon(const String& ic, int16_t cx, int16_t cy, uint16_t col, uint16_t bg, bool mutedOverlay) {
  if (ic == "mic") {
    tft.fillRoundRect(cx - 4, cy - 12, 9, 14, 4, col);
    tft.drawCircle(cx, cy - 2, 8, col);
    tft.fillRect(cx - 9, cy - 11, 19, 9, bg);
    tft.fillRoundRect(cx - 4, cy - 12, 9, 14, 4, col);
    tft.drawFastVLine(cx, cy + 6, 5, col);
    tft.drawFastHLine(cx - 5, cy + 11, 11, col);
    if (mutedOverlay) { tft.drawLine(cx - 10, cy + 10, cx + 10, cy - 10, COL_TEXT); tft.drawLine(cx - 9, cy + 10, cx + 11, cy - 10, COL_TEXT); }
  } else if (ic == "vol") {
    tft.fillRect(cx - 10, cy - 4, 5, 9, col);
    tft.fillTriangle(cx - 5, cy - 4, cx + 2, cy - 10, cx + 2, cy + 10, col);
    tft.fillTriangle(cx - 5, cy + 4, cx - 5, cy - 4, cx + 2, cy + 10, col);
    if (mutedOverlay) {
      tft.drawLine(cx + 5, cy - 4, cx + 11, cy + 4, COL_TEXT);
      tft.drawLine(cx + 11, cy - 4, cx + 5, cy + 4, COL_TEXT);
    } else {
      tft.drawFastVLine(cx + 6, cy - 4, 9, col);
      tft.drawFastVLine(cx + 10, cy - 7, 15, col);
    }
  } else if (ic == "cam") {
    tft.fillRoundRect(cx - 12, cy - 7, 24, 16, 3, col);
    tft.fillRect(cx - 5, cy - 10, 10, 4, col);
    tft.fillCircle(cx, cy + 1, 5, bg);
    tft.fillCircle(cx, cy + 1, 3, col);
  } else if (ic == "discord") {
    drawAppLogo("discord", cx, cy, 12);
  } else if (ic == "spotify") {
    tft.fillCircle(cx, cy, 12, col);
    tft.drawFastHLine(cx - 6, cy - 4, 13, bg);
    tft.drawFastHLine(cx - 5, cy,     11, bg);
    tft.drawFastHLine(cx - 4, cy + 4, 9,  bg);
  } else if (ic == "steam") {
    tft.fillRoundRect(cx - 12, cy - 7, 24, 14, 6, col);
    tft.fillRect(cx - 8, cy - 1, 6, 2, bg);
    tft.fillRect(cx - 6, cy - 3, 2, 6, bg);
    tft.fillCircle(cx + 6, cy - 2, 2, bg);
    tft.fillCircle(cx + 3, cy + 2, 2, bg);
  } else if (ic == "ytm") {
    tft.fillCircle(cx, cy, 12, col);
    tft.fillTriangle(cx - 4, cy - 6, cx - 4, cy + 6, cx + 7, cy, COL_TEXT);
  } else if (ic == "lock") {
    tft.drawCircle(cx, cy - 5, 6, col);
    tft.fillRect(cx - 8, cy - 3, 17, 14, col);
    tft.fillCircle(cx, cy + 3, 2, bg);
    tft.fillRect(cx - 1, cy + 4, 3, 4, bg);
  } else if (ic == "moon") {
    tft.fillCircle(cx, cy, 10, col);
    tft.fillCircle(cx + 5, cy - 3, 9, bg);
  } else if (ic == "globe") {
    tft.drawCircle(cx, cy, 11, col);
    tft.drawFastHLine(cx - 10, cy, 21, col);
    tft.drawFastVLine(cx, cy - 10, 21, col);
    tft.drawCircle(cx, cy, 5, col);
  } else if (ic == "play") {
    tft.fillTriangle(cx - 8, cy - 10, cx - 8, cy + 10, cx + 4, cy, col);
    tft.fillRect(cx + 6, cy - 9, 3, 18, col);
  } else if (ic == "next") {
    tft.fillTriangle(cx - 10, cy - 8, cx - 10, cy + 8, cx + 1, cy, col);
    tft.fillTriangle(cx + 1, cy - 8, cx + 1, cy + 8, cx + 11, cy, col);
  } else if (ic == "bolt") {
    tft.fillTriangle(cx + 2, cy - 12, cx - 8, cy + 1, cx + 1, cy + 1, col);
    tft.fillTriangle(cx - 1, cy - 1, cx + 8, cy - 1, cx - 2, cy + 12, col);
  } else if (ic == "folder") {
    tft.fillRoundRect(cx - 12, cy - 5, 24, 16, 2, col);
    tft.fillRect(cx - 12, cy - 9, 10, 5, col);
  } else if (ic == "calc") {
    tft.drawRoundRect(cx - 9, cy - 11, 18, 22, 2, col);
    tft.fillRect(cx - 6, cy - 8, 12, 5, col);
    for (int r = 0; r < 2; r++) for (int c = 0; c < 3; c++) tft.fillRect(cx - 6 + c * 5, cy + r * 5, 3, 3, col);
  } else if (ic == "heart") {
    tft.fillCircle(cx - 5, cy - 3, 6, col);
    tft.fillCircle(cx + 5, cy - 3, 6, col);
    tft.fillTriangle(cx - 11, cy - 1, cx + 11, cy - 1, cx, cy + 11, col);
  } else {
    tft.fillCircle(cx, cy, 9, col);
  }
}

void drawSingleDeckTile(int idx, bool flash) {
  int colIdx = idx % 3;
  int rowIdx = idx / 3;
  int16_t x = 10 + colIdx * 102;
  int16_t y = 38 + rowIdx * 90;
  int16_t w = 96, h = 82;

  DeckSlot& s = deckSlots[idx];
  bool isMicAct = (s.action == "mic_mute");
  bool isVolAct = (s.action == "vol_mute");
  bool isMuted  = (isMicAct && gear.micMuted) || (isVolAct && gear.volMuted);

  uint16_t ac = isMuted ? COL_ACCENT : deckColorFromName(s.color);
  uint16_t bg = flash ? ac : (isMuted ? 0x5800 : COL_CARD);
  uint16_t fg = flash ? COL_BG : ac;

  tft.fillRoundRect(x, y, w, h, 8, bg);
  tft.drawRoundRect(x, y, w, h, 8, ac);
  tft.drawFastHLine(x + 8, y + 1, w - 16, ac);

  drawDeckVectorIcon(s.icon, x + w / 2, y + 32, fg, bg, isMuted);

  String lbl = s.label;
  if (isMicAct) lbl = gear.micMuted ? "MIC OFF" : (s.label.length() ? s.label : "MIC ON");
  if (isVolAct) lbl = gear.volMuted ? "SOM OFF" : (s.label.length() ? s.label : "SOM");
  if (lbl.length() > 12) lbl = lbl.substring(0, 12);

  tft.setTextSize(1);
  tft.setTextColor(flash ? COL_BG : COL_TEXT, bg);
  int16_t tw = lbl.length() * 6;
  tft.setCursor(x + (w - tw) / 2, y + 62);
  tft.print(lbl);
}

void saveDeckToSd() {
  if (!sdReady) return;
  File f = SD.open("/deck.json", FILE_WRITE);
  if (!f) return;
  f.seek(0);
  JsonDocument doc;
  JsonArray arr = doc["btns"].to<JsonArray>();
  for (int i = 0; i < 6; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["l"] = deckSlots[i].label;
    o["i"] = deckSlots[i].icon;
    o["c"] = deckSlots[i].color;
    o["a"] = deckSlots[i].action;
  }
  serializeJson(doc, f);
  f.close();
}

void loadDeckFromSd() {
  if (!sdReady || !SD.exists("/deck.json")) return;
  File f = SD.open("/deck.json", FILE_READ);
  if (!f) return;
  JsonDocument doc;
  if (!deserializeJson(doc, f) && doc["btns"].is<JsonArray>()) {
    JsonArray arr = doc["btns"].as<JsonArray>();
    int idx = 0;
    for (JsonObject o : arr) {
      if (idx >= 6) break;
      deckSlots[idx].label  = String(o["l"] | deckSlots[idx].label.c_str());
      deckSlots[idx].icon   = String(o["i"] | deckSlots[idx].icon.c_str());
      deckSlots[idx].color  = String(o["c"] | deckSlots[idx].color.c_str());
      deckSlots[idx].action = String(o["a"] | deckSlots[idx].action.c_str());
      idx++;
    }
  }
  f.close();
}

void renderDeckScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COL_POMO);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(10, 8);
  tft.print("STREAM DECK");
  drawGlobalTopBadges(314, 10, COL_BG);

  for (int i = 0; i < 6; i++) drawSingleDeckTile(i, false);

  tft.setTextSize(1);
  tft.setTextColor(COL_TIME, COL_BG);
  tft.setCursor(12, 218);
  tft.print("Customize icones e atalhos no DeskHub Studio");
  drawSwipeIndicator(3, 6);
}

// ======================== Tela Mixer de Audio Touch (SCR_AUDIO — Slider Arrastavel!) ========================
void drawAudioSliderOnly() {
  int v = gear.volMuted ? 0 : constrain(gear.vol, 0, 100);
  uint16_t ac = gear.volMuted ? COL_ACCENT : (gear.btOn ? 0x1DDF : COL_CYAN);

  tft.fillRect(16, 52, 288, 22, COL_BG);
  tft.setTextSize(2);
  tft.setTextColor(ac, COL_BG);
  tft.setCursor(18, 54);
  tft.print(gear.volMuted ? "MUTADO" : (String(v) + "%"));

  tft.setTextSize(1);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.setCursor(116, 59);
  tft.print("Arraste ou toque na barra");

  // Trilho Touch gigante (x=18..302, y=80..114)
  tft.fillRoundRect(18, 82, 284, 28, 8, COL_BAR_BG);
  tft.drawRoundRect(18, 82, 284, 28, 8, COL_FRAME);
  int16_t fw = constrain(280 * v / 100, 0, 280);
  if (fw > 4) tft.fillRoundRect(20, 84, fw, 24, 6, ac);
  int16_t knobX = constrain(20 + fw, 28, 292);
  tft.fillCircle(knobX, 96, 11, COL_TEXT);
  tft.fillCircle(knobX, 96, 6, ac);
}

void renderAudioMixerScreen() {
  tft.fillScreen(COL_BG);
  uint16_t ac = gear.btOn ? 0x1DDF : COL_CYAN;
  tft.fillRect(0, 0, SCREEN_W, 3, ac);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(10, 8);
  tft.print("AUDIO MIXER");
  drawGlobalTopBadges(314, 10, COL_BG);

  // Saida ativa
  tft.setTextSize(1);
  tft.setTextColor(ac, COL_BG);
  tft.setCursor(14, 34);
  String outLbl = String("SAIDA: ") + (gear.outName.length() > 0 ? gear.outName : String("Padrao"));
  if (outLbl.length() > 42) outLbl = outLbl.substring(0, 42);
  tft.print(outLbl);

  drawAudioSliderOnly();

  // Controles de Volume + Mic (y=124, h=42)
  drawTouchButton(14,  124, 68, 42, "-10%",    COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(88,  124, 72, 42, gear.volMuted ? "UNMUTE" : "MUTE", gear.volMuted ? 0x5800 : COL_CARD, gear.volMuted ? COL_ACCENT : COL_CYAN, COL_TEXT, 1);
  drawTouchButton(166, 124, 68, 42, "+10%",    COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(240, 124, 66, 42, gear.micMuted ? "MIC OFF" : "MIC ON", gear.micMuted ? 0x5800 : COL_CARD, gear.micMuted ? COL_ACCENT : COL_SPOTIFY, COL_TEXT, 1);

  // Controles de Midia rapidos (y=176, h=42)
  drawTouchButton(14,  176, 92, 42, "<< PREV", COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(112, 176, 96, 42, "PLAY/PAU",COL_CARD, COL_SPOTIFY, COL_SPOTIFY, 1);
  drawTouchButton(214, 176, 92, 42, "NEXT >>", COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawSwipeIndicator(4, 6);
}

// ======================== Tela Radar Financeiro & Rede (SCR_RADAR) ========================
void renderRadarScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COL_SPOTIFY);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(10, 8);
  tft.print("RADAR & REDE");
  drawGlobalTopBadges(314, 10, COL_BG);

  // Card USD/BRL
  bool usdNeg = gear.usdPct.startsWith("-");
  uint16_t usdCol = usdNeg ? COL_ACCENT : COL_SPOTIFY;
  tft.fillRoundRect(10, 34, 146, 68, 7, COL_CARD);
  tft.drawRoundRect(10, 34, 146, 68, 7, usdCol);
  tft.setTextSize(1); tft.setTextColor(COL_MUTED, COL_CARD);
  tft.setCursor(18, 42); tft.print("DOLAR (USD/BRL)");
  tft.setTextSize(2); tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(18, 58); tft.print("R$ " + gear.usd);
  tft.setTextSize(1); tft.setTextColor(usdCol, COL_CARD);
  tft.setCursor(18, 84); tft.print("24h: " + gear.usdPct);

  // Card BTC/BRL
  bool btcNeg = gear.btcPct.startsWith("-");
  uint16_t btcCol = btcNeg ? COL_ACCENT : COL_SUN;
  tft.fillRoundRect(164, 34, 146, 68, 7, COL_CARD);
  tft.drawRoundRect(164, 34, 146, 68, 7, btcCol);
  tft.setTextSize(1); tft.setTextColor(COL_MUTED, COL_CARD);
  tft.setCursor(172, 42); tft.print("BITCOIN (BTC)");
  tft.setTextSize(2); tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(172, 58); tft.print("R$ " + gear.btc);
  tft.setTextSize(1); tft.setTextColor(btcCol, COL_CARD);
  tft.setCursor(172, 84); tft.print("24h: " + gear.btcPct);

  // Card Rede & Wi-Fi ESP
  tft.fillRoundRect(10, 110, 300, 68, 7, COL_CARD);
  tft.drawRoundRect(10, 110, 300, 68, 7, COL_CYAN);
  tft.setTextSize(1);
  tft.setTextColor(COL_CYAN, COL_CARD);
  tft.setCursor(20, 118); tft.print("TRAFEGO PC:  DOWN " + gear.netDown + "   |   UP " + gear.netUp);
  tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(20, 136); tft.print("ESP IP: " + WiFi.localIP().toString() + "   RSSI: " + String(WiFi.RSSI()) + " dBm");
  tft.setTextColor(COL_MUTED, COL_CARD);
  unsigned long upMin = millis() / 60000UL;
  tft.setCursor(20, 154); tft.print("Uptime: " + String(upMin) + " min  |  Recon: " + String(dhWifiReconnectCount) + "  |  v3.5.0");

  // Botoes rapidos no rodape
  drawTouchButton(10,  188, 146, 36, touchCal.invertColors ? "COR: INVERT" : "COR: NORMAL", COL_CARD, COL_SUN, COL_SUN, 1);
  drawTouchButton(164, 188, 146, 36, "WI-FI SETUP", COL_CARD, COL_CYAN, COL_CYAN, 1);
  drawSwipeIndicator(5, 6);
}

// ======================== Tela Menu Rapido (Swipe Down — Grid 3x3 + Utilidades v3.5) ========================
void renderQuickMenuScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COL_CYAN);
  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(10, 8);
  tft.print("DESKHUB v3.5");
  tft.setTextSize(1);
  tft.setTextColor(sdReady ? COL_SPOTIFY : COL_MUTED, COL_BG);
  tft.setCursor(190, 13);
  String info = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : String("Sem Wi-Fi");
  tft.print(info);

  // Linha 1
  drawTouchButton(10,  34, 96, 48, "AUTO",        COL_CARD, COL_CYAN,     COL_CYAN,    1);
  drawTouchButton(112, 34, 96, 48, "PERIFERICOS", COL_CARD, 0x1DDF,       0x1DDF,      1);
  drawTouchButton(214, 34, 96, 48, "STREAM DECK", COL_CARD, COL_POMO,     COL_POMO,    1);
  // Linha 2
  drawTouchButton(10,  88, 96, 48, "AUDIO MIXER", COL_CARD, COL_DISCORD,  COL_DISCORD2,1);
  drawTouchButton(112, 88, 96, 48, "MONITOR PC",  COL_CARD, COL_SPOTIFY,  COL_SPOTIFY, 1);
  drawTouchButton(214, 88, 96, 48, "RADAR / NET", COL_CARD, COL_SUN,      COL_SUN,     1);
  // Linha 3
  drawTouchButton(10,  142, 96, 48, "RELOGIO",    COL_CARD, COL_TEXT,     COL_TEXT,    1);
  drawTouchButton(112, 142, 96, 48, "POMODORO",   COL_CARD, COL_ACCENT,   COL_ACCENT,  1);
  drawTouchButton(214, 142, 96, 48, "GALERIA SD", COL_CARD, COL_STEAM,    COL_STEAM,   1);
  // Rodape utilitario
  drawTouchButton(10,  198, 96, 34, "WI-FI",      COL_CARD, COL_SPOTIFY,  COL_TEXT,    1);
  drawTouchButton(112, 198, 96, 34, "CALIBRAR",   COL_CARD, COL_DISCORD,  COL_DISCORD2,1);
  drawTouchButton(214, 198, 96, 34, "FECHAR",     COL_CARD, COL_FRAME,    COL_MUTED,   1);
}

// ======================== Tela Touch Wi-Fi Scanner + Teclado QWERTY (320x240) ========================
void drawSignalBars(int16_t x, int16_t y, int pct) {
  int bars = (pct >= 75) ? 4 : ((pct >= 50) ? 3 : ((pct >= 25) ? 2 : 1));
  uint16_t col = (bars >= 3) ? COL_SPOTIFY : ((bars == 2) ? COL_SUN : COL_ACCENT);
  for (int i = 0; i < 4; i++) {
    int16_t bh = 4 + i * 3;
    tft.fillRect(x + i * 5, y + (13 - bh), 3, bh, (i < bars) ? col : COL_BAR_BG);
  }
}

void renderWifiListScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 4, COL_CYAN);
  tft.setTextSize(1);
  tft.setTextColor(COL_CYAN, COL_BG);
  tft.setCursor(10, 11);
  tft.print("WI-FI 2.4GHz");

  String rightSt = dhWifiPortalActive
    ? String("AP: ") + dhWifiApName
    : ((WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : String("Desconectado"));
  if (rightSt.length() > 22) rightSt = rightSt.substring(0, 22);
  tft.setTextColor(dhWifiPortalActive ? COL_SUN : COL_SPOTIFY, COL_BG);
  tft.setCursor(SCREEN_W - 10 - rightSt.length() * 6, 11);
  tft.print(rightSt);
  tft.drawFastHLine(10, 26, 300, COL_FRAME);

  if (wifiUiStatusMsg.length() > 0) {
    tft.setTextSize(1);
    tft.setTextColor(COL_ACCENT, COL_BG);
    tft.setCursor(10, 29);
    tft.print(wifiUiStatusMsg);
  }

  uint8_t startIdx = wifiListPage * 5;
  if (dhScanCount == 0) {
    drawWrappedBox("Toque em SCAN para buscar redes 2.4 GHz", 16, 288, 86, 2, 2, COL_MUTED);
  } else {
    for (int row = 0; row < 5; row++) {
      int idx = startIdx + row;
      if (idx >= dhScanCount) break;
      int16_t ry = 38 + row * 31;
      bool isCur = (WiFi.status() == WL_CONNECTED && WiFi.SSID().equals(dhScanList[idx].ssid));
      tft.fillRoundRect(10, ry, 300, 27, 5, COL_CARD);
      tft.drawRoundRect(10, ry, 300, 27, 5, isCur ? COL_SPOTIFY : COL_FRAME);

      if (isCur) tft.fillCircle(20, ry + 13, 3, COL_SPOTIFY);
      String nm = String(dhScanList[idx].ssid);
      if (nm.length() > 28) nm = nm.substring(0, 27) + ".";
      tft.setTextSize(1);
      tft.setTextColor(COL_TEXT, COL_CARD);
      tft.setCursor(isCur ? 28 : 18, ry + 10);
      tft.print(nm);

      if (dhScanList[idx].enc) {
        // Mini cadeado
        tft.drawRect(271, ry + 12, 7, 6, COL_MUTED);
        tft.drawFastHLine(272, ry + 10, 5, COL_MUTED);
        tft.drawPixel(272, ry + 11, COL_MUTED);
        tft.drawPixel(276, ry + 11, COL_MUTED);
      }
      drawSignalBars(284, ry + 7, dhRssiToPercent(dhScanList[idx].rssi));
    }
  }

  drawTouchButton(10,  200, 70, 32, "SCAN",   COL_CARD, COL_CYAN,    COL_CYAN,    1);
  drawTouchButton(86,  200, 70, 32, (wifiListPage == 0) ? "PAG 2" : "PAG 1", COL_CARD, COL_FRAME, COL_TEXT, 1);
  drawTouchButton(162, 200, 74, 32, "PORTAL", COL_CARD, COL_SUN,     COL_SUN,     1);
  drawTouchButton(242, 200, 68, 32, "VOLTAR", COL_CARD, COL_ACCENT,  COL_TEXT,    1);
}

// Layouts do teclado QWERTY Touch
static const char* const KB_ROW0[3] = { "qwertyuiop", "QWERTYUIOP", "1234567890" };
static const char* const KB_ROW1[3] = { "asdfghjkl",  "ASDFGHJKL",  "@#_&-+()/*" };
static const char* const KB_ROW2[3] = { "zxcvbnm",    "ZXCVBNM",    "!?.,:;$"    };

void drawWifiKbInputBox() {
  tft.fillRoundRect(10, 26, 234, 28, 6, COL_CARD);
  tft.drawRoundRect(10, 26, 234, 28, 6, COL_CYAN);

  String shown = "";
  if (wifiKbShowPass) {
    shown = wifiKbPass;
  } else {
    for (size_t i = 0; i < wifiKbPass.length(); i++) {
      shown += (i + 1 == wifiKbPass.length()) ? wifiKbPass[i] : '*';
    }
  }
  shown += "_";
  if (shown.length() > 18) shown = shown.substring(shown.length() - 18);

  tft.setTextSize(2);
  tft.setTextColor(COL_TEXT, COL_CARD);
  tft.setCursor(16, 33);
  tft.print(shown);

  drawTouchButton(250, 26, 60, 28, wifiKbShowPass ? "OCULT" : "VER", COL_CARD, COL_FRAME, COL_MUTED, 1);
}

void drawWifiKeyboardKeys() {
  tft.fillRect(0, 60, SCREEN_W, 180, COL_BG);

  // Linha 0: 10 teclas (w=29, gap=2, x0=6)
  const char* r0 = KB_ROW0[wifiKbMode];
  for (int i = 0; i < 10; i++) {
    char s[2] = { r0[i], 0 };
    drawTouchButton(6 + i * 31, 62, 29, 38, s, COL_CARD, COL_FRAME, COL_TEXT, 2);
  }

  // Linha 1: 9 teclas (abc/ABC) ou 10 teclas (123)
  const char* r1 = KB_ROW1[wifiKbMode];
  int n1 = strlen(r1);
  if (n1 == 9) {
    for (int i = 0; i < 9; i++) {
      char s[2] = { r1[i], 0 };
      drawTouchButton(12 + i * 33, 105, 30, 38, s, COL_CARD, COL_FRAME, COL_TEXT, 2);
    }
  } else {
    for (int i = 0; i < 10; i++) {
      char s[2] = { r1[i], 0 };
      drawTouchButton(6 + i * 31, 105, 29, 38, s, COL_CARD, COL_FRAME, COL_TEXT, 2);
    }
  }

  // Linha 2: SHIFT + 7 teclas + DEL
  drawTouchButton(6, 148, 42, 38, (wifiKbMode == 1) ? "abc" : "ABC",
    (wifiKbMode == 1) ? COL_CYAN : COL_CARD, COL_CYAN, (wifiKbMode == 1) ? COL_BG : COL_CYAN, 1);
  const char* r2 = KB_ROW2[wifiKbMode];
  for (int i = 0; i < 7; i++) {
    char s[2] = { r2[i], 0 };
    drawTouchButton(52 + i * 31, 148, 29, 38, s, COL_CARD, COL_FRAME, COL_TEXT, 2);
  }
  drawTouchButton(271, 148, 43, 38, "DEL", COL_CARD, COL_ACCENT, COL_ACCENT, 1);

  // Linha 3: 123/ABC | ESPACO | VOLTAR | CONECTAR
  drawTouchButton(6,   192, 56, 40, (wifiKbMode == 2) ? "abc" : "123", COL_CARD, COL_SUN,     COL_SUN,  1);
  drawTouchButton(66,  192, 88, 40, "ESPACO",                          COL_CARD, COL_FRAME,   COL_TEXT, 1);
  drawTouchButton(158, 192, 64, 40, "VOLTAR",                          COL_CARD, COL_FRAME,   COL_MUTED,1);
  drawTouchButton(226, 192, 88, 40, "CONECTAR",                        COL_SPOTIFY, COL_SPOTIFY, COL_BG, 1);
}

void renderWifiKeyboardScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 4, COL_SPOTIFY);
  String lbl = "REDE: " + wifiKbSsid;
  if (lbl.length() > 36) lbl = lbl.substring(0, 35) + ".";
  tft.setTextSize(1);
  tft.setTextColor(COL_CYAN, COL_BG);
  tft.setCursor(10, 10);
  tft.print(lbl);
  drawWifiKbInputBox();
  drawWifiKeyboardKeys();
}

// ======================== Tela Calibracao Touch (2 Cantos) ========================
void renderCalibrationScreen() {
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 4, COL_DISCORD);
  drawWrappedBox("CALIBRACAO TOUCH", 20, 280, 80, 1, 2, COL_TEXT);
  if (calStage == 0) {
    drawWrappedBox("Toque no alvo NO CANTO SUPERIOR ESQUERDO", 20, 280, 116, 2, 1, COL_MUTED);
    tft.drawCircle(24, 24, 10, COL_ACCENT);
    tft.drawFastHLine(10, 24, 29, COL_TEXT);
    tft.drawFastVLine(24, 10, 29, COL_TEXT);
  } else {
    drawWrappedBox("Agora toque no alvo NO CANTO INFERIOR DIREITO", 20, 280, 116, 2, 1, COL_SPOTIFY);
    tft.drawCircle(SCREEN_W - 24, SCREEN_H - 24, 10, COL_SPOTIFY);
    tft.drawFastHLine(SCREEN_W - 38, SCREEN_H - 24, 29, COL_TEXT);
    tft.drawFastVLine(SCREEN_W - 24, SCREEN_H - 38, 29, COL_TEXT);
  }
}

// ======================== Overlay Notificacao Pop-up (320x240 — Toque dispensa!) ========================
void updateNotifyCountdownBar() {
  unsigned long elapsed = millis() - notify.startedMs;
  int remW = (elapsed < notify.durationMs)
    ? constrain((int)((long)(notify.durationMs - elapsed) * SCREEN_W / notify.durationMs), 0, SCREEN_W) : 0;
  if (remW == notify.lastBarW) return;
  uint16_t accent = colorForApp(notify.app);
  if (remW > 0) tft.fillRect(0, SCREEN_H - 6, remW, 6, accent);
  if (remW < SCREEN_W) tft.fillRect(remW, SCREEN_H - 6, SCREEN_W - remW, 6, COL_BAR_BG);
  notify.lastBarW = remW;
}

void renderNotifyOverlay() {
  uint16_t accent = colorForApp(notify.app);
  tft.fillScreen(COL_BG);
  tft.fillRect(0, 0, SCREEN_W, 5, accent);
  drawAppLogo(notify.app, 24, 26, 11);

  tft.setTextSize(2);
  tft.setTextColor(accent, COL_BG);
  String appLabel = notify.appName.length() > 0 ? notify.appName : String("Notificacao");
  if (appLabel.length() > 16) appLabel = appLabel.substring(0, 16);
  tft.setCursor(44, 18);
  tft.print(appLabel);

  tft.setTextSize(1);
  tft.setTextColor(COL_TIME, COL_BG);
  tft.setCursor(236, 22);
  tft.print("Toque: fechar");
  tft.drawFastHLine(12, 44, 296, COL_FRAME);

  if (notify.title.length() > 0) {
    drawWrappedBox(notify.title, 16, 288, 56, 2, 2, COL_TEXT, 44);
    if (notify.body.length() > 0) {
      drawWrappedBox(notify.body, 16, 288, 112, 5, 1, COL_MUTED, 96);
    }
  } else if (notify.body.length() > 0) {
    drawWrappedBox(notify.body, 16, 288, 64, 5, 2, COL_TEXT, 140);
  }
  notify.lastBarW = -1;
  updateNotifyCountdownBar();
}

// ======================== Overlay Volume HUD (320x240 — Toque dispensa!) ========================
void renderVolumeHudV3(bool clearBg) {
  uint16_t ac = volHud.muted ? COL_ACCENT : COL_CYAN;
  if (clearBg) {
    tft.fillScreen(COL_BG);
    tft.fillRect(0, 0, SCREEN_W, 4, ac);
  }
  tft.fillRoundRect(34, 58, 252, 124, 12, COL_CARD);
  tft.drawRoundRect(34, 58, 252, 124, 12, ac);

  // Icone de alto-falante vetorial grande
  int16_t sx = 60, sy = 88;
  tft.fillRect(sx, sy + 8, 10, 16, ac);
  tft.fillTriangle(sx + 10, sy + 8, sx + 24, sy, sx + 24, sy + 32, ac);
  if (volHud.muted || volHud.level == 0) {
    tft.drawLine(sx + 30, sy + 8,  sx + 44, sy + 24, COL_ACCENT);
    tft.drawLine(sx + 31, sy + 8,  sx + 45, sy + 24, COL_ACCENT);
    tft.drawLine(sx + 44, sy + 8,  sx + 30, sy + 24, COL_ACCENT);
    tft.drawLine(sx + 45, sy + 8,  sx + 31, sy + 24, COL_ACCENT);
  } else {
    if (volHud.level >= 15) tft.drawFastVLine(sx + 31, sy + 11, 10, ac);
    if (volHud.level >= 45) tft.drawFastVLine(sx + 37, sy + 7,  18, ac);
    if (volHud.level >= 75) tft.drawFastVLine(sx + 43, sy + 3,  26, ac);
  }

  tft.setTextSize(1);
  tft.setTextColor(COL_MUTED, COL_CARD);
  tft.setCursor(124, 72);
  tft.print("VOLUME DO PC");

  char vBuf[10];
  if (volHud.muted) strcpy(vBuf, "MUTE");
  else snprintf(vBuf, sizeof(vBuf), "%u%%", volHud.level);
  tft.setTextSize(3);
  tft.setTextColor(volHud.muted ? COL_ACCENT : COL_TEXT, COL_CARD);
  tft.setCursor(124, 90);
  tft.print(vBuf);

  // Barra LED segmentada (20 segmentos)
  int segs = volHud.muted ? 0 : constrain((int)volHud.level * 20 / 100, 0, 20);
  for (int i = 0; i < 20; i++) {
    int16_t bx = 54 + i * 11;
    uint16_t sc = (i < segs) ? ((i >= 16) ? COL_SUN : ac) : COL_BAR_BG;
    tft.fillRoundRect(bx, 144, 8, 16, 2, sc);
  }
}

// ======================== Tela Standby: Relogio Gigante + Clima HD + Gato Touch 4x ========================
void drawWeatherIconHD(int16_t x, int16_t y, int code, bool isDay) {
  tft.fillRect(x - 2, y - 2, 38, 36, COL_BG);
  auto cloud = [&](int16_t cx, int16_t cy, uint16_t col) {
    tft.fillCircle(cx + 8,  cy + 13, 7, col);
    tft.fillCircle(cx + 16, cy + 9,  8, col);
    tft.fillCircle(cx + 25, cy + 13, 7, col);
    tft.fillRect(cx + 8, cy + 12, 18, 8, col);
  };
  auto sun = [&](int16_t sx, int16_t sy, int16_t r) {
    tft.fillCircle(sx, sy, r, COL_SUN);
    for (int i = 0; i < 8; i++) {
      float a = i * 0.785398f;
      tft.drawLine(sx + (int)roundf(cosf(a)*(r+2)), sy + (int)roundf(sinf(a)*(r+2)),
                   sx + (int)roundf(cosf(a)*(r+5)), sy + (int)roundf(sinf(a)*(r+5)), COL_SUN);
    }
  };
  if (code == 0) {
    if (isDay) sun(x + 17, y + 16, 8);
    else { tft.fillCircle(x + 17, y + 16, 9, COL_MOON); tft.fillCircle(x + 22, y + 13, 8, COL_BG); }
  } else if (code == 1 || code == 2) {
    if (isDay) sun(x + 11, y + 10, 5);
    cloud(x + 2, y + 8, COL_CLOUD);
  } else if (code == 3) {
    cloud(x + 5, y + 4, COL_CLOUD_DK);
    cloud(x + 1, y + 9, COL_CLOUD);
  } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    cloud(x + 1, y + 2, COL_CLOUD_DK);
    for (int i = 0; i < 4; i++) tft.drawLine(x + 8 + i * 7, y + 23, x + 5 + i * 7, y + 30, COL_RAIN);
  } else if (code >= 95) {
    cloud(x + 1, y + 2, 0x6B4D);
    tft.fillTriangle(x + 16, y + 19, x + 11, y + 26, x + 17, y + 26, COL_BOLT);
    tft.fillTriangle(x + 15, y + 25, x + 21, y + 25, x + 14, y + 32, COL_BOLT);
  } else {
    cloud(x + 1, y + 8, COL_CLOUD_DK);
  }
}

void drawDateAndWeatherBar() {
  weatherDirty = false;
  tft.fillRect(0, 62, SCREEN_W, 44, COL_BG);

  time_t now = time(nullptr);
  String wdayStr = "---", dayStr = "--";
  if (now > 1700000000L) {
    struct tm* t = localtime(&now);
    wdayStr = WEEKDAYS_EN[t->tm_wday % 7];
    char dBuf[4]; snprintf(dBuf, sizeof(dBuf), "%02d", t->tm_mday);
    dayStr = String(dBuf);
    lastRenderedMday = t->tm_mday;
  }

  tft.setTextSize(3);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.setCursor(16, 72); tft.print(wdayStr);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(78, 72); tft.print(dayStr);

  tft.drawFastVLine(134, 68, 30, COL_FRAME);
  drawWeatherIconHD(146, 66, weather.weatherCode, weather.isDay);

  String tempStr = weather.hasWeather ? String((int)roundf(weather.tempC)) : "--";
  tft.setTextSize(3);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(194, 72);
  tft.print(tempStr);
  int16_t degX = 194 + tempStr.length() * 18 + 5;
  tft.drawCircle(degX, 76, 3, COL_TEXT);
  tft.setCursor(degX + 7, 72);
  tft.print("C");

  tft.drawFastHLine(12, 108, 296, 0x18E4);
  drawClockGearBadgeArea();
}

void drawClockDigits(bool forceRedraw) {
  time_t now = time(nullptr);
  char buf[10];
  if (now > 1700000000L) {
    struct tm* t = localtime(&now);
    if (t->tm_mday != lastRenderedMday) weatherDirty = true;
    if (!forceRedraw && t->tm_sec == lastClockSec) return;
    lastClockSec = t->tm_sec;
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
  } else {
    if (!forceRedraw && lastClockStr == "--:--:--") return;
    strcpy(buf, "--:--:--");
  }

  String currentStr(buf);
  const int16_t startX = 28; // 8 * 33 = 264 px -> centralizado em 320!
  tft.setTextSize(5);
  for (int i = 0; i < 8; i++) {
    if (forceRedraw || i >= (int)lastClockStr.length() || lastClockStr[i] != currentStr[i]) {
      uint16_t col = (i >= 6) ? COL_ACCENT : COL_TEXT;
      tft.setTextColor(col, COL_BG);
      tft.setCursor(startX + i * 33, 12);
      tft.write(currentStr[i]);
    }
  }
  lastClockStr = currentStr;
}

// ======================== Gato Interativo 4x (Zona Blindada y >= 114, x = 0..256) ========================
constexpr int16_t CAT_PLAY_MAX_X = 256; // Reserva x=260..314 para mini-botoes Pet Care!

uint16_t catColorFromChar(char c) {
  switch (c) {
    case '#': return COL_CAT_FUR;
    case 'g': return COL_CAT_EAR;
    case 'y': return COL_SUN;
    case 'w': return COL_TEXT;
    case 'p': return COL_CAT_PINK;
    default:  return COL_BG;
  }
}

void drawCatHappinessBar() {
  // Medidor visual de 5 coracoes acima dos botoes Pet Care!
  tft.fillRect(260, 108, 58, 9, COL_BG);
  for (uint8_t i = 0; i < 5; i++) {
    uint16_t c = (i < cat.happiness) ? COL_CAT_PINK : COL_BAR_BG;
    int16_t hx = 262 + i * 11;
    tft.fillRect(hx + 1, 109, 2, 1, c);
    tft.fillRect(hx + 5, 109, 2, 1, c);
    tft.fillRect(hx,     110, 8, 2, c);
    tft.fillRect(hx + 1, 112, 6, 2, c);
    tft.fillRect(hx + 3, 114, 2, 1, c);
  }
}

void drawCatPetButtons() {
  drawCatHappinessBar();
  drawTouchButton(262, 120, 52, 23, "PET",   COL_CARD, COL_CAT_PINK, COL_CAT_PINK, 1);
  drawTouchButton(262, 147, 52, 23, "PEIXE", COL_CARD, COL_SUN,      COL_SUN,      1);
  drawTouchButton(262, 174, 52, 23, "BOLA",  COL_CARD, COL_ACCENT,   COL_ACCENT,   1);
  drawTouchButton(262, 201, 52, 23, "ZZZ",   COL_CARD, COL_DISCORD2, COL_DISCORD2, 1);
}

void drawCatFloor() {
  tft.fillRect(0, FLOOR_Y, CAT_PLAY_MAX_X, 16, COL_BG);
  // Piso de madeira estilizado + caminha aconchegante a esquerda + tigela de racao a direita!
  tft.fillRect(8,   FLOOR_Y, 244, 4, COL_FLOOR);
  tft.fillRect(14,  FLOOR_Y + 6, 48, 2, 0x6245);
  tft.fillRect(88,  FLOOR_Y + 6, 80, 2, 0x6245);
  tft.fillRect(190, FLOOR_Y + 6, 46, 2, 0x6245);
  // Caminha almofada roxa/rosa no canto esquerdo
  tft.fillRoundRect(10, FLOOR_Y - 7, 30, 7, 3, COL_DISCORD);
  tft.fillRoundRect(14, FLOOR_Y - 5, 22, 4, 2, COL_CAT_PINK);
  // Tigelinha de comida/agua no canto direito
  tft.fillRoundRect(224, FLOOR_Y - 6, 22, 6, 2, COL_CYAN);
  tft.fillRect(227, FLOOR_Y - 8, 16, 2, COL_SUN);
}

void drawSafeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
  if (w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (x + w > CAT_PLAY_MAX_X) w = CAT_PLAY_MAX_X - x;
  if (y < CAT_ZONE_Y) { h -= (CAT_ZONE_Y - y); y = CAT_ZONE_Y; }
  if (y + h > FLOOR_Y) h = FLOOR_Y - y;
  if (w <= 0 || h <= 0) return;
  tft.fillRect(x, y, w, h, col);
}

void clearCatHeadroom() {
  drawSafeFillRect(0, CAT_ZONE_Y, CAT_PLAY_MAX_X, CAT_BASE_Y - CAT_ZONE_Y, COL_BG);
}

void drawCatSprite(const char (*sprite)[CAT_GRID_W + 1], int16_t x, int16_t y, bool flipX) {
  x = constrain(x, 4, CAT_PLAY_MAX_X - CAT_W - 4);
  if (y < CAT_ZONE_Y) y = CAT_ZONE_Y;

  int16_t prevY = CAT_BASE_Y + cat.prevYOffset;
  if (x > cat.prevX)      drawSafeFillRect(cat.prevX, prevY, x - cat.prevX, CAT_H, COL_BG);
  else if (x < cat.prevX) drawSafeFillRect(x + CAT_W, prevY, cat.prevX - x, CAT_H, COL_BG);
  if (y < prevY)          drawSafeFillRect(x, y + CAT_H, CAT_W, prevY - y, COL_BG);
  else if (y > prevY)     drawSafeFillRect(x, prevY, CAT_W, y - prevY, COL_BG);

  alignas(4) uint16_t rowPixels[CAT_W];
  for (int gy = 0; gy < CAT_GRID_H; gy++) {
    for (int gx = 0; gx < CAT_GRID_W; gx++) {
      int srcX = flipX ? (CAT_GRID_W - 1 - gx) : gx;
      uint16_t col = catColorFromChar(pgm_read_byte(&sprite[gy][srcX]));
      int base = gx * CAT_SCALE;
      rowPixels[base] = rowPixels[base + 1] = rowPixels[base + 2] = rowPixels[base + 3] = col;
    }
    int16_t py = y + gy * CAT_SCALE;
    for (int sy = 0; sy < CAT_SCALE; sy++) {
      if (py + sy >= CAT_ZONE_Y && py + sy < FLOOR_Y) {
        tft.drawRGBBitmap(x, py + sy, rowPixels, CAT_W, 1);
      }
    }
  }
  cat.prevX = x;
  cat.prevYOffset = y - CAT_BASE_Y;
}

void clearToy() {
  if (cat.prevBallX >= 0) {
    drawSafeFillRect(cat.prevBallX - 8, cat.prevBallY - 8, 17, 17, COL_BG);
    cat.prevBallX = -20; cat.prevBallY = -20;
  }
}

void drawYarnBall() {
  clearToy();
  if (!cat.ballVisible) return;
  cat.ballX = constrain(cat.ballX, 10, CAT_PLAY_MAX_X - 10);
  cat.ballY = constrain(cat.ballY, CAT_ZONE_Y + 6, FLOOR_Y - 6);
  tft.fillCircle(cat.ballX, cat.ballY, 5, COL_ACCENT);
  tft.drawPixel(cat.ballX - 2, cat.ballY - 2, COL_TEXT);
  cat.prevBallX = cat.ballX; cat.prevBallY = cat.ballY;
}

void drawButterfly(int16_t bx, int16_t by, bool wingsUp) {
  bx = constrain(bx, 12, CAT_PLAY_MAX_X - 12);
  by = constrain(by, CAT_ZONE_Y + 8, FLOOR_Y - 18);
  int16_t wy = wingsUp ? (by - 4) : by;
  tft.fillRect(bx - 6, wy, 4, 4, COL_RAIN);
  tft.fillRect(bx + 3, wy, 4, 4, COL_RAIN);
  tft.drawPixel(bx - 5, wy, COL_SUN);
  tft.drawPixel(bx + 5, wy, COL_SUN);
  tft.drawFastVLine(bx, by - 2, 5, COL_TEXT);
  cat.prevBallX = bx; cat.prevBallY = by;
}

void drawFishSnack(int16_t fx, int16_t fy) {
  fx = constrain(fx, 14, CAT_PLAY_MAX_X - 14);
  fy = FLOOR_Y - 6;
  tft.fillRoundRect(fx - 5, fy - 3, 10, 6, 2, COL_SUN);
  tft.fillTriangle(fx + 5, fy, fx + 9, fy - 3, fx + 9, fy + 3, COL_POMO);
  tft.drawPixel(fx - 3, fy - 1, COL_BG);
  cat.prevBallX = fx; cat.prevBallY = fy;
}

void drawMiniHeart(int16_t x, int16_t y, uint16_t col) {
  if (y < CAT_ZONE_Y || x + 8 > CAT_PLAY_MAX_X) return;
  tft.fillRect(x + 1, y,     2, 1, col);
  tft.fillRect(x + 5, y,     2, 1, col);
  tft.fillRect(x,     y + 1, 8, 3, col);
  tft.fillRect(x + 1, y + 4, 6, 2, col);
  tft.fillRect(x + 3, y + 6, 2, 1, col);
}

void startCatAction(CatAction nextAction, int16_t targetX = -1, int16_t targetY = -1) {
  clearCatHeadroom();
  clearToy();
  cat.ballVisible = false;
  cat.yOffset = 0;
  cat.action = nextAction;
  cat.step = 0;
  cat.lastFrameMs = 0;
  unsigned long now = millis();

  switch (nextAction) {
    case CAT_SIT:     cat.actionEndMs = now + random(4000, 7000); break;
    case CAT_STAND:   cat.actionEndMs = now + random(1500, 2400); break;
    case CAT_WALK:
      if (targetX >= 0) {
        cat.walkDir = (targetX > cat.x + CAT_W / 2) ? 1 : -1;
      } else {
        if (cat.x < 40) cat.walkDir = 1;
        else if (cat.x > 160) cat.walkDir = -1;
        else cat.walkDir = (random(0, 2) == 0) ? 1 : -1;
      }
      cat.facingLeft = (cat.walkDir < 0);
      cat.actionEndMs = now + random(2400, 4200);
      break;
    case CAT_MEOW:    cat.actionEndMs = now + 2400; break;
    case CAT_SPIN:    cat.actionEndMs = now + 2200; break;
    case CAT_PLAY:
      cat.ballVisible = true;
      cat.ballX = (targetX >= 0) ? constrain(targetX, 16, CAT_PLAY_MAX_X - 16)
                                 : ((cat.x > 110) ? (cat.x - 16) : (cat.x + CAT_W + 16));
      cat.ballY = (targetY >= 0) ? constrain(targetY, CAT_ZONE_Y + 10, FLOOR_Y - 8) : (FLOOR_Y - 12);
      cat.ballVx = (cat.ballX < cat.x + CAT_W / 2) ? -6 : 6;
      cat.ballVy = -5;
      cat.actionEndMs = now + random(5500, 8000);
      break;
    case CAT_SLEEP:   cat.actionEndMs = now + random(7500, 11500); break;
    case CAT_STRETCH: cat.actionEndMs = now + 2400; break;
    case CAT_GROOM:   cat.actionEndMs = now + random(3400, 5200); break;
    case CAT_JUMP:    cat.actionEndMs = now + 2000; break;
    case CAT_BUTTERFLY:
      cat.ballVisible = true;
      cat.ballX = (targetX >= 0) ? constrain(targetX, 18, CAT_PLAY_MAX_X - 18) : ((cat.x > 110) ? 40 : 210);
      cat.ballY = (targetY >= 0) ? constrain(targetY, CAT_ZONE_Y + 10, 164) : 134;
      cat.ballVx = (cat.ballX > 120) ? -4 : 4;
      cat.actionEndMs = now + random(5500, 8000);
      break;
    case CAT_PET:
      if (cat.happiness < 5) cat.happiness++;
      catTotalPets++;
      cat.actionEndMs = now + 3800;
      break;
    case CAT_EAT:
      cat.ballVisible = true;
      cat.ballX = constrain(cat.facingLeft ? (cat.x - 10) : (cat.x + CAT_W + 10), 20, CAT_PLAY_MAX_X - 20);
      cat.ballY = FLOOR_Y - 6;
      if (cat.happiness < 5) cat.happiness++;
      cat.actionEndMs = now + 4200;
      break;
  }
}

void chooseNextCatAction() {
  if (cat.action == CAT_SLEEP)   { startCatAction(CAT_STRETCH); return; }
  if (cat.action == CAT_STRETCH) { startCatAction(CAT_STAND);   return; }
  int r = random(0, 100);
  if (r < 16)      startCatAction(CAT_SIT);
  else if (r < 30) startCatAction(CAT_WALK);
  else if (r < 42) startCatAction(CAT_MEOW);
  else if (r < 54) startCatAction(CAT_SPIN);
  else if (r < 68) startCatAction(CAT_PLAY);
  else if (r < 80) startCatAction(CAT_BUTTERFLY);
  else if (r < 88) startCatAction(CAT_GROOM);
  else if (r < 94) startCatAction(CAT_JUMP);
  else             startCatAction(CAT_SLEEP);
}

void updateCatAnimation() {
  unsigned long now = millis();
  if (now >= cat.actionEndMs) chooseNextCatAction();

  unsigned long frameInterval = 280;
  if (cat.action == CAT_WALK)      frameInterval = 160;
  if (cat.action == CAT_SPIN)      frameInterval = 180;
  if (cat.action == CAT_PLAY)      frameInterval = 115;
  if (cat.action == CAT_BUTTERFLY) frameInterval = 125;
  if (cat.action == CAT_JUMP)      frameInterval = 160;
  if (cat.action == CAT_SLEEP)     frameInterval = 620;
  if (cat.action == CAT_PET || cat.action == CAT_EAT) frameInterval = 230;

  if (cat.lastFrameMs != 0 && (now - cat.lastFrameMs < frameInterval)) return;
  cat.lastFrameMs = now;
  cat.step++;

  switch (cat.action) {
    case CAT_SIT: {
      const char (*spr)[CAT_GRID_W + 1] = ((cat.step % 9) == 0) ? SPR_SIT_BLINK : (((cat.step & 1) == 1) ? SPR_SIT_WAG : SPR_SIT_1);
      drawCatSprite(spr, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    }
    case CAT_STAND:   drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y, cat.facingLeft); break;
    case CAT_STRETCH: drawCatSprite(SPR_STRETCH, cat.x, CAT_BASE_Y, cat.facingLeft); break;
    case CAT_GROOM:   drawCatSprite(((cat.step & 1) == 0) ? SPR_GROOM_1 : SPR_GROOM_2, cat.x, CAT_BASE_Y, cat.facingLeft); break;
    case CAT_JUMP: {
      bool inAir = ((cat.step & 1) == 1);
      cat.yOffset = inAir ? -16 : 0;
      drawCatSprite(inAir ? SPR_JUMP : SPR_SIT_1, cat.x, CAT_BASE_Y + cat.yOffset, cat.facingLeft);
      clearCatHeadroom();
      drawMiniHeart(constrain(cat.x + 28, 8, CAT_PLAY_MAX_X - 16), 130 - (cat.step % 4) * 4, COL_CAT_PINK);
      break;
    }
    case CAT_WALK: {
      cat.x += cat.walkDir * 7;
      if (cat.x <= 8) { cat.x = 8; cat.walkDir = 1; cat.facingLeft = false; }
      else if (cat.x >= CAT_PLAY_MAX_X - CAT_W - 8) { cat.x = CAT_PLAY_MAX_X - CAT_W - 8; cat.walkDir = -1; cat.facingLeft = true; }
      drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      break;
    }
    case CAT_MEOW: {
      bool open = (cat.step <= 6) && ((cat.step & 1) == 1);
      drawCatSprite(open ? SPR_MEOW : SPR_SIT_1, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      if (cat.step >= 1 && cat.step <= 6) {
        int16_t bx = constrain(cat.facingLeft ? (cat.x - 10) : (cat.x + 24), 8, CAT_PLAY_MAX_X - 58);
        tft.drawRoundRect(bx, 134, 52, 20, 4, COL_TEXT);
        tft.setTextSize(1); tft.setTextColor(COL_CAT_PINK, COL_BG);
        tft.setCursor(bx + 10, 140); tft.print("miau!");
      }
      break;
    }
    case CAT_SPIN: {
      uint8_t ph = cat.step % 4;
      cat.yOffset = ((cat.step & 1) == 1) ? -8 : 0;
      if (ph == 0)      drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y + cat.yOffset, false);
      else if (ph == 1) drawCatSprite(SPR_BACK,  cat.x, CAT_BASE_Y + cat.yOffset, false);
      else if (ph == 2) drawCatSprite(SPR_STAND, cat.x, CAT_BASE_Y + cat.yOffset, true);
      else              drawCatSprite(SPR_FRONT, cat.x, CAT_BASE_Y + cat.yOffset, false);
      break;
    }
    case CAT_PLAY: {
      clearToy();
      cat.ballX += cat.ballVx;
      cat.ballY += cat.ballVy;
      cat.ballVy += 1;
      if (cat.ballY < CAT_ZONE_Y + 8) { cat.ballY = CAT_ZONE_Y + 8; cat.ballVy = 2; }
      if (cat.ballY >= FLOOR_Y - 6)   { cat.ballY = FLOOR_Y - 6; cat.ballVy = -random(5, 8); }
      if (cat.ballX <= 12)            { cat.ballX = 12; cat.ballVx = abs(cat.ballVx); }
      else if (cat.ballX >= CAT_PLAY_MAX_X - 12) { cat.ballX = CAT_PLAY_MAX_X - 12; cat.ballVx = -abs(cat.ballVx); }

      int16_t cc = cat.x + CAT_W / 2;
      cat.facingLeft = (cat.ballX < cc);
      int16_t dist = abs(cat.ballX - cc);
      if (dist > 46) {
        cat.x = constrain(cat.x + ((cat.ballX > cc) ? 7 : -7), 6, CAT_PLAY_MAX_X - CAT_W - 6);
        drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y + (((cat.step & 1) == 0) ? -4 : 0), cat.facingLeft);
      } else {
        drawCatSprite(SPR_PLAY_PAW, cat.x, CAT_BASE_Y + (((cat.step & 1) == 0) ? -6 : 0), cat.facingLeft);
        if (dist < 36) { cat.ballVx = cat.facingLeft ? -7 : 7; cat.ballVy = -6; }
      }
      drawYarnBall();
      break;
    }
    case CAT_BUTTERFLY: {
      clearToy();
      cat.ballX += cat.ballVx;
      cat.ballY = constrain(cat.ballY + (((cat.step & 2) == 0) ? -3 : 3), CAT_ZONE_Y + 10, 160);
      if (cat.ballX <= 16) { cat.ballX = 16; cat.ballVx = 4; }
      else if (cat.ballX >= CAT_PLAY_MAX_X - 16) { cat.ballX = CAT_PLAY_MAX_X - 16; cat.ballVx = -4; }

      int16_t cc = cat.x + CAT_W / 2;
      cat.facingLeft = (cat.ballX < cc);
      if (abs(cat.ballX - cc) > 36) {
        cat.x = constrain(cat.x + ((cat.ballX > cc) ? 6 : -6), 6, CAT_PLAY_MAX_X - CAT_W - 6);
        drawCatSprite(((cat.step & 1) == 0) ? SPR_WALK_1 : SPR_WALK_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      } else {
        bool tryJump = ((cat.step % 3) == 1);
        drawCatSprite(tryJump ? SPR_JUMP : SPR_PLAY_PAW, cat.x, CAT_BASE_Y + (tryJump ? -14 : 0), cat.facingLeft);
      }
      drawButterfly(cat.ballX, cat.ballY, (cat.step & 1) == 0);
      break;
    }
    case CAT_SLEEP: {
      drawCatSprite(((cat.step & 1) == 0) ? SPR_SLEEP_1 : SPR_SLEEP_2, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      int16_t zx = constrain(cat.x + 36, 10, CAT_PLAY_MAX_X - 36);
      uint8_t zp = cat.step % 3;
      tft.setTextSize(1);
      tft.setTextColor(COL_TIME, COL_BG);  tft.setCursor(zx, 158 - zp * 5);      tft.print("z");
      if (zp >= 1) { tft.setTextColor(COL_MUTED, COL_BG); tft.setCursor(zx + 10, 144 - zp * 4); tft.print("Z"); }
      if (zp == 2) { tft.setTextColor(COL_TEXT, COL_BG);  tft.setCursor(zx + 20, 130);          tft.print("Z"); }
      break;
    }
    case CAT_PET: {
      drawCatSprite(((cat.step & 1) == 0) ? SPR_SIT_BLINK : SPR_SIT_WAG, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      int16_t hx = constrain(cat.x + 12, 8, CAT_PLAY_MAX_X - 58);
      int16_t off = (cat.step % 4) * 5;
      drawMiniHeart(hx, 146 - off, COL_ACCENT);
      drawMiniHeart(hx + 38, 152 - off, COL_CAT_PINK);
      tft.setTextSize(1); tft.setTextColor(COL_CAT_PINK, COL_BG);
      tft.setCursor(hx + 10, 136); tft.print("prrr~");
      break;
    }
    case CAT_EAT: {
      drawCatSprite(((cat.step & 1) == 0) ? SPR_GROOM_1 : SPR_MEOW, cat.x, CAT_BASE_Y, cat.facingLeft);
      clearCatHeadroom();
      if (cat.step < 10) drawFishSnack(cat.ballX, cat.ballY);
      else clearToy();
      int16_t tx = constrain(cat.x + 14, 8, CAT_PLAY_MAX_X - 54);
      tft.setTextSize(1); tft.setTextColor(COL_SUN, COL_BG);
      tft.setCursor(tx, 140); tft.print((cat.step & 1) ? "nham!" : "delicia!");
      break;
    }
  }
}

void enterClockScreen() {
  currentScreen = SCR_CLOCK;
  needModeReset = needHeaderRedraw = needTitleRedraw = needArtistRedraw = false;
  needCoverRedraw = needLyricsRedraw = needSpinFrame = needRingRedraw = false;
  needDiscordReset = needGameReset = needSysRedraw = false;
  lastClockStr = ""; lastClockSec = -1; lastRenderedMday = -1;
  tft.fillScreen(COL_BG);
  drawClockDigits(true);
  drawDateAndWeatherBar();
  drawCatFloor();
  drawCatPetButtons();
  cat.prevX = cat.x; cat.prevYOffset = 0; cat.prevBallX = -20; cat.prevBallY = -20;
  startCatAction(CAT_SIT);
  updateCatAnimation();
}

// ======================== Tela de Boot — DeskHub v3.0 Touch Smart Display ========================
bool bootFrameDrawn = false;

void drawBootStatus(const String& line1, const String& line2, int progressPct = -1) {
  if (!bootFrameDrawn) {
    tft.fillScreen(COL_BG);
    tft.fillRect(0,   0, 64, 5, COL_ACCENT);
    tft.fillRect(64,  0, 64, 5, COL_SPOTIFY);
    tft.fillRect(128, 0, 64, 5, COL_DISCORD);
    tft.fillRect(192, 0, 64, 5, COL_STEAM);
    tft.fillRect(256, 0, 64, 5, COL_CYAN);

    tft.setTextSize(3);
    tft.setTextColor(COL_TEXT, COL_BG);
    tft.setCursor((SCREEN_W - 12 * 18) / 2, 24);
    tft.print("DESKHUB v3.0");

    tft.setTextSize(1);
    tft.setTextColor(COL_CYAN, COL_BG);
    tft.setCursor((SCREEN_W - 28 * 6) / 2, 56);
    tft.print("TOUCH PC SMART DISPLAY 320x240");

    // 4 modulos grandes
    drawPlayerLogo(64,  106, 20);
    drawAppLogo("discord", 128, 106, 20);
    drawAppLogo("game",    192, 106, 20);
    drawAppLogo("pc",      256, 106, 20);

    tft.setTextSize(1);
    tft.setTextColor(COL_MUTED, COL_BG);
    tft.setCursor(46,  134); tft.print("MUSICA");
    tft.setCursor(107, 134); tft.print("DISCORD");
    tft.setCursor(177, 134); tft.print("JOGOS");
    tft.setCursor(235, 134); tft.print("PC+TOUCH");

    tft.drawFastHLine(24, 154, 272, COL_FRAME);
    bootFrameDrawn = true;
  }

  tft.fillRect(0, 162, SCREEN_W, 74, COL_BG);
  drawTextBoxLine(line1, 0, 12, 296, 166, COL_TEXT, 2, COL_BG, true);
  drawTextBoxLine(line2, 0, 12, 296, 190, COL_MUTED, 1, COL_BG, true);
  if (progressPct >= 0) {
    int16_t bx = 40, bw = 240;
    int fillW = constrain(progressPct * bw / 100, 0, bw);
    tft.drawRect(bx - 1, 210, bw + 2, 10, COL_FRAME);
    if (fillW > 0) tft.fillRect(bx, 211, fillW, 8, COL_CYAN);
    if (fillW < bw) tft.fillRect(bx + fillW, 211, bw - fillW, 8, COL_BAR_BG);
  }
}

// ======================== Prioridade Estrita & Ciclo de Telas ========================
bool isDiscordActive(unsigned long now) { return discord.active && (now - discord.lastUpdateMs <= ACTIVITY_TIMEOUT_MS); }
bool isGameActive(unsigned long now)    { return game.active && (now - game.lastUpdateMs <= ACTIVITY_TIMEOUT_MS); }

bool isMusicPriorityActive(unsigned long now) {
  if (!track.active) return false;
  if (track.playing) {
    if (now - lastHttpActivityMs > PLAYING_DISCONNECT_MS) {
      track.playing = false; pausedSinceMs = now; return false;
    }
    return true;
  }
  unsigned long lim = (isDiscordActive(now) || isGameActive(now)) ? PAUSED_YIELD_ACTIVITY_MS : PAUSED_IDLE_MS;
  return !(pausedSinceMs > 0 && (now - pausedSinceMs > lim));
}

ActiveScreen computeAutoScreen(unsigned long now) {
  // Prioridade: 1. Musica -> 2. Discord -> 3. Jogo -> 4. Relogio + Gato
  if (isMusicPriorityActive(now)) return SCR_MUSIC;
  if (isDiscordActive(now))       return SCR_DISCORD;
  if (isGameActive(now))          return SCR_GAME;
  return SCR_CLOCK;
}

ActiveScreen computeDesiredScreen(unsigned long now) {
  if (calActive) return SCR_CALIBRATE;
  if (wifiUiActive) return wifiKbOpen ? SCR_WIFI_KB : SCR_WIFI_LIST;
  if (menuOpen)  return SCR_MENU;
  if (volHud.active) {
    if (now - volHud.startedMs >= volHud.durationMs) volHud.active = false;
    else return SCR_VOLUME;
  }
  if (notify.active) {
    if (now - notify.startedMs >= notify.durationMs) notify.active = false;
    else return SCR_NOTIFY;
  }
  switch (viewOverride) {
    case VIEW_SYS:      return SCR_SYS;
    case VIEW_GEAR:     return SCR_GEAR;
    case VIEW_DECK:     return SCR_DECK;
    case VIEW_AUDIO:    return SCR_AUDIO;
    case VIEW_RADAR:    return SCR_RADAR;
    case VIEW_CLOCK:    return SCR_CLOCK;
    case VIEW_POMODORO: return SCR_POMODORO;
    case VIEW_GALLERY:  return SCR_GALLERY;
    case VIEW_MUSIC:    if (isMusicPriorityActive(now)) return SCR_MUSIC;    viewOverride = VIEW_AUTO; break;
    case VIEW_DISCORD:  if (isDiscordActive(now))       return SCR_DISCORD;  viewOverride = VIEW_AUTO; break;
    case VIEW_GAME:     if (isGameActive(now))          return SCR_GAME;     viewOverride = VIEW_AUTO; break;
    case VIEW_AUTO: default: break;
  }
  return computeAutoScreen(now);
}

void cycleView(unsigned long now, int dir) {
  ViewOverride ring[11];
  int count = 0;
  if (isMusicPriorityActive(now)) ring[count++] = VIEW_MUSIC;
  if (isDiscordActive(now))       ring[count++] = VIEW_DISCORD;
  if (isGameActive(now))          ring[count++] = VIEW_GAME;
  ring[count++] = VIEW_SYS;
  ring[count++] = VIEW_GEAR;
  ring[count++] = VIEW_DECK;
  ring[count++] = VIEW_AUDIO;
  ring[count++] = VIEW_RADAR;
  ring[count++] = VIEW_POMODORO;
  if (sdReady && sdWallpaperCount > 0) ring[count++] = VIEW_GALLERY;
  ring[count++] = VIEW_CLOCK;

  ViewOverride cur = VIEW_CLOCK;
  if (currentScreen == SCR_MUSIC)         cur = VIEW_MUSIC;
  else if (currentScreen == SCR_DISCORD)  cur = VIEW_DISCORD;
  else if (currentScreen == SCR_GAME)     cur = VIEW_GAME;
  else if (currentScreen == SCR_SYS)      cur = VIEW_SYS;
  else if (currentScreen == SCR_GEAR)     cur = VIEW_GEAR;
  else if (currentScreen == SCR_DECK)     cur = VIEW_DECK;
  else if (currentScreen == SCR_AUDIO)    cur = VIEW_AUDIO;
  else if (currentScreen == SCR_RADAR)    cur = VIEW_RADAR;
  else if (currentScreen == SCR_POMODORO) cur = VIEW_POMODORO;
  else if (currentScreen == SCR_GALLERY)  cur = VIEW_GALLERY;

  int idx = 0;
  for (int i = 0; i < count; i++) if (ring[i] == cur) { idx = i; break; }
  int nextIdx = (idx + dir + count) % count;
  ViewOverride chosen = ring[nextIdx];

  ActiveScreen autoTarget = computeAutoScreen(now);
  bool matchesAuto =
    (chosen == VIEW_MUSIC   && autoTarget == SCR_MUSIC)   ||
    (chosen == VIEW_DISCORD && autoTarget == SCR_DISCORD) ||
    (chosen == VIEW_GAME    && autoTarget == SCR_GAME)    ||
    (chosen == VIEW_CLOCK   && autoTarget == SCR_CLOCK);
  viewOverride = matchesAuto ? VIEW_AUTO : chosen;
}

const char* screenNameStr(ActiveScreen s) {
  switch (s) {
    case SCR_MUSIC: return "music"; case SCR_DISCORD: return "discord";
    case SCR_GAME: return "game";   case SCR_SYS: return "sys";
    case SCR_GEAR: return "gear";   case SCR_DECK: return "deck";
    case SCR_AUDIO: return "audio"; case SCR_RADAR: return "radar";
    case SCR_POMODORO: return "pomodoro"; case SCR_GALLERY: return "gallery"; case SCR_MENU: return "menu";
    case SCR_NOTIFY: return "notify"; case SCR_VOLUME: return "volume";
    case SCR_WIFI_LIST: return "wifi_list"; case SCR_WIFI_KB: return "wifi_kb";
    default: return "clock";
  }
}

// ======================== Motor de Gestos & Toques XPT2046 ========================
bool touchDown = false;
int16_t tStartX = 0, tStartY = 0, tLastX = 0, tLastY = 0;
int16_t tLastRawX = 0, tLastRawY = 0;
unsigned long lastTouchPollMs = 0;
unsigned long lastCatRubMs = 0;

bool readTouchMapped(int16_t& sx, int16_t& sy, int16_t& rx, int16_t& ry) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  if (p.z < 180) return false; // ignora ruido fraco
  rx = p.x; ry = p.y;
  sx = constrain((int16_t)map(p.x, touchCal.minX, touchCal.maxX, 0, SCREEN_W - 1), 0, SCREEN_W - 1);
  sy = constrain((int16_t)map(p.y, touchCal.minY, touchCal.maxY, 0, SCREEN_H - 1), 0, SCREEN_H - 1);
  return true;
}

bool hitRect(int16_t tx, int16_t ty, int16_t x, int16_t y, int16_t w, int16_t h) {
  return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

void handleTapAt(int16_t tx, int16_t ty) {
  unsigned long now = millis();

  if (currentScreen == SCR_CALIBRATE) {
    if (calStage == 0) {
      calRawX1 = tLastRawX; calRawY1 = tLastRawY;
      calStage = 1;
      renderCalibrationScreen();
    } else {
      // Extrapola dos alvos (24px das bordas) para 0..SCREEN_W-1
      float dx = (float)(tLastRawX - calRawX1) / (float)(SCREEN_W - 48);
      float dy = (float)(tLastRawY - calRawY1) / (float)(SCREEN_H - 48);
      if (fabsf(dx) > 3.0f && fabsf(dy) > 3.0f) {
        touchCal.minX = (int16_t)(calRawX1 - dx * 24.0f);
        touchCal.maxX = (int16_t)(tLastRawX + dx * 24.0f);
        touchCal.minY = (int16_t)(calRawY1 - dy * 24.0f);
        touchCal.maxY = (int16_t)(tLastRawY + dy * 24.0f);
        saveTouchCalibration();
        saveSdConfig();
      }
      calActive = false; menuOpen = false; viewOverride = VIEW_AUTO;
    }
    return;
  }

  if (currentScreen == SCR_VOLUME) {
    volHud.active = false; // Toque dispensa Volume HUD imediatamente!
    return;
  }

  if (currentScreen == SCR_NOTIFY) {
    notify.active = false; // Toque dispensa notificacao imediatamente!
    return;
  }

  if (currentScreen == SCR_GALLERY) {
    if (!sdReady || sdWallpaperCount == 0) {
      if (hitRect(tx, ty, 84, 190, 152, 42)) viewOverride = VIEW_AUTO;
      return;
    }
    if (tx < SCREEN_W / 2) {
      sdWallpaperIdx = (sdWallpaperIdx + sdWallpaperCount - 1) % sdWallpaperCount;
    } else {
      sdWallpaperIdx = (sdWallpaperIdx + 1) % sdWallpaperCount;
    }
    needGalleryDraw = true;
    return;
  }

  if (currentScreen == SCR_WIFI_LIST) {
    if (hitRect(tx, ty, 10, 200, 70, 34)) {
      wifiUiStatusMsg = "Escaneando...";
      renderWifiListScreen();
      dhWifiScanNearby();
      wifiListPage = 0;
      wifiUiStatusMsg = "";
      needWifiUiRedraw = true;
      return;
    }
    if (hitRect(tx, ty, 86, 200, 70, 34)) {
      wifiListPage = (wifiListPage == 0 && dhScanCount > 5) ? 1 : 0;
      needWifiUiRedraw = true;
      return;
    }
    if (hitRect(tx, ty, 162, 200, 74, 34)) {
      dhWifiStartPortal("DeskHub-Touch-Setup");
      wifiUiStatusMsg = "Celular -> 192.168.4.1";
      needWifiUiRedraw = true;
      return;
    }
    if (hitRect(tx, ty, 242, 200, 68, 34)) {
      if (WiFi.status() == WL_CONNECTED) {
        wifiUiActive = false; wifiKbOpen = false;
      } else {
        wifiUiStatusMsg = "Escolha uma rede primeiro";
        needWifiUiRedraw = true;
      }
      return;
    }
    // Toque em uma das 5 redes listadas -> abre Teclado QWERTY Touch!
    uint8_t startIdx = wifiListPage * 5;
    for (int row = 0; row < 5; row++) {
      int idx = startIdx + row;
      if (idx >= dhScanCount) break;
      int16_t ry = 38 + row * 31;
      if (hitRect(tx, ty, 10, ry, 300, 28)) {
        wifiKbSsid = String(dhScanList[idx].ssid);
        wifiKbPass = "";
        wifiKbMode = 0;
        wifiKbShowPass = true;
        wifiUiStatusMsg = "";
        wifiKbOpen = true;
        needWifiUiRedraw = true;
        return;
      }
    }
    return;
  }

  if (currentScreen == SCR_WIFI_KB) {
    // Botao VER / OCULT
    if (hitRect(tx, ty, 248, 24, 66, 32)) {
      wifiKbShowPass = !wifiKbShowPass;
      drawWifiKbInputBox();
      return;
    }
    // Linha 0: 10 teclas
    if (ty >= 60 && ty <= 102) {
      int i = constrain((tx - 6) / 31, 0, 9);
      if (wifiKbPass.length() < 64) { wifiKbPass += KB_ROW0[wifiKbMode][i]; drawWifiKbInputBox(); }
      return;
    }
    // Linha 1: 9 ou 10 teclas
    if (ty >= 103 && ty <= 145) {
      const char* r1 = KB_ROW1[wifiKbMode];
      int n1 = strlen(r1);
      int i = (n1 == 9) ? constrain((tx - 12) / 33, 0, 8) : constrain((tx - 6) / 31, 0, 9);
      if (wifiKbPass.length() < 64) { wifiKbPass += r1[i]; drawWifiKbInputBox(); }
      return;
    }
    // Linha 2: SHIFT + 7 teclas + DEL
    if (ty >= 146 && ty <= 188) {
      if (tx < 50) {
        wifiKbMode = (wifiKbMode == 1) ? 0 : 1;
        drawWifiKeyboardKeys();
        return;
      }
      if (tx >= 270) {
        if (wifiKbPass.length() > 0) { wifiKbPass.remove(wifiKbPass.length() - 1); drawWifiKbInputBox(); }
        return;
      }
      int i = constrain((tx - 52) / 31, 0, 6);
      if (wifiKbPass.length() < 64) { wifiKbPass += KB_ROW2[wifiKbMode][i]; drawWifiKbInputBox(); }
      return;
    }
    // Linha 3: 123/abc | ESPACO | VOLTAR | CONECTAR
    if (ty >= 190) {
      if (tx < 64) {
        wifiKbMode = (wifiKbMode == 2) ? 0 : 2;
        drawWifiKeyboardKeys();
        return;
      }
      if (tx < 156) {
        if (wifiKbPass.length() < 64) { wifiKbPass += ' '; drawWifiKbInputBox(); }
        return;
      }
      if (tx < 224) {
        wifiKbOpen = false;
        needWifiUiRedraw = true;
        return;
      }
      // CONECTAR!
      dhWifiSaveNetwork(wifiKbSsid, wifiKbPass);
      dhWifiPendingSsid = wifiKbSsid;
      dhWifiPendingPass = wifiKbPass;
      dhWifiPendingConnect = true;
      dhWifiActionAtMs = millis();
      return;
    }
    return;
  }

  if (currentScreen == SCR_MENU) {
    if      (hitRect(tx, ty, 10,  34,  96, 48)) { viewOverride = VIEW_AUTO;     menuOpen = false; }
    else if (hitRect(tx, ty, 112, 34,  96, 48)) { viewOverride = VIEW_GEAR;     menuOpen = false; }
    else if (hitRect(tx, ty, 214, 34,  96, 48)) { viewOverride = VIEW_DECK;     menuOpen = false; }
    else if (hitRect(tx, ty, 10,  88,  96, 48)) { viewOverride = VIEW_AUDIO;    menuOpen = false; }
    else if (hitRect(tx, ty, 112, 88,  96, 48)) { viewOverride = VIEW_SYS;      menuOpen = false; }
    else if (hitRect(tx, ty, 214, 88,  96, 48)) { viewOverride = VIEW_RADAR;    menuOpen = false; }
    else if (hitRect(tx, ty, 10,  142, 96, 48)) { viewOverride = VIEW_CLOCK;    menuOpen = false; }
    else if (hitRect(tx, ty, 112, 142, 96, 48)) { viewOverride = VIEW_POMODORO; menuOpen = false; }
    else if (hitRect(tx, ty, 214, 142, 96, 48)) { viewOverride = VIEW_GALLERY;  menuOpen = false; }
    else if (hitRect(tx, ty, 10,  198, 96, 34)) {
      menuOpen = false;
      wifiUiActive = true; wifiKbOpen = false; wifiListPage = 0; wifiUiStatusMsg = "";
      dhWifiScanNearby();
      needWifiUiRedraw = true;
    }
    else if (hitRect(tx, ty, 112, 198, 96, 34)) { calActive = true; calStage = 0; menuOpen = false; }
    else if (hitRect(tx, ty, 214, 198, 96, 34)) { menuOpen = false; }
    return;
  }

  if (currentScreen == SCR_GEAR) {
    if (hitRect(tx, ty, 10, 188, 224, 36)) {
      gear.micMuted = !gear.micMuted;
      enqueuePcCommand("mic_mute");
      needGearRedraw = true;
      return;
    }
    if (hitRect(tx, ty, 240, 188, 70, 36)) { viewOverride = VIEW_DECK; return; }
    if (hitRect(tx, ty, 164, 110, 146, 70)) { viewOverride = VIEW_AUDIO; return; }
    return;
  }

  if (currentScreen == SCR_DECK) {
    for (int i = 0; i < 6; i++) {
      int16_t bx = 10 + (i % 3) * 102;
      int16_t by = 38 + (i / 3) * 90;
      if (hitRect(tx, ty, bx, by, 96, 82)) {
        drawSingleDeckTile(i, true);
        if (deckSlots[i].action == "mic_mute") gear.micMuted = !gear.micMuted;
        if (deckSlots[i].action == "vol_mute") gear.volMuted = !gear.volMuted;
        enqueuePcCommand(("deck_slot:" + String(i)).c_str());
        delay(90);
        drawSingleDeckTile(i, false);
        return;
      }
    }
    return;
  }

  if (currentScreen == SCR_AUDIO) {
    if (hitRect(tx, ty, 16, 74, 288, 46)) {
      int pct = constrain((tx - 20) * 100 / 280, 0, 100);
      gear.vol = pct; gear.volMuted = false;
      enqueuePcCommand(("vol_set:" + String(pct)).c_str());
      drawAudioSliderOnly();
      return;
    }
    if (hitRect(tx, ty, 14,  124, 68, 42)) { gear.vol = max(0, gear.vol - 10); gear.volMuted = false; enqueuePcCommand("vol_down"); drawAudioSliderOnly(); return; }
    if (hitRect(tx, ty, 88,  124, 72, 42)) { gear.volMuted = !gear.volMuted; enqueuePcCommand("vol_mute"); needAudioRedraw = true; return; }
    if (hitRect(tx, ty, 166, 124, 68, 42)) { gear.vol = min(100, gear.vol + 10); gear.volMuted = false; enqueuePcCommand("vol_up"); drawAudioSliderOnly(); return; }
    if (hitRect(tx, ty, 240, 124, 66, 42)) { gear.micMuted = !gear.micMuted; enqueuePcCommand("mic_mute"); needAudioRedraw = true; return; }
    if (hitRect(tx, ty, 14,  176, 92, 42)) { enqueuePcCommand("media_prev"); return; }
    if (hitRect(tx, ty, 112, 176, 96, 42)) { enqueuePcCommand("media_playpause"); return; }
    if (hitRect(tx, ty, 214, 176, 92, 42)) { enqueuePcCommand("media_next"); return; }
    return;
  }

  if (currentScreen == SCR_RADAR) {
    if (hitRect(tx, ty, 10, 188, 146, 36)) {
      touchCal.invertColors = touchCal.invertColors ? 0 : 1;
      tft.invertDisplay(touchCal.invertColors != 0);
      saveTouchCalibration();
      needRadarRedraw = true;
      return;
    }
    if (hitRect(tx, ty, 164, 188, 146, 36)) {
      wifiUiActive = true; wifiKbOpen = false; wifiListPage = 0; wifiUiStatusMsg = "";
      dhWifiScanNearby();
      needWifiUiRedraw = true;
      return;
    }
    return;
  }

  if (currentScreen == SCR_MUSIC) {
    DisplayMode m = (track.mode == MODE_SYS) ? MODE_FULL : track.mode;
    if (m == MODE_FULL) {
      if (hitRect(tx, ty, 176, 180, 42, 42))      { enqueuePcCommand("media_prev"); return; }
      if (hitRect(tx, ty, 222, 180, 42, 42))      { enqueuePcCommand("media_playpause"); return; }
      if (hitRect(tx, ty, 268, 180, 44, 42))      { enqueuePcCommand("media_next"); return; }
      if (hitRect(tx, ty, 8,   16,  160, 160))    { track.mode = MODE_SPIN; needModeReset = true; return; }
    } else if (m == MODE_SPIN) {
      if (hitRect(tx, ty, 4,   188, 52, 48))      { enqueuePcCommand("media_prev"); return; }
      if (hitRect(tx, ty, 264, 188, 52, 48))      { enqueuePcCommand("media_next"); return; }
      track.mode = MODE_VINYL; needModeReset = true; return;
    } else if (m == MODE_VINYL || m == MODE_LYRICS) {
      if (hitRect(tx, ty, 84,  196, 46, 38))      { enqueuePcCommand("media_prev"); return; }
      if (hitRect(tx, ty, 136, 196, 48, 38))      { enqueuePcCommand("media_playpause"); return; }
      if (hitRect(tx, ty, 188, 196, 48, 38))      { enqueuePcCommand("media_next"); return; }
      track.mode = (m == MODE_VINYL) ? MODE_ART : MODE_FULL; needModeReset = true; return;
    } else {
      track.mode = (m == MODE_ART) ? MODE_EQ : ((m == MODE_EQ) ? MODE_LYRICS : MODE_FULL);
      needModeReset = true; return;
    }
    return;
  }

  if (currentScreen == SCR_DISCORD) {
    if (hitRect(tx, ty, 20, 190, 134, 44)) {
      discord.mutedUi = !discord.mutedUi;
      enqueuePcCommand("discord_mute");
      drawDiscordTouchControls();
      return;
    }
    if (hitRect(tx, ty, 164, 190, 134, 44)) {
      discord.deafenedUi = !discord.deafenedUi;
      enqueuePcCommand("discord_deafen");
      drawDiscordTouchControls();
      return;
    }
    return;
  }

  if (currentScreen == SCR_SYS) {
    if (hitRect(tx, ty, 10,  194, 60, 38)) { viewOverride = VIEW_AUTO; return; }
    if (hitRect(tx, ty, 72,  194, 60, 38) && isMusicPriorityActive(now)) { viewOverride = VIEW_MUSIC; return; }
    if (hitRect(tx, ty, 134, 194, 60, 38) && isDiscordActive(now))       { viewOverride = VIEW_DISCORD; return; }
    if (hitRect(tx, ty, 196, 194, 60, 38) && isGameActive(now))          { viewOverride = VIEW_GAME; return; }
    if (hitRect(tx, ty, 258, 194, 52, 38)) { viewOverride = VIEW_POMODORO; return; }
    return;
  }

  if (currentScreen == SCR_POMODORO) {
    if (hitRect(tx, ty, 194, 54, 114, 46)) {
      pomo.running = !pomo.running;
      pomo.lastTickMs = now;
      needPomoRedraw = true;
    } else if (hitRect(tx, ty, 194, 106, 114, 42)) {
      pomo.running = false;
      pomo.remSec = pomo.totalSec;
      needPomoRedraw = true;
    } else if (hitRect(tx, ty, 194, 154, 114, 42)) {
      pomo.running = false;
      pomo.isBreak = !pomo.isBreak;
      pomo.totalSec = pomo.isBreak ? (5 * 60) : (25 * 60);
      pomo.remSec = pomo.totalSec;
      needPomoRedraw = true;
    } else if (hitRect(tx, ty, 194, 200, 114, 34)) {
      viewOverride = VIEW_AUTO;
    }
    return;
  }

  if (currentScreen == SCR_CLOCK) {
    // Mini botoes Pet Care a direita
    if (hitRect(tx, ty, 260, 116, 56, 26)) { startCatAction(CAT_PET);   updateCatAnimation(); return; }
    if (hitRect(tx, ty, 260, 144, 56, 26)) { startCatAction(CAT_EAT);   updateCatAnimation(); return; }
    if (hitRect(tx, ty, 260, 172, 56, 26)) { startCatAction(CAT_PLAY);  updateCatAnimation(); return; }
    if (hitRect(tx, ty, 260, 200, 56, 26)) { startCatAction(CAT_SLEEP); updateCatAnimation(); return; }

    // Interacao direta por toque no Gato, Chao ou Ceu!
    if (ty >= CAT_ZONE_Y && tx < CAT_PLAY_MAX_X) {
      if (hitRect(tx, ty, cat.x - 6, CAT_BASE_Y - 12, CAT_W + 12, CAT_H + 16)) {
        startCatAction(CAT_PET);
      } else if (ty < 168) {
        startCatAction(CAT_BUTTERFLY, tx, ty);
      } else {
        startCatAction(CAT_PLAY, tx, ty);
      }
      updateCatAnimation();
    }
    return;
  }
}

void pollTouchGestures() {
  unsigned long now = millis();
  if (now - lastTouchPollMs < 35) return;
  lastTouchPollMs = now;

  int16_t sx = 0, sy = 0, rx = 0, ry = 0;
  bool pressed = readTouchMapped(sx, sy, rx, ry);

  if (pressed) {
    if (!touchDown) {
      touchDown = true;
      tStartX = tLastX = sx;
      tStartY = tLastY = sy;
      tLastRawX = rx; tLastRawY = ry;
    } else {
      tLastX = sx; tLastY = sy;
      tLastRawX = rx; tLastRawY = ry;
      // Slider de volume arrastavel em tempo real na tela Audio Mixer!
      if (currentScreen == SCR_AUDIO && hitRect(sx, sy, 16, 74, 288, 46)) {
        int pct = constrain((sx - 20) * 100 / 280, 0, 100);
        if (abs(pct - gear.vol) >= 3) {
          gear.vol = pct; gear.volMuted = false;
          drawAudioSliderOnly();
          if (now - lastAudioDragCmdMs >= 260) {
            lastAudioDragCmdMs = now;
            enqueuePcCommand(("vol_set:" + String(pct)).c_str());
          }
        }
      }
      // Carinho continuo ao esfregar o dedo no gato!
      if (currentScreen == SCR_CLOCK && (now - lastCatRubMs > 500) &&
          hitRect(sx, sy, cat.x - 6, CAT_BASE_Y - 10, CAT_W + 12, CAT_H + 12)) {
        lastCatRubMs = now;
        if (cat.action != CAT_PET) startCatAction(CAT_PET);
        else cat.actionEndMs = now + 2600;
      }
    }
    return;
  }

  if (touchDown) {
    touchDown = false;
    int16_t dx = tLastX - tStartX;
    int16_t dy = tLastY - tStartY;

    if (currentScreen == SCR_CALIBRATE || currentScreen == SCR_WIFI_LIST || currentScreen == SCR_WIFI_KB) {
      handleTapAt(tLastX, tLastY);
      return;
    }

    // Gesto Swipe Down do topo -> Menu Rapido!
    if (!menuOpen && tStartY < 64 && dy > 48 && abs(dy) > abs(dx)) {
      menuOpen = true;
      return;
    }
    // Gesto Swipe Up no Menu -> Fechar!
    if (menuOpen && dy < -45) {
      menuOpen = false;
      return;
    }
    // Evita disparar swipe de troca de tela ao arrastar o slider de volume!
    if (currentScreen == SCR_AUDIO && hitRect(tStartX, tStartY, 16, 74, 288, 46)) {
      int pct = constrain((tLastX - 20) * 100 / 280, 0, 100);
      gear.vol = pct; gear.volMuted = false;
      enqueuePcCommand(("vol_set:" + String(pct)).c_str());
      drawAudioSliderOnly();
      return;
    }
    // Gesto Swipe Esquerda / Direita -> Trocar Tela!
    if (!menuOpen && abs(dx) > 48 && abs(dx) > abs(dy)) {
      cycleView(now, (dx < 0) ? +1 : -1);
      lastViewChangeMs = now;
      return;
    }
    // Toque simples (Tap)
    if (abs(dx) < 26 && abs(dy) < 26) {
      handleTapAt(tStartX, tStartY);
    }
  }
}

// ======================== NTP, Clima & Servidor HTTP ========================
void syncNtpClock() { configTime(weather.utcOffsetSec, 0, "a.ntp.br", "pool.ntp.org", "time.nist.gov"); }

bool fetchLocationByIp() {
  WiFiClient client; HTTPClient http; http.setTimeout(4000);
  if (!http.begin(client, "http://ip-api.com/json/?fields=status,lat,lon,offset")) return false;
  int code = http.GET(); bool ok = false;
  if (code == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString()) && strcmp(doc["status"] | "", "success") == 0) {
      weather.lat = doc["lat"] | weather.lat;
      weather.lon = doc["lon"] | weather.lon;
      weather.utcOffsetSec = doc["offset"] | weather.utcOffsetSec;
      weather.hasLocation = true; ok = true; syncNtpClock();
    }
  }
  http.end(); return ok;
}

bool fetchWeatherNow() {
  if (!weather.hasLocation) fetchLocationByIp();
  WiFiClient client; HTTPClient http; http.setTimeout(5000);
  char url[160];
  snprintf(url, sizeof(url),
    "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day",
    weather.lat, weather.lon);
  if (!http.begin(client, url)) return false;
  int code = http.GET(); bool ok = false;
  if (code == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      JsonObject cur = doc["current"];
      if (!cur.isNull()) {
        weather.tempC = cur["temperature_2m"] | weather.tempC;
        weather.weatherCode = cur["weather_code"] | 0;
        weather.isDay = (cur["is_day"] | 1) != 0;
        weather.hasWeather = true; weatherDirty = true; ok = true;
      }
    }
  }
  http.end(); weather.lastFetchMs = millis(); return ok;
}

void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}
void handleOptions() { sendCorsHeaders(); server.send(204); }

void handlePing() {
  sendCorsHeaders();
  String json = String("{\"ok\":true,\"device\":\"deskhub-v3-touch\",\"version\":\"3.5.1\",\"driver\":\"") +
    (USE_ST7789V_DRIVER ? "ST7789V" : "ILI9341") +
    "\",\"res\":\"320x240\",\"ip\":\"" +
    WiFi.localIP().toString() + "\",\"ssid\":\"" + WiFi.SSID() +
    "\",\"rssi\":" + String(WiFi.RSSI()) +
    ",\"uptime\":" + String(millis() / 1000) +
    ",\"reconnects\":" + String(dhWifiReconnectCount) +
    ",\"invert\":" + (touchCal.invertColors ? "true" : "false") +
    ",\"btOn\":" + (gear.btOn ? "true" : "false") +
    ",\"btBat\":" + String(gear.btBat) +
    ",\"micMuted\":" + (gear.micMuted ? "true" : "false") +
    ",\"screen\":\"" + screenNameStr(currentScreen) +
    "\",\"sd\":" + (sdReady ? "true" : "false") +
    ",\"sdWallpapers\":" + String(sdWallpaperCount) +
    ",\"sdCacheHits\":" + String(sdCacheHits) + "}";
  server.send(200, "application/json", json);
}

void handleVolume() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
  volHud.level = constrain(doc["level"] | 50, 0, 100);
  volHud.muted = doc["muted"] | false;
  volHud.startedMs = millis();
  volHud.active = true;
  needVolDraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handlePomodoroCmd() {
  sendCorsHeaders();
  String act = server.hasArg("action") ? server.arg("action") : String("toggle");
  act.toLowerCase();
  unsigned long now = millis();
  if (act == "toggle" || act == "start") {
    pomo.running = (act == "start") ? true : !pomo.running;
    pomo.lastTickMs = now;
    viewOverride = VIEW_POMODORO;
  } else if (act == "pause") {
    pomo.running = false;
  } else if (act == "reset") {
    pomo.running = false;
    pomo.remSec = pomo.totalSec;
    viewOverride = VIEW_POMODORO;
  } else if (act == "mode") {
    pomo.running = false;
    pomo.isBreak = !pomo.isBreak;
    pomo.totalSec = pomo.isBreak ? (5 * 60) : (25 * 60);
    pomo.remSec = pomo.totalSec;
    viewOverride = VIEW_POMODORO;
  }
  needPomoRedraw = true;
  server.send(200, "application/json", String("{\"ok\":true,\"running\":") + (pomo.running ? "true" : "false") +
    ",\"remSec\":" + String(pomo.remSec) + ",\"isBreak\":" + (pomo.isBreak ? "true" : "false") + "}");
}

void handleCommandsPoll() {
  sendCorsHeaders();
  server.send(200, "application/json", "{\"ok\":true,\"commands\":" + drainCommandsJsonArray() + "}");
}

void handleViewCommand() {
  sendCorsHeaders();
  String m = server.hasArg("mode") ? server.arg("mode") : String("");
  m.toLowerCase();
  unsigned long now = millis();

  bool isToggle = (m == "next" || m == "prev" || m == "toggle_sys");
  if (isToggle && (now - lastViewChangeMs < 300)) {
    server.send(200, "application/json", "{\"ok\":true,\"debounced\":true}");
    return;
  }

  menuOpen = false;
  if (m == "auto")           viewOverride = VIEW_AUTO;
  else if (m == "sys")       viewOverride = VIEW_SYS;
  else if (m == "gear")      viewOverride = VIEW_GEAR;
  else if (m == "deck")      viewOverride = VIEW_DECK;
  else if (m == "audio")     viewOverride = VIEW_AUDIO;
  else if (m == "radar")     viewOverride = VIEW_RADAR;
  else if (m == "clock")     viewOverride = VIEW_CLOCK;
  else if (m == "pomodoro")  viewOverride = VIEW_POMODORO;
  else if (m == "gallery")   viewOverride = VIEW_GALLERY;
  else if (m == "discord")   viewOverride = isDiscordActive(now) ? VIEW_DISCORD : VIEW_AUTO;
  else if (m == "game")      viewOverride = isGameActive(now) ? VIEW_GAME : VIEW_AUTO;
  else if (m == "toggle_sys") viewOverride = (currentScreen == SCR_SYS || viewOverride == VIEW_SYS) ? VIEW_AUTO : VIEW_SYS;
  else if (m == "next")      cycleView(now, +1);
  else if (m == "prev")      cycleView(now, -1);
  else if (m == "menu")      menuOpen = !menuOpen;
  else if (m == "wifi")      { wifiUiActive = true; wifiKbOpen = false; wifiListPage = 0; dhWifiScanNearby(); needWifiUiRedraw = true; }
  else if (m == "invert")    { touchCal.invertColors = touchCal.invertColors ? 0 : 1; tft.invertDisplay(touchCal.invertColors != 0); saveTouchCalibration(); }
  else if (m == "calibrate") { calActive = true; calStage = 0; }

  lastViewChangeMs = now;
  server.send(200, "application/json", String("{\"ok\":true,\"screen\":\"") + screenNameStr(computeDesiredScreen(now)) + "\"}");
}

void handleDeckConfig() {
  sendCorsHeaders();
  if (server.method() == HTTP_GET) {
    JsonDocument doc;
    doc["ok"] = true;
    JsonArray arr = doc["btns"].to<JsonArray>();
    for (int i = 0; i < 6; i++) {
      JsonObject o = arr.add<JsonObject>();
      o["l"] = deckSlots[i].label;
      o["i"] = deckSlots[i].icon;
      o["c"] = deckSlots[i].color;
      o["a"] = deckSlots[i].action;
    }
    String out; serializeJson(doc, out);
    server.send(200, "application/json", out);
    return;
  }
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) || !doc["btns"].is<JsonArray>()) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }
  JsonArray arr = doc["btns"].as<JsonArray>();
  int idx = 0;
  for (JsonObject o : arr) {
    if (idx >= 6) break;
    deckSlots[idx].label  = String(o["l"] | deckSlots[idx].label.c_str());
    deckSlots[idx].icon   = String(o["i"] | deckSlots[idx].icon.c_str());
    deckSlots[idx].color  = String(o["c"] | deckSlots[idx].color.c_str());
    deckSlots[idx].action = String(o["a"] | deckSlots[idx].action.c_str());
    idx++;
  }
  saveDeckToSd();
  if (doc["show"] | false) { menuOpen = false; viewOverride = VIEW_DECK; }
  needDeckRedraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleGear() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }

  bool newBtOn   = doc["btOn"] | false;
  int  newBtBat  = doc["btBat"] | -1;
  bool newMicMut = doc["micMuted"] | false;
  bool badgeChanged = (newBtOn != gear.btOn) || (newBtBat != gear.btBat) || (newMicMut != gear.micMuted);

  gear.btOn     = newBtOn;
  gear.btName   = String(doc["btName"] | "Fone BT");
  gear.btBat    = newBtBat;
  gear.micMuted = newMicMut;
  gear.micName  = String(doc["micName"] | "Microfone");
  gear.outName  = String(doc["outName"] | "Alto-falantes");
  gear.vol      = constrain(doc["vol"] | gear.vol, 0, 100);
  gear.volMuted = doc["volMuted"] | false;

  gear.mOn   = doc["mOn"] | false;
  gear.mName = String(doc["mName"] | "Retro R8");
  gear.mBat  = doc["mBat"] | -1;
  gear.mInfo = String(doc["mInfo"] | "2.4G");

  gear.kOn   = doc["kOn"] | false;
  gear.kName = String(doc["kName"] | "Retro KB");
  gear.kBat  = doc["kBat"] | -1;
  gear.kInfo = String(doc["kInfo"] | "2.4G");

  gear.cOn   = doc["cOn"] | false;
  gear.cName = String(doc["cName"] | "Ultimate 2");
  gear.cBat  = doc["cBat"] | -1;
  gear.cInfo = String(doc["cInfo"] | "XInput");

  if (!doc["usd"].isNull())    gear.usd     = String(doc["usd"] | "--");
  if (!doc["usdPct"].isNull()) gear.usdPct  = String(doc["usdPct"] | "0%");
  if (!doc["btc"].isNull())    gear.btc     = String(doc["btc"] | "--");
  if (!doc["btcPct"].isNull()) gear.btcPct  = String(doc["btcPct"] | "0%");
  if (!doc["netDown"].isNull()) gear.netDown = String(doc["netDown"] | "0M");
  if (!doc["netUp"].isNull())   gear.netUp   = String(doc["netUp"] | "0M");

  gear.valid = true;
  gear.lastUpdateMs = millis();

  // Toast automatico estilo AirPods quando o fone Bluetooth conecta/desconecta!
  if (gear.hasPrevBt && (gear.btOn != gear.prevBtOn)) {
    notify.app = "bt";
    notify.appName = gear.btOn ? "Fone Bluetooth" : "Bluetooth";
    notify.title = gear.btName;
    if (gear.btOn) {
      notify.body = (gear.btBat >= 0) ? ("Conectado ao PC  •  Bateria " + String(gear.btBat) + "%") : String("Conectado ao PC");
    } else {
      notify.body = "Fone desconectado";
    }
    notify.durationMs = 3200;
    notify.startedMs = millis();
    notify.active = true;
    needNotifyDraw = true;
  }
  gear.prevBtOn = gear.btOn;
  gear.hasPrevBt = true;

  if (badgeChanged) needBadgeRedraw = true;
  if (currentScreen == SCR_GEAR)  needGearRedraw  = true;
  if (currentScreen == SCR_DECK)  needDeckRedraw  = true;
  if (currentScreen == SCR_AUDIO) needAudioRedraw = true;
  if (currentScreen == SCR_RADAR) needRadarRedraw = true;

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleNotify() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
  notify.app = String(doc["app"] | "windows"); notify.app.toLowerCase();
  notify.appName = String(doc["appName"] | "Notificacao");
  notify.title = String(doc["title"] | "");
  notify.body = String(doc["body"] | "");
  notify.durationMs = constrain((unsigned long)(doc["durationMs"] | 5500), 2000UL, 12000UL);
  notify.startedMs = millis(); notify.active = true; needNotifyDraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleActivity() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
  unsigned long now = millis();

  if (doc["discord"].is<JsonObject>()) {
    JsonObject d = doc["discord"];
    if (!(d["active"] | false)) {
      discord.active = false;
    } else {
      String ch  = String(d["channel"] | "Canal de Voz");
      String srv = String(d["server"] | "Discord");
      bool mut   = d["muted"] | false;
      bool deaf  = d["deafened"] | false;
      bool cam   = d["cam"] | false;
      int cnt    = d["memberCount"] | 0;
      String mem = String(d["membersText"] | "");
      String avH = String(d["avatarHash"] | "");
      int avW    = d["avatarW"] | 200;
      int avHpx  = d["avatarH"] | 48;
      bool changed = (!discord.active) || ch != discord.channel || srv != discord.server ||
                     mut != discord.mutedUi || deaf != discord.deafenedUi || cam != discord.camActive ||
                     cnt != discord.memberCount || mem != discord.membersText;
      discord.active = true; discord.channel = ch; discord.server = srv;
      discord.mutedUi = mut; discord.deafenedUi = deaf; discord.camActive = cam;
      discord.memberCount = cnt; discord.membersText = mem;
      discord.avatarHash = avH; discord.avatarW = avW; discord.avatarH = avHpx;
      discord.elapsed = d["elapsed"] | 0; discord.lastUpdateMs = now; discord.lastTickMs = now;
      if (changed && currentScreen == SCR_DISCORD) needDiscordReset = true;
    }
  }
  if (doc["game"].is<JsonObject>()) {
    JsonObject g = doc["game"];
    bool prevAct = game.active; String prevTitle = game.title;
    if (!(g["active"] | false)) {
      game.active = false;
    } else {
      String t = String(g["title"] | "");
      String p = String(g["platform"] | "Steam");
      String h = String(g["coverHash"] | "");
      int sz = constrain(g["coverSize"] | MAX_COVER_DIM, 48, MAX_COVER_DIM);
      int totH = g["totalHours"] | 0;
      int achU = g["achUnlocked"] | 0;
      int achT = g["achTotal"] | 0;
      bool changed = (!game.active) || t != game.title || p != game.platform ||
                     totH != game.totalHours || achU != game.achUnlocked || achT != game.achTotal;
      game.active = true; game.title = t; game.platform = p;
      game.elapsed = g["elapsed"] | 0; game.coverHash = h; game.coverSize = sz;
      game.totalHours = totH; game.achUnlocked = achU; game.achTotal = achT;
      game.lastUpdateMs = now; game.lastTickMs = now;
      if (changed && currentScreen == SCR_GAME) needGameReset = true;
    }
    if ((prevAct != game.active || prevTitle != game.title) && currentScreen == SCR_DISCORD) needDiscordReset = true;
  }

  bool musicUsingCover = isMusicPriorityActive(now);
  bool needDiscordAvatars = (!musicUsingCover) && discord.active && discord.avatarHash.length() > 0 &&
    (!hasCoverData || storedCoverHash != discord.avatarHash);
  bool needCover = (!musicUsingCover) && (!discord.active) && game.active && game.coverHash.length() > 0 &&
    (!hasCoverData || storedCoverHash != game.coverHash || storedCoverW != game.coverSize);
  if (needCover && loadCoverFromSd(game.coverHash, game.coverSize)) {
    needCover = false;
    if (currentScreen == SCR_GAME) needCoverRedraw = true;
  }
  String resp = String("{\"ok\":true,\"needDiscordAvatars\":") + (needDiscordAvatars ? "true" : "false") +
    ",\"needCover\":" + (needCover ? "true" : "false") +
    ",\"commands\":" + drainCommandsJsonArray() + "}";
  server.send(200, "application/json", resp);
}

void handleSysStats() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
  sysStats.cpu = constrain(doc["cpu"] | 0, 0, 100);
  sysStats.ram = constrain(doc["ram"] | 0, 0, 100);
  sysStats.gpu = constrain(doc["gpu"] | 0, 0, 100);
  sysStats.gpuTemp = doc["gpuTemp"] | 0;
  sysStats.valid = true;
  sysStats.lastUpdateMs = millis();

  sysStats.cpuHist[sysStats.histHead] = sysStats.cpu;
  sysStats.gpuHist[sysStats.histHead] = sysStats.gpu;
  sysStats.histHead = (sysStats.histHead + 1) % HIST_LEN;
  if (sysStats.histCount < HIST_LEN) sysStats.histCount++;

  if (currentScreen == SCR_SYS) needSysRedraw = true;
  server.send(200, "application/json", "{\"ok\":true,\"commands\":" + drainCommandsJsonArray() + "}");
}

void handleCatCommand() {
  sendCorsHeaders();
  String act = server.hasArg("action") ? server.arg("action") : String("pet");
  act.toLowerCase();
  CatAction chosen = CAT_PET;
  if (act == "call" || act == "meow") chosen = CAT_MEOW;
  else if (act == "play" || act == "ball") chosen = CAT_PLAY;
  else if (act == "butterfly") chosen = CAT_BUTTERFLY;
  else if (act == "spin") chosen = CAT_SPIN;
  else if (act == "sleep") chosen = CAT_SLEEP;
  else if (act == "eat" || act == "fish") chosen = CAT_EAT;
  if (currentScreen == SCR_CLOCK) { startCatAction(chosen); updateCatAnimation(); }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleTrack() {
  sendCorsHeaders();
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"missing body\"}"); return; }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
  lastHttpActivityMs = millis();

  DisplayMode newMode = parseDisplayMode(doc["displayMode"] | "full");
  bool modeChanged = (newMode != track.mode);
  if (modeChanged) {
    if (newMode == MODE_SYS) viewOverride = VIEW_SYS;
    else if (track.mode == MODE_SYS && viewOverride == VIEW_SYS) viewOverride = VIEW_AUTO;
    track.mode = newMode;
  }

  if (!(doc["active"] | false)) {
    track.active = false; track.playing = false;
    server.send(200, "application/json", "{\"ok\":true,\"needCover\":false,\"commands\":" + drainCommandsJsonArray() + "}");
    return;
  }

  const char* ta = doc["titleAscii"] | ""; const char* tr = doc["title"] | "Sem titulo";
  const char* aa = doc["artistAscii"] | ""; const char* ar = doc["artist"] | "Music";
  String newTitle = (ta[0] != '\0') ? String(ta) : String(tr);
  String newArtist = (aa[0] != '\0') ? String(aa) : String(ar);
  String newLc = String(doc["lyricLine"] | "");
  String newLn = String(doc["lyricNext"] | "");
  String newHash = String(doc["coverHash"] | "");
  int newSize = constrain(doc["coverSize"] | MAX_COVER_DIM, 48, MAX_COVER_DIM);
  bool newPlay = doc["playing"] | false;
  bool newSpot = (strcmp(doc["source"] | "ytm", "spotify") == 0);

  bool tChg = newTitle != track.title, aChg = newArtist != track.artist;
  bool lChg = (newLc != track.lyricCurrent || newLn != track.lyricNext);
  bool sChg = newSpot != track.isSpotify;
  bool szChg = newSize != track.coverSize;

  if (!newPlay) { if (track.playing || pausedSinceMs == 0) pausedSinceMs = millis(); }
  else pausedSinceMs = 0;

  track.active = true; track.playing = newPlay; track.isSpotify = newSpot;
  track.title = newTitle; track.artist = newArtist;
  track.lyricCurrent = newLc; track.lyricNext = newLn;
  track.position = doc["position"] | 0; track.duration = doc["duration"] | 0;
  track.coverHash = newHash; track.coverSize = newSize;
  lastTickMs = millis();

  bool needCover = newHash.length() > 0 && (!hasCoverData || storedCoverHash != newHash || storedCoverW != newSize);
  if (needCover && loadCoverFromSd(newHash, newSize)) {
    needCover = false;
    if (currentScreen == SCR_MUSIC) {
      if (track.mode == MODE_SPIN) { needSpinFrame = true; needRingRedraw = true; }
      else if (track.mode == MODE_FULL || track.mode == MODE_ART) needCoverRedraw = true;
    }
  }

  if (currentScreen == SCR_MUSIC) {
    if (tChg || modeChanged) { titleScrollOffset = 0; titlePauseUntilMs = millis() + 1800; }
    if (aChg || modeChanged) { artistScrollOffset = 0; artistPauseUntilMs = millis() + 1800; }
    if (modeChanged || sChg) needModeReset = true;
    else {
      needHeaderRedraw = true;
      if (tChg) needTitleRedraw = true;
      if (aChg) needArtistRedraw = true;
      if (lChg) needLyricsRedraw = true;
      if (szChg) needCoverRedraw = true;
      needRingRedraw = true;
    }
  }

  String resp = String("{\"ok\":true,\"needCover\":") + (needCover ? "true" : "false") +
    ",\"commands\":" + drainCommandsJsonArray() + "}";
  server.send(200, "application/json", resp);
}

void handleCoverUpload() {
  HTTPUpload& upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    int reqW = constrain(server.hasArg("w") ? server.arg("w").toInt() : track.coverSize, 16, SCREEN_W);
    int reqH = constrain(server.hasArg("h") ? server.arg("h").toInt() : reqW, 16, SCREEN_H);
    while ((long)reqW * reqH > (long)MAX_COVER_DIM * MAX_COVER_DIM && reqH > 16) reqH--;
    uploadW = reqW; uploadH = reqH;
    uploadRow = uploadCol = 0; uploadHasHiByte = false; coverUploadActive = true;
    lastHttpActivityMs = millis();
  } else if (upload.status == UPLOAD_FILE_WRITE && coverUploadActive) {
    for (size_t i = 0; i < upload.currentSize && uploadRow < uploadH; i++) {
      if (!uploadHasHiByte) { uploadHiByte = upload.buf[i]; uploadHasHiByte = true; }
      else {
        coverBuf[uploadRow * uploadW + uploadCol] = ((uint16_t)uploadHiByte << 8) | upload.buf[i];
        uploadHasHiByte = false;
        if (++uploadCol >= uploadW) { uploadCol = 0; uploadRow++; }
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    coverUploadActive = false;
    if (uploadRow >= uploadH) {
      storedCoverW = uploadW; storedCoverH = uploadH; hasCoverData = true;
      storedCoverHash = server.hasArg("hash") ? server.arg("hash") : track.coverHash;
      if (!storedCoverHash.startsWith("dc_")) saveCoverToSd(storedCoverHash, storedCoverW, storedCoverH);
      if (currentScreen == SCR_MUSIC) {
        if (track.mode == MODE_SPIN) { needSpinFrame = true; needRingRedraw = true; }
        else if (track.mode == MODE_FULL || track.mode == MODE_ART) needCoverRedraw = true;
      } else if (currentScreen == SCR_GAME) needCoverRedraw = true;
      else if (currentScreen == SCR_DISCORD && storedCoverHash.startsWith("dc_")) needCoverRedraw = true;
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    coverUploadActive = false;
  }
}

void handleCoverComplete() { sendCorsHeaders(); server.send(200, "application/json", "{\"ok\":true}"); }

// ======================== Wi-Fi Comercial (EEPROM + Fallback + Touch + Captive Portal) ========================
const DhWifiFallback WIFI_FALLBACKS[] = {
  { WIFI_SSID_1, WIFI_PASSWORD_1 }, { WIFI_SSID_1, WIFI_PASSWORD_1B }, { WIFI_SSID_2, WIFI_PASSWORD_2 }
};

void bootUiProgressV3(const String& l1, const String& l2, int pct) {
  drawBootStatus(l1, l2, pct);
}

bool connectWiFi() {
  bootFrameDrawn = false;
  drawBootStatus("Buscando Wi-Fi...", "Iniciando DeskHub Pro Touch v3.5", 12);
  if (dhWifiConnectSavedOrFallback(WIFI_FALLBACKS, 3, bootUiProgressV3, MDNS_HOSTNAME)) {
    return true;
  }
  // Nenhuma rede conectada -> abre Portal AP + Tela Touch para escolher e digitar Wi-Fi direto na tela!
  dhWifiStartPortal("DeskHub-Touch-Setup");
  wifiUiActive = true;
  wifiKbOpen = false;
  wifiListPage = 0;
  wifiUiStatusMsg = "Toque na rede ou use 192.168.4.1";
  needWifiUiRedraw = true;
  return false;
}

void registerAllHttpRoutesV3() {
  server.on("/ping", HTTP_GET, handlePing);
  server.on("/ping", HTTP_OPTIONS, handleOptions);
  server.on("/commands", HTTP_GET, handleCommandsPoll);
  server.on("/commands", HTTP_OPTIONS, handleOptions);
  server.on("/view", HTTP_POST, handleViewCommand);
  server.on("/view", HTTP_GET, handleViewCommand);
  server.on("/view", HTTP_OPTIONS, handleOptions);
  server.on("/track", HTTP_POST, handleTrack);
  server.on("/track", HTTP_OPTIONS, handleOptions);
  server.on("/cover", HTTP_POST, handleCoverComplete, handleCoverUpload);
  server.on("/cover", HTTP_OPTIONS, handleOptions);
  server.on("/notify", HTTP_POST, handleNotify);
  server.on("/notify", HTTP_OPTIONS, handleOptions);
  server.on("/activity", HTTP_POST, handleActivity);
  server.on("/activity", HTTP_OPTIONS, handleOptions);
  server.on("/sysstats", HTTP_POST, handleSysStats);
  server.on("/sysstats", HTTP_OPTIONS, handleOptions);
  server.on("/gear", HTTP_POST, handleGear);
  server.on("/gear", HTTP_OPTIONS, handleOptions);
  server.on("/deck", HTTP_POST, handleDeckConfig);
  server.on("/deck", HTTP_GET, handleDeckConfig);
  server.on("/deck", HTTP_OPTIONS, handleOptions);
  server.on("/cat", HTTP_POST, handleCatCommand);
  server.on("/cat", HTTP_GET, handleCatCommand);
  server.on("/cat", HTTP_OPTIONS, handleOptions);
  server.on("/volume", HTTP_POST, handleVolume);
  server.on("/volume", HTTP_OPTIONS, handleOptions);
  server.on("/pomodoro", HTTP_POST, handlePomodoroCmd);
  server.on("/pomodoro", HTTP_GET, handlePomodoroCmd);
  server.on("/pomodoro", HTTP_OPTIONS, handleOptions);
  dhWifiRegisterRoutes(server);
}

// ======================== Setup & Loop ========================
void setup() {
  Serial.begin(115200);
  delay(100);
  randomSeed(micros() ^ ESP.getCycleCount());

  // Garante CS de todos os dispositivos SPI (TFT + Touch + SD) em HIGH antes de iniciar!
  pinMode(TFT_CS, OUTPUT);   digitalWrite(TFT_CS, HIGH);
  pinMode(TOUCH_CS, OUTPUT); digitalWrite(TOUCH_CS, HIGH);
  pinMode(SD_CS, OUTPUT);    digitalWrite(SD_CS, HIGH);

  initSpinMask();
  loadTouchCalibration();
  dhWifiInitEeprom();

#if USE_ST7789V_DRIVER
  tft.init(240, 320);
  tft.setSPISpeed(27000000);
  tft.invertDisplay(touchCal.invertColors != 0);
#else
  tft.begin(27000000);
  tft.invertDisplay(touchCal.invertColors != 0);
#endif
  tft.setRotation(DISPLAY_ROTATION);
  tft.setTextWrap(false);
  tft.fillScreen(COL_BG);

  ts.begin();
  ts.setRotation(DISPLAY_ROTATION);

  initSdCard();
  loadDeckFromSd();
  registerAllHttpRoutesV3();

  bool wifiOk = connectWiFi();
  server.begin();

  if (wifiOk) {
    drawBootStatus(sdReady ? "Online + SD OK!" : "Online!", WiFi.localIP().toString(), 85);
    syncNtpClock();
    fetchLocationByIp();
    fetchWeatherNow();
    drawBootStatus("Pronto!", WiFi.localIP().toString(), 100);
    delay(900);
    enterClockScreen();
  }
}

void loop() {
  server.handleClient();
  if (dhWifiPortalActive) dhDnsServer.processNextRequest();
  else MDNS.update();
  pollTouchGestures();

  // Troca de Wi-Fi via Teclado Touch ou Portal Web /wifi
  if (dhWifiPendingConnect && millis() >= dhWifiActionAtMs) {
    dhWifiPendingConnect = false;
    bootFrameDrawn = false;
    bool ok = dhWifiTryConnectSingle(dhWifiPendingSsid.c_str(), dhWifiPendingPass.c_str(), 12000, bootUiProgressV3, 25);
    if (ok) {
      dhWifiStopPortal();
      if (MDNS.begin(MDNS_HOSTNAME)) MDNS.addService("http", "tcp", 80);
      wifiUiActive = false; wifiKbOpen = false; wifiUiStatusMsg = "";
      drawBootStatus("Wi-Fi Conectado!", WiFi.localIP().toString(), 90);
      syncNtpClock();
      fetchLocationByIp();
      fetchWeatherNow();
      drawBootStatus("Novo IP:", WiFi.localIP().toString(), 100);
      delay(2200);
      enterClockScreen();
    } else {
      wifiUiActive = true;
      wifiKbOpen = false;
      wifiUiStatusMsg = "Falha: confira a senha!";
      needWifiUiRedraw = true;
    }
    return;
  }

  if (dhWifiPendingPortal && millis() >= dhWifiActionAtMs) {
    dhWifiPendingPortal = false;
    dhWifiStartPortal("DeskHub-Touch-Setup");
    wifiUiActive = true; wifiKbOpen = false;
    wifiUiStatusMsg = "Celular -> 192.168.4.1";
    needWifiUiRedraw = true;
    return;
  }

  if (dhWifiPortalActive && !wifiKbOpen && dhWifiShouldAutoRetryFromPortal(WIFI_FALLBACKS, 3)) {
    bootFrameDrawn = false;
    if (dhWifiConnectSavedOrFallback(WIFI_FALLBACKS, 3, bootUiProgressV3, MDNS_HOSTNAME, 1)) {
      dhWifiStopPortal();
      wifiUiActive = false; wifiKbOpen = false;
      syncNtpClock();
      fetchWeatherNow();
      enterClockScreen();
      return;
    }
    needWifiUiRedraw = true;
  }

  if (!wifiUiActive && !dhWifiPortalActive && dhWifiNeedsHardReconnect()) {
    if (connectWiFi()) enterClockScreen();
    return;
  }

  unsigned long now = millis();

  // Ticker independente do Pomodoro mesmo em segundo plano
  if (pomo.running && (now - pomo.lastTickMs >= 1000)) {
    pomo.lastTickMs = now;
    if (pomo.remSec > 0) {
      pomo.remSec--;
      if (currentScreen == SCR_POMODORO) { drawPomoRing(false); drawPomoDigits(); }
    } else {
      pomo.running = false;
      if (!pomo.isBreak) { pomoCompletedCount++; saveSdConfig(); }
      notify.app = "pc"; notify.appName = "DeskHub Pomodoro";
      notify.title = pomo.isBreak ? "Pausa encerrada!" : "Foco concluido!";
      notify.body = pomo.isBreak ? "Hora de voltar ao foco." : "Hora de descansar 5 minutos!";
      notify.durationMs = 6000; notify.startedMs = now; notify.active = true; needNotifyDraw = true;
    }
  }

  ActiveScreen desired = computeDesiredScreen(now);
  if (desired != currentScreen) {
    currentScreen = desired;
    switch (desired) {
      case SCR_CALIBRATE: renderCalibrationScreen(); return;
      case SCR_WIFI_LIST: needWifiUiRedraw = false; renderWifiListScreen(); return;
      case SCR_WIFI_KB:   needWifiUiRedraw = false; renderWifiKeyboardScreen(); return;
      case SCR_MENU:      renderQuickMenuScreen(); return;
      case SCR_NOTIFY:    needNotifyDraw = false; renderNotifyOverlay(); return;
      case SCR_VOLUME:    needVolDraw = false; renderVolumeHudV3(true); return;
      case SCR_CLOCK:     enterClockScreen(); return;
      case SCR_SYS:       needSysRedraw = false; renderSysMonitorScreen(true); return;
      case SCR_GEAR:      needGearRedraw = false; renderGearScreen(); return;
      case SCR_DECK:      needDeckRedraw = false; renderDeckScreen(); return;
      case SCR_AUDIO:     needAudioRedraw = false; renderAudioMixerScreen(); return;
      case SCR_RADAR:     needRadarRedraw = false; renderRadarScreen(); return;
      case SCR_POMODORO:  needPomoRedraw = false; renderPomodoroScreen(); return;
      case SCR_GALLERY:   needGalleryDraw = false; renderGalleryScreen(); return;
      case SCR_MUSIC:
        titleScrollOffset = artistScrollOffset = 0;
        titlePauseUntilMs = artistPauseUntilMs = now + 1800;
        needModeReset = true; break;
      case SCR_DISCORD:
        titleScrollOffset = artistScrollOffset = 0;
        titlePauseUntilMs = artistPauseUntilMs = now + 1800;
        needDiscordReset = true; break;
      case SCR_GAME:
        titleScrollOffset = artistScrollOffset = 0;
        titlePauseUntilMs = artistPauseUntilMs = now + 1800;
        needGameReset = true; break;
    }
  }

  if (currentScreen == SCR_CALIBRATE || currentScreen == SCR_MENU) return;

  if (currentScreen == SCR_WIFI_LIST) {
    if (needWifiUiRedraw) { needWifiUiRedraw = false; renderWifiListScreen(); }
    return;
  }
  if (currentScreen == SCR_WIFI_KB) {
    if (needWifiUiRedraw) { needWifiUiRedraw = false; renderWifiKeyboardScreen(); }
    return;
  }

  if (currentScreen == SCR_VOLUME) {
    if (needVolDraw) { needVolDraw = false; renderVolumeHudV3(false); }
    return;
  }

  if (currentScreen == SCR_NOTIFY) {
    if (needNotifyDraw) { needNotifyDraw = false; renderNotifyOverlay(); }
    else updateNotifyCountdownBar();
    return;
  }

  if (currentScreen == SCR_POMODORO) {
    if (needPomoRedraw) { needPomoRedraw = false; renderPomodoroScreen(); }
    return;
  }

  if (currentScreen == SCR_GALLERY) {
    if (needGalleryDraw) { needGalleryDraw = false; renderGalleryScreen(); }
    else if (sdReady && sdWallpaperCount > 0) drawGalleryClockPill(false);
    return;
  }

  if (currentScreen == SCR_GEAR) {
    if (needGearRedraw) { needGearRedraw = false; needBadgeRedraw = false; renderGearScreen(); }
    return;
  }

  if (currentScreen == SCR_DECK) {
    if (needDeckRedraw) { needDeckRedraw = false; needBadgeRedraw = false; renderDeckScreen(); }
    return;
  }

  if (currentScreen == SCR_AUDIO) {
    if (needAudioRedraw) { needAudioRedraw = false; needBadgeRedraw = false; renderAudioMixerScreen(); }
    return;
  }

  if (currentScreen == SCR_RADAR) {
    if (needRadarRedraw) { needRadarRedraw = false; needBadgeRedraw = false; renderRadarScreen(); }
    return;
  }

  if (currentScreen == SCR_SYS) {
    if (needSysRedraw) { needSysRedraw = false; renderSysMonitorScreen(false); }
    else drawSysBottomTouchBar(false);
    if (needBadgeRedraw) { needBadgeRedraw = false; drawGlobalTopBadges(314, 10, COL_BG); }
    return;
  }

  if (currentScreen == SCR_DISCORD) {
    if (needDiscordReset) { needDiscordReset = false; needCoverRedraw = false; renderDiscordScreen(); return; }
    if (needCoverRedraw)  { needCoverRedraw = false; drawDiscordAvatarCardV3(); }
    updateDiscordVoiceWave(false);
    if (now - discord.lastTickMs >= 1000) {
      discord.lastTickMs = now; discord.elapsed++; drawDiscordTimerOnly();
    }
    return;
  }

  if (currentScreen == SCR_GAME) {
    if (needGameReset) { needGameReset = false; needCoverRedraw = false; renderGameScreen(); return; }
    if (needCoverRedraw) { needCoverRedraw = false; drawScaledCover(12, 22, 150, COL_STEAM, true); }
    if (now - game.lastTickMs >= 1000) {
      game.lastTickMs = now; game.elapsed++; drawGameLiveMetrics(false);
    }
    return;
  }

  if (currentScreen == SCR_CLOCK) {
    drawClockDigits(false);
    if (weatherDirty) drawDateAndWeatherBar();
    else if (needBadgeRedraw) { needBadgeRedraw = false; drawClockGearBadgeArea(); }
    updateCatAnimation();
    unsigned long interval = weather.hasWeather ? WEATHER_REFRESH_MS : WEATHER_RETRY_MS;
    if (now - weather.lastFetchMs >= interval) { fetchWeatherNow(); drawDateAndWeatherBar(); }
    return;
  }

  // ---- SCR_MUSIC (6 Modos HD + Controles Touch) ----
  DisplayMode m = (track.mode == MODE_SYS) ? MODE_FULL : track.mode;
  if (needModeReset) {
    needModeReset = needHeaderRedraw = needTitleRedraw = needArtistRedraw = false;
    needCoverRedraw = needLyricsRedraw = needSpinFrame = needRingRedraw = false;
    switch (m) {
      case MODE_FULL:   renderFullLayout(); break;
      case MODE_SPIN:   renderSpinLayout(); break;
      case MODE_VINYL:  renderVinylLayout(); break;
      case MODE_ART:    renderArtLayout(); break;
      case MODE_EQ:     renderEqLayout(); break;
      case MODE_LYRICS: renderLyricsLayout(); break;
      default: break;
    }
    return;
  }

  bool tickedSec = false;
  if (track.active && track.playing && (now - lastTickMs >= 1000)) {
    lastTickMs = now;
    if (track.duration > 0 && track.position < track.duration) { track.position++; tickedSec = true; }
  }

  switch (m) {
    case MODE_FULL:
      if (needHeaderRedraw || tickedSec || needBadgeRedraw) { needHeaderRedraw = false; needBadgeRedraw = false; drawFullHeaderAndTime(); drawGlobalTopBadges(314, 18, COL_BG); }
      if (needCoverRedraw)  { needCoverRedraw = false;  drawScaledCover(10, 18, 156, COL_FRAME, false); }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawTextBoxLine(track.title, titleScrollOffset, 174, 140, 56, COL_TEXT, 2, COL_BG, false); }
      if (needArtistRedraw) { needArtistRedraw = false; drawTextBoxLine(track.artist, artistScrollOffset, 174, 140, 82, COL_MUTED, 1, COL_BG, false); }
      if (now - lastScrollMs >= 260) {
        lastScrollMs = now;
        if ((int)track.title.length() > 11 && now >= titlePauseUntilMs) {
          titleScrollOffset++; if (titleScrollOffset >= (int)track.title.length() + 7) { titleScrollOffset = 0; titlePauseUntilMs = now + 1800; }
          drawTextBoxLine(track.title, titleScrollOffset, 174, 140, 56, COL_TEXT, 2, COL_BG, false);
        }
        if ((int)track.artist.length() > 23 && now >= artistPauseUntilMs) {
          artistScrollOffset++; if (artistScrollOffset >= (int)track.artist.length() + 7) { artistScrollOffset = 0; artistPauseUntilMs = now + 1800; }
          drawTextBoxLine(track.artist, artistScrollOffset, 174, 140, 82, COL_MUTED, 1, COL_BG, false);
        }
      }
      break;
    case MODE_SPIN:
      if (needRingRedraw || tickedSec) { needRingRedraw = false; drawCircularRing(SPIN_CX, SPIN_CY, SPIN_RING_IN, SPIN_RING_OUT, false); }
      if (needSpinFrame || (track.playing && hasMusicCoverReady() && (now - lastSpinMs >= 95))) {
        if (track.playing) { spinAngleRad += 0.09f; if (spinAngleRad >= 6.283185f) spinAngleRad -= 6.283185f; }
        lastSpinMs = now; needSpinFrame = false; renderSpinFrame();
      }
      break;
    case MODE_VINYL:
      if (needRingRedraw || tickedSec) { needRingRedraw = false; drawCircularRing(VINYL_CX, VINYL_CY, VINYL_RING_IN, VINYL_RING_OUT, false); }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawTextBoxLine(track.title, titleScrollOffset, 10, 300, 168, COL_TEXT, 2, COL_BG, true); }
      if (needArtistRedraw) { needArtistRedraw = false; drawTextBoxLine(track.artist, artistScrollOffset, 10, 300, 190, COL_MUTED, 1, COL_BG, true); }
      if (needSpinFrame || (track.playing && (now - lastSpinMs >= 65))) {
        if (track.playing) { spinAngleRad += 0.09f; if (spinAngleRad >= 6.283185f) spinAngleRad -= 6.283185f; }
        lastSpinMs = now; needSpinFrame = false; renderGraphicVinylFrame();
      }
      break;
    case MODE_ART:
      if (needHeaderRedraw || tickedSec) { needHeaderRedraw = false; drawMusicProgressBar(20, 226, 280, 5); }
      if (needCoverRedraw)  { needCoverRedraw = false; drawScaledCover(62, 6, 196, COL_FRAME, false); }
      if (needTitleRedraw)  { needTitleRedraw = false; drawTextBoxLine(track.title, titleScrollOffset, 12, 296, 208, COL_TEXT, 1, COL_BG, true); }
      break;
    case MODE_EQ:
      if (needHeaderRedraw || tickedSec) { needHeaderRedraw = false; drawEqFooter(); }
      if (needTitleRedraw)  { needTitleRedraw = false;  drawTextBoxLine(track.title, titleScrollOffset, 10, 300, 10, COL_TEXT, 2, COL_BG, true); }
      if (needArtistRedraw) { needArtistRedraw = false; drawTextBoxLine(track.artist, artistScrollOffset, 10, 300, 34, COL_MUTED, 1, COL_BG, true); }
      updateEqAnimation();
      break;
    case MODE_LYRICS:
      if (needTitleRedraw) { needTitleRedraw = needHeaderRedraw = false; drawLyricsHeader(true); }
      else if (needHeaderRedraw || tickedSec) { needHeaderRedraw = false; drawLyricsHeader(false); }
      if (needLyricsRedraw) { needLyricsRedraw = false; drawLyricsBodyOnly(); }
      break;
    default: break;
  }
}
