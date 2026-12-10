#include "MonitorWeb.h"
#include "Config.h"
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

bool addModuleFunction(cJSON* functions, unsigned id, int type, const char* name) {
    cJSON* entry = cJSON_CreateObject();
    const bool added = entry && cJSON_AddNumberToObject(entry, "fctId", id) &&
        cJSON_AddNumberToObject(entry, "fctType", type) &&
        cJSON_AddStringToObject(entry, "name", name) &&
        cJSON_AddBoolToObject(entry, "lock", false) && cJSON_AddItemToArray(functions, entry);
    if (!added) cJSON_Delete(entry);
    return added;
}

esp_err_t sendMenuList(httpd_req_t* request, unsigned menu, unsigned count) {
    cJSON* list = cJSON_CreateArray();
    cJSON* entry = cJSON_CreateObject();
    const bool complete = list && entry && cJSON_AddNumberToObject(entry, "id", menu) &&
        cJSON_AddNumberToObject(entry, "count", count) && cJSON_AddItemToArray(list, entry);
    if (!complete) cJSON_Delete(entry);
    return sendJson(request, list, complete);
}

struct MenuPage { long offset; unsigned limit; };

MenuPage menuPage(httpd_req_t* request, unsigned count) {
    char query[96], argument[16];
    MenuPage page{0, 10};
    if (httpd_req_get_url_query_str(request, query, sizeof query) != ESP_OK) return page;
    if (httpd_query_key_value(query, "offset", argument, sizeof argument) == ESP_OK)
        page.offset = strtol(argument, nullptr, 10);
    if (httpd_query_key_value(query, "count", argument, sizeof argument) == ESP_OK) {
        const long requested = strtol(argument, nullptr, 10);
        if (requested == -1) page.limit = count;
        else if (requested > 0 && requested < long(page.limit)) page.limit = unsigned(requested);
    }
    return page;
}
}

bool MonitorWeb::begin(const MonitorData& snapshot, const biowin::Parameters& values,
                       const lon::Discovery& discovery, uint32_t now) {
    if (running()) return true;
    if (!lock) lock = xSemaphoreCreateMutex();
    if (!lock) return false;
    update(snapshot, values, discovery, now);

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 10;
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
    httpd_uri_t lonNodes = page;
    lonNodes.uri = "/api/lon/nodes";
    lonNodes.handler = serveLonNodes;
    httpd_uri_t lonScan = page;
    lonScan.uri = "/api/lon/scan";
    lonScan.method = HTTP_POST;
    lonScan.handler = startLonScan;
    httpd_uri_t restart = page;
    restart.uri = "/api/restart";
    restart.method = HTTP_POST;
    restart.handler = requestRestart;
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
        httpd_register_uri_handler(server, &distance) != ESP_OK ||
        httpd_register_uri_handler(server, &lonNodes) != ESP_OK ||
        httpd_register_uri_handler(server, &lonScan) != ESP_OK ||
        httpd_register_uri_handler(server, &restart) != ESP_OK) {
        httpd_stop(server);
        server = nullptr;
        return false;
    }
    return true;
}

