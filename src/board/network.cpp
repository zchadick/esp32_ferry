#include "network.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiMulti.h>
#include <sys/time.h>
#include <time.h>

#include "app_settings.h"
#include "wsdot_root_ca.h"

namespace board {

namespace {

// Any time before this means the clock hasn't been set yet (2024-01-01)
constexpr time_t kValidAfter = 1704067200;

// The known networks (config.local.h). run() scans and joins the strongest one in range.
WiFiMulti g_wifiMulti;

// Time allowed to join a network once the scan has picked it
constexpr uint32_t kJoinTimeoutMs = 10000;

// Collects a response body. Large bodies (the season's timetable) land in PSRAM, because big
// allocations go there automatically when PSRAM is enabled.
class StringSink : public Stream {
public:
    explicit StringSink(std::string& out) : out_(out) {}
    size_t write(uint8_t c) override {
        out_.push_back(static_cast<char>(c));
        return 1;
    }
    size_t write(const uint8_t* data, size_t size) override {
        out_.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}

private:
    std::string& out_;
};

}  // namespace

void wifiStart() {
#ifdef CONFIG_HOSTNAME
    WiFi.setHostname(CONFIG_HOSTNAME);  // the name the router sees (DHCP); must come before WiFi.mode()
#endif
    WiFi.mode(WIFI_STA);
    // Reconnecting is left to wifiKeepConnected(), which scans again and so can also switch to the
    // other network. The driver's own auto-reconnect would only retry the last one.
    WiFi.setAutoReconnect(false);
    g_wifiMulti.addAP(CONFIG_WIFI_SSID, CONFIG_WIFI_PASSWORD);
#ifdef CONFIG_WIFI_SSID_2
    g_wifiMulti.addAP(CONFIG_WIFI_SSID_2, CONFIG_WIFI_PASSWORD_2);
#endif
}

void wifiKeepConnected() {
    if (!wifiConnected()) g_wifiMulti.run(kJoinTimeoutMs);
}

bool wifiConnected() { return WiFi.status() == WL_CONNECTED; }

std::string wifiNetworkName() { return WiFi.SSID().c_str(); }

void timeStart() { configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov"); }

bool timeValid() { return time(nullptr) > kValidAfter; }

int64_t nowMs() {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

ferry::HttpGet httpsGet(ferry::Logger log) {
    return [log](const std::string& url) {
        ferry::HttpResponse response;
        if (!wifiConnected()) return response;

        WiFiClientSecure client;
        client.setCACert(WSDOT_ROOT_CA);
        HTTPClient http;
        http.setReuse(false);
        http.setConnectTimeout(15000);
        http.setTimeout(30000);
        http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
        if (!http.begin(client, url.c_str())) {
            log(ferry::LogLevel::Warn, "HTTPS: could not start the request");
            return response;
        }
        http.addHeader("Accept", "application/json");
        const int code = http.GET();
        if (code <= 0) {
            log(ferry::LogLevel::Warn, std::string("HTTPS: ") + HTTPClient::errorToString(code).c_str());
            http.end();
            return response;
        }
        const int size = http.getSize();
        if (size > 0) response.body.reserve(size);
        StringSink sink(response.body);
        if (http.writeToStream(&sink) < 0) {
            log(ferry::LogLevel::Warn, "HTTPS: response cut off");
            http.end();
            return ferry::HttpResponse{};
        }
        http.end();
        response.reached = true;
        response.status = code;
        return response;
    };
}

}  // namespace board
