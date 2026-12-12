/**
 * Persona 3 Reload (P3R) Opening Animation 1:1 Screen-Accurate Hi-Fi MP3 Player Firmware (Rev 2.7)
 * Hardware (Rev 2.7):
 *   - Waveshare ESP32-S3-Zero / -M (2x9P Thru-Hole Compat, Dual-Core 240MHz, 4MB QIO Flash, 2MB QSPI PSRAM, Native USB 2.0 OTG)
 *   - PCM5102A 32-Bit/384kHz I2S DAC + TPA6132A2 DirectPath Headphone Amp (-6dB Gain Stage) on Main PCB -X Wing
 *   - 2.25" 76x284 ST7789P3 SPI Bar IPS/TFT Display (8-Pin 0.5mm FPC -> C2856797)
 *   - TF-01A MicroSD Card Slot + AO3401A Q3 GP14 Peripheral Power Gate + GP15 (ADC2_CH4) 100k/100k VBAT Divider
 *   - 551255 350-400mAh (compat 601260) Polymer LiPo Battery + K1 Long-Press Deep-Sleep Off / Wakeup
 *   - Rev 2.7 Firmware: NVS state memory, real audio elapsed time, decode/stalled/connecttoFS error guard, 3.18V hysteresis, on-demand SPI
 */

#include <Arduino.h>
#include <vector>
#include <algorithm>
#include <SPI.h>
#include <SD.h>
#include "sd_diskio.h"
#include <Update.h>
#include <Preferences.h>
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "soc/gpio_sig_map.h"
#include "soc/gpio_struct.h"
#include "esp_rom_gpio.h"
#include <LovyanGFX.hpp>
#include "Audio.h"
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "USB.h"
#include "USBMSC.h"
#endif
#include "p3r_ui_assets.h"
#include "p3r_cjk_font.h"

// ============================================================================
// LOVYANGFX 2.25" 76x284 ST7789P3 BAR IPS/TFT CONFIGURATION (SPI2 / FSPI)
// ============================================================================
class LGFX_P3R : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 _panel_instance;
    lgfx::Bus_SPI      _bus_instance;
    lgfx::Light_PWM    _light_instance;

public:
    LGFX_P3R() {
        {
            auto cfg = _bus_instance.config();
            cfg.spi_host = SPI2_HOST;
            cfg.spi_mode = 3; // ST7789P3 with CS tied LOW strictly requires SPI Mode 3 (glitch-free handoff in setup)
            cfg.freq_write = 40000000; // 40MHz halves pushSprite SPI blocking time for stutter-free audio
            cfg.freq_read  = 16000000;
            cfg.spi_3wire  = false;
            cfg.use_lock   = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk = PIN_TFT_SCLK;
            cfg.pin_mosi = PIN_TFT_MOSI;
            cfg.pin_miso = -1;
            cfg.pin_dc   = PIN_TFT_DC;
            _bus_instance.config(cfg);
            _panel_instance.setBus(&_bus_instance);
        }
        {
            auto cfg = _panel_instance.config();
            cfg.pin_cs          = PIN_TFT_CS;
            cfg.pin_rst         = PIN_TFT_RST;
            cfg.pin_busy        = -1;
            cfg.panel_width     = 76;
            cfg.panel_height    = 284;
            cfg.offset_x        = 82;
            cfg.offset_y        = 18;
            cfg.offset_rotation = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable        = false;
            cfg.invert          = true;  // Standard for ST7789P3 IPS bar panels
            cfg.rgb_order       = false;
            cfg.dlen_16bit      = false;
            cfg.bus_shared      = false;
            _panel_instance.config(cfg);
        }
        {
            auto cfg = _light_instance.config();
            cfg.pin_bl      = PIN_TFT_BLK;
            cfg.invert      = true;  // High-side P-MOS (Q1 AO3401A) active-LOW backlight switch
            cfg.freq        = 32000; // >20kHz ultrasonic PWM eliminates acoustic coil/MLCC whine
            cfg.pwm_channel = 7;
            _light_instance.config(cfg);
            _panel_instance.setLight(&_light_instance);
        }
        setPanel(&_panel_instance);
    }
};

static LGFX_P3R tft;
static LGFX_Sprite canvas(&tft); // Offscreen 284x76 double-buffer for tear-free 60fps roll
static Preferences p3rPrefs;

Audio audio;
#if defined(CONFIG_IDF_TARGET_ESP32S3)
USBMSC msc;
static volatile bool usbExitRequested = false;
static bool usbExitConfirmPending = false;
static uint32_t usbExitConfirmExpireMs = 0;
#endif

// Note: MicroSD uses SPI3_HOST so it never contends with TFT's SPI2_HOST!
static SPIClass sdSPI(HSPI);

enum PlayerMode {
    MODE_SD_HIFI_PLAYER = 0,
    MODE_USB_FLASH_DRIVE = 1
};

enum UIMode {
    UI_P3R_ANIME_GREY_LCD = 0, // 1:1 P3R Opening Light-Grey LCD (#D4DCE0 bg, #12161A ink)
    UI_P3R_OFFICIAL_BLUE  = 1  // Official Model Cyan-Blue LCD (#A4CDD9 bg, #0C1820 ink)
};

struct HiFiEQPreset {
    const char* name;
    int8_t bassDb;
    int8_t midDb;
    int8_t trebleDb;
};

static const HiFiEQPreset P3R_HIFI_EQ_PRESETS[4] = {
    {"CLEAR BASS+", +5, +1, +3},
    {"VOCAL BOOST", +1, +4, +3},
    {"DARK HOUR",   +6,  0, +2},
    {"HIFI DIRECT",  0,  0,  0}
};

static PlayerMode currentMode = MODE_SD_HIFI_PLAYER;
static UIMode currentUIMode = UI_P3R_ANIME_GREY_LCD;
static uint8_t currentEQIdx = 0;
static size_t currentTrackIdx = 0;
static size_t prevTrackIdx = 0;
static bool isPlaying = true;
static bool isRepeatLoop = true;
static bool isShuffleMode = false; // false = Sequential Loop (↻), true = Shuffle (⇄)
static bool sdMounted = false;
static bool usbMscActive = false;
static volatile bool trackFinishedFlag = false;
static bool trackFailurePending = false;
static uint16_t consecutiveReadErrors = 0;
static bool sdReadErrState = false;
static volatile bool trackDecodedValid = false;
static uint32_t trackActiveDecodeMs = 0;
static uint32_t lastTrackActivePollMs = 0;
static bool suppressInitialK4Hold = false;
static uint8_t currentVolume = 10; // 0..21
static uint32_t elapsedSec = 96;   // Starts at 01:36 ("Burn My Dread")
static uint32_t prevElapsedSec = 96;
static uint32_t lastTickMs = 0;
static uint32_t lastFrameMs = 0;
static uint32_t lastUserActivityMs = 0;
static bool volOverlayActive = false;
static uint32_t volOverlayExpireMs = 0;
static bool isDisplaySleeping = false;
static bool alwaysOnDisplay = false;
static bool uiDirty = true;
static String toastLine1 = "";
static String toastLine2 = "";
static uint32_t toastExpireMs = 0;
static uint32_t vbatMv = 0;
static bool vbatValid = false;
static uint8_t batFillPx = 18;
static constexpr uint8_t  P3R_TFT_BRIGHTNESS     = 135;    // Crisp & battery-friendly IPS brightness
static constexpr uint32_t P3R_SCREEN_SLEEP_MS    = 10000;  // 10s screen idle timeout
static constexpr uint32_t P3R_PAUSE_DEEPSLEEP_MS = 180000; // 3-min pause auto deep sleep (<0.05mA)

static uint32_t lastBatSampleMs = 0;
static uint8_t lowBatStreak = 0;
static uint32_t pausedSinceMs = 0;

// NVS persistence state (debounced + saved before sleep/USB reboot)
static bool nvsDirty = false;
static uint32_t lastNvsChangeMs = 0;
static uint8_t savedVolume = 10;
static uint8_t savedEQIdx = 0;
static uint8_t savedUIMode = 0;
static bool savedShuffle = false;
static bool savedAlwaysOn = false;
static uint16_t savedTrack = 0;
static uint16_t savedFolderIdx = 0;
static size_t currentFolderIdx = 0;
static uint32_t savedResumePos = 0;
static uint32_t pendingResumePos = 0;
static uint8_t sleepTimerMinutes = 0; // 0=OFF, 30, 60, 90
static uint32_t sleepTimerDeadlineMs = 0;
static uint32_t currentCpuMhz = 240;

static constexpr uint32_t fnv1a32(const char* s, uint32_t h = 2166136261UL) {
    return (*s == '\0') ? h : fnv1a32(s + 1, (h ^ (uint8_t)(*s)) * 16777619UL);
}
static constexpr uint32_t P3R_BUILD_SIG = fnv1a32(__DATE__ " " __TIME__);
RTC_NOINIT_ATTR static uint32_t rtcOtaWakeMagic;
static constexpr uint32_t P3R_OTA_WAKE_MAGIC = 0x5033524FUL;

static void showStatusToast(const char* l1, const char* l2, uint32_t nowMs, uint32_t durMs = 1200) {
    toastLine1 = l1 ? String(l1) : "";
    toastLine2 = l2 ? String(l2) : "";
    toastExpireMs = nowMs + durMs;
    uiDirty = true;
}

struct DynamicTrack {
    String path;
    String displayTitle;
    uint32_t fallbackSec;
};

struct FolderPlaylist {
    String dirPath;
    String displayName;
    std::vector<DynamicTrack> tracks;
};