void MonitorWeb::update(const MonitorData& snapshot, const biowin::Parameters& values,
                        const lon::Discovery& discovery, uint32_t now) {
    // Drop a snapshot if the HTTP task is copying the previous one.
    if (xSemaphoreTake(lock, 0) != pdTRUE) return;
    data = snapshot;
    parameters = values;
    for (unsigned address = 1; address <= lon::lastNode; ++address)
        nodes[address] = discovery.node(address);
    scannedThrough = discovery.scannedThrough();
    scanComplete = discovery.scanComplete();
    if (scanComplete) {
        auto expected = ScanRequest::Running;
        scanRequest.compare_exchange_strong(expected, ScanRequest::Idle);
    }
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

bool MonitorWeb::moduleReadActive() const {
    const TickType_t lastRequest = moduleRequestAt.load();
    return lastRequest && xTaskGetTickCount() - lastRequest < pdMS_TO_TICKS(300000);
}

bool MonitorWeb::takeLonScanRequest() {
    auto expected = ScanRequest::Queued;
    return scanRequest.compare_exchange_strong(expected, ScanRequest::Running);
}

bool MonitorWeb::restartDue() const {
    const TickType_t requested = restartRequestedAt.load();
    return requested && xTaskGetTickCount() - requested >= pdMS_TO_TICKS(1500);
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

bool MonitorWeb::readNode(unsigned address, lon::NodeInfo& node) const {
    if (xSemaphoreTake(lock, pdMS_TO_TICKS(20)) != pdTRUE) return false;
    node = nodes[address];
    xSemaphoreGive(lock);
    return true;
}

esp_err_t MonitorWeb::servePage(httpd_req_t* request) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    return httpd_resp_send(request, monitorPage, sizeof monitorPage - 1);
}

esp_err_t MonitorWeb::requestRestart(httpd_req_t* request) {
    char host[80], origin[96];
    constexpr char scheme[] = "http://";
    if (request->content_len ||
        httpd_req_get_hdr_value_str(request, "Host", host, sizeof host) != ESP_OK ||
        httpd_req_get_hdr_value_str(request, "Origin", origin, sizeof origin) != ESP_OK ||
        strncmp(origin, scheme, sizeof scheme - 1) || strcmp(origin + sizeof scheme - 1, host))
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid restart request");

    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    if (!web.digest.authenticate(request)) return ESP_OK;

    httpd_resp_set_status(request, "202 Accepted");
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t result = httpd_resp_sendstr(request, restartPage);
    if (result == ESP_OK && !web.restartRequestedAt.load())
        web.restartRequestedAt.store(xTaskGetTickCount());
    return result;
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
        cJSON_AddStringToObject(root, "ipAddress", snapshot.ipAddress) &&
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
    if (path == "/api/1.0/lookup/1" || path == "/api/1.0/nodes") {
        return web.serveHeatNexusNodes(request, path == "/api/1.0/lookup/1");
    }
    if (path == "/api/1.0/info/deviceinfo") {
        httpd_resp_set_type(request, "application/json; charset=utf-8");
        httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        return httpd_resp_sendstr(request, "{\"device\":\"BioWIN Core2 gateway\",\"version\":\"0.3.0\"}");
    }
    heatnexus::PeerPath peer;
    if (heatnexus::parsePeerPath(path.c_str(), peer) && peer.node != 60)
        return web.serveHeatNexusPeer(request, peer);
    return web.serveHeatNexusValues(request, path.c_str());
}

esp_err_t MonitorWeb::serveLonNodes(httpd_req_t* request) {
    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    if (xSemaphoreTake(web.lock, pdMS_TO_TICKS(20)) != pdTRUE)
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "LON nodes unavailable");
    const auto scan = web.scanRequest.load();
    const unsigned progress = scan == ScanRequest::Queued ? 0 : web.scannedThrough;
    const bool finished = scan == ScanRequest::Idle && web.scanComplete;
    const bool canScan = web.data.lon && web.data.lonTx;
    xSemaphoreGive(web.lock);

    cJSON* root = cJSON_CreateObject();
    cJSON* list = root ? cJSON_AddArrayToObject(root, "nodes") : nullptr;
    bool complete = list && cJSON_AddNumberToObject(root, "domain", DOMAIN) &&
        cJSON_AddNumberToObject(root, "subnet", BOILER_SUBNET) &&
        cJSON_AddNumberToObject(root, "scannedThrough", progress) &&
        cJSON_AddBoolToObject(root, "canScan", canScan) &&
        cJSON_AddBoolToObject(root, "scanning", scan != ScanRequest::Idle) &&
        cJSON_AddBoolToObject(root, "complete", finished);
    for (unsigned address = 1; complete && address <= lon::lastNode; ++address) {
        lon::NodeInfo peer;
        if (!web.readNode(address, peer)) {
            complete = false;
            break;
        }
        if (!peer.frames) continue;
        const char* name = peer.name();
        if (address == BOILER_NODE) name = "BioWIN";
        const char* identity = peer.program ? "program-id" : name ? "installation" : "unknown";
        char program[17], neuron[13];
        snprintf(program, sizeof program, "%016llX", static_cast<unsigned long long>(peer.program));
        snprintf(neuron, sizeof neuron, "%012llx", static_cast<unsigned long long>(peer.neuron));
        cJSON* entry = cJSON_CreateObject();
        const bool programAdded = entry && (peer.program
            ? cJSON_AddStringToObject(entry, "programId", program) != nullptr
            : cJSON_AddNullToObject(entry, "programId") != nullptr);
        complete = programAdded && cJSON_AddStringToObject(entry, "name", name ? name : "Okänd LON-nod") &&
            cJSON_AddStringToObject(entry, "identitySource", identity) &&
            (!peer.neuron || cJSON_AddStringToObject(entry, "neuronId", neuron)) &&
            cJSON_AddNumberToObject(entry, "nodeId", address) &&
            cJSON_AddNumberToObject(entry, "frames", peer.frames) &&
            cJSON_AddNumberToObject(entry, "lastSeenMs", uint32_t(millis() - peer.seenAt)) &&
            cJSON_AddBoolToObject(entry, "statusReply", peer.statusReply) &&
            cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
    }
    return sendJson(request, root, complete);
}

