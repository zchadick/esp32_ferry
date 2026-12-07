// The ferry monitor on the Waveshare ESP32-S3-(Touch-)LCD-7.
//
// Two tasks:
//  - the Arduino loop (the UI task) runs LVGL and is the only code that touches LVGL;
//  - the network task connects to Wi-Fi, sets the clock, and runs the ferry refreshes.
// They share a small mailbox under a mutex: a status line, the latest FerryState, and whether a
// refresh is running (so the title icon turns yellow while loading).
// A double tap on the touchscreen asks the network task for a refresh right away (see manual_refresh.h).
//
// Serial (115200 baud, UART USB-C port) logs start-up, each refresh, and free memory every minute.
// The board restarts once a day at CONFIG_DAILY_REBOOT_HOUR:MINUTE, Seattle time. A minute before,
// the screen flashes solid colors (see screen_schedule.h).
// The backlight is off during CONFIG_SCREEN_OFF/ON hours, with the screen black; a double tap wakes it
// until the next off time. A note in RTC memory carries the time and any wake across the daily
// reboot, so the board comes back dark (and knows the time before SNTP) when it reboots at night.

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <atomic>
#include <string>

#include "app_settings.h"
#include "display.h"
#include "ferry_service.h"
#include "manual_refresh.h"
#include "network.h"
#include "pacific_time.h"
#include "screen_schedule.h"
#include "touch.h"
#include "ui.h"