static std::vector<FolderPlaylist> folderPlaylists;
static std::vector<DynamicTrack> playlist;

static void setSafeCpuFreq(uint32_t targetMhz) {
    if (targetMhz != 160 && targetMhz != 80) targetMhz = 160;
    if (currentCpuMhz != targetMhz) {
        setCpuFrequencyMhz(targetMhz);
        currentCpuMhz = targetMhz;
    }
}

// Whole-Screen Vertical Page-Roll State (60fps Ease-Out Cubic across 76px height)
static bool isPageRolling = false;
static int8_t rollDirection = 1;
static float rollProgress = 0.0f;
static uint8_t audioBars[8] = {5, 7, 4, 8, 6, 7, 3, 5};

// ============================================================================
// ESP32-S3 NATIVE USB MASS STORAGE (U盘直传免拆卡模式) CALLBACKS
// ============================================================================
#if defined(CONFIG_IDF_TARGET_ESP32S3)
static bool usbSectorTransfer(bool isWrite, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    const uint32_t secSize = SD.sectorSize();
    const uint64_t totalSectors = SD.numSectors();
    if (secSize == 0 || secSize > 512 || buffer == nullptr || bufsize == 0) return false;

    uint64_t byteOffset = (uint64_t)offset;
    uint32_t remaining = bufsize;
    uint8_t* ptr = buffer;
    uint8_t scratch[512];

    while (remaining > 0) {
        uint64_t curLba = (uint64_t)lba + (byteOffset / secSize);
        uint32_t inSecOff = (uint32_t)(byteOffset % secSize);
        if (curLba >= totalSectors) return false;

        uint32_t chunk = secSize - inSecOff;
        if (chunk > remaining) chunk = remaining;

        if (inSecOff == 0 && chunk == secSize) {
            bool ok = isWrite ? SD.writeRAW(ptr, (uint32_t)curLba) : SD.readRAW(ptr, (uint32_t)curLba);
            if (!ok) return false;
        } else {
            if (!SD.readRAW(scratch, (uint32_t)curLba)) return false;
            if (isWrite) {
                memcpy(scratch + inSecOff, ptr, chunk);
                if (!SD.writeRAW(scratch, (uint32_t)curLba)) return false;
            } else {
                memcpy(ptr, scratch + inSecOff, chunk);
            }
        }
        ptr += chunk;
        byteOffset += chunk;
        remaining -= chunk;
    }
    return true;
}

static int32_t onUSBRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    return usbSectorTransfer(false, lba, offset, (uint8_t*)buffer, bufsize) ? (int32_t)bufsize : -1;
}

static int32_t onUSBWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    return usbSectorTransfer(true, lba, offset, buffer, bufsize) ? (int32_t)bufsize : -1;
}

static bool onUSBStartStop(uint8_t power_condition, bool start, bool load_eject) {
    (void)power_condition;
    if (load_eject && !start) {
        usbExitRequested = true;
    }
    return true;
}
#endif

// ============================================================================
// SD CARD PLAYLIST SCANNING, SORTING & "01_" PREFIX STRIPPING
// ============================================================================
static String getBasename(const String& path) {
    int slashIdx = path.lastIndexOf('/');
    return (slashIdx >= 0) ? path.substring(slashIdx + 1) : path;
}

static bool isAudioFile(const String& name) {
    String base = getBasename(name);
    if (base.startsWith(".") || base.equalsIgnoreCase("update.bin")) return false;
    String lower = base;
    lower.toLowerCase();
    return lower.endsWith(".mp3") || lower.endsWith(".flac") || lower.endsWith(".wav");
}

static String stripTrackPrefix(const String& rawPath) {
    String name = getBasename(rawPath);
    int dotIdx = name.lastIndexOf('.');
    if (dotIdx > 0) {
        name = name.substring(0, dotIdx);
    }

    size_t i = 0;
    while (i < name.length() && isdigit((unsigned char)name[i])) {
        i++;
    }
    if (i > 0 && i < name.length()) {
        char sep = name[i];
        if (sep == '_' || sep == '-' || sep == '.' || sep == ' ') {
            while (i < name.length() && (name[i] == '_' || name[i] == '-' || name[i] == '.' || name[i] == ' ')) {
                i++;
            }
            if (i < name.length()) {
                name = name.substring(i);
            }
        }
    }
    return name;
}

static bool hasNonAscii(const String& s) {
    for (size_t i = 0; i < s.length(); i++) {
        if ((uint8_t)s[i] >= 0x80) return true;
    }
    return false;
}

static void popLastUtf8Char(String& s) {
    if (s.isEmpty()) return;
    while (!s.isEmpty()) {
        uint8_t c = (uint8_t)s[s.length() - 1];
        s.remove(s.length() - 1);
        if ((c & 0xC0) != 0x80) break; // Stop once leading byte of codepoint is removed
    }
}

static const lgfx::IFont* selectFontForText(const String& s, const lgfx::IFont* asciiFont) {
    return hasNonAscii(s) ? (const lgfx::IFont*)&P3R_CJK_FONT : asciiFont;
}

static String fitTitleToWidth(const String& title, int32_t maxWidthPx,
                              const lgfx::IFont* asciiFont = &fonts::FreeSansBold12pt7b) {
    canvas.setFont(selectFontForText(title, asciiFont));
    if (canvas.textWidth(title) <= maxWidthPx) {
        return title;
    }
    String trimmed = title;
    while (!trimmed.isEmpty()) {
        popLastUtf8Char(trimmed);
        if (trimmed.isEmpty()) break;
        String candidate = trimmed + "...";
        if (canvas.textWidth(candidate) <= maxWidthPx) {
            return candidate;
        }
    }
    return "...";
}

static void scanDirectoryForAudio(const char* dirPath, std::vector<String>& outPaths) {
    File dir = SD.open(dirPath);
    if (!dir || !dir.isDirectory()) return;

    while (true) {
        File entry = dir.openNextFile();
        if (!entry) break;
        if (!entry.isDirectory() && entry.size() >= 128) {
            String entryName = String(entry.name());
            if (isAudioFile(entryName)) {
                String base = getBasename(entryName);
                String fullPath = (strcmp(dirPath, "/") == 0)
                    ? ("/" + base)
                    : (String(dirPath) + "/" + base);
                outPaths.push_back(fullPath);
            }
        }
        entry.close();
    }
    dir.close();
}

static void addFolderIfNonEmpty(const String& dirPath, const String& displayName) {
    std::vector<String> paths;
    scanDirectoryForAudio(dirPath.c_str(), paths);
    if (paths.empty()) return;

    std::sort(paths.begin(), paths.end(), [](const String& a, const String& b) {
        String ba = getBasename(a);
        String bb = getBasename(b);
        ba.toLowerCase();
        bb.toLowerCase();
        return ba < bb;
    });

    FolderPlaylist fp;
    fp.dirPath = dirPath;
    fp.displayName = displayName;
    for (const String& p : paths) {
        DynamicTrack trk;
        trk.path = p;
        trk.displayTitle = fitTitleToWidth(stripTrackPrefix(p), 210);
        trk.fallbackSec = 180;
        fp.tracks.push_back(trk);
    }
    folderPlaylists.push_back(fp);
}

void scanSDPlaylist() {
    folderPlaylists.clear();
    playlist.clear();

    if (sdMounted) {
        addFolderIfNonEmpty("/", "MAIN");

        std::vector<String> subDirs;
        File root = SD.open("/");
        if (root && root.isDirectory()) {
            while (true) {
                File entry = root.openNextFile();
                if (!entry) break;
                if (entry.isDirectory()) {
                    String base = getBasename(String(entry.name()));
                    if (!base.isEmpty() && !base.startsWith(".") &&
                        !base.equalsIgnoreCase("System Volume Information") &&
                        !base.equalsIgnoreCase("$RECYCLE.BIN") &&
                        !base.equalsIgnoreCase("FOUND.000")) {
                        subDirs.push_back(base);
                    }
                }
                entry.close();
            }
            root.close();
        }

        std::sort(subDirs.begin(), subDirs.end(), [](const String& a, const String& b) {
            String la = a;
            String lb = b;
            la.toLowerCase();
            lb.toLowerCase();
            return la < lb;
        });

        for (const String& subName : subDirs) {
            String disp = subName;
            if (!hasNonAscii(disp)) {
                disp.toUpperCase();
            }
            disp = fitTitleToWidth(disp, 180, &fonts::FreeSans9pt7b);
            addFolderIfNonEmpty("/" + subName, disp);
        }

        if (!folderPlaylists.empty()) {
            currentFolderIdx = (savedFolderIdx < folderPlaylists.size()) ? savedFolderIdx : 0;
            playlist = folderPlaylists[currentFolderIdx].tracks;
        }
    }

    if (playlist.empty()) {
        for (size_t i = 0; i < P3R_PLAYLIST_COUNT; i++) {
            DynamicTrack trk;
            trk.path = "";
            trk.displayTitle = fitTitleToWidth(String(P3R_DEFAULT_PLAYLIST[i].displayTitle), 210);
            trk.fallbackSec = P3R_DEFAULT_PLAYLIST[i].durationSec + 30;
            playlist.push_back(trk);
        }
    }
}

size_t pickNextTrackIndex(int8_t dir) {
    size_t count = playlist.size();
    if (count <= 1) return 0;
    if (isShuffleMode && dir > 0 && consecutiveReadErrors == 0) {
        size_t r = currentTrackIdx;
        while (r == currentTrackIdx) {
            r = (size_t)(esp_random() % count);
        }
        return r;
    }
    if (dir >= 0) return (currentTrackIdx + 1) % count;
    return (currentTrackIdx == 0) ? (count - 1) : (currentTrackIdx - 1);
}

