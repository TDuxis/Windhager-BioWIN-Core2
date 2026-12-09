#include "MonitorWeb.h"
#include "MonitorPage.h"
#include "HeatNexusModel.h"
#include <Arduino.h>
#include <cJSON.h>
#include <cmath>
#include <freertos/task.h>

namespace {
bool addValue(cJSON* object, const char* name, float value) {
    return std::isfinite(value) ? cJSON_AddNumberToObject(object, name, value) != nullptr
                                : cJSON_AddNullToObject(object, name) != nullptr;
}

esp_err_t sendJson(httpd_req_t* request, cJSON* root, bool complete) {
    char* body = complete ? cJSON_PrintUnformatted(root) : nullptr;
    cJSON_Delete(root);
    if (!body) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t result = httpd_resp_sendstr(request, body);
    cJSON_free(body);
    return result;
}

void formatHeatNexusValue(char* value, size_t size, const heatnexus::Datapoint& point,
                         const MonitorData* snapshot, const biowin::Parameters& parameters,
                         const TfLunaReading& reading, uint32_t now) {
    using heatnexus::Source;
    double number = NAN;
    if (snapshot) {
        switch (point.source) {
            case Source::Water: number = snapshot->water; break;
            case Source::Flue: number = snapshot->flue; break;
            case Source::Power: number = snapshot->power; break;
            case Source::Alarm:
                if (snapshot->alarm >= 0) number = snapshot->alarm;
                break;
            case Source::Phase: {
                const int phase = heatnexus::infoWinPhase(snapshot->burnerCode);
                if (phase >= 0) number = phase;
                break;
            }
            case Source::Clock:
                if (snapshot->boilerTime[0]) {
                    snprintf(value, size, "%.5s", snapshot->boilerTime);
                    return;
                }
                break;
            case Source::Nv: {
                const auto cached = parameters.number(point.nvIndex, now);
                if (cached.unit) number = cached.value;
                break;
            }
            case Source::Feed: number = snapshot->feed; break;
            case Source::Pellets24h: number = snapshot->pellets; break;
            case Source::Coverage:
                if (std::isfinite(snapshot->pellets)) number = snapshot->coverage;
                break;
            case Source::BurnerState:
                if (snapshot->burnerCode >= 0) {
                    snprintf(value, size, "%s", snapshot->state);
                    return;
                }
                break;
            case Source::PelletHeight: case Source::PelletLevel: break;
        }
    }
    if (reading.available(now)) {
        if (point.source == Source::PelletHeight) number = reading.heightCm();
        if (point.source == Source::PelletLevel) number = reading.percent();
    }
    heatnexus::formatValue(value, size, number, point.decimals);
}

bool addHeatNexusMetadata(cJSON* object, const heatnexus::Datapoint& point) {
    char oid[24];
    point.oid(oid, sizeof oid);
    return cJSON_AddStringToObject(object, "OID", oid) &&
        cJSON_AddNumberToObject(object, "groupNr", point.group) &&
        cJSON_AddNumberToObject(object, "memberNr", point.member) &&
        cJSON_AddStringToObject(object, "name", point.name) &&
        cJSON_AddNumberToObject(object, "typeId", point.type) &&
        cJSON_AddNumberToObject(object, "subtypeId", point.subtype) &&
        cJSON_AddStringToObject(object, "unit", point.unit) &&
        cJSON_AddNumberToObject(object, "unitId", point.unitId) &&
        (!point.min || cJSON_AddStringToObject(object, "minValue", point.min)) &&
        (!point.max || cJSON_AddStringToObject(object, "maxValue", point.max)) &&
        (!point.step || cJSON_AddStringToObject(object, "step", point.step)) &&
        (!point.choices || cJSON_AddStringToObject(object, "enum", point.choices)) &&
        cJSON_AddNumberToObject(object, "stepId", 0) &&
        cJSON_AddBoolToObject(object, "writeProt", true);
}
}

