// ESP32 implementation of WmataClient::httpGet, using Arduino's HTTPClient.
// Excluded from the desktop (CMake) build.

#include "api/WmataClient.h"
#include "api/WmataNetworkDiagnostics.h"
#include "ErrorLog.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <atomic>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>

extern ErrorLog errorLog;

namespace
{
    // Hold the reason and uptime together because Wi-Fi events run on another task.
    std::atomic<uint32_t> lastDisconnect{0};

    class DiagnosticSecureClient : public WiFiClientSecure
    {
    public:
        bool reused = false;
        const char *stage = "get";
        int setupError = 0;

        int connect(const char *host, uint16_t port, int32_t timeout) override
        {
            // This Arduino core leaves _lastError untouched if DNS lookup fails.
            constexpr int unresolved = (std::numeric_limits<int>::max)();
            _lastError = unresolved;
            reused = false;
            const int connected = WiFiClientSecure::connect(host, port, timeout);
            if (connected)
                return connected;

            setupError = _lastError == unresolved ? 0 : _lastError;
            // The core returns -1 for both socket setup and handshake timeouts.
            stage = _lastError == unresolved ? "dns" : (setupError < -1 ? "tls" : "setup");
            _lastError = setupError;
            return 0;
        }
    };
}

void beginWmataNetworkDiagnostics()
{
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
        const uint32_t timestamp = millis() & 0xFFFFFF00UL;
        lastDisconnect.store(timestamp | info.wifi_sta_disconnected.reason);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
}

namespace wmata
{

    // #region PRIVATE Methods declared in api/WmataClient.h
    std::string WmataClient::httpGet(const std::string &path) const
    {
        Serial.println("httpGet called");
        // WMATA requests run serially and share one fixed HTTPS origin.
        static DiagnosticSecureClient client;
        static HTTPClient http;
        client.setHandshakeTimeout(10); // Seconds, independent of the HTTP read timeout.
        client.setInsecure(); // Skips certificate validation; pin WMATA's root CA for production use.
        http.setTimeout(10000);
        http.setReuse(true);

        // Retry once on a fresh socket if an idle connection failed in transit.
        std::string recoveredFailure;
        for (;;)
        {
            client.reused = client.connected();
            client.stage = "get";
            client.setupError = 0;
            if (!http.begin(client, String("https://api.wmata.com") + path.c_str()))
            {
                client.stop();
                http.end();
                throw std::runtime_error("HTTP begin failed");
            }

            http.addHeader("api_key", apiKey_.c_str());

            const unsigned long started = millis();
            int code = http.GET();
            if (code == HTTP_CODE_OK)
            {
                client.stage = "body";
                StreamString body;
                code = http.writeToStream(&body);
                if (code >= 0)
                {
                    http.end();
                    if (!recoveredFailure.empty())
                        errorLog.log("E-0004", __FILE__, recoveredFailure.c_str());
                    return body.length() == 0 ? std::string{} : std::string(body.c_str(), body.length());
                }
            }

            std::string message = (code > 0)
                                      ? "WMATA API returned HTTP " + std::to_string(code)
                                      : HTTPClient::errorToString(code).c_str();
            if (code < 0)
            {
                const unsigned long elapsed = millis() - started;
                const auto wifiStatus = WiFi.status();
                char rssi[12] = "n/a";
                if (wifiStatus == WL_CONNECTED)
                    std::snprintf(rssi, sizeof(rssi), "%ld", static_cast<long>(WiFi.RSSI()));

                const uint32_t disconnect = lastDisconnect.load();
                char disconnectInfo[24] = "-";
                if (disconnect != 0)
                {
                    const uint32_t ageMs = static_cast<uint32_t>(millis()) - (disconnect & 0xFFFFFF00UL);
                    std::snprintf(disconnectInfo, sizeof(disconnectInfo), "%u/%lus",
                                  static_cast<unsigned>(disconnect & 0xFF),
                                  static_cast<unsigned long>(ageMs / 1000));
                }

                char diagnostics[77];
                std::snprintf(diagnostics, sizeof(diagnostics),
                              "%s/%s h=%d ms=%lu w=%d r=%s ssl=%d d=%s",
                              client.reused ? "reuse" : "fresh", client.stage, code,
                              elapsed, static_cast<int>(wifiStatus), rssi, client.setupError,
                              disconnectInfo);
                message = std::string(diagnostics) + " " + message;
            }

            // Close on failure, since an unread or incomplete response may remain.
            client.stop();
            http.end();
            if (code < 0 && client.reused && recoveredFailure.empty())
            {
                recoveredFailure = "Recovered: " + message;
                continue;
            }
            throw std::runtime_error(recoveredFailure.empty() ? message : "Retry: " + message);
        }
    }
    // #endregion
}