static String lastAudioDiag = "";
static uint8_t lastFailCode = 0;
static String lastFileHex = "";

void audio_info(const char *info) {
    if (info && info[0]) {
        if (strncmp(info, "Closing audio file", 18) == 0 ||
            strncmp(info, "buffers freed", 13) == 0) {
            return;
        }
        lastAudioDiag = String(info);
    }
}

void audio_eof_mp3(const char *info) {
    (void)info;
    trackFinishedFlag = true;
}

static inline void markNvsDirty(uint32_t nowMs) {
    nvsDirty = true;
    lastNvsChangeMs = nowMs;
}

static void saveSettingsToNVS(bool force = false) {
    if (!nvsDirty) return;
    if (!force && (millis() - lastNvsChangeMs < 2500)) return;

    uint16_t curTrk = (uint16_t)currentTrackIdx;
    uint16_t curFld = (uint16_t)currentFolderIdx;
    uint8_t curUi = (uint8_t)currentUIMode;
    if (savedVolume != currentVolume || savedEQIdx != currentEQIdx ||
        savedUIMode != curUi || savedShuffle != isShuffleMode ||
        savedAlwaysOn != alwaysOnDisplay || savedTrack != curTrk ||
        savedFolderIdx != curFld || savedResumePos != pendingResumePos) {
        if (p3rPrefs.begin("p3r", false)) {
            if (savedVolume != currentVolume) {
                p3rPrefs.putUChar("vol", currentVolume);
                savedVolume = currentVolume;
            }
            if (savedEQIdx != currentEQIdx) {
                p3rPrefs.putUChar("eq", currentEQIdx);
                savedEQIdx = currentEQIdx;
            }
            if (savedUIMode != curUi) {
                p3rPrefs.putUChar("ui", curUi);
                savedUIMode = curUi;
            }
            if (savedShuffle != isShuffleMode) {
                p3rPrefs.putBool("shuf", isShuffleMode);
                savedShuffle = isShuffleMode;
            }
            if (savedAlwaysOn != alwaysOnDisplay) {
                p3rPrefs.putBool("aon", alwaysOnDisplay);
                savedAlwaysOn = alwaysOnDisplay;
            }
            if (savedTrack != curTrk) {
                p3rPrefs.putUShort("trk", curTrk);
                savedTrack = curTrk;
            }
            if (savedFolderIdx != curFld) {
                p3rPrefs.putUShort("fld", curFld);
                savedFolderIdx = curFld;
            }
            if (savedResumePos != pendingResumePos) {
                p3rPrefs.putULong("pos", pendingResumePos);
                savedResumePos = pendingResumePos;
            }
            p3rPrefs.end();
        }
    }
    nvsDirty = false;
}

static void handleAudioTrackFailure() {
    audio.stopSong();
    pendingResumePos = 0;
    trackFinishedFlag = false;
    trackFailurePending = false;
    consecutiveReadErrors++;
    if (consecutiveReadErrors < playlist.size()) {
        trackFailurePending = true;
    } else {
        isPlaying = false;
        sdReadErrState = true;
        isPageRolling = false;
        rollProgress = 0.0f;
        uiDirty = true;
    }
}

static constexpr uint32_t TRACK_FADE_IN_FRAMES = 1323; // ~30ms @ 44.1kHz
static volatile uint32_t trackFadeInDone = TRACK_FADE_IN_FRAMES;
static volatile uint16_t liveAudioPeak = 0;
static bool i2sPausedMuted = false;

static inline void ensureI2SUnmuted() {
    if (i2sPausedMuted) {
        i2s_zero_dma_buffer(I2S_NUM_0);
        i2s_start(I2S_NUM_0);
        i2sPausedMuted = false;
    }
}

static void captureCurrentResumePos() {
    if (currentMode == MODE_SD_HIFI_PLAYER && sdMounted && trackDecodedValid &&
        !playlist.empty() && currentTrackIdx < playlist.size() &&
        !playlist[currentTrackIdx].path.isEmpty()) {
        uint32_t fp = audio.getFilePos();
        uint32_t bf = audio.inBufferFilled();
        uint32_t curPos = (fp > bf) ? (fp - bf) : 0;
        if (curPos > 4096) {
            pendingResumePos = curPos;
        }
    }
}

void triggerTrackSwitch(size_t newIdx, int8_t dir, bool recordNvs = true, uint32_t resumePos = 0) {
    if (playlist.empty()) return;
    setSafeCpuFreq(160);
    ensureI2SUnmuted();
    if (currentMode == MODE_SD_HIFI_PLAYER && audio.isRunning()) {
        audio.stopSong();
        delay(15); // Zero I2S DMA buffer cleanly before SD open to eliminate track-switch crackle
    }
    newIdx = newIdx % playlist.size();
    prevTrackIdx = currentTrackIdx;
    prevElapsedSec = elapsedSec;
    currentTrackIdx = newIdx;
    pendingResumePos = resumePos;
    isPlaying = true;
    pausedSinceMs = 0;
    rollDirection = dir;
    rollProgress = 0.0f;
    isPageRolling = !isDisplaySleeping;
    trackFinishedFlag = false;
    trackFailurePending = false;
    trackDecodedValid = false;
    trackActiveDecodeMs = 0;
    lastAudioDiag = "";
    lastFailCode = 0;
    lastFileHex = "";
    uiDirty = true;
    uint32_t nowMs = millis();
    lastTrackActivePollMs = nowMs;
    if (recordNvs) {
        markNvsDirty(nowMs);
    }

    if (currentMode == MODE_SD_HIFI_PLAYER && sdMounted && !playlist[currentTrackIdx].path.isEmpty()) {
        elapsedSec = 0;
        trackFadeInDone = 0;
        if (!audio.connecttoFS(SD, playlist[currentTrackIdx].path.c_str(), resumePos)) {
            lastFailCode = 1;
            handleAudioTrackFailure();
        } else {
            sdReadErrState = false;
        }
    } else {
        consecutiveReadErrors = 0;
        sdReadErrState = false;
        elapsedSec = (currentTrackIdx < P3R_PLAYLIST_COUNT)
            ? P3R_DEFAULT_PLAYLIST[currentTrackIdx].opTimestampSec
            : 0;
    }
    lastTickMs = nowMs;
}

static void switchToNextFolder(uint32_t nowMs) {
    if (folderPlaylists.size() <= 1) {
        String msg = folderPlaylists.empty()
            ? String("NO FOLDERS")
            : (folderPlaylists[0].displayName + " (1 ONLY)");
        showStatusToast("F O L D E R", msg.c_str(), nowMs, 1200);
        return;
    }
    currentFolderIdx = (currentFolderIdx + 1) % folderPlaylists.size();
    playlist = folderPlaylists[currentFolderIdx].tracks;
    currentTrackIdx = 0;
    prevTrackIdx = 0;
    consecutiveReadErrors = 0;
    sdReadErrState = false;
    triggerTrackSwitch(0, +1, true);
    String msg = folderPlaylists[currentFolderIdx].displayName + " (" + String(playlist.size()) + ")";
    showStatusToast("F O L D E R", msg.c_str(), nowMs, 1400);
    markNvsDirty(nowMs);
}

// ============================================================================
// P3R OPENING CUTSCENE UI (284x76 LIGHT-GREY LCD + BLACK INK)
// ============================================================================
static inline uint16_t getLcdBgColor() {
    return (currentUIMode == UI_P3R_ANIME_GREY_LCD)
        ? tft.color565(212, 220, 224)  // #D4DCE0 Anime Light-Grey LCD
        : tft.color565(164, 205, 217); // #A4CDD9 Official Cyan-Blue LCD
}

static inline uint16_t getLcdInkColor() {
    return tft.color565(18, 22, 26);   // #12161A Crisp LCD Ink
}

void playHelloBootAnimation() {
    uint16_t bg = getLcdBgColor();
    uint16_t ink = getLcdInkColor();
    static const char HELLO_CHARS[6] = {'H', 'E', 'L', 'L', 'O', '!'};
    static const int16_t CHAR_X[6]   = {36,  76,  116, 152, 188, 232};

    for (int frame = 0; frame <= 24; frame++) {
        uint8_t bright = (uint8_t)constrain(12 + (frame * (P3R_TFT_BRIGHTNESS - 12)) / 24, 12, P3R_TFT_BRIGHTNESS);
        int16_t revealW = (frame * 284) / 24;

        canvas.fillScreen(bg);
        if (revealW > 0) {
            canvas.setClipRect(0, 0, revealW, 76);
            canvas.setTextColor(ink, bg);
            canvas.setFont(&fonts::FreeSansBold18pt7b);
            char singleChar[2] = {0, 0};
            for (int i = 0; i < 6; i++) {
                singleChar[0] = HELLO_CHARS[i];
                canvas.drawString(singleChar, CHAR_X[i], 22);
            }
            canvas.clearClipRect();
        }
        // Push clean frame to ST7789 GRAM BEFORE lighting backlight so frame 0 never flashes random pixels
        canvas.pushSprite(0, 0);
        tft.setBrightness(bright);
        delay(22);
    }
    tft.setBrightness(P3R_TFT_BRIGHTNESS); // Crisp & battery-friendly IPS brightness
    delay(650);
}