esp_err_t MonitorWeb::startLonScan(httpd_req_t* request) {
    char command[2];
    // A cross-origin form cannot send this header. CORS is disabled.
    if (request->content_len ||
        httpd_req_get_hdr_value_str(request, "X-BioWIN-Scan", command, sizeof command) != ESP_OK ||
        strcmp(command, "1") != 0)
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "Invalid scan request");

    auto& web = *static_cast<MonitorWeb*>(request->user_ctx);
    if (xSemaphoreTake(web.lock, pdMS_TO_TICKS(20)) != pdTRUE)
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "LON nodes unavailable");
    const bool canScan = web.data.lon && web.data.lonTx &&
        xTaskGetTickCount() - web.dataAt < pdMS_TO_TICKS(6000);
    if (canScan) {
        auto expected = ScanRequest::Idle;
        web.scanRequest.compare_exchange_strong(expected, ScanRequest::Queued);
    }
    xSemaphoreGive(web.lock);
    if (!canScan) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "LON transmission unavailable");
    }
    httpd_resp_set_status(request, "202 Accepted");
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, "{\"scanning\":true}");
}

esp_err_t MonitorWeb::serveHeatNexusNodes(httpd_req_t* request, bool functions) {
    const uint64_t gateway = ESP.getEfuseMac() & 0xffffffffffffULL;
    const auto addNode = [functions](cJSON* list, unsigned address, const char* name, uint64_t identity,
                                    uint64_t program, int function, bool boiler) {
        char id[13], programId[17];
        snprintf(id, sizeof id, "%012llx", static_cast<unsigned long long>(identity));
        snprintf(programId, sizeof programId, "%016llX", static_cast<unsigned long long>(program));
        cJSON* entry = cJSON_CreateObject();
        cJSON* device = entry ? cJSON_AddObjectToObject(entry, "device") : nullptr;
        bool complete = device && cJSON_AddNumberToObject(device, "id", 1) &&
            cJSON_AddStringToObject(device, "name", name) &&
            cJSON_AddNumberToObject(entry, "nodeId", address) &&
            cJSON_AddNumberToObject(entry, "subnet", BOILER_SUBNET) &&
            cJSON_AddStringToObject(entry, "group", "1") &&
            cJSON_AddStringToObject(entry, "name", name) &&
            cJSON_AddStringToObject(entry, "neuronId", id) &&
            (!program || cJSON_AddStringToObject(entry, "programId", programId));
        if (complete && functions) {
            cJSON* list = cJSON_AddArrayToObject(entry, "functions");
            complete = list && (function < 0 || addModuleFunction(list, 0, function, name)) &&
                (boiler || addModuleFunction(list, 32, -1, "NV's"));
        }
        complete = complete && cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
        return complete;
    };

    cJSON* list = cJSON_CreateArray();
    bool complete = list && addNode(list, 60, "BioWIN", gateway, 0x90010014030A0551ULL, 9, true);
    for (unsigned address = 1; complete && address <= lon::lastNode; ++address) {
        if (address == BOILER_NODE || address == 60) continue;
        lon::NodeInfo peer;
        if (!readNode(address, peer)) {
            complete = false;
            break;
        }
        if (!peer.frames) continue;
        const auto* profile = peer.profile();
        const char* peerName = peer.name();
        char name[24];
        snprintf(name, sizeof name, "%s %u", peerName ? peerName : "LON-nod", address);
        // Keep Home Assistant's device ID stable when a peer is later identified.
        const uint64_t id = ((gateway ^ 0x020000000000ULL) & 0xffffffffff00ULL) | address;
        complete = addNode(list, address, name, id, peer.program, profile ? profile->function : -1, false);
    }
    return sendJson(request, list, complete);
}

