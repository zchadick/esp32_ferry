// First board bring-up: "hello" over serial plus a colour test pattern on the screen.
//
// Serial (115200 baud, UART USB-C port) prints the chip, flash and PSRAM details, each start-up step,
// and a heartbeat every 5 seconds. The screen shows, top to bottom:
//   - eight colour bars, left to right: white, yellow, cyan, green, magenta, red, blue, black
//   - three ramps from black to full: red, green, blue
//   - a grey ramp from black to white
// with a 1-pixel white border around the edge, to check that nothing is cut off.
//
// Pins and timings come from Waveshare's board file for the ESP32-S3-Touch-LCD-7
// (ESP32_Display_Panel, BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_7.h).

#include <Arduino.h>
#include <Wire.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>

namespace {

constexpr int kWidth = 800;
constexpr int kHeight = 480;

// I2C bus shared by the CH422G IO expander and the touch controller.
constexpr int kI2cSda = 8;
constexpr int kI2cScl = 9;

// The CH422G has no register map: each "I2C address" is a command.
constexpr uint8_t kCh422gMode = 0x24;    // system parameters: bit 0 = IO pins are outputs
constexpr uint8_t kCh422gOutput = 0x38;  // output levels of EXIO0..EXIO7

// EXIO bits on this board.
constexpr uint8_t kTouchReset = 1 << 1;  // active low
constexpr uint8_t kBacklight = 1 << 2;   // high = on
constexpr uint8_t kLcdReset = 1 << 3;    // active low
constexpr uint8_t kSdCs = 1 << 4;        // high = SD card not selected
// EXIO5 (USB_SEL) stays low, which selects USB rather than CAN on the native USB port.

uint8_t g_exio = 0;
esp_lcd_panel_handle_t g_panel = nullptr;

bool ch422gWrite(uint8_t command, uint8_t value) {
    Wire.beginTransmission(command);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool setExio(uint8_t value) {
    g_exio = value;
    return ch422gWrite(kCh422gOutput, value);
}

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

bool initPanel() {
    esp_lcd_rgb_panel_config_t config = {};
    config.clk_src = LCD_CLK_SRC_DEFAULT;
    config.timings.pclk_hz = 16 * 1000 * 1000;
    config.timings.h_res = kWidth;
    config.timings.v_res = kHeight;
    config.timings.hsync_pulse_width = 4;
    config.timings.hsync_back_porch = 8;
    config.timings.hsync_front_porch = 8;
    config.timings.vsync_pulse_width = 4;
    config.timings.vsync_back_porch = 8;
    config.timings.vsync_front_porch = 8;
    config.timings.flags.pclk_active_neg = 1;
    config.data_width = 16;
    config.in_color_format = LCD_COLOR_FMT_RGB565;
    config.out_color_format = LCD_COLOR_FMT_RGB565;
    config.num_fbs = 1;
    config.bounce_buffer_size_px = kWidth * 10;
    config.hsync_gpio_num = GPIO_NUM_46;
    config.vsync_gpio_num = GPIO_NUM_3;
    config.de_gpio_num = GPIO_NUM_5;
    config.pclk_gpio_num = GPIO_NUM_7;
    config.disp_gpio_num = GPIO_NUM_NC;
    const int data[16] = {14, 38, 18, 17, 10,       // B3..B7
                          39, 0, 45, 48, 47, 21,    // G2..G7
                          1, 2, 42, 41, 40};        // R3..R7
    for (int i = 0; i < 16; ++i) config.data_gpio_nums[i] = static_cast<gpio_num_t>(data[i]);
    config.flags.fb_in_psram = 1;

    esp_err_t err = esp_lcd_new_rgb_panel(&config, &g_panel);
    if (err != ESP_OK) {
        Serial.printf("  esp_lcd_new_rgb_panel failed: %s\n", esp_err_to_name(err));
        return false;
    }
    err = esp_lcd_panel_reset(g_panel);
    if (err == ESP_OK) err = esp_lcd_panel_init(g_panel);
    if (err != ESP_OK) {
        Serial.printf("  panel reset/init failed: %s\n", esp_err_to_name(err));
        return false;
    }
    return true;
}

void drawTestPattern(uint16_t* fb) {
    static const uint16_t bars[8] = {
        rgb565(255, 255, 255), rgb565(255, 255, 0), rgb565(0, 255, 255), rgb565(0, 255, 0),
        rgb565(255, 0, 255),   rgb565(255, 0, 0),   rgb565(0, 0, 255),   rgb565(0, 0, 0),
    };
    const int barsBottom = kHeight / 2;           // 240
    const int rampHeight = (kHeight - barsBottom) / 4;  // 60 each: red, green, blue, grey

    for (int y = 0; y < kHeight; ++y) {
        uint16_t* row = fb + y * kWidth;
        for (int x = 0; x < kWidth; ++x) {
            uint16_t c;
            if (y < barsBottom) {
                c = bars[x * 8 / kWidth];
            } else {
                const uint8_t v = static_cast<uint8_t>(x * 255 / (kWidth - 1));
                switch ((y - barsBottom) / rampHeight) {
                    case 0: c = rgb565(v, 0, 0); break;
                    case 1: c = rgb565(0, v, 0); break;
                    case 2: c = rgb565(0, 0, v); break;
                    default: c = rgb565(v, v, v); break;
                }
            }
            if (x == 0 || y == 0 || x == kWidth - 1 || y == kHeight - 1) c = 0xFFFF;
            row[x] = c;
        }
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println();
    Serial.println("=== Ferry board bring-up: hello ===");
    Serial.printf("Chip: %s rev %d, %d cores, %lu MHz\n", ESP.getChipModel(), ESP.getChipRevision(),
                  ESP.getChipCores(), static_cast<unsigned long>(ESP.getCpuFreqMHz()));
    Serial.printf("Flash: %lu bytes\n", static_cast<unsigned long>(ESP.getFlashChipSize()));
    Serial.printf("PSRAM: %lu bytes (%lu free)\n", static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreePsram()));
    Serial.printf("Heap: %lu bytes free\n", static_cast<unsigned long>(ESP.getFreeHeap()));

    Serial.println("Step 1: IO expander (CH422G)");
    Wire.begin(kI2cSda, kI2cScl, 400000);
    const bool modeOk = ch422gWrite(kCh422gMode, 0x01);
    // Backlight off, LCD held in reset, touch out of reset, SD card deselected.
    const bool outOk = setExio(kTouchReset | kSdCs);
    Serial.printf("  %s\n", modeOk && outOk ? "ok" : "FAILED (no answer on I2C)");
    delay(10);
    setExio(g_exio | kLcdReset);
    delay(100);

    Serial.println("Step 2: RGB panel");
    if (!initPanel()) {
        Serial.println("  FAILED, stopping here");
        return;
    }
    Serial.println("  ok");

    Serial.println("Step 3: test pattern");
    void* fb = nullptr;
    if (esp_lcd_rgb_panel_get_frame_buffer(g_panel, 1, &fb) != ESP_OK || fb == nullptr) {
        Serial.println("  FAILED: no frame buffer");
        return;
    }
    drawTestPattern(static_cast<uint16_t*>(fb));
    Serial.println("  ok");

    Serial.println("Step 4: backlight on");
    Serial.printf("  %s\n", setExio(g_exio | kBacklight) ? "ok" : "FAILED");
    Serial.println("Done. Heartbeat every 5 s.");
}

void loop() {
    static uint32_t last = 0;
    if (millis() - last >= 5000) {
        last = millis();
        Serial.printf("alive: %lu s, heap %lu free, PSRAM %lu free\n",
                      static_cast<unsigned long>(millis() / 1000),
                      static_cast<unsigned long>(ESP.getFreeHeap()),
                      static_cast<unsigned long>(ESP.getFreePsram()));
    }
    delay(50);
}