void drawRepeatLoopIcon(int x, int y, uint16_t ink) {
    canvas.drawFastHLine(x + 3, y + 1, 12, ink);
    canvas.drawFastHLine(x + 3, y + 2, 12, ink);
    canvas.fillRect(x + 1, y + 3, 2, 4, ink);
    canvas.fillTriangle(x + 14, y - 1, x + 14, y + 4, x + 18, y + 1, ink);

    canvas.drawFastHLine(x + 3, y + 11, 12, ink);
    canvas.drawFastHLine(x + 3, y + 12, 12, ink);
    canvas.fillRect(x + 15, y + 7, 2, 4, ink);
    canvas.fillTriangle(x + 4, y + 9, x + 4, y + 14, x, y + 11, ink);
}

void drawShuffleIcon(int x, int y, uint16_t ink) {
    canvas.drawFastHLine(x, y + 2, 5, ink);
    canvas.drawFastHLine(x, y + 10, 5, ink);
    canvas.drawLine(x + 5, y + 2, x + 12, y + 10, ink);
    canvas.drawLine(x + 5, y + 10, x + 12, y + 2, ink);
    canvas.drawFastHLine(x + 12, y + 2, 5, ink);
    canvas.drawFastHLine(x + 12, y + 10, 5, ink);
    canvas.fillTriangle(x + 15, y, x + 15, y + 4, x + 18, y + 2, ink);
    canvas.fillTriangle(x + 15, y + 8, x + 15, y + 12, x + 18, y + 10, ink);
}

void audio_process_extern(int16_t* buff, uint16_t len, bool *continueI2S) {
    *continueI2S = true;
    if (!buff || len == 0) return;
    trackDecodedValid = true;
    consecutiveReadErrors = 0;

    uint8_t ch = audio.getChannels();
    if (ch < 1 || ch > 2) ch = 2;

    if (trackFadeInDone < TRACK_FADE_IN_FRAMES) {
        uint32_t done = trackFadeInDone;
        for (uint16_t i = 0; i < len; i++) {
            if (done < TRACK_FADE_IN_FRAMES) {
                int32_t gainQ12 = (int32_t)((done * 4096U) / TRACK_FADE_IN_FRAMES);
                uint32_t base = (uint32_t)i * ch;
                buff[base] = (int16_t)(((int32_t)buff[base] * gainQ12) >> 12);
                if (ch == 2) {
                    buff[base + 1] = (int16_t)(((int32_t)buff[base + 1] * gainQ12) >> 12);
                }
                done++;
            }
        }
        trackFadeInDone = done;
    }

    if (isDisplaySleeping && trackFadeInDone >= TRACK_FADE_IN_FRAMES) {
        return; // Zero wasted CPU peak-metering work while screen is off
    }

    uint16_t peak = 0;
    uint32_t totalSamples = (uint32_t)len * ch;
    for (uint32_t i = 0; i < totalSamples; i += 8) {
        int32_t s = buff[i];
        uint16_t a = (uint16_t)(s < 0 ? -s : s);
        if (a > peak) peak = a;
    }
    liveAudioPeak = (uint16_t)((liveAudioPeak * 3U + peak) / 4U);
}

void updateAudioReactiveBars(uint32_t nowMs) {
    if (!isPlaying) {
        for (int i = 0; i < 8; i++) audioBars[i] = 3;
        return;
    }
    uint16_t vu = liveAudioPeak;
    liveAudioPeak = (uint16_t)((liveAudioPeak * 7U) / 8U);
    uint8_t baseLvl = (vu > 64) ? (uint8_t)constrain((vu >> 8) / 6 + 4, 4, 18) : 8;
    for (int i = 0; i < 8; i++) {
        int8_t wave = (int8_t)(((nowMs / 70 + i * 3) % 7) - 3);
        audioBars[i] = (uint8_t)constrain(baseLvl + wave, 3, 18);
    }
}

void drawSingleFullPage(size_t trkIdx, uint32_t timeSec, int16_t yOff, uint16_t bg, uint16_t ink) {
    // 1. Top-Left: Large Track Title (1:1 P3R OP scale on 284x76, auto-switches to 16px CN+JA font on non-ASCII)
    canvas.setTextColor(ink, bg);
    const String titleStr = (trkIdx < playlist.size()) ? playlist[trkIdx].displayTitle : String("");
    bool isCjkTitle = hasNonAscii(titleStr);
    canvas.setFont(selectFontForText(titleStr, &fonts::FreeSansBold12pt7b));
    canvas.drawString(titleStr, 10, (isCjkTitle ? 13 : 10) + yOff);

    // 2. Top-Right: Shuffle (⇄) or Sequential Loop (↻) + Battery Icon
    if (isShuffleMode) {
        drawShuffleIcon(222, 12 + yOff, ink);
    } else if (isRepeatLoop) {
        drawRepeatLoopIcon(222, 12 + yOff, ink);
    }
    canvas.drawRect(248, 12 + yOff, 24, 12, ink);
    canvas.fillRect(272, 15 + yOff, 3, 6, ink);
    canvas.fillRect(251, 15 + yOff, batFillPx, 6, ink);

    // 3. Bottom-Left: Play Triangle / Pause Bars + Timestamp ("▶ 01:36")
    if (isPlaying) {
        canvas.fillTriangle(10, 48 + yOff, 10, 64 + yOff, 21, 56 + yOff, ink);
    } else {
        canvas.fillRect(10, 48 + yOff, 4, 16, ink);
        canvas.fillRect(17, 48 + yOff, 4, 16, ink);
    }

    canvas.setFont(&fonts::FreeSansBold9pt7b);
    char timeBuf[16];
    snprintf(timeBuf, sizeof(timeBuf), "%02lu:%02lu", (unsigned long)(timeSec / 60), (unsigned long)(timeSec % 60));
    canvas.drawString(timeBuf, 28, 49 + yOff);

    // 4. Bottom-Right: Optional Sleep Timer badge + "VOL" label + 8 Audio-Reactive / Volume Bars
    canvas.setFont(&fonts::Font0);
    if (sleepTimerMinutes > 0 && sleepTimerDeadlineMs != 0) {
        int32_t remMs = (int32_t)(sleepTimerDeadlineMs - millis());
        uint32_t remMin = (remMs > 0) ? (((uint32_t)remMs + 59999UL) / 60000UL) : 1;
        char zBuf[12];
        snprintf(zBuf, sizeof(zBuf), "Z%lu", (unsigned long)remMin);
        canvas.drawString(zBuf, 162, 56 + yOff);
    }
    canvas.drawString("VOL", 196, 56 + yOff);
    bool showVolLevel = volOverlayActive;
    for (int i = 0; i < 8; i++) {
        uint8_t h = showVolLevel
            ? ((i * 21 / 7 <= currentVolume) ? 18 : 4)
            : audioBars[i];
        canvas.fillRect(220 + i * 7, 64 - h + yOff, 5, h, ink);
    }
}

void renderP3ROpeningExactUI() {
    if (isDisplaySleeping) return;

    uint16_t bg = getLcdBgColor();
    uint16_t ink = getLcdInkColor();
    canvas.fillScreen(bg);

    if (currentMode == MODE_USB_FLASH_DRIVE) {
        canvas.setTextColor(ink, bg);
        canvas.setFont(&fonts::FreeSansBold12pt7b);
#if defined(CONFIG_IDF_TARGET_ESP32S3)
        if (usbExitConfirmPending) {
            canvas.drawString("EJECT USB FIRST", 30, 14);
            canvas.setFont(&fonts::FreeSans9pt7b);
            canvas.drawString("K1/K4 AGAIN: EXIT", 46, 46);
        } else
#endif
        {
            canvas.drawString("U S B   D I S K", 42, 16);
            canvas.setFont(&fonts::FreeSans9pt7b);
            canvas.drawString("PC FILE TRANSFER", 58, 46);
        }
        canvas.pushSprite(0, 0);
        return;
    }

    if (sdReadErrState) {
        canvas.setTextColor(ink, bg);
        canvas.setFont(&fonts::FreeSansBold9pt7b);
        String hdr = "ERR C:" + String(lastFailCode) + " P:" + String(psramFound() ? 1 : 0) + " N:" + String(playlist.size());
        canvas.drawString(hdr, 6, 2);

        canvas.setFont(&fonts::Font0);
        String msg = lastAudioDiag.length() ? lastAudioDiag : String("connecttoFS=false");
        canvas.drawString(msg.substring(0, std::min<size_t>(msg.length(), 44)), 6, 24);
        if (msg.length() > 44) {
            canvas.drawString(msg.substring(44, std::min<size_t>(msg.length(), 88)), 6, 36);
        }
        if (lastFileHex.length()) {
            canvas.drawString(lastFileHex.substring(0, std::min<size_t>(lastFileHex.length(), 44)), 6, 50);
        }
        if (!playlist.empty()) {
            String fp = playlist[0].path;
            canvas.drawString(fp.substring(0, std::min<size_t>(fp.length(), 44)), 6, 62);
        }
        canvas.pushSprite(0, 0);
        return;
    }

    if (toastExpireMs != 0 && (int32_t)(millis() - toastExpireMs) < 0) {
        canvas.setTextColor(ink, bg);
        canvas.setFont(selectFontForText(toastLine1, &fonts::FreeSansBold12pt7b));
        canvas.drawString(toastLine1, 20, 14);
        canvas.setFont(selectFontForText(toastLine2, &fonts::FreeSans9pt7b));
        canvas.drawString(toastLine2, 20, 46);
        canvas.pushSprite(0, 0);
        return;
    }

    if (isPageRolling) {
        // 60fps Ease-Out Cubic vertical roll across 76px height (~224ms total)
        float inv = 1.0f - rollProgress;
        float eased = 1.0f - (inv * inv * inv);
        int16_t offsetPx = (int16_t)roundf(eased * 76.0f);

        int16_t outYOff = rollDirection * offsetPx;
        int16_t inYOff  = -rollDirection * (76 - offsetPx);

        drawSingleFullPage(prevTrackIdx, prevElapsedSec, outYOff, bg, ink);
        drawSingleFullPage(currentTrackIdx, elapsedSec, inYOff, bg, ink);

        rollProgress += 1.0f / 14.0f;
        if (rollProgress >= 1.0f) {
            isPageRolling = false;
            rollProgress = 0.0f;
        }
    } else {
        drawSingleFullPage(currentTrackIdx, elapsedSec, 0, bg, ink);
    }

    canvas.pushSprite(0, 0);
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)
void mountUSBMSCOnBoot() {
    if (!sdMounted) return;
    currentMode = MODE_USB_FLASH_DRIVE;
    if (!usbMscActive) {
        msc.vendorID("S.E.E.S");
        msc.productID("P3R_WALKMAN");
        msc.productRevision("2.7");
        msc.onRead(onUSBRead);
        msc.onWrite(onUSBWrite);
        msc.onStartStop(onUSBStartStop);
        msc.mediaPresent(true);
        msc.begin(SD.numSectors(), SD.sectorSize());
        USB.begin();
        usbMscActive = true;
    }
    renderP3ROpeningExactUI();
    tft.setBrightness(P3R_TFT_BRIGHTNESS);
}