bool MonitorWeb::begin(const MonitorData& snapshot, const biowin::Parameters& values, uint32_t now) {
    if (running()) return true;
    if (!lock) lock = xSemaphoreCreateMutex();
    if (!lock) return false;
    update(snapshot, values, now);

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 8;
    config.stack_size = 8192;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    if (httpd_start(&server, &config) != ESP_OK) return false;

    httpd_uri_t page = {};
    page.uri = "/";
    page.method = HTTP_GET;
    page.handler = servePage;
    page.user_ctx = this;
    httpd_uri_t status = page;
    status.uri = "/api/status";
    status.handler = serveStatus;
    httpd_uri_t alarms = page;
    alarms.uri = "/api/alarms";
    alarms.handler = serveAlarms;
    httpd_uri_t parameters = page;
    parameters.uri = "/api/parameters";
    parameters.handler = serveParameters;
    httpd_uri_t distance = page;
    distance.uri = "/distance";
    distance.handler = serveDistance;
    httpd_uri_t heat = page;
    heat.uri = "/api/1.0/*";
    heat.handler = serveHeatNexus;
    httpd_uri_t heatWrite = heat;
    heatWrite.method = HTTP_PUT;
    if (httpd_register_uri_handler(server, &heat) != ESP_OK ||
        httpd_register_uri_handler(server, &heatWrite) != ESP_OK ||
        httpd_register_uri_handler(server, &page) != ESP_OK ||
        httpd_register_uri_handler(server, &status) != ESP_OK ||
        httpd_register_uri_handler(server, &alarms) != ESP_OK ||
        httpd_register_uri_handler(server, &parameters) != ESP_OK ||
        httpd_register_uri_handler(server, &distance) != ESP_OK) {
        httpd_stop(server);
        server = nullptr;
        return false;
    }
    return true;
}

void MonitorWeb::update(const MonitorData& snapshot, const biowin::Parameters& values, uint32_t now) {
    // Drop a snapshot if the HTTP task is copying the previous one.
    if (xSemaphoreTake(lock, 0) != pdTRUE) return;
    data = snapshot;
    parameters = values;
    parametersAt = now;
    dataAt = xTaskGetTickCount();
    xSemaphoreGive(lock);
}

void MonitorWeb::updatePelletLevel(const TfLunaReading& reading) {
    portENTER_CRITICAL(&levelLock);
    level = reading;
    portEXIT_CRITICAL(&levelLock);
}

TfLunaReading MonitorWeb::readPelletLevel() {
    portENTER_CRITICAL(&levelLock);
    const TfLunaReading reading = level;
    portEXIT_CRITICAL(&levelLock);
    return reading;
}

bool MonitorWeb::parameterViewActive() const {
    const TickType_t lastRequest = parameterRequestAt.load();
    return lastRequest && xTaskGetTickCount() - lastRequest < pdMS_TO_TICKS(12000);
}

bool MonitorWeb::heatNexusActive() const {
    const TickType_t lastRequest = heatNexusRequestAt.load();
    return lastRequest && xTaskGetTickCount() - lastRequest < pdMS_TO_TICKS(300000);
}

bool MonitorWeb::read(MonitorData& snapshot, biowin::Parameters* values) const {
    if (xSemaphoreTake(lock, pdMS_TO_TICKS(20)) != pdTRUE) return false;
    const bool fresh = xTaskGetTickCount() - dataAt < pdMS_TO_TICKS(6000);
    if (fresh) {
        snapshot = data;
        if (values) *values = parameters;
    }
    xSemaphoreGive(lock);
    return fresh;
}

esp_err_t MonitorWeb::servePage(httpd_req_t* request) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    return httpd_resp_send(request, monitorPage, sizeof monitorPage - 1);
}

