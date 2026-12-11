// ESP32 implementation of WmataClient::httpGet, using Arduino's HTTPClient.
// Excluded from the desktop (CMake) build.

#include "api/WmataClient.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <StreamString.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <cstdio>
#include <stdexcept>
#include <string>

namespace wmata
{

    static int tryConnection(HTTPClient &http, WiFiClientSecure &client, const std::string &path,
                             const std::string &apiKey, StreamString &body, unsigned long &started)
    {
        if (!http.begin(client, String("https://api.wmata.com") + path.c_str()))
        {
            client.stop();
            http.end();
            throw std::runtime_error("HTTP begin failed");
        }

        // WMATA expects the API key as an HTTP header.
        http.addHeader("api_key", apiKey.c_str());

        started = millis();
        const int status = http.GET();
        const int bodyResult = status == HTTP_CODE_OK ? http.writeToStream(&body) : 0;
        const int code = bodyResult < 0 ? bodyResult : status;

        // Close on failure, since an unread or incomplete response may remain.
        if (code != HTTP_CODE_OK)
            client.stop();
        http.end();
        return code;
    }

    // #region PRIVATE Methods declared in api/WmataClient.h
    std::string WmataClient::httpGet(const std::string &path) const
    {
        // WMATA requests run serially and share one fixed HTTPS origin.
        static WiFiClientSecure client;
        static HTTPClient http;
        // TLS handshake and HTTP read inactivity each have a separate 10-second timeout.
        // A refresh can take longer if it hits both phases or retries a failed attempt.
        client.setHandshakeTimeout(10);
        client.setInsecure(); // Skips certificate validation; pin WMATA's root CA for production use.
        http.setTimeout(10000);
        // Keep HTTPS open when WMATA allows it so the next poll can skip TCP and TLS setup.
        http.setReuse(true);

        StreamString body;
        // A failed attempt closes its socket, so a retry opens a fresh connection.
        const bool reused = client.connected();
        unsigned long started = 0;
        int code = tryConnection(http, client, path, apiKey_, body, started);
        if (reused && code < 0)
        {
            body.remove(0);
            code = tryConnection(http, client, path, apiKey_, body, started);
        }

        if (code != HTTP_CODE_OK)
        {
            std::string message = (code > 0)
                                      ? "WMATA API returned HTTP " + std::to_string(code)
                                      : std::string("Connection failed: ") + HTTPClient::errorToString(code).c_str();
            if (code < 0)
            {
                const auto elapsed = millis() - started;
                const auto wifiStatus = WiFi.status();
                const auto rssi = wifiStatus == WL_CONNECTED ? std::to_string(WiFi.RSSI()) : "n/a";
                char tlsDescription[1]; // Only the numeric TLS error fits reliably in flash logs.
                const int tlsError = client.lastError(tlsDescription, sizeof(tlsDescription));

                char diagnostics[64];
                std::snprintf(diagnostics, sizeof(diagnostics), " ms=%lu wifi=%d rssi=%s tls=%d",
                              elapsed, static_cast<int>(wifiStatus), rssi.c_str(), tlsError);
                message += diagnostics;
            }
            throw std::runtime_error(message);
        }

        return body.length() == 0 ? std::string{} : std::string(body.c_str(), body.length());
    }
    // #endregion
}