void requestUSBDiskReboot() {
    if (!sdMounted) return;
    uint16_t bg = getLcdBgColor();
    uint16_t ink = getLcdInkColor();
    canvas.fillScreen(bg);
    canvas.setTextColor(ink, bg);
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    canvas.drawString("U S B   M O D E", 46, 16);
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.drawString("REBOOTING...", 74, 46);
    canvas.pushSprite(0, 0);

    setSafeCpuFreq(160);
    captureCurrentResumePos();
    nvsDirty = true;
    audio.stopSong();
    SD.end();
    sdMounted = false;

    saveSettingsToNVS(true);
    if (p3rPrefs.begin("p3r", false)) {
        p3rPrefs.putBool("usb_msc", true);
        p3rPrefs.end();
    }

    delay(150);
    ESP.restart();
}

void exitUSBDiskModeSafely() {
    usbExitRequested = false;
    uint16_t bg = getLcdBgColor();
    uint16_t ink = getLcdInkColor();
    canvas.fillScreen(bg);
    canvas.setTextColor(ink, bg);
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    canvas.drawString("R E M O U N T", 54, 16);
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.drawString("LOADING TRACKS...", 56, 46);
    canvas.pushSprite(0, 0);

    if (usbMscActive) {
        msc.mediaPresent(false);
        delay(150);
        msc.end();
        usbMscActive = false;
    }
    if (sdMounted) {
        SD.end();
        sdMounted = false;
    }
    delay(120);
    ESP.restart();
}
#endif

static bool pendingDeepSleep = false;

static void finishDeepSleepPowerOff() {
    // Float peripheral pins before cutting 3V3_PERI to prevent phantom backfeeding
    const int periPins[] = {
        PIN_TFT_MOSI, PIN_TFT_SCLK, PIN_TFT_DC, PIN_TFT_BLK, PIN_VBAT_ADC,
        PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT,
        PIN_SD_CS, PIN_SD_MOSI, PIN_SD_SCK, PIN_SD_MISO
    };
    for (int pin : periPins) {
        if (pin >= 0) pinMode(pin, INPUT);
    }

    // Drive GP14 HIGH + latch GPIO hold so Q3 AO3401A stays OFF across deep sleep
    digitalWrite(PIN_PERI_PWR_EN, HIGH);
    gpio_hold_en((gpio_num_t)PIN_PERI_PWR_EN);
    gpio_deep_sleep_hold_en();

    // Keep RTC peripheral domain powered and enforce internal RTC_GPIO pull-up on K1 (GPIO1)
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    rtc_gpio_init((gpio_num_t)PIN_BTN_PLAY_PAUSE);
    rtc_gpio_set_direction((gpio_num_t)PIN_BTN_PLAY_PAUSE, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en((gpio_num_t)PIN_BTN_PLAY_PAUSE);
    rtc_gpio_pulldown_dis((gpio_num_t)PIN_BTN_PLAY_PAUSE);

    // Wake on K1 press (active LOW via RTC_GPIO1)
    esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BTN_PLAY_PAUSE, 0);
    delay(20);
    esp_deep_sleep_start();
}

static void enterPostFlashDeepSleep() {
    finishDeepSleepPowerOff();
}

static void enterDeepSleepPowerOff() {
    captureCurrentResumePos();
    markNvsDirty(millis());
    saveSettingsToNVS(true);
    tft.setBrightness(0);
    tft.sleep();
    audio.stopSong();
    if (sdMounted) {
        SD.end();
        sdMounted = false;
    }
    finishDeepSleepPowerOff();
}

static void updateBatteryTelemetry(uint32_t nowMs, bool force = false) {
    uint32_t intervalMs = isDisplaySleeping ? 15000UL : 2000UL;
    if (!force && (nowMs - lastBatSampleMs < intervalMs)) return;
    lastBatSampleMs = nowMs;

    uint32_t mvSum = 0;
    for (int i = 0; i < 4; i++) {
        mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
    }
    uint32_t rawVbatMv = (mvSum / 4) * 2;
    if (rawVbatMv < 2400) {
        // Bench USB-only test without external VBAT divider populated -> display full bar cleanly without shutdown
        vbatValid = false;
        vbatMv = 0;
        if (batFillPx != 18) {
            batFillPx = 18;
            uiDirty = true;
        }
        lowBatStreak = 0;
        return;
    }

    vbatValid = true;
    vbatMv = (vbatMv == 0) ? rawVbatMv : (vbatMv * 3 + rawVbatMv) / 4;
    uint8_t newFill = (uint8_t)constrain(((int32_t)vbatMv - 3300) * 18 / (4150 - 3300), 1, 18);
    if (newFill != batFillPx) {
        batFillPx = newFill;
        uiDirty = true;
    }

    if (vbatMv < 3180) {
        if (++lowBatStreak >= 5 && !pendingDeepSleep) {
            pendingDeepSleep = true;
            enterDeepSleepPowerOff();
        }
    } else {
        lowBatStreak = 0;
    }
}

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static void handleUSBButtonExitPrompt(uint32_t nowMs) {
    if (!usbExitConfirmPending) {
        usbExitConfirmPending = true;
        usbExitConfirmExpireMs = nowMs + 4000;
        uiDirty = true;
    } else {
        usbExitConfirmPending = false;
        usbExitRequested = true;
        uiDirty = true;
    }
}
#endif

struct BtnState {
    bool down = false;
    uint32_t downMs = 0;
    uint32_t lastRepeatMs = 0;
    bool longHandled = false;
    bool suppressRelease = false;
};