esp_err_t MonitorWeb::serveStatus(httpd_req_t* request) {
    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    MonitorData snapshot;
    if (!web.read(snapshot)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    }
    cJSON* root = cJSON_CreateObject();
    const TfLunaReading reading = web.readPelletLevel();
    const bool levelAvailable = reading.available(millis());
    char currentAlarm[96];
    if (snapshot.alarm > 0) alarmText(currentAlarm, sizeof currentAlarm, snapshot.alarm);
    const bool complete = root &&
        addValue(root, "water", snapshot.water) && addValue(root, "flue", snapshot.flue) &&
        addValue(root, "power", snapshot.power) && addValue(root, "feed", snapshot.feed) &&
        addValue(root, "pellets", snapshot.pellets) &&
        addValue(root, "pelletLevelCm", levelAvailable ? float(reading.distanceCm) : NAN) &&
        addValue(root, "pelletHeightCm", levelAvailable ? float(reading.heightCm()) : NAN) &&
        addValue(root, "pelletLevelPercent", levelAvailable ? float(reading.percent()) : NAN) &&
        cJSON_AddNumberToObject(root, "coverage", snapshot.coverage) &&
        cJSON_AddStringToObject(root, "state", snapshot.state) &&
        cJSON_AddNumberToObject(root, "alarm", snapshot.alarm) &&
        cJSON_AddStringToObject(root, "alarmText", snapshot.alarm > 0 ? currentAlarm : "") &&
        cJSON_AddBoolToObject(root, "wifi", snapshot.wifi) && cJSON_AddBoolToObject(root, "lon", snapshot.lon) &&
        cJSON_AddBoolToObject(root, "ntp", snapshot.ntp) && cJSON_AddBoolToObject(root, "storage", snapshot.storage) &&
        cJSON_AddStringToObject(root, "storageStatus", snapshot.storageStatus) &&
        cJSON_AddBoolToObject(root, "clockVerified", snapshot.clockVerified) &&
        cJSON_AddStringToObject(root, "ssid", snapshot.ssid) &&
        cJSON_AddStringToObject(root, "time", snapshot.time) &&
        cJSON_AddStringToObject(root, "boilerTime", snapshot.boilerTime) &&
        cJSON_AddStringToObject(root, "clockStatus", snapshot.clockStatus) &&
        cJSON_AddStringToObject(root, "txStatus", snapshot.txStatus) &&
        cJSON_AddNumberToObject(root, "goodFrames", snapshot.goodFrames) &&
        cJSON_AddNumberToObject(root, "badFrames", snapshot.badFrames) &&
        cJSON_AddNumberToObject(root, "sentFrames", snapshot.sentFrames) &&
        cJSON_AddStringToObject(root, "version", snapshot.version) &&
        cJSON_AddStringToObject(root, "buildDate", snapshot.buildDate);
    return sendJson(request, root, complete);
}

esp_err_t MonitorWeb::serveDistance(httpd_req_t* request) {
    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    const TfLunaReading reading = web.readPelletLevel();
    const uint32_t now = millis();
    char distance[8] = "null";
    if (reading.available(now)) snprintf(distance, sizeof distance, "%u", unsigned(reading.distanceCm));

    // Match the old sketch's String(temperature, 1) and keep the Dallas field for Home Assistant.
    char temperature[16];
    dtostrf(reading.temperatureC, 3, 1, temperature);
    char body[192];
    snprintf(body, sizeof body,
             "{\"distance_cm\":%s,\"strength\":%u,\"temperature_c\":%s,\"ow_temp_c\":null,"
             "\"lidar_present\":%s,\"fresh\":%s,\"last_update_ms\":%lu}",
             distance, unsigned(reading.strength), temperature, reading.present(now) ? "true" : "false",
             reading.fresh(now) ? "true" : "false", static_cast<unsigned long>(reading.updatedAt));
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body);
}

