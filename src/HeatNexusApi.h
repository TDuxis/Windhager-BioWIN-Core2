#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "HeatNexusModel.h"

#if __has_include("HeatNexusCredentials.h")
#include "HeatNexusCredentials.h"
#else
// Windhager's default, for LAN compatibility testing only.
constexpr char HEATNEXUS_PASSWORD[] = "123";
#endif

// HTTP runs in its own task: a slow HTTP peer must not stall LON polling.
// The only shared application state is a small, protected value snapshot.
class HeatNexusApi {
    WebServer server{80};
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    float temperature = NAN;
    uint32_t observed = 0;
    bool seen = false;
    bool started = false;

    String value() {
        portENTER_CRITICAL(&mux);
        const float t = temperature;
        const uint32_t at = observed;
        const bool valid = seen;
        portEXIT_CRITICAL(&mux);
        char out[32];
        heatnexus::formatValue(out, sizeof out, t, valid, millis(), at);
        return String(out);
    }

    String identity() {
        // Stable synthetic gateway identity, not a claimed physical Neuron ID.
        char id[13];
        snprintf(id, sizeof id, "%012llx",
                 static_cast<unsigned long long>(ESP.getEfuseMac() & 0xffffffffffffULL));
        return String(id);
    }

    String node(bool functions) {
        String s = F("[{\"nodeId\":60,\"subnet\":1,\"group\":\"1\",\"name\":\"BioWIN\",\"neuronId\":\"");
        s += identity();
        s += F("\",\"programId\":\"90010014030A0551\",\"device\":{\"id\":1,\"name\":\"BioWIN\"}");
        if (functions)
            s += F(",\"functions\":[{\"fctId\":0,\"fctType\":9,\"lock\":false,\"name\":\"BioWIN\"}]");
        s += F("}]");
        return s;
    }

    String metadata() {
        String s = F("{\"OID\":\"/1/60/0/0/7/0\",\"groupNr\":0,\"memberNr\":7,\"name\":\"Kesseltemperatur Ist\",\"typeId\":14,\"subtypeId\":-1,\"unit\":\"°C\",\"unitId\":1,\"minValue\":\"-10.50\",\"maxValue\":\"95.50\",\"step\":\"0.01\",\"stepId\":0,\"writeProt\":true,\"value\":\"");
        s += value();
        s += F("\"}");
        return s;
    }

    void reply(int status, const String& body) {
        server.sendHeader("Cache-Control", "no-store");
        server.send(status, "application/json; charset=utf-8", body);
    }

    void dispatch() {
        if (!server.authenticate("USER", HEATNEXUS_PASSWORD)) {
            server.requestAuthentication(DIGEST_AUTH, "BioWIN gateway");
            return;
        }
        if (server.method() != HTTP_GET) {
            reply(405, F("{\"message\":\"Read only\"}"));
            return;
        }
        const String path = server.uri();
        if (path == "/api/1.0/lookup/1") reply(200, node(true));
        else if (path == "/api/1.0/nodes") reply(200, node(false));
        else if (path == "/api/1.0/info/deviceinfo")
            reply(200, F("{\"device\":\"BioWIN Core2 gateway\",\"version\":\"0.1.0\"}"));
        else if (path == "/api/1.0/lookup/1/60/0")
            reply(200, F("[{\"id\":155,\"count\":1}]"));
        else if (path == "/api/1.0/lookup/1/60/0/155") {
            if (server.hasArg("offset") && server.arg("offset").toInt() > 0) reply(200, "[]");
            else reply(200, String("[") + metadata() + "]");
        }
        else if (path == "/api/1.0/lookup/1/60/0/0/7/0") reply(200, metadata());
        else if (path == "/api/1.0/datapoint/1/60/0/0/7/0")
            reply(200, String("{\"value\":\"") + value() + "\"}");
        else reply(404, F("{\"message\":\"Not found\"}"));
    }

    static void run(void* arg) {
        auto* self = static_cast<HeatNexusApi*>(arg);
        self->server.onNotFound([self]() { self->dispatch(); });
        self->server.begin();
        for (;;) {
            if (WiFi.status() == WL_CONNECTED) self->server.handleClient();
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

public:
    void publish(float t, uint32_t at, bool valid) {
        portENTER_CRITICAL(&mux);
        temperature = t;
        observed = at;
        seen = valid;
        portEXIT_CRITICAL(&mux);
    }

    void beginIfConnected() {
        if (started || WiFi.status() != WL_CONNECTED || !HEATNEXUS_PASSWORD[0]) return;
        started = xTaskCreate(run, "heatnexus", 6144, this, 1, nullptr) == pdPASS;
        if (started) Serial.printf("HeatNexus API: http://%s/api/1.0/lookup/1\n",
                                  WiFi.localIP().toString().c_str());
    }
};