void handleSide4Buttons(uint32_t nowMs) {
    static BtnState b1, b2, b3, b4;
    static uint8_t k4TapCount = 0;
    static uint32_t k4LastTapMs = 0;
    static bool k23ComboActive = false;
    static bool k14ComboActive = false;

    if (currentMode == MODE_SD_HIFI_PLAYER && k4TapCount > 0 && (nowMs - k4LastTapMs >= 320)) {
        uint8_t taps = k4TapCount;
        k4TapCount = 0;
        k4LastTapMs = 0;
        if (taps == 1) {
            switchToNextFolder(nowMs);
        } else if (taps == 2) {
            isShuffleMode = !isShuffleMode;
            uiDirty = true;
            markNvsDirty(nowMs);
        }
    }

    auto samplePressed = [](int pin) -> bool { return digitalRead(pin) == LOW; };
    bool p1 = samplePressed(PIN_BTN_PLAY_PAUSE);
    bool p2 = samplePressed(PIN_BTN_NEXT);
    bool p3 = samplePressed(PIN_BTN_PREV);
    bool p4 = samplePressed(PIN_BTN_MODE_REPEAT);
    if (suppressInitialK4Hold) {
        if (!p4) {
            suppressInitialK4Hold = false;
        }
        p4 = false;
    }

    if (p1 || p2 || p3 || p4) {
        lastUserActivityMs = nowMs;
        if (isDisplaySleeping) {
            setSafeCpuFreq(160);
            isDisplaySleeping = false;
            tft.wakeup();
            tft.setBrightness(P3R_TFT_BRIGHTNESS);
            uiDirty = true;
            // Fall through intentionally so the waking button also performs its own action
        }
    }

    // Simultaneous K2 + K3 press: Cycle Hi-Fi EQ preset without firing Next/Prev/Vol
    if (currentMode == MODE_SD_HIFI_PLAYER && p2 && p3) {
        if (!k23ComboActive) {
            k23ComboActive = true;
            currentEQIdx = (currentEQIdx + 1) % 4;
            const HiFiEQPreset& eq = P3R_HIFI_EQ_PRESETS[currentEQIdx];
            audio.setTone(eq.bassDb, eq.midDb, eq.trebleDb);
            showStatusToast("H I - F I   E Q", eq.name, nowMs);
            markNvsDirty(nowMs);
        }
        b2.down = true;
        b2.suppressRelease = true;
        b2.longHandled = true;
        b3.down = true;
        b3.suppressRelease = true;
        b3.longHandled = true;
    } else if (!p2 && !p3) {
        k23ComboActive = false;
    }

    // Simultaneous K1 + K4 press: Cycle Sleep Timer (30 / 60 / 90 min / OFF)
    if (currentMode == MODE_SD_HIFI_PLAYER && p1 && p4) {
        if (!k14ComboActive) {
            k14ComboActive = true;
            if (sleepTimerMinutes == 0) sleepTimerMinutes = 30;
            else if (sleepTimerMinutes == 30) sleepTimerMinutes = 60;
            else if (sleepTimerMinutes == 60) sleepTimerMinutes = 90;
            else sleepTimerMinutes = 0;

            sleepTimerDeadlineMs = (sleepTimerMinutes > 0)
                ? (nowMs + (uint32_t)sleepTimerMinutes * 60000UL)
                : 0;
            const char* msg = (sleepTimerMinutes == 30) ? "30 MIN AUTO OFF"
                : (sleepTimerMinutes == 60) ? "60 MIN AUTO OFF"
                : (sleepTimerMinutes == 90) ? "90 MIN AUTO OFF"
                : "TIMER OFF";
            showStatusToast("S L E E P   T I M E R", msg, nowMs, 1500);
        }
        b1.down = true;
        b1.suppressRelease = true;
        b1.longHandled = true;
        b4.down = true;
        b4.suppressRelease = true;
        b4.longHandled = true;
        k4TapCount = 0;
        k4LastTapMs = 0;
    } else if (!p1 && !p4) {
        k14ComboActive = false;
    }

    // Button 1 (K1): Short = PLAY/PAUSE (or exit USB Disk Mode), Hold 2.5s = Deep Sleep Power-Off
    if (p1) {
        if (!b1.down) {
            b1.down = true;
            b1.downMs = nowMs;
            b1.longHandled = false;
        } else if (!b1.suppressRelease && !b1.longHandled && (nowMs - b1.downMs >= 2500)) {
            b1.longHandled = true;
            if (currentMode == MODE_SD_HIFI_PLAYER) {
                pendingDeepSleep = true;
                captureCurrentResumePos();
                markNvsDirty(nowMs);
                audio.stopSong();
                uint16_t bg = getLcdBgColor();
                uint16_t ink = getLcdInkColor();
                canvas.fillScreen(bg);
                canvas.setTextColor(ink, bg);
                canvas.setFont(&fonts::FreeSansBold12pt7b);
                canvas.drawString("P O W E R   O F F", 36, 16);
                canvas.setFont(&fonts::FreeSans9pt7b);
                canvas.drawString("RELEASE KEY...", 68, 46);
                canvas.pushSprite(0, 0);
            }
        }
    } else if (b1.down) {
        uint32_t heldMs = nowMs - b1.downMs;
        bool suppressed = b1.suppressRelease;
        bool longDone = b1.longHandled;
        b1.down = false;
        b1.suppressRelease = false;
        b1.longHandled = false;
        if (pendingDeepSleep) {
            enterDeepSleepPowerOff();
            return;
        }
        if (!suppressed && !longDone && heldMs >= 30) {
            if (currentMode == MODE_USB_FLASH_DRIVE) {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
                handleUSBButtonExitPrompt(nowMs);
#endif
                return;
            }
            if (currentMode == MODE_SD_HIFI_PLAYER) {
                if (sdReadErrState) {
                    consecutiveReadErrors = 0;
                    sdReadErrState = false;
                    triggerTrackSwitch(currentTrackIdx, +1, false);
                    return;
                }
                isPlaying = !isPlaying;
                if (isPlaying) {
                    setSafeCpuFreq(160);
                    ensureI2SUnmuted();
                    trackFadeInDone = 0;
                    pausedSinceMs = 0;
                    audio.pauseResume();
                } else {
                    captureCurrentResumePos();
                    markNvsDirty(nowMs);
                    pausedSinceMs = nowMs;
                    audio.pauseResume();
                    delay(10); // Flush zeroed DMA cleanly before stopping I2S clocks
                    if (!i2sPausedMuted) {
                        i2s_stop(I2S_NUM_0);
                        i2sPausedMuted = true;
                    }
                }
                lastTrackActivePollMs = nowMs;
                uiDirty = true;
            }
        }
    }

    // Button 2 (K2): Short = NEXT TRACK, Non-blocking Hold (>=350ms) = VOLUME UP
    if (p2) {
        if (!b2.down) {
            b2.down = true;
            b2.downMs = nowMs;
            b2.lastRepeatMs = 0;
            b2.longHandled = false;
        } else if (currentMode == MODE_SD_HIFI_PLAYER && !b2.suppressRelease && (nowMs - b2.downMs >= 350)) {
            b2.longHandled = true;
            if (nowMs - b2.lastRepeatMs >= 110) {
                b2.lastRepeatMs = nowMs;
                if (currentVolume < 21) currentVolume++;
                audio.setVolume(currentVolume);
                volOverlayActive = true;
                volOverlayExpireMs = nowMs + 1500;
                uiDirty = true;
                markNvsDirty(nowMs);
            }
        }
    } else if (b2.down) {
        uint32_t heldMs = nowMs - b2.downMs;
        bool suppressed = b2.suppressRelease;
        bool longDone = b2.longHandled;
        b2.down = false;
        b2.suppressRelease = false;
        b2.longHandled = false;
        if (!suppressed && !longDone && heldMs >= 30 && currentMode == MODE_SD_HIFI_PLAYER) {
            consecutiveReadErrors = 0;
            sdReadErrState = false;
            triggerTrackSwitch(pickNextTrackIndex(+1), +1);
        }
    }

    // Button 3 (K3): Short = PREV TRACK, Non-blocking Hold (>=350ms) = VOLUME DOWN
    if (p3) {
        if (!b3.down) {
            b3.down = true;
            b3.downMs = nowMs;
            b3.lastRepeatMs = 0;
            b3.longHandled = false;
        } else if (currentMode == MODE_SD_HIFI_PLAYER && !b3.suppressRelease && (nowMs - b3.downMs >= 350)) {
            b3.longHandled = true;
            if (nowMs - b3.lastRepeatMs >= 110) {
                b3.lastRepeatMs = nowMs;
                if (currentVolume > 0) currentVolume--;
                audio.setVolume(currentVolume);
                volOverlayActive = true;
                volOverlayExpireMs = nowMs + 1500;
                uiDirty = true;
                markNvsDirty(nowMs);
            }
        }
    } else if (b3.down) {
        uint32_t heldMs = nowMs - b3.downMs;
        bool suppressed = b3.suppressRelease;
        bool longDone = b3.longHandled;
        b3.down = false;
        b3.suppressRelease = false;
        b3.longHandled = false;
        if (!suppressed && !longDone && heldMs >= 30 && currentMode == MODE_SD_HIFI_PLAYER) {
            consecutiveReadErrors = 0;
            sdReadErrState = false;
            triggerTrackSwitch(pickNextTrackIndex(-1), -1);
        }
    }

    // Button 4 (K4):
    // - Short single-click (<1000ms): Switch Folder Playlist
    // - Short double-click (<320ms): Toggle Sequential Loop vs. Shuffle
    // - Short triple-click (<320ms): Toggle Always-On Display vs. 15s Auto-Sleep
    // - Medium hold (1000..2999ms): Toggle Anime Grey LCD / Official Cyan-Blue LCD
    // - Long hold (>=3000ms): Enter USB Flash Drive (reboot to MSC) or Exit USB Disk Mode
    if (p4) {
        if (!b4.down) {
            b4.down = true;
            b4.downMs = nowMs;
            b4.longHandled = false;
        } else if (!b4.suppressRelease && !b4.longHandled && (nowMs - b4.downMs >= 3000)) {
            b4.longHandled = true;
            k4TapCount = 0;
            k4LastTapMs = 0;
#if defined(CONFIG_IDF_TARGET_ESP32S3)
            if (currentMode == MODE_USB_FLASH_DRIVE) {
                handleUSBButtonExitPrompt(nowMs);
            } else {
                requestUSBDiskReboot();
            }
#else
            playHelloBootAnimation();
#endif
            return;
        }
    } else if (b4.down) {
        uint32_t heldMs = nowMs - b4.downMs;
        bool suppressed = b4.suppressRelease;
        bool longDone = b4.longHandled;
        b4.down = false;
        b4.suppressRelease = false;
        b4.longHandled = false;
        if (!suppressed && !longDone && heldMs >= 30 && currentMode == MODE_SD_HIFI_PLAYER) {
            if (heldMs >= 1000) {
                k4TapCount = 0;
                k4LastTapMs = 0;
                currentUIMode = (currentUIMode == UI_P3R_ANIME_GREY_LCD)
                    ? UI_P3R_OFFICIAL_BLUE
                    : UI_P3R_ANIME_GREY_LCD;
                uiDirty = true;
                markNvsDirty(nowMs);
            } else {
                k4TapCount++;
                if (k4TapCount >= 3) {
                    k4TapCount = 0;
                    k4LastTapMs = 0;
                    alwaysOnDisplay = !alwaysOnDisplay;
                    showStatusToast("D I S P L A Y", alwaysOnDisplay ? "ALWAYS ON" : "AUTO SLEEP 10S", nowMs);
                    markNvsDirty(nowMs);
                } else {
                    k4LastTapMs = nowMs;
                }
            }
        }
    }
}

void checkAndApplySDCardFirmwareUpdate() {
    if (!sdMounted || !SD.exists("/update.bin")) return;

    File updateBin = SD.open("/update.bin", FILE_READ);
    if (!updateBin || updateBin.isDirectory()) return;

    size_t updateSize = updateBin.size();
    if (updateSize == 0) {
        updateBin.close();
        return;
    }

    uint16_t bg = getLcdBgColor();
    uint16_t ink = getLcdInkColor();
    canvas.fillScreen(bg);
    canvas.setTextColor(ink, bg);
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    canvas.drawString("U P D A T I N G", 40, 14);
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.drawString("DO NOT TURN OFF...", 50, 44);
    canvas.pushSprite(0, 0);
    tft.setBrightness(P3R_TFT_BRIGHTNESS);

    if (Update.begin(updateSize)) {
        size_t written = Update.writeStream(updateBin);
        if (written == updateSize && Update.end(true)) {
            updateBin.close();
            SD.remove("/update.bin");
            canvas.fillScreen(bg);
            canvas.setFont(&fonts::FreeSansBold12pt7b);
            canvas.drawString("U P D A T E   O K !", 34, 26);
            canvas.pushSprite(0, 0);
            delay(800);
            rtcOtaWakeMagic = P3R_OTA_WAKE_MAGIC;
            ESP.restart();
        }
    }
    updateBin.close();
}