esp_err_t MonitorWeb::serveAlarms(httpd_req_t* request) {
    MonitorData snapshot;
    if (!static_cast<MonitorWeb*>(request->user_ctx)->read(snapshot)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Alarms unavailable");
    }
    cJSON* list = cJSON_CreateArray();
    bool complete = list != nullptr;
    for (unsigned i = 0; complete && i < snapshot.alarmCount; ++i) {
        const auto& alarm = snapshot.alarms[i];
        char text[96], start[24], end[24];
        alarmText(text, sizeof text, alarm.code);
        stamp(start, sizeof start, alarm.start);
        if (alarm.end) stamp(end, sizeof end, alarm.end);
        cJSON* entry = cJSON_CreateObject();
        complete = entry && cJSON_AddStringToObject(entry, "text", text) &&
            cJSON_AddStringToObject(entry, "start", start) &&
            cJSON_AddStringToObject(entry, "end", alarm.end ? end : "") &&
            cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
    }
    return sendJson(request, list, complete);
}

esp_err_t MonitorWeb::serveParameters(httpd_req_t* request) {
    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    biowin::Parameters values;
    uint32_t now = 0;
    if (xSemaphoreTake(web.lock, pdMS_TO_TICKS(20)) != pdTRUE) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Parameters unavailable");
    }
    const TickType_t ticks = xTaskGetTickCount();
    const bool fresh = ticks - web.dataAt < pdMS_TO_TICKS(6000);
    if (fresh) {
        now = web.parametersAt;
        values = web.parameters;
    }
    xSemaphoreGive(web.lock);
    if (!fresh) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Parameters unavailable");
    web.parameterRequestAt.store(ticks);

    cJSON* list = cJSON_CreateArray();
    bool complete = list != nullptr;
    for (unsigned i = 0; complete && i < biowin::PARAMETER_COUNT; ++i) {
        const auto& parameter = biowin::bioWin322Parameters[i];
        const auto& value = values.values[i];
        cJSON* entry = cJSON_CreateObject();
        char text[64];
        biowin::formatParameter(text, sizeof text, parameter.type, value);
        complete = entry && cJSON_AddNumberToObject(entry, "index", parameter.index) &&
            cJSON_AddStringToObject(entry, "name", parameter.name) &&
            (value.fresh(now) ? cJSON_AddStringToObject(entry, "value", text)
                              : cJSON_AddNullToObject(entry, "value")) &&
            cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
    }
    return sendJson(request, list, complete);
}