esp_err_t MonitorWeb::serveHeatNexusPeer(httpd_req_t* request, const heatnexus::PeerPath& route) {
    using Kind = heatnexus::PeerPath::Kind;
    lon::NodeInfo peer;
    if (!readNode(route.node, peer))
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "LON node unavailable");
    if (!peer.frames || route.node == BOILER_NODE)
        return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Not found");

    if (route.function == 32) {
        if (route.kind == Kind::Menus) return sendMenuList(request, 0, 1);
        if (route.group || route.member)
            return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Not found");
        if (route.kind == Kind::Menu && menuPage(request, 1).offset > 0) {
            cJSON* list = cJSON_CreateArray();
            return sendJson(request, list, list != nullptr);
        }
        cJSON* entry = cJSON_CreateObject();
        char value[8];
        snprintf(value, sizeof value, "%u", route.node);
        bool complete = entry && cJSON_AddStringToObject(entry, "value", value);
        if (complete && route.kind != Kind::Value) {
            char oid[24];
            snprintf(oid, sizeof oid, "/1/%u/32/0/0/0", route.node);
            complete = cJSON_AddStringToObject(entry, "OID", oid) &&
                cJSON_AddNumberToObject(entry, "nvIndex", 0) &&
                cJSON_AddStringToObject(entry, "nvName", "Core2 LON-nod") &&
                cJSON_AddStringToObject(entry, "snvtName", "SNVT_count") &&
                cJSON_AddNumberToObject(entry, "typeId", 4) &&
                cJSON_AddBoolToObject(entry, "writeProt", true);
        }
        if (route.kind != Kind::Menu) return sendJson(request, entry, complete);
        cJSON* list = cJSON_CreateArray();
        const bool added = complete && list && cJSON_AddItemToArray(list, entry);
        if (!added) cJSON_Delete(entry);
        return sendJson(request, list, added);
    }

    const auto* profile = peer.profile();
    if (!profile || profile->function < 0)
        return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Not found");
    moduleRequestAt.store(xTaskGetTickCount());
    const bool mixer = profile->function == 14;
    const auto* points = mixer ? heatnexus::mixerPoints : heatnexus::bufferPoints;
    const unsigned count = mixer ? lon::moduleValues : 1;
    if (route.kind == Kind::Menus) return sendMenuList(request, 155, count);

    const uint32_t now = millis();
    const auto fill = [&](cJSON* entry, unsigned i) {
        if (!entry) return false;
        const auto& point = points[i];
        const auto& sample = peer.values[i];
        char value[32], oid[24];
        heatnexus::formatValue(value, sizeof value, sample.fresh(now) ? sample.value : NAN, point.decimals);
        if (!cJSON_AddStringToObject(entry, "value", value)) return false;
        if (route.kind == Kind::Value) return true;
        snprintf(oid, sizeof oid, "/1/%u/0/%u/%u/0", route.node, point.group, point.member);
        return cJSON_AddStringToObject(entry, "OID", oid) &&
            cJSON_AddNumberToObject(entry, "groupNr", point.group) &&
            cJSON_AddNumberToObject(entry, "memberNr", point.member) &&
            cJSON_AddStringToObject(entry, "name", point.name) &&
            cJSON_AddNumberToObject(entry, "typeId", point.type) &&
            cJSON_AddNumberToObject(entry, "subtypeId", -1) &&
            cJSON_AddNumberToObject(entry, "unitId", point.unitId) &&
            cJSON_AddStringToObject(entry, "unit", point.unit) &&
            cJSON_AddBoolToObject(entry, "writeProt", true);
    };
    if (route.kind == Kind::Menu && route.group == 155) {
        const auto page = menuPage(request, count);
        cJSON* list = cJSON_CreateArray();
        bool complete = list != nullptr;
        unsigned written = 0;
        for (unsigned i = 0; complete && i < count && written < page.limit; ++i) {
            if (long(i) < page.offset) continue;
            cJSON* entry = cJSON_CreateObject();
            complete = fill(entry, i) && cJSON_AddItemToArray(list, entry);
            if (!complete) cJSON_Delete(entry);
            ++written;
        }
        return sendJson(request, list, complete);
    }
    if (route.kind != Kind::Menu) {
        for (unsigned i = 0; i < count; ++i) {
            if (points[i].group != route.group || points[i].member != route.member) continue;
            cJSON* entry = cJSON_CreateObject();
            return sendJson(request, entry, fill(entry, i));
        }
    }
    return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Not found");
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

    const auto page = menuPage(request, heatnexus::menuCount(menu));
    unsigned index = 0, written = 0;
    cJSON* list = cJSON_CreateArray();
    bool complete = list != nullptr;
    for (const auto& item : heatnexus::datapoints) {
        if (!complete || written == page.limit) break;
        if (item.menu != menu || long(index++) < page.offset) continue;
        cJSON* entry = cJSON_CreateObject();
        complete = fill(entry, item) && cJSON_AddItemToArray(list, entry);
        if (!complete) cJSON_Delete(entry);
        ++written;
    }
    return sendJson(request, list, complete);
}