static void softStartPeripheralRail() {
    // Limit Q3 (AO3401A) gate drive to 5mA and precharge 3V3_PERI (44uF..150uF) with gentle sub-us -> us pulses
    // so 3V3_ALWAYS never dips below the ESP32-S3 2.44V brownout threshold on cold boot!
    gpio_set_drive_capability((gpio_num_t)PIN_PERI_PWR_EN, GPIO_DRIVE_CAP_0);
    const uint32_t mask = (1UL << PIN_PERI_PWR_EN);

    // Stage 1: ~250ns..1.0us micro-pulses (40..160 cycles @ 160MHz) with 200us off-time
    for (int stage = 0; stage < 6; stage++) {
        uint32_t onCycles = 40U + (uint32_t)stage * 24U;
        for (int n = 0; n < 45; n++) {
            uint32_t start = xthal_get_ccount();
            GPIO.out_w1tc = mask; // GP14 LOW -> Q3 gate nudged gently in current-limited region
            while ((uint32_t)(xthal_get_ccount() - start) < onCycles) {
                __asm__ __volatile__("nop");
            }
            GPIO.out_w1ts = mask; // GP14 HIGH -> Q3 OFF cleanly
            delayMicroseconds(200);
        }
    }
    // Stage 2: 2us..20us ramp as 3V3_PERI nears 3.2V
    for (int us = 2; us <= 20; us += 2) {
        for (int n = 0; n < 12; n++) {
            GPIO.out_w1tc = mask;
            delayMicroseconds(us);
            GPIO.out_w1ts = mask;
            delayMicroseconds(150);
        }
    }
    // Stage 3: Hold steady ON
    GPIO.out_w1tc = mask;
    digitalWrite(PIN_PERI_PWR_EN, LOW);
    gpio_set_drive_capability((gpio_num_t)PIN_PERI_PWR_EN, GPIO_DRIVE_CAP_2);
}

static void initST7789P3AfterGlitchFreePOR() {
    tft.startWrite();
    tft.writeCommand(0x01); // SWRESET
    delay(150);
    tft.writeCommand(0x11); // SLPOUT
    delay(150);
    tft.writeCommand(0x3A); // COLMOD: 16-bit RGB565
    tft.writeData(0x55);
    tft.writeCommand(0x21); // INVON
    tft.writeCommand(0x13); // NORON
    tft.writeCommand(0x29); // DISPON
    delay(30);
    tft.endWrite();

    tft.setRotation(1);
    tft.setColorDepth(16);
    tft.invertDisplay(true);
    tft.fillScreen(TFT_BLACK);
}

void setup() {
    gpio_hold_dis((gpio_num_t)PIN_PERI_PWR_EN);
    gpio_deep_sleep_hold_dis();
    rtc_gpio_deinit((gpio_num_t)PIN_BTN_PLAY_PAUSE);
    btStop();
    setSafeCpuFreq(160);

    // Keep 3V3_PERI OFF while initializing SPI2, GDMA, and Light_PWM (latches SPI_CK_IDLE_EDGE=1 inside SPI2)
    pinMode(PIN_PERI_PWR_EN, OUTPUT);
    digitalWrite(PIN_PERI_PWR_EN, HIGH);

    bool isOtaReboot = (rtcOtaWakeMagic == P3R_OTA_WAKE_MAGIC);
    rtcOtaWakeMagic = 0;
    pinMode(PIN_BTN_MODE_REPEAT, INPUT_PULLUP);
    bool k4HeldNow = (digitalRead(PIN_BTN_MODE_REPEAT) == LOW);
    if (p3rPrefs.begin("p3r", false)) {
        uint32_t lastBld = p3rPrefs.getULong("bld", 0);
        if (lastBld != P3R_BUILD_SIG) {
            p3rPrefs.putULong("bld", P3R_BUILD_SIG);
            p3rPrefs.end();
            if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0 && !isOtaReboot && !k4HeldNow) {
                enterPostFlashDeepSleep();
            }
        } else {
            p3rPrefs.end();
        }
    }

    tft.setBrightness(0); // Set brightness 0 before init() to avoid brief default-127 PWM flash
    tft.init();

    // True 0.00V discharge with zero ESD back-powering into 3V3_PERI or C11 (TFT_RST)
    tft.setBrightness(255); // Drives inverted GP44 LOW (0V) without detaching LEDC PWM
    esp_rom_gpio_connect_out_signal(PIN_TFT_SCLK, SIG_GPIO_OUT_IDX, false, false);
    esp_rom_gpio_connect_out_signal(PIN_TFT_MOSI, SIG_GPIO_OUT_IDX, false, false);
    const int pinsToLow[] = {
        PIN_TFT_SCLK, PIN_TFT_MOSI, PIN_TFT_DC,
        PIN_SD_CS, PIN_SD_MOSI, PIN_SD_SCK, PIN_SD_MISO,
        PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT
    };
    for (int p : pinsToLow) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
    }
    delay(350); // Allow 3V3_PERI & C11 (TFT_RST) to discharge fully to 0.00V

    // Clean hardware RC POR while R14 (10k -> 3V3_PERI) brings SCLK smoothly HIGH with 3V3_PERI
    tft.setBrightness(0); // Backlight OFF before power-up
    pinMode(PIN_TFT_SCLK, INPUT);
    // Release SD and I2S pins before 3V3_PERI turns ON so R8 pulls SD_CS HIGH and SD_MISO isn't shorted LOW
    pinMode(PIN_SD_CS, INPUT);
    pinMode(PIN_SD_MOSI, INPUT);
    pinMode(PIN_SD_SCK, INPUT);
    pinMode(PIN_SD_MISO, INPUT);
    pinMode(PIN_I2S_BCK, INPUT);
    pinMode(PIN_I2S_WS, INPUT);
    pinMode(PIN_I2S_DOUT, INPUT);
    softStartPeripheralRail(); // Soft-start 3V3_PERI ON (prevents brownout with 22uF..100uF bulk caps)
    delay(180); // Clean RC POR complete; SCLK stays rock-steady HIGH

    // Zero-glitch 1 -> 1 handoff back to SPI2 Mode 3
    digitalWrite(PIN_TFT_SCLK, HIGH);
    pinMode(PIN_TFT_SCLK, OUTPUT);
    tft.startWrite();
    tft.endWrite(); // Re-asserts SPI_CK_IDLE_EDGE=1 & SPI_UPDATE in SPI2 while GP9 is held HIGH
    esp_rom_gpio_connect_out_signal(PIN_TFT_SCLK, FSPICLK_OUT_IDX, false, false);
    esp_rom_gpio_connect_out_signal(PIN_TFT_MOSI, FSPID_OUT_IDX, false, false);

    pinMode(PIN_BTN_PLAY_PAUSE, INPUT_PULLUP);
    pinMode(PIN_BTN_NEXT, INPUT_PULLUP);
    pinMode(PIN_BTN_PREV, INPUT_PULLUP);
    pinMode(PIN_BTN_MODE_REPEAT, INPUT_PULLUP);
    pinMode(PIN_VBAT_ADC, INPUT);
    analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);
    updateBatteryTelemetry(millis(), true);

    bool reqUsbMsc = false;
    if (p3rPrefs.begin("p3r", false)) {
        reqUsbMsc = p3rPrefs.getBool("usb_msc", false);
        if (reqUsbMsc) {
            p3rPrefs.putBool("usb_msc", false);
        }
        savedVolume = constrain(p3rPrefs.getUChar("vol", 10), 0, 21);
        savedEQIdx = p3rPrefs.getUChar("eq", 0) % 4;
        savedUIMode = (p3rPrefs.getUChar("ui", (uint8_t)UI_P3R_ANIME_GREY_LCD) <= 1)
            ? p3rPrefs.getUChar("ui", (uint8_t)UI_P3R_ANIME_GREY_LCD)
            : (uint8_t)UI_P3R_ANIME_GREY_LCD;
        savedShuffle = p3rPrefs.getBool("shuf", false);
        savedAlwaysOn = p3rPrefs.getBool("aon", false);
        savedTrack = p3rPrefs.getUShort("trk", 0);
        savedFolderIdx = p3rPrefs.getUShort("fld", 0);
        savedResumePos = p3rPrefs.getULong("pos", 0);
        pendingResumePos = savedResumePos;

        currentVolume = savedVolume;
        currentEQIdx = savedEQIdx;
        currentUIMode = (UIMode)savedUIMode;
        isShuffleMode = savedShuffle;
        alwaysOnDisplay = savedAlwaysOn;
        p3rPrefs.end();
    }

    bool k4HeldAtBoot = (digitalRead(PIN_BTN_MODE_REPEAT) == LOW);

    initST7789P3AfterGlitchFreePOR();
    canvas.createSprite(284, 76);

    sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    pinMode(PIN_SD_MISO, INPUT_PULLUP);
    sdMounted = SD.begin(PIN_SD_CS, sdSPI, 10000000UL);
    if (!sdMounted) {
        delay(50);
        sdMounted = SD.begin(PIN_SD_CS, sdSPI, 4000000UL);
    }
    sdcard_type_t rawCardType = CARD_NONE;
    uint32_t rawCardMB = 0;
    if (!sdMounted) {
        uint8_t pdrv = sdcard_init(PIN_SD_CS, &sdSPI, 4000000);
        if (pdrv != 0xFF) {
            rawCardType = sdcard_type(pdrv);
            uint64_t bytes = (uint64_t)sdcard_num_sectors(pdrv) * (uint64_t)sdcard_sector_size(pdrv);
            rawCardMB = (uint32_t)(bytes / (1024ULL * 1024ULL));
            sdcard_uninit(pdrv);
        }
    }