esp_err_t MonitorWeb::serveHeatNexus(httpd_req_t* request) {
    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    if (!web.digest.authenticate(request)) return ESP_OK;
    if (request->method != HTTP_GET) {
        httpd_resp_set_status(request, "405 Method Not Allowed");
        return httpd_resp_sendstr(request, "Read only");
    }
    String path(request->uri);
    const int query = path.indexOf('?');
    if (query >= 0) path = path.substring(0, query);
    String body;
    if (path == "/api/1.0/lookup/1" || path == "/api/1.0/nodes") {
        char id[13];
        snprintf(id, sizeof id, "%012llx",
                 static_cast<unsigned long long>(ESP.getEfuseMac() & 0xffffffffffffULL));
        body = String("[{\"nodeId\":60,\"subnet\":1,\"group\":\"1\",\"name\":\"BioWIN\",\"neuronId\":\"") + id +
               "\",\"programId\":\"90010014030A0551\",\"device\":{\"id\":1,\"name\":\"BioWIN\"}";
        if (path == "/api/1.0/lookup/1")
            body += ",\"functions\":[{\"fctId\":0,\"fctType\":9,\"lock\":false,\"name\":\"BioWIN\"}]";
        body += "}]";
    } else if (path == "/api/1.0/info/deviceinfo") {
        body = "{\"device\":\"BioWIN Core2 gateway\",\"version\":\"0.2.0\"}";
    } else {
        return web.serveHeatNexusValues(request, path.c_str());
    }
    httpd_resp_set_type(request, "application/json; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body.c_str());
}

esp_err_t MonitorWeb::serveHeatNexusValues(httpd_req_t* request, const char* path) {
    constexpr char functionPath[] = "/api/1.0/lookup/1/60/0";
    if (strcmp(path, functionPath) == 0) {
        heatNexusRequestAt.store(xTaskGetTickCount());
        cJSON* list = cJSON_CreateArray();
        bool complete = list != nullptr;
        for (const unsigned id : heatnexus::menus) {
            if (!complete) break;
            cJSON* entry = cJSON_CreateObject();
            complete = entry && cJSON_AddNumberToObject(entry, "id", id) &&
                cJSON_AddNumberToObject(entry, "count", heatnexus::menuCount(id)) &&
                cJSON_AddItemToArray(list, entry);
            if (!complete) cJSON_Delete(entry);
        }
        return sendJson(request, list, complete);
    }

    unsigned menu = 0;
    for (const unsigned id : heatnexus::menus) {
        char candidate[32];
        snprintf(candidate, sizeof candidate, "%s/%u", functionPath, id);
        if (strcmp(path, candidate) == 0) {
            menu = id;
            break;
        }
    }

    constexpr char lookupPrefix[] = "/api/1.0/lookup";
    constexpr char datapointPrefix[] = "/api/1.0/datapoint";
    const bool metadata = strncmp(path, lookupPrefix, sizeof lookupPrefix - 1) == 0;
    char query[96] = {};
    if (httpd_req_get_url_query_str(request, query, sizeof query) != ESP_OK) query[0] = 0;
    const heatnexus::Datapoint* point = nullptr;
    if (!menu) {
        if (metadata) {
            point = heatnexus::findDatapoint(path + sizeof lookupPrefix - 1);
        } else if (strncmp(path, datapointPrefix, sizeof datapointPrefix - 1) == 0) {
            point = heatnexus::findDatapoint(path + sizeof datapointPrefix - 1);
        } else if (strcmp(path, "/api/1.0/object") == 0) {
            char oid[24];
            if (httpd_query_key_value(query, "OID", oid, sizeof oid) == ESP_OK) {
                point = heatnexus::findDatapoint(oid);
                if (point && point->source != heatnexus::Source::BurnerState) point = nullptr;
            }
        }
        if (!point) return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Not found");
    }

    heatNexusRequestAt.store(xTaskGetTickCount());
    MonitorData data;
    biowin::Parameters parameters;
    const MonitorData* snapshot = read(data, &parameters) ? &data : nullptr;
    const TfLunaReading reading = readPelletLevel();
    const uint32_t now = millis();
    const auto fill = [&](cJSON* entry, const heatnexus::Datapoint& item) {
        char value[32];
        formatHeatNexusValue(value, sizeof value, item, snapshot, parameters, reading, now);
        return entry && (!metadata || addHeatNexusMetadata(entry, item)) &&
            cJSON_AddStringToObject(entry, "value", value);
    };

    if (point) {
        cJSON* entry = cJSON_CreateObject();
        return sendJson(request, entry, fill(entry, *point));
    }

    char argument[16];
    long offset = 0;
    unsigned limit = 10;
    if (httpd_query_key_value(query, "offset", argument, sizeof argument) == ESP_OK)
        offset = strtol(argument, nullptr, 10);
    if (httpd_query_key_value(query, "count", argument, sizeof argument) == ESP_OK) {
        const long count = strtol(argument, nullptr, 10);
        if (count == -1) limit = heatnexus::menuCount(menu);
        else if (count > 0 && count < long(limit)) limit = unsigned(count);
    }
    unsigned index = 0, written = 0;
    cJSON* list = cJSON_CreateArray();
    bool complete = list != nullptr;
    for (const auto& item : heatnexus::datapoints) {
        if (!complete || written == limit) break;
        if (item.menu != menu || long(index++) < offset) continue;
        cJSON* entry = cJSON_CreateObject();
        complete = fill(entry, item) && cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
        ++written;
    }
    return sendJson(request, list, complete);
}