namespace {


struct Mailbox {
    SemaphoreHandle_t lock = nullptr;
    std::string status;
    bool statusChanged = false;
    std::string wifiNotice;  // bottom right: the MAC address while Wi-Fi has a problem
    bool wifiNoticeChanged = false;
    ferry::FerryState state;
    bool stateChanged = false;
    int64_t rebootAt = 0;    // set by the network task once the clock is set (for the flash)
    int64_t wokenUntil = 0;  // set by the UI task (saved in the restart note)
};

Mailbox g_mail;
std::atomic<bool> g_loading{false};
std::atomic<bool> g_manualRefresh{false};  // set by a double tap, cleared when the refresh starts
TaskHandle_t g_networkTask = nullptr;

// Left in RTC memory by the daily reboot (it survives a software restart, not a power cut)
struct RestartNote {
    uint32_t magic;
    int64_t savedAt;     // UTC ms just before the restart
    int64_t wokenUntil;  // ScreenSchedule::wokenUntil()
};
constexpr uint32_t kRestartNoteMagic = 0x5c4ee70f;
RTC_NOINIT_ATTR RestartNote g_restartNote;

// From the note, if this start follows the daily reboot: a clock to use until SNTP sets the real one
bool g_haveRestartClock = false;
int64_t g_restartClockBase = 0;  // UTC ms at millis() == 0, roughly

bool g_screenLit = true;
std::atomic<bool> g_wakeRequested{false};  // a double tap while dark

void postStatus(const std::string& text) {
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.status = text;
    g_mail.statusChanged = true;
    xSemaphoreGive(g_mail.lock);
}

// Show or hide the board's MAC address at the bottom right (a network's owner may need it to let
// the board in). Network task only.
void showMacAddress(bool show) {
    static bool shown = false;
    if (show == shown) return;
    shown = show;
    std::string text;
    if (show) {
        uint8_t mac[6] = {};
        board::wifiMacAddress(mac);
        text = ferry::macAddressScreenText(mac);
    }
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.wifiNotice = text;
    g_mail.wifiNoticeChanged = true;
    xSemaphoreGive(g_mail.lock);
}

void postState(const ferry::FerryState& state) {
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.state = state;
    g_mail.stateChanged = true;
    xSemaphoreGive(g_mail.lock);
}

void logLine(ferry::LogLevel level, const std::string& message) {
    static const char* names[] = {"debug", "info", "warn", "error"};
    const std::string when = board::timeValid() ? ferry::seattleClock(board::nowMs()) : ("+" + std::to_string(millis() / 1000) + "s");
    Serial.printf("[%s] %s: %s\n", when.c_str(), names[static_cast<int>(level)], message.c_str());
}

// Time between tries to join Wi-Fi while not connected
constexpr uint32_t kWifiRetryMs = 5000;

// Without time from SNTP this long after joining, the network probably doesn't reach the internet
constexpr uint32_t kNoInternetAfterMs = 30000;

// One try to join Wi-Fi. Logs a failure when its kind changes, or once a minute while it lasts, and
// shows the MAC address while it fails. Returns the text for the screen: "" once connected; with no
// saved network in range, the saved names and the networks the scan saw; otherwise, each saved
// network in range that couldn't be joined, and why.
std::string tryWifi() {
    static ferry::WifiProblem lastLogged = ferry::WifiProblem::None;
    static uint32_t lastLoggedAt = 0;
    const board::WifiAttempt attempt = board::wifiKeepConnected();
    showMacAddress(attempt.problem != ferry::WifiProblem::None);
    if (attempt.problem == ferry::WifiProblem::None) {
        lastLogged = ferry::WifiProblem::None;
        return "";
    }
    if (attempt.problem != lastLogged || millis() - lastLoggedAt >= 60000) {
        logLine(ferry::LogLevel::Warn,
                "Wi-Fi: " + ferry::wifiProblemLogText(attempt.problem) + " (" + attempt.detail + ")");
        if (attempt.problem == ferry::WifiProblem::NoKnownNetwork) {
            logLine(ferry::LogLevel::Warn, "Wi-Fi: " + ferry::seenNetworksLogText(attempt.seen));
        }
        lastLogged = attempt.problem;
        lastLoggedAt = millis();
    }
    return attempt.failures.empty() ? ferry::noSavedNetworkScreenText(board::wifiSavedNames(), attempt.seen)
                                    : ferry::joinFailuresScreenText(attempt.failures);
}

// Wi-Fi, clock, then refreshes forever
void networkTask(void*) {
    postStatus("Connecting to Wi-Fi\xE2\x80\xA6");
    logLine(ferry::LogLevel::Info, "connecting to Wi-Fi");
    board::wifiStart();
    for (;;) {
        // Before the first data the screen has room to say why
        const std::string problemText = tryWifi();
        if (problemText.empty()) break;
        postStatus("Connecting to Wi-Fi\xE2\x80\xA6\n\n" + problemText);
        vTaskDelay(pdMS_TO_TICKS(kWifiRetryMs));
    }
    logLine(ferry::LogLevel::Info, "Wi-Fi connected to " + board::wifiNetworkName());

    postStatus("Waiting for time\xE2\x80\xA6");
    board::timeStart();
    // A guest network's sign-in page lets the board join but blocks everything else, SNTP included
    const uint32_t waitStarted = millis();
    bool noInternetShown = false;
    while (!board::timeValid()) {
        if (!noInternetShown && millis() - waitStarted >= kNoInternetAfterMs) {
            noInternetShown = true;
            logLine(ferry::LogLevel::Warn, "no time from SNTP after " + std::to_string(kNoInternetAfterMs / 1000) +
                                               " s: the network may not reach the internet (sign-in page?)");
            postStatus("Waiting for time\xE2\x80\xA6\n\n" + ferry::noInternetScreenText(board::wifiNetworkName()));
            showMacAddress(true);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    showMacAddress(false);
    logLine(ferry::LogLevel::Info, "clock set");
    postStatus("Loading ferry schedule\xE2\x80\xA6");

    ferry::Settings settings = appSettings();
#ifdef BOARD_REFRESH_OVERRIDE_MS
    // Testing only: build with PLATFORMIO_BUILD_FLAGS="-D BOARD_REFRESH_OVERRIDE_MS=30000"
    settings.updateIntervalMs = BOARD_REFRESH_OVERRIDE_MS;
    logLine(ferry::LogLevel::Warn, "test build: refreshing every " + std::to_string(BOARD_REFRESH_OVERRIDE_MS / 1000) + " s");
#endif
    ferry::FerryService service(settings, board::httpsGet(logLine), board::nowMs, logLine);
#ifdef BOARD_TEST_REBOOT_EVERY_MIN
    // Testing only: reboot at the next whole multiple of this many minutes
    constexpr int64_t kEvery = BOARD_TEST_REBOOT_EVERY_MIN * ferry::MINUTE_MS;
    const int64_t rebootAt = (board::nowMs() / kEvery + 1) * kEvery;
    logLine(ferry::LogLevel::Warn, "test build: rebooting every " + std::to_string(BOARD_TEST_REBOOT_EVERY_MIN) + " min");
#else
    const int64_t rebootAt = ferry::nextSeattleTimeOfDay(board::nowMs(), CONFIG_DAILY_REBOOT_HOUR, CONFIG_DAILY_REBOOT_MINUTE);
#endif
    logLine(ferry::LogLevel::Info, "daily reboot at " + ferry::seattleClock(rebootAt));
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.rebootAt = rebootAt;
    xSemaphoreGive(g_mail.lock);
    bool wasConnected = true;
    for (;;) {
        // Daily restart (checked between refreshes, never during one)
        if (board::nowMs() >= rebootAt) {
            logLine(ferry::LogLevel::Info, "daily reboot");
            xSemaphoreTake(g_mail.lock, portMAX_DELAY);
            g_restartNote.wokenUntil = g_mail.wokenUntil;
            xSemaphoreGive(g_mail.lock);
            g_restartNote.savedAt = board::nowMs();
            g_restartNote.magic = kRestartNoteMagic;
            Serial.flush();
            ESP.restart();
        }
        if (!board::wifiConnected()) {
            if (wasConnected) logLine(ferry::LogLevel::Warn, "Wi-Fi lost");
            wasConnected = false;
            // Scan and join whichever configured network is in range. The screen keeps the last data,
            // and the footer reports the failed updates.
            static uint32_t lastTry = 0;
            if (lastTry == 0 || millis() - lastTry >= kWifiRetryMs) {
                lastTry = millis();
                tryWifi();  // the screen keeps the data; the log has the details, the corner the MAC address
            }
        }
        if (!wasConnected && board::wifiConnected()) {
            logLine(ferry::LogLevel::Info, "Wi-Fi reconnected to " + board::wifiNetworkName());
            wasConnected = true;
        }
        const bool manual = g_manualRefresh.exchange(false);
        if (manual || board::nowMs() >= service.nextRefreshAt()) {
            if (manual) logLine(ferry::LogLevel::Info, "refresh: double tap");
            g_loading = true;
            const uint32_t started = millis();
            service.refresh();
            g_loading = false;
            const ferry::FerryState& s = service.state();
            logLine(s.lastRefreshFailed ? ferry::LogLevel::Warn : ferry::LogLevel::Info,
                    "refresh took " + std::to_string((millis() - started) / 1000) + " s, " + std::to_string(s.sailings.size()) +
                        " rows" + (s.lastRefreshFailed ? ", failed: " + s.error : ""));
            if (!s.hasData && s.lastRefreshNoResponse && board::wifiConnected()) {
                // Joined, clock set, but no response at all: likely a sign-in page that let SNTP through
                postStatus("Couldn't load the ferry schedule (" + s.error + ").\n\n" +
                           ferry::noInternetScreenText(board::wifiNetworkName()));
                showMacAddress(true);
            } else {
                postState(s);
                if (board::wifiConnected()) showMacAddress(false);
            }
        }
        // Wait a second, or less if a double tap asks for a refresh
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    }
}

// Poll the touchscreen; a double tap asks for a refresh unless one is running (it joins that one) or
// the last double-tap refresh was under CONFIG_TOUCH_REFRESH_COOLDOWN_MS ago
void checkTouch(uint32_t now) {
    static ferry::DoubleTapDetector doubleTap;
    static ferry::ManualRefreshGate gate(CONFIG_TOUCH_REFRESH_COOLDOWN_MS);
    static uint32_t lastPoll = 0;
    if (now - lastPoll < 20) return;
    lastPoll = now;
    int x = 0, y = 0;
    const bool touched = board::touchRead(x, y);
    if (!doubleTap.update(touched, x, y, now)) return;
    // While dark at night, a double tap also wakes the screen (and refreshes, as below)
    if (!g_screenLit) g_wakeRequested = true;
    if (!board::timeValid() || g_loading || g_manualRefresh) {
        logLine(ferry::LogLevel::Debug, "double tap ignored (not ready or already refreshing)");
    } else if (!gate.tryStart(now)) {
        logLine(ferry::LogLevel::Debug, "double tap ignored (cooldown)");
    } else {
        g_manualRefresh = true;
        if (g_networkTask != nullptr) xTaskNotifyGive(g_networkTask);
    }
}

ferry::ScreenHours screenHours() {
#if defined(BOARD_TEST_SCREEN_OFF_MIN) && defined(BOARD_TEST_SCREEN_ON_MIN)
    // Testing only: off and on as minutes after Seattle midnight
    ferry::ScreenHours h;
    h.offHour = BOARD_TEST_SCREEN_OFF_MIN / 60;
    h.offMinute = BOARD_TEST_SCREEN_OFF_MIN % 60;
    h.onHour = BOARD_TEST_SCREEN_ON_MIN / 60;
    h.onMinute = BOARD_TEST_SCREEN_ON_MIN % 60;
    return h;
#else
    return appScreenHours();
#endif
}

ferry::ScreenSchedule g_schedule(screenHours());

// The time for the screen schedule: the real clock once set, else the restart note's estimate.
// False if neither is known (a cold start before SNTP), when the screen stays lit.
bool screenClock(int64_t& now) {
    if (board::timeValid()) {
        now = board::nowMs();
        return true;
    }
    if (!g_haveRestartClock) return false;
    now = g_restartClockBase + millis();
    return true;
}

// Light or darken the screen by the schedule, and show the pre-reboot flash. UI task only.
void updateScreen() {
    int64_t now = 0;
    if (!screenClock(now)) return;

    if (g_wakeRequested.exchange(false) && !g_screenLit) {
        g_schedule.wake(now);
        logLine(ferry::LogLevel::Info, "screen woken by double tap until " + ferry::seattleClock(g_schedule.wokenUntil()));
        xSemaphoreTake(g_mail.lock, portMAX_DELAY);
        g_mail.wokenUntil = g_schedule.wokenUntil();
        xSemaphoreGive(g_mail.lock);
    }

    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    const int64_t rebootAt = g_mail.rebootAt;
    xSemaphoreGive(g_mail.lock);

    const bool lit = g_schedule.screenOn(now);
    const int64_t flash = rebootAt > 0 ? ferry::flashColorAt(now, rebootAt) : -1;
    ui::showCover(flash >= 0 ? flash : (lit ? -1 : 0x000000));

    if (lit == g_screenLit) return;
    g_screenLit = lit;
    if (lit) {
        lv_refr_now(nullptr);  // draw the ferry screen before the light comes on
        board::backlightOn();
        logLine(ferry::LogLevel::Info, "screen on");
    } else {
        board::backlightOff();
        logLine(ferry::LogLevel::Info, "screen off until " +
                                           ferry::seattleClock(ferry::nextSeattleTimeOfDay(now, screenHours().onHour, screenHours().onMinute)));
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("=== Ferry monitor ===");
    Serial.printf("PSRAM %lu bytes, heap %lu bytes free\n", static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreeHeap()));

    g_mail.lock = xSemaphoreCreateMutex();

    // After the daily reboot, the restart note gives the time and any wake (read once, then cleared)
    const esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_SW && g_restartNote.magic == kRestartNoteMagic) {
        g_haveRestartClock = true;
        g_restartClockBase = g_restartNote.savedAt - static_cast<int64_t>(millis());
        g_schedule.restoreWake(g_restartNote.wokenUntil);
        g_mail.wokenUntil = g_restartNote.wokenUntil;
        Serial.println("Restarted by the daily reboot");
    }
    g_restartNote.magic = 0;

    if (!board::displayInit()) {
        Serial.println("Display failed; stopping.");
        return;
    }
    ui::create();
    // Dark at start-up only after a daily reboot inside the off hours (a cold start shows its status)
    int64_t now = 0;
    g_screenLit = !screenClock(now) || g_schedule.screenOn(now);
    if (!g_screenLit) ui::showCover(0x000000);
    lv_timer_handler();  // draw the first screen before the backlight comes on
    if (g_screenLit) board::backlightOn();
    Serial.printf("Display ready, screen %s\n", g_screenLit ? "on" : "off (night)");
    board::touchInit();

    // Core 0 also runs Wi-Fi; the Arduino loop (LVGL) runs on core 1
    xTaskCreatePinnedToCore(networkTask, "network", 16384, nullptr, 1, &g_networkTask, 0);
}

void loop() {
    static uint32_t lastTick = millis();
    static bool shownLoading = false;
    static uint32_t lastMemoryLog = 0;

    const uint32_t now = millis();
    lv_tick_inc(now - lastTick);
    lastTick = now;

    // The icon stays yellow for at least 2 seconds, so a quick refresh is still visible
    static uint32_t loadingShownAt = 0;
    const bool loadingNow = g_loading;
    if (loadingNow && !shownLoading) {
        shownLoading = true;
        loadingShownAt = now;
        ui::setLoading(true);
    } else if (!loadingNow && shownLoading && now - loadingShownAt >= 2000) {
        shownLoading = false;
        ui::setLoading(false);
    }

    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    if (g_mail.statusChanged) {
        g_mail.statusChanged = false;
        ui::showStatus(g_mail.status);
    }
    if (g_mail.wifiNoticeChanged) {
        g_mail.wifiNoticeChanged = false;
        ui::showWifiNotice(g_mail.wifiNotice);
    }
    if (g_mail.stateChanged) {
        g_mail.stateChanged = false;
        ui::show(g_mail.state, board::nowMs());
    }
    xSemaphoreGive(g_mail.lock);

    if (board::timeValid()) ui::tick(board::nowMs());
    checkTouch(now);
    static uint32_t lastScreenCheck = 0;
    if (now - lastScreenCheck >= 250) {
        lastScreenCheck = now;
        updateScreen();
    }

    if (now - lastMemoryLog >= 60000) {
        lastMemoryLog = now;
        static uint32_t lastFrames = 0;
        const uint32_t frames = board::frameCount();
        Serial.printf("memory: heap %lu free (min %lu), PSRAM %lu free; screen %.1f frames/s\n",
                      static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getMinFreeHeap()),
                      static_cast<unsigned long>(ESP.getFreePsram()), (frames - lastFrames) / 60.0);
        lastFrames = frames;
    }

    lv_timer_handler();
    delay(5);
}
