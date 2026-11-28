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
// The board restarts once a day at CONFIG_DAILY_REBOOT_HOUR:MINUTE, Seattle time.

#include <Arduino.h>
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
#include "touch.h"
#include "ui.h"

namespace {


struct Mailbox {
    SemaphoreHandle_t lock = nullptr;
    std::string status;
    bool statusChanged = false;
    ferry::FerryState state;
    bool stateChanged = false;
};

Mailbox g_mail;
std::atomic<bool> g_loading{false};
std::atomic<bool> g_manualRefresh{false};  // set by a double tap, cleared when the refresh starts
TaskHandle_t g_networkTask = nullptr;

void postStatus(const std::string& text) {
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.status = text;
    g_mail.statusChanged = true;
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

// One try to join Wi-Fi. Logs a failure when its kind changes, or once a minute while it lasts.
ferry::WifiProblem tryWifi() {
    static ferry::WifiProblem lastLogged = ferry::WifiProblem::None;
    static uint32_t lastLoggedAt = 0;
    const board::WifiAttempt attempt = board::wifiKeepConnected();
    if (attempt.problem == ferry::WifiProblem::None) {
        lastLogged = ferry::WifiProblem::None;
    } else if (attempt.problem != lastLogged || millis() - lastLoggedAt >= 60000) {
        logLine(ferry::LogLevel::Warn,
                "Wi-Fi: " + ferry::wifiProblemLogText(attempt.problem) + " (" + attempt.detail + ")");
        lastLogged = attempt.problem;
        lastLoggedAt = millis();
    }
    return attempt.problem;
}

// Wi-Fi, clock, then refreshes forever
void networkTask(void*) {
    postStatus("Connecting to Wi-Fi\xE2\x80\xA6");
    logLine(ferry::LogLevel::Info, "connecting to Wi-Fi");
    board::wifiStart();
    for (;;) {
        const ferry::WifiProblem problem = tryWifi();
        if (problem == ferry::WifiProblem::None) break;
        // Before the first data the screen has room to say why
        postStatus("Connecting to Wi-Fi\xE2\x80\xA6\n\n" + ferry::wifiProblemScreenText(problem));
        vTaskDelay(pdMS_TO_TICKS(kWifiRetryMs));
    }
    logLine(ferry::LogLevel::Info, "Wi-Fi connected to " + board::wifiNetworkName());

    postStatus("Waiting for time\xE2\x80\xA6");
    board::timeStart();
    while (!board::timeValid()) vTaskDelay(pdMS_TO_TICKS(250));
    logLine(ferry::LogLevel::Info, "clock set");
    postStatus("Loading ferry schedule\xE2\x80\xA6");

    ferry::Settings settings = appSettings();
#ifdef BOARD_REFRESH_OVERRIDE_MS
    // Testing only: build with PLATFORMIO_BUILD_FLAGS="-D BOARD_REFRESH_OVERRIDE_MS=30000"
    settings.updateIntervalMs = BOARD_REFRESH_OVERRIDE_MS;
    logLine(ferry::LogLevel::Warn, "test build: refreshing every " + std::to_string(BOARD_REFRESH_OVERRIDE_MS / 1000) + " s");
#endif
    ferry::FerryService service(settings, board::httpsGet(logLine), board::nowMs, logLine);
    const int64_t rebootAt = ferry::nextSeattleTimeOfDay(board::nowMs(), CONFIG_DAILY_REBOOT_HOUR, CONFIG_DAILY_REBOOT_MINUTE);
    logLine(ferry::LogLevel::Info, "daily reboot at " + ferry::seattleClock(rebootAt));
    bool wasConnected = true;
    for (;;) {
        // Daily restart (checked between refreshes, never during one)
        if (board::nowMs() >= rebootAt) {
            logLine(ferry::LogLevel::Info, "daily reboot");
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
                tryWifi();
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
            postState(s);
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
    if (!board::timeValid() || g_loading || g_manualRefresh) {
        logLine(ferry::LogLevel::Debug, "double tap ignored (not ready or already refreshing)");
    } else if (!gate.tryStart(now)) {
        logLine(ferry::LogLevel::Debug, "double tap ignored (cooldown)");
    } else {
        g_manualRefresh = true;
        if (g_networkTask != nullptr) xTaskNotifyGive(g_networkTask);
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
    if (!board::displayInit()) {
        Serial.println("Display failed; stopping.");
        return;
    }
    ui::create();
    lv_timer_handler();  // draw the first screen before the backlight comes on
    board::backlightOn();
    Serial.println("Display ready");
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
    if (g_mail.stateChanged) {
        g_mail.stateChanged = false;
        ui::show(g_mail.state, board::nowMs());
    }
    xSemaphoreGive(g_mail.lock);

    if (board::timeValid()) ui::tick(board::nowMs());
    checkTouch(now);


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