#if defined(CONFIG_IDF_TARGET_ESP32S3)
    if ((reqUsbMsc || k4HeldAtBoot) && sdMounted) {
        suppressInitialK4Hold = k4HeldAtBoot;
        mountUSBMSCOnBoot();
        lastUserActivityMs = millis();
        return;
    }
#endif

    checkAndApplySDCardFirmwareUpdate();
    playHelloBootAnimation();

    audio.setPinout(PIN_I2S_BCK, PIN_I2S_WS, PIN_I2S_DOUT);
    audio.setVolume(currentVolume);
    const HiFiEQPreset& eq = P3R_HIFI_EQ_PRESETS[currentEQIdx];
    audio.setTone(eq.bassDb, eq.midDb, eq.trebleDb);

    scanSDPlaylist();
    bool hasRealTracks = (!playlist.empty() && !playlist[0].path.isEmpty());
    if (!hasRealTracks) {
        uint16_t bg = getLcdBgColor();
        uint16_t ink = getLcdInkColor();
        canvas.fillScreen(bg);
        canvas.setTextColor(ink, bg);
        canvas.setFont(&fonts::FreeSansBold9pt7b);
        if (sdMounted) {
            canvas.drawString("SD MOUNTED (FAT32)", 10, 14);
            canvas.drawString("0 MP3/FLAC ON SD CARD", 10, 42);
        } else if (rawCardType != CARD_NONE) {
            canvas.drawString("SD CARD OK (" + String(rawCardMB) + "MB)", 10, 14);
            canvas.drawString("NEED FAT32 FORMAT!", 10, 42);
        } else {
            canvas.drawString("SD SPI INIT FAILED", 10, 14);
            canvas.drawString("CHECK CARD / J2 PINS", 10, 42);
        }
        canvas.pushSprite(0, 0);
        delay(3000);
    }
    size_t startTrack = (!playlist.empty()) ? ((size_t)savedTrack % playlist.size()) : 0;
    triggerTrackSwitch(startTrack, +1, false, savedResumePos);
    lastUserActivityMs = millis();
}

void loop() {
    uint32_t nowMs = millis();

#if defined(CONFIG_IDF_TARGET_ESP32S3)
    if (usbExitConfirmPending && (int32_t)(nowMs - usbExitConfirmExpireMs) >= 0) {
        usbExitConfirmPending = false;
        uiDirty = true;
    }
    if (currentMode == MODE_USB_FLASH_DRIVE && usbExitRequested) {
        exitUSBDiskModeSafely();
        return;
    }
#endif

    if (volOverlayActive && (int32_t)(nowMs - volOverlayExpireMs) >= 0) {
        volOverlayActive = false;
        uiDirty = true;
    }
    if (toastExpireMs != 0 && (int32_t)(nowMs - toastExpireMs) >= 0) {
        toastExpireMs = 0;
        uiDirty = true;
    }

    if (currentMode == MODE_SD_HIFI_PLAYER && !pendingDeepSleep) {
        if (sleepTimerMinutes > 0 && sleepTimerDeadlineMs != 0 && (int32_t)(nowMs - sleepTimerDeadlineMs) >= 0) {
            sleepTimerMinutes = 0;
            sleepTimerDeadlineMs = 0;
            pendingDeepSleep = true;
            enterDeepSleepPowerOff();
            return;
        }

        if (!isPlaying) {
            setSafeCpuFreq(80);
        } else {
            setSafeCpuFreq(160); // Keep 480MHz BBPLL locked while I2S runs on PLL_F160M
        }

        bool wasPlayingBeforeAudioLoop = isPlaying;
        if (wasPlayingBeforeAudioLoop) {
            audio.loop();
            if (audio.isRunning()) {
                uint32_t pumpStart = millis();
                if (!trackDecodedValid) {
                    for (int k = 0; k < 128 && !trackDecodedValid && audio.isRunning() && (millis() - pumpStart < 15); k++) {
                        audio.loop();
                    }
                } else {
                    int maxIters = isPageRolling ? 12 : 6;
                    uint32_t maxMs = isPageRolling ? 8 : 4;
                    for (int k = 0; k < maxIters && audio.isRunning() && (millis() - pumpStart < maxMs); k++) {
                        audio.loop();
                    }
                }
            }
        }
        if (wasPlayingBeforeAudioLoop && !isPageRolling && !trackDecodedValid && !sdReadErrState &&
            !trackFinishedFlag && !trackFailurePending &&
            !playlist.empty() && !playlist[currentTrackIdx].path.isEmpty()) {
            uint32_t dt = (uint32_t)(nowMs - lastTrackActivePollMs);
            trackActiveDecodeMs += (dt > 250) ? 250 : dt;
        }
        lastTrackActivePollMs = nowMs;
        updateBatteryTelemetry(nowMs);
        saveSettingsToNVS(false);
    }
    handleSide4Buttons(nowMs);

    if (pendingDeepSleep) return;

    // Auto-sleep TFT + cut backlight after 10s idle unless Always-On Display is enabled (any button wakes immediately)
    if (!alwaysOnDisplay && !isDisplaySleeping && currentMode == MODE_SD_HIFI_PLAYER && (nowMs - lastUserActivityMs > P3R_SCREEN_SLEEP_MS)) {
        isDisplaySleeping = true;
        isPageRolling = false;
        rollProgress = 0.0f;
        tft.setBrightness(0);
        tft.sleep();
    }

    // Auto deep-sleep (<0.05mA) if paused & unattended for 3 minutes (unless Always-On Display is enabled)
    if (currentMode == MODE_SD_HIFI_PLAYER && !isPlaying && !alwaysOnDisplay && !sdReadErrState &&
        pausedSinceMs != 0 && (nowMs - pausedSinceMs >= P3R_PAUSE_DEEPSLEEP_MS) &&
        (nowMs - lastUserActivityMs >= P3R_PAUSE_DEEPSLEEP_MS)) {
        enterDeepSleepPowerOff();
        return;
    }

    if (currentMode == MODE_SD_HIFI_PLAYER && !sdReadErrState &&
        (trackFinishedFlag || trackFailurePending) && !isPageRolling) {
        if (trackFailurePending) {
            trackFailurePending = false;
            trackFinishedFlag = false;
            triggerTrackSwitch(pickNextTrackIndex(+1), +1);
        } else {
            trackFinishedFlag = false;
            if (!playlist.empty() && !playlist[currentTrackIdx].path.isEmpty() && !trackDecodedValid) {
                lastFailCode = 4;
                handleAudioTrackFailure();
                if (!sdReadErrState && trackFailurePending) {
                    trackFailurePending = false;
                    triggerTrackSwitch(pickNextTrackIndex(+1), +1);
                }
            } else {
                triggerTrackSwitch(pickNextTrackIndex(+1), +1);
            }
        }
    }

    if (currentMode == MODE_SD_HIFI_PLAYER && isPlaying && !isPageRolling && !sdReadErrState &&
        !trackFinishedFlag && !trackFailurePending &&
        !playlist.empty() && !playlist[currentTrackIdx].path.isEmpty()) {
        if (!audio.isRunning() || (!trackDecodedValid && trackActiveDecodeMs >= 15000)) {
            lastFailCode = !audio.isRunning() ? 2 : 3;
            handleAudioTrackFailure();
        }
    }

    if (currentMode == MODE_SD_HIFI_PLAYER && isPlaying && !isPageRolling && !playlist.empty() && !isDisplaySleeping) {
        if (!playlist[currentTrackIdx].path.isEmpty()) {
            uint32_t audioSec = audio.getAudioCurrentTime();
            if (audioSec != elapsedSec) {
                elapsedSec = audioSec;
                uiDirty = true;
            }
        } else if (nowMs - lastTickMs >= 1000) {
            lastTickMs = nowMs;
            elapsedSec++;
            uiDirty = true;
            if (elapsedSec > playlist[currentTrackIdx].fallbackSec) {
                triggerTrackSwitch(pickNextTrackIndex(+1), +1);
            }
        }
    }

    // Event-driven / on-demand TFT SPI push (avoids redundant 60fps SPI writes when paused or USB disk idle)
    bool animActive = !isDisplaySleeping && (isPageRolling || (currentMode == MODE_SD_HIFI_PLAYER && isPlaying));
    uint32_t frameIntervalMs = isPageRolling ? 20 : 60;
    if (!isDisplaySleeping && (uiDirty || (animActive && (nowMs - lastFrameMs >= frameIntervalMs)))) {
        lastFrameMs = nowMs;
        uiDirty = false;
        updateAudioReactiveBars(nowMs);
        renderP3ROpeningExactUI();
        if (currentMode == MODE_SD_HIFI_PLAYER && isPlaying && audio.isRunning()) {
            audio.loop();
        }
    }
    if (currentMode == MODE_SD_HIFI_PLAYER && !isPlaying && isDisplaySleeping && !pendingDeepSleep) {
        delay(15);
    }
}
