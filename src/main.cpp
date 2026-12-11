#include "FirmwareVersion.h" // Core2-programmets Git-version, genereras av PlatformIO.
#include <M5Unified.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <esp_ota_ops.h>
#if __has_include("OTACredentials.h")
#include "OTACredentials.h"
#else
constexpr char OTA_PASSWORD[] = "";
#endif
constexpr char OTA_HOSTNAME[] = "biowin-core2";
bool otaStarted = false;
#include <PubSubClient.h>
#include <LittleFS.h>
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <time.h>
#include <esp_sntp.h>
#include <atomic>
#include <math.h>
#include <cstring>
#include "Config.h"
#include "Protocol.h"
#include "Bus.h"
#include "ActiveLon.h"
#include "HeatNexusModel.h"
#include "MonitorWeb.h"
#include "ScreenIdle.h"
#include "StorageInit.h"
#include "TfLuna.h"
Bus bus;Bus* Bus::instance=nullptr;
MonitorWeb web;
TfLuna pelletSensor;
ScreenIdle screenIdle;
biowin::Listener boiler(DOMAIN, BOILER_SUBNET, BOILER_NODE, BOILER_PROFILE);
biowin::ActiveLon activeLon({BOILER_NODE, SOURCE_NODE, DOMAIN, BOILER_SUBNET, 1});
lon::Discovery lonDiscovery({BOILER_NODE, SOURCE_NODE, DOMAIN, BOILER_SUBNET, 1});
biowin::Parameters parameters;
WiFiClient net;PubSubClient mqtt(net);bool storageOK=false;
const char* storageStatus = "Lagring: ej startad";
struct Value{float v=NAN;uint32_t ms=0;void set(float x){v=x;ms=millis();}bool fresh(uint32_t age=30000)const{return isfinite(v)&&uint32_t(millis()-ms)<age;}} water,flue,power,feed,fault;
char state[24]="--";uint32_t stateAt=0;bool stateSeen=false,busOK=false;
int burnerCode = -1;
struct Minute{uint32_t id;float kg;uint16_t sec;};Minute minutes[1440]={};
AlarmHistory alarmHistory;
bool confirmFormat=false;
int page=0,scroll=0;uint32_t lastDisplayCheck=0,lastAlarmSave=0,lastSample=0,lastMqtt=0,lastConnect=0;
uint32_t boilerSeconds=0, boilerTimeAt=0, autoAttemptAt=0;
bool boilerTimeSeen=false;
int autoPeriod=-1;
std::atomic<bool> ntpSynced{false};
uint32_t nowEpoch(){time_t t=time(nullptr);return t>1700000000?t:0;}
void alarmUpdate(uint16_t code) {
    fault.set(code);
    if (alarmHistory.active != code) alarmHistory.update(code, nowEpoch());
}
void updateBoilerClock(const uint8_t* data, uint32_t now) {
    boilerSeconds = unsigned(data[4]) * 3600 + unsigned(data[5]) * 60 + data[6];
    boilerTimeAt = now;
    boilerTimeSeen = true;
}

bool localClock(biowin::ClockStamp& stamp, int* period = nullptr) {
    if (!ntpSynced.load()) return false;
    const time_t epoch = nowEpoch();
    tm local;
    if (!epoch || !localtime_r(&epoch, &local)) return false;
    const int year = local.tm_year + 1900;
    stamp = {{uint8_t(year >> 8), uint8_t(year), uint8_t(local.tm_mon + 1),
              uint8_t(local.tm_mday), uint8_t(local.tm_hour), uint8_t(local.tm_min), uint8_t(local.tm_sec)}};
    if (period) *period = 2 * (local.tm_year * 366 + local.tm_yday) + (local.tm_isdst > 0);
    return biowin::validClock(stamp.bytes, sizeof stamp.bytes);
}
uint32_t lastValidLonAt=0;
bool validLonSeen=false;
constexpr uint32_t LON_ACTIVITY_TIMEOUT_MS=30000;
bool lonActive(){return validLonSeen && uint32_t(millis()-lastValidLonAt)<LON_ACTIVITY_TIMEOUT_MS;}
void updateStatus(const biowin::Reading& reading, uint32_t now) {
    const uint8_t* data = reading.data;
    burnerCode = !reading.displayState && reading.len == 2 ? lon::be(data) : -1;
    if (reading.displayState) {
        snprintf(state, sizeof state, "Status %c%c %u", isPrintable(data[0]) ? data[0] : '?',
                 isPrintable(data[1]) ? data[1] : '?', unsigned(data[3]));
    } else if (reading.len != 2 || !biowin::formatBurnerState(state, sizeof state, lon::be(data))) {
        const size_t prefixLength = snprintf(state, sizeof state, "Okänd: ");
        const size_t shown = reading.len < 5 ? reading.len : 5;
        for (size_t i = 0; i < shown; ++i) {
            const size_t offset = prefixLength + 2 * i;
            snprintf(state + offset, sizeof state - offset, "%02X", unsigned(data[i]));
        }
        if (reading.len > shown) strcat(state, "...");
    }
    stateAt = now;
    stateSeen = true;
}

void receive(const uint8_t* frame, size_t length) {
    const uint32_t now = millis();
    lastValidLonAt = now; // Bus::poll calls receive only for CRC-valid frames.
    validLonSeen = true;
    lon::Message message;
    size_t payload;
    if (length >= 2 && lon::readHeader(frame, length - 2, message, payload))
        lonDiscovery.track(message, now);
    if (!lon::parse(frame, length, message)) return;
    lonDiscovery.observe(message, now);
    if (BOILER_PROFILE == biowin::Profile::BioWin322 && message.domain == DOMAIN &&
        message.source == BOILER_NODE && message.sourceSubnet == BOILER_SUBNET) {
        parameters.observe(message, now);
    }

    if (bus.canTransmit()) {
        biowin::ClockStamp stamp;
        const bool syncBusy = activeLon.clockBusy();
        activeLon.observe(message, now, syncBusy && localClock(stamp) ? &stamp : nullptr);
    }

    biowin::Reading reading;
    if (!boiler.observe(message, now, reading)) return;
    using biowin::Signal;
    switch (reading.signal) {
        case Signal::Water: water.set(reading.value); break;
        case Signal::Flue: flue.set(reading.value); break;
        case Signal::Power: power.set(reading.value); break;
        case Signal::Feed: feed.set(reading.value); break;
        case Signal::Fault: alarmUpdate(uint16_t(reading.value)); break;
        case Signal::State: updateStatus(reading, now); break;
        case Signal::Clock: updateBoilerClock(reading.data, now); break;
        case Signal::Count: break;
    }
}
constexpr char STORAGE_LABEL[] = "spiffs";
constexpr char ALARM_FILE[] = "/alarms.bin";
constexpr char ALARM_TEMP_FILE[] = "/alarms.tmp";
constexpr uint32_t LEGACY_STORAGE_MAGIC = 0x42495731;
constexpr uint32_t ALARM_STORAGE_MAGIC = 0x42494131;

const esp_partition_t* storagePartition() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
                                    STORAGE_LABEL);
}

bool mountStorage() {
    return LittleFS.begin(false, "/littlefs", 10, STORAGE_LABEL);
}

bool formatStorage(const esp_partition_t& partition) {
    if (storageOK) {
        LittleFS.end();
        if (esp_littlefs_mounted(STORAGE_LABEL)) {
            storageStatus = "Lagring: kunde ej stängas";
            return false;
        }
    }
    const esp_err_t formatted = esp_littlefs_format_partition(&partition);
    storageOK = mountStorage();
    if (formatted != ESP_OK) {
        Serial.printf("LittleFS format failed: %s\n", esp_err_to_name(formatted));
        storageStatus = "Lagring: formatering misslyckades";
        return false;
    }
    storageStatus = storageOK ? "Lagring OK (formaterad)" : "Lagring: LittleFS startfel";
    return true;
}

const char* startStorage() {
    const auto* partition = storagePartition();
    if (!partition) return "Lagring: partition saknas";

    storageOK = mountStorage();
    if (storageOK) return "Lagring OK";
    if (partition->encrypted) return "Lagring: krypterad partition";

    const auto contents = storage::inspect(partition->size, [&](size_t offset, uint8_t* data, size_t length) {
        return esp_partition_read_raw(partition, offset, data, length) == ESP_OK;
    });
    if (contents == storage::Contents::Data) return "Lagring: innehåller data";
    if (contents == storage::Contents::Unreadable) return "Lagring: flash kan ej läsas";
    const bool formatted = formatStorage(*partition);
    return formatted && storageOK ? "Lagring OK (initierad)" : storageStatus;
}

struct StoreHeader{uint32_t magic,head,count;int32_t active;};
bool readAlarms(const char* path, AlarmHistory& loaded, bool legacy) {
    File file = LittleFS.open(path, "r");
    // Older versions stored the pellets minute buckets before the alarm entries.
    const size_t offset = sizeof(StoreHeader) + (legacy ? sizeof minutes : 0);
    if (!file || file.size() != offset + sizeof loaded.entries) return false;
    StoreHeader header;
    if (file.read(reinterpret_cast<uint8_t*>(&header), sizeof header) != sizeof header ||
        header.magic != (legacy ? LEGACY_STORAGE_MAGIC : ALARM_STORAGE_MAGIC) ||
        header.head >= ALARM_CAPACITY || header.count > ALARM_CAPACITY ||
        header.active < -1 || header.active > UINT16_MAX) return false;
    if (!file.seek(offset) || file.read(reinterpret_cast<uint8_t*>(loaded.entries), sizeof loaded.entries)
                            != sizeof loaded.entries) return false;
    loaded.head = header.head;
    loaded.count = header.count;
    loaded.active = header.active;
    if (loaded.active > 0 && (!loaded.count || loaded.newest(0).code != loaded.active ||
                              loaded.newest(0).end)) return false;
    return true;
}

void loadAlarms() {
    AlarmHistory loaded;
    if (readAlarms(ALARM_FILE, loaded, false) || readAlarms("/state.bin", loaded, true) ||
        readAlarms("/state.bak", loaded, true)) alarmHistory = loaded;
}

void saveAlarms() {
    if (!storageOK || !alarmHistory.dirty) return;
    lastAlarmSave = millis();
    File file = LittleFS.open(ALARM_TEMP_FILE, "w");
    if (!file) return;
    const StoreHeader header = {ALARM_STORAGE_MAGIC, alarmHistory.head, alarmHistory.count, alarmHistory.active};
    const bool written = file.write(reinterpret_cast<const uint8_t*>(&header), sizeof header) == sizeof header &&
        file.write(reinterpret_cast<const uint8_t*>(alarmHistory.entries), sizeof alarmHistory.entries)
            == sizeof alarmHistory.entries;
    file.close();
    if (!written) return;
    AlarmHistory saved;
    if (readAlarms(ALARM_TEMP_FILE, saved, false) &&
        saved.head == alarmHistory.head && saved.count == alarmHistory.count &&
        saved.active == alarmHistory.active &&
        !std::memcmp(saved.entries, alarmHistory.entries, sizeof saved.entries) &&
        LittleFS.rename(ALARM_TEMP_FILE, ALARM_FILE)) alarmHistory.dirty = false;
}

void sample(){uint32_t ms=millis();if(uint32_t(ms-lastSample)<1000)return;uint32_t dt=ms-lastSample;lastSample=ms;uint32_t t=nowEpoch();if(!t||!feed.fresh()||dt>2000)return;uint32_t id=t/60;auto &b=minutes[id%1440];if(b.id!=id)b={id,0,0};if(b.sec<60){b.kg+=feed.v*dt/3600000.f;b.sec++;}}
float total(unsigned &coverage){coverage=0;float kg=0;uint32_t t=nowEpoch();if(!t)return NAN;uint32_t id=t/60;for(auto &b:minutes)if(b.id<=id&&id-b.id<1440){kg+=b.kg;coverage+=b.sec;}return kg;}
void doBus() {
    bus.poll(receive);
    if (!bus.canTransmit()) return;
    const uint32_t now = millis();
    biowin::ClockStamp stamp;
    int period;
    const bool timeValid = localClock(stamp, &period);
    const bool active = lonActive();
    if (active && web.takeLonScanRequest()) lonDiscovery.startScan();
    if (AUTO_CLOCK && active && timeValid && !activeLon.clockBusy() &&
        (period != autoPeriod || (!activeLon.clockOK() && now - autoAttemptAt >= 1800000))) {
        activeLon.queueClock();
        autoPeriod = period;
        autoAttemptAt = now;
    }
    const auto fresh = [now](biowin::Signal signal) {
        constexpr uint32_t age = 15000;
        using biowin::Signal;
        switch (signal) {
            case Signal::Water: return water.fresh(age);
            case Signal::Flue: return flue.fresh(age);
            case Signal::Power: return power.fresh(age);
            case Signal::Feed: return feed.fresh(age);
            case Signal::Fault: return fault.fresh(age);
            case Signal::State: return stateSeen && now - stateAt < age;
            case Signal::Clock: return boilerTimeSeen && now - boilerTimeAt < age;
            default: return false;
        }
    };
    activeLon.poll(now, active, timeValid ? &stamp : nullptr, boiler, fresh,
                   [](const uint8_t* frame, size_t length) { return bus.send(frame, length); },
                   [now](unsigned start) {
                       if (BOILER_PROFILE != biowin::Profile::BioWin322) return -1;
                       if (web.parameterViewActive()) return parameters.nextRead(start, now);
                       if (web.heatNexusActive()) return parameters.nextRead(start, now, heatnexus::pollsNv);
                       return -1;
                   }, &lonDiscovery, web.moduleReadActive());
}

const char* clockStatus() {
    using Stage = biowin::ActiveLon::ClockStage;
    switch (activeLon.clockStage()) {
        case Stage::Queued: return "Klocka: väntar på NTP";
        case Stage::CheckTime: return "Klocka: läser pannans tid";
        case Stage::CheckBinding: return "Klocka: kontrollerar bindning";
        case Stage::Write: return "Klocka: skickar lokal tid";
        case Stage::ReadBack: return "Klocka: läser tillbaka";
        case Stage::Current: return "Klocka: redan rätt";
        case Stage::Verified: return "Klocka: ställd och verifierad";
        case Stage::TimedOut: return "Klocka: ingen giltig läsning";
        case Stage::InvalidBinding: return "Klocka: tidsingång ej bekräftad";
        case Stage::Unverified: return "Klocka: skrivning ej verifierad";
        default: return "Klocka: väntar på synk";
    }
}

const char* txStatus() {
    return bus.canTransmit() ? "TX aktiv" : !busOK ? "LON: startfel" :
           ENABLE_TX ? "TX: startfel" : "TX spärrad i Config.h";
}

bool boilerStateFresh(uint32_t now) { return stateSeen && now - stateAt < 30000; }

const char* boilerState() { return boilerStateFresh(millis()) ? state : "Status okänd"; }

int activeAlarm() { return fault.fresh() ? alarmHistory.active : -1; }

bool formatBoilerTime(char* buffer, size_t length) {
    const uint32_t elapsed = millis() - boilerTimeAt;
    if (!boilerTimeSeen || elapsed >= 30000) return false;
    const unsigned seconds = (boilerSeconds + elapsed / 1000) % 86400;
    snprintf(buffer, length, "%02u:%02u:%02u", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    return true;
}

bool formatLocalTime(char* buffer, size_t length) {
    const time_t epoch = nowEpoch();
    tm local;
    if (!epoch || !localtime_r(&epoch, &local)) return false;
    return strftime(buffer, length, "%H:%M", &local) != 0;
}

void formatWifiIp(char (&address)[16]) {
    address[0] = '\0';
    if (WiFi.status() != WL_CONNECTED) return;
    const IPAddress ip = WiFi.localIP();
    if (uint32_t(ip)) {
        snprintf(address, sizeof address, "%u.%u.%u.%u",
                 unsigned(ip[0]), unsigned(ip[1]), unsigned(ip[2]), unsigned(ip[3]));
    }
}

void webLoop() {
    if (WiFi.status() != WL_CONNECTED) return;
    static uint32_t updatedAt = 0;
    static bool advertised = false;
    const uint32_t now = millis();
    if (updatedAt && now - updatedAt < (web.running() ? 1000u : 5000u)) return;
    updatedAt = now;

    MonitorData snapshot{};
    snapshot.water = water.fresh() ? water.v : NAN;
    snapshot.flue = flue.fresh() ? flue.v : NAN;
    snapshot.power = power.fresh() ? power.v : NAN;
    snapshot.feed = feed.fresh() ? feed.v : NAN;
    unsigned coverage;
    const float kg = total(coverage);
    snapshot.pellets = coverage ? kg : NAN;
    snapshot.coverage = coverage / 864;
    snapshot.alarm = activeAlarm();
    snapshot.burnerCode = boilerStateFresh(now) ? burnerCode : -1;
    snapshot.txStatus = txStatus();
    snapshot.clockStatus = clockStatus();
    snapshot.version = BIOWIN_SW_VERSION;
    snapshot.buildDate = __DATE__;
    snprintf(snapshot.state, sizeof snapshot.state, "%s", boilerState());
    formatLocalTime(snapshot.time, sizeof snapshot.time);
    formatBoilerTime(snapshot.boilerTime, sizeof snapshot.boilerTime);
    const String ssid = WiFi.SSID();
    snprintf(snapshot.ssid, sizeof snapshot.ssid, "%s", ssid.c_str());
    formatWifiIp(snapshot.ipAddress);
    snapshot.wifi = true;
    snapshot.lon = lonActive();
    snapshot.lonTx = bus.canTransmit();
    snapshot.ntp = ntpSynced.load();
    snapshot.storage = storageOK;
    snapshot.storageStatus = storageStatus;
    snapshot.clockVerified = activeLon.clockOK();
    snapshot.goodFrames = bus.good;
    snapshot.badFrames = bus.bad;
    snapshot.sentFrames = bus.txCount;
    snapshot.alarmCount = alarmHistory.count;
    for (unsigned i = 0; i < snapshot.alarmCount; ++i) {
        snapshot.alarms[i] = alarmHistory.newest(i);
    }

    if (web.running()) web.update(snapshot, parameters, lonDiscovery, now);
    else if (!web.begin(snapshot, parameters, lonDiscovery, now)) {
        Serial.println("Web server start failed");
        return;
    }
    if (!advertised && (otaStarted || MDNS.begin(OTA_HOSTNAME))) {
        advertised = MDNS.addService("http", "tcp", 80);
        if (advertised) Serial.printf("Web ready: http://%s.local\n", OTA_HOSTNAME);
    }
}

class SwedishDisplayFont final : public lgfx::GLCDfont {
public:
    SwedishDisplayFont() : GLCDfont(lgfx::fonts::Font0) {}

    size_t drawChar(lgfx::LGFXBase* gfx, int32_t x, int32_t y, uint16_t code,
                    const lgfx::TextStyle* style, lgfx::FontMetrics* metrics,
                    int32_t& filledX) const override {
        // M5GFX decodes UTF-8 before drawing. Font0 stores these glyphs in CP437 order.
        switch (code) {
            case u'Ä': code = 0x8e; break;
            case u'Å': code = 0x8f; break;
            case u'Ö': code = 0x99; break;
            case u'ä': code = 0x84; break;
            case u'å': code = 0x86; break;
            case u'ö': code = 0x94; break;
        }
        return GLCDfont::drawChar(gfx, x, y, code, style, metrics, filledX);
    }
};

void textAt(lgfx::LGFXBase &d,int x,int y,const char*s,uint16_t c=0xffff,int size=1){d.setTextSize(size);d.setTextColor(c);d.setCursor(x,y);d.print(s);}
constexpr uint16_t UI_BG=0x10c3,UI_PANEL=0x2145,UI_WHITE=0xffff,UI_GREY=0xbdf7,UI_GREEN=0x6f91,UI_BLUE=0x6e9f,UI_ORANGE=0xfd46,UI_RED=0xf986;
void tile(lgfx::LGFXBase &d,int x,int y,const char*title,const Value &v,const char*unit,uint16_t c){d.fillRoundRect(x,y,151,45,5,UI_PANEL);textAt(d,x+7,y+5,title,UI_GREY);char b[32];if(v.fresh())snprintf(b,sizeof b,"%.1f %s",v.v,unit);else strcpy(b,"--");textAt(d,x+7,y+20,b,c,2);}
void draw(lgfx::LGFXBase &d){
 static const SwedishDisplayFont font;
 d.setFont(&font);
 d.fillScreen(UI_BG);char b[96];textAt(d,6,5,"BioWIN Exklusiv",UI_WHITE,2);textAt(d,190,8,WiFi.status()==WL_CONNECTED?"WiFi":"--",UI_GREEN);textAt(d,225,8,lonActive()?"LON":"--",lonActive()?UI_GREEN:UI_GREY);if(!formatLocalTime(b,sizeof b))strcpy(b,"--:--");textAt(d,280,8,b);d.drawFastHLine(0,23,320,UI_PANEL);
 if (page == 0) {
    textAt(d,7,30,boilerState(),UI_GREEN,2);
    if (power.fresh()) snprintf(b,sizeof b,"%.0f%%",power.v);
    else strcpy(b,"--%");
    textAt(d,260,30,b,UI_GREEN,2);
    d.fillRect(7,50,306,5,UI_PANEL);
    if (power.fresh()) d.fillRect(7,50,(int)(306*power.v/100),5,UI_GREEN);
    tile(d,5,59,"Panntemperatur",water,"C",UI_BLUE);
    tile(d,164,59,"Rökgastemperatur",flue,"C",UI_ORANGE);
    unsigned cov;
    const float kg = total(cov);
    Value sum;
    if (cov) sum.set(kg);
    tile(d,5,107,"Pellets 24h (beräkn.)",sum,"kg",UI_WHITE);
    tile(d,164,107,"Pellets beräkn.",feed,"kg/h",UI_WHITE);
    snprintf(b,sizeof b,"Datatäckning %u%%",cov/864);
    textAt(d,8,154,b,UI_GREY);
    const auto& level = pelletSensor.reading();
    const bool levelAvailable = level.available(millis());
    const unsigned percent = levelAvailable ? level.percent() : 0;
    d.fillRoundRect(5,165,310,17,4,UI_PANEL);
    if (levelAvailable) snprintf(b,sizeof b,"Pelletsnivå %u cm (%u %%)",level.heightCm(),percent);
    else strcpy(b,"Pelletsnivå --");
    textAt(d,9,170,b,levelAvailable ? UI_WHITE : UI_GREY);
    d.fillRect(195,171,111,5,UI_BG);
    if (percent) d.fillRect(195,171,111*percent/100,5,UI_GREEN);
    const int alarm = activeAlarm();
    if (alarm < 0) strcpy(b,"Larmstatus okänd");
    else if (!alarm) strcpy(b,"Inga aktiva larm");
    else alarmText(b,sizeof b,alarm);
    d.fillRoundRect(5,186,310,24,4,alarmHistory.active>0?0x7800:UI_PANEL);
    d.setTextSize(1);
    b[d.textLength(b,302)] = '\0';
    textAt(d,9,194,b,alarmHistory.active>0?UI_WHITE:UI_GREEN);
 }
 else if(page==1){textAt(d,7,29,"Larmlogg (tryck / för att bläddra)",UI_GREY);for(int i=0;i<3;i++){unsigned off=scroll+i;if(off>=alarmHistory.count)break;const auto& a=alarmHistory.newest(off);int y=46+i*51;d.fillRoundRect(5,y,310,48,4,UI_PANEL);alarmText(b,sizeof b,a.code);textAt(d,10,y+4,b,a.end?UI_WHITE:UI_RED);char s[24],f[24];stamp(s,sizeof s,a.start);stamp(f,sizeof f,a.end);snprintf(b,sizeof b,"%s - %s",s,a.end?f:"aktivt");textAt(d,10,y+21,b,UI_GREY);}}
 else {textAt(d,8,30,txStatus(),bus.canTransmit()?UI_GREEN:UI_ORANGE);snprintf(b,sizeof b,"CRC OK: %lu  Fel: %lu  TX: %lu",(unsigned long)bus.good,(unsigned long)bus.bad,(unsigned long)bus.txCount);textAt(d,8,48,b);textAt(d,8,66,ntpSynced.load()?"NTP: tid giltig":"NTP: väntar på tid");
  char clock[9];
  if(formatBoilerTime(clock,sizeof clock))snprintf(b,sizeof b,"Panna: %s",clock);else strcpy(b,"Panna: ingen återläsning");
  textAt(d,8,84,b);textAt(d,8,102,clockStatus(),activeLon.clockOK()?UI_GREEN:UI_ORANGE);textAt(d,8,120,storageStatus,storageOK?UI_GREEN:UI_ORANGE);
  const String ssid = WiFi.SSID();
  if (ssid.length()) {
    snprintf(b,sizeof b,"WiFi: %s",ssid.c_str());
    textAt(d,8,136,b,UI_GREEN);
  } else {
    textAt(d,8,136,"WiFi: ej ansluten",UI_ORANGE);
  }
  char ipAddress[16];
  formatWifiIp(ipAddress);
  snprintf(b,sizeof b,"IP: %s",ipAddress[0]?ipAddress:"ej tilldelad");textAt(d,8,148,b,UI_WHITE);
  snprintf(b,sizeof b,"SW: %s  Build: %s",BIOWIN_SW_VERSION,__DATE__);textAt(d,8,158,b,UI_WHITE);
  if(confirmFormat){
    textAt(d,8,168,"Raderar filer i lagringspartitionen",UI_ORANGE);
    d.fillRoundRect(5,182,151,27,5,0x7800);textAt(d,13,191,"Radera och formatera",UI_WHITE);
    d.fillRoundRect(164,182,151,27,5,UI_PANEL);textAt(d,172,191,"Avbryt",UI_WHITE);
  }else{
    d.fillRoundRect(5,170,151,36,5,UI_PANEL);textAt(d,13,183,"Synka pannans klocka",bus.canTransmit()?UI_WHITE:UI_GREY);
    d.fillRoundRect(164,170,151,36,5,UI_PANEL);textAt(d,172,183,"Formatera lagring",UI_WHITE);
  }}
 const char* tabs[]={"Översikt","Larmlogg","System"};for(int i=0;i<3;i++){d.fillRect(i*107,214,106,26,page==i?0x3a6a:UI_PANEL);textAt(d,i*107+10,223,tabs[i],UI_WHITE);}}
void updateDisplay(bool force = false) {
  auto &display = M5.Display;
  static M5Canvas frames[2];
  static const bool buffered = [&display] {
    for (auto &frame : frames) {
      frame.setPsram(true);
      frame.setColorDepth(16);
      if (!frame.createSprite(display.width(), display.height())) {
        for (auto &allocated : frames) allocated.deleteSprite();
        return false;
      }
    }
    return true;
  }();

  if (!buffered) {
    draw(display);
    return;
  }

  static int nextFrame = 0;
  static bool firstFrame = true;
  auto &frame = frames[nextFrame];
  const auto &previous = frames[1 - nextFrame];
  draw(frame);
  const size_t bytes = size_t(frame.width()) * frame.height() * sizeof(uint16_t);
  if (!force && !firstFrame && std::memcmp(frame.getBuffer(), previous.getBuffer(), bytes) == 0) return;

  frame.pushSprite(&display, 0, 0);
  nextFrame = 1 - nextFrame;
  firstFrame = false;
}

void requestStorageFormat() {
    const auto* partition = storagePartition();
    if (!partition) storageStatus = "Lagring: partition saknas";
    else if (partition->encrypted) storageStatus = "Lagring: krypterad partition";
    else {
        storageStatus = "Lagring: formaterar...";
        updateDisplay();
        if (formatStorage(*partition)) {
            alarmHistory = AlarmHistory{};
            fault = Value{};
            scroll = 0;
        }
    }
    Serial.println(storageStatus);
}

void publish(const char*key,const char*value){char topic[100];snprintf(topic,sizeof topic,"%s/%s",MQTT_BASE,key);mqtt.publish(topic,value,true);}
void pubVal(const char*k,const Value&v){char b[32];if(v.fresh())snprintf(b,sizeof b,"%.2f",v.v);else strcpy(b,"unknown");publish(k,b);}
void mqttLoop(){if(!MQTT_HOST[0]||WiFi.status()!=WL_CONNECTED)return;uint32_t ms=millis();if(!mqtt.connected()){if(ms-lastConnect<15000)return;lastConnect=ms;char id[32];snprintf(id,sizeof id,"biowin-%08lx",(unsigned long)ESP.getEfuseMac());mqtt.connect(id,MQTT_USER,MQTT_PASSWORD);return;}mqtt.loop();if(ms-lastMqtt<10000)return;lastMqtt=ms;pubVal("water_c",water);pubVal("flue_c",flue);pubVal("power_pct",power);pubVal("feed_kg_h",feed);pubVal("fault",fault);publish("status",stateSeen&&ms-stateAt<30000?state:"unknown");unsigned cov;float kg=total(cov);char b[32];if(cov)snprintf(b,sizeof b,"%.3f",kg);else strcpy(b,"unknown");publish("pellets_24h_kg",b);snprintf(b,sizeof b,"%u",cov/864);publish("coverage_pct",b);}
// The Core2 starts in landscape with its touch buttons below the display.
void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  storageStatus = startStorage();
  Serial.println(storageStatus);
  if (storageOK) loadAlarms();
  for (const auto& module : LON_MODULES) lonDiscovery.bindModule(module);
  busOK = bus.begin();
  Serial1.setRxBufferSize(2048);
  Serial1.begin(115200, SERIAL_8N1, TF_LUNA_RX_PIN, TF_LUNA_TX_PIN);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);          // stäng av modem-sleep
  WiFi.setAutoReconnect(true);
  if (WIFI_SSID[0]) WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  sntp_set_time_sync_notification_cb([](timeval*){ntpSynced.store(true);});
  configTzTime(TZ_RULE, "se.pool.ntp.org", "pool.ntp.org");
  mqtt.setServer(MQTT_HOST,MQTT_PORT);
  mqtt.setSocketTimeout(1);
  lastDisplayCheck = lastSample = millis();
  screenIdle.start(lastDisplayCheck);
  updateDisplay();
}
void otaLoop() {
  if (WiFi.status() != WL_CONNECTED || strlen(OTA_PASSWORD) < 12) return;
  if (!otaStarted) {
    if (!esp_ota_get_next_update_partition(nullptr)) {
      static bool warned = false;
      if (!warned) { Serial.println("OTA disabled: no update partition"); warned = true; }
      return;
    }
    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.onStart([]() {
      if (ArduinoOTA.getCommand() == U_FLASH) saveAlarms();
      Serial.println("OTA start");
    });
    ArduinoOTA.onEnd([]() { Serial.println("OTA complete"); });
    ArduinoOTA.onError([](ota_error_t error) { Serial.printf("OTA error: %u\n", unsigned(error)); });
    ArduinoOTA.begin();
    otaStarted = true;
    Serial.printf("OTA ready: %s (%s)\n", OTA_HOSTNAME, WiFi.localIP().toString().c_str());
  }
  ArduinoOTA.handle();
}

void loop() {
  if (web.restartDue()) {
    if (storageOK && alarmHistory.dirty) saveAlarms();
    ESP.restart();
    return;
  }
  otaLoop();
  M5.update();
  doBus();
  // HardwareSerial::read uses a zero timeout. Limit work per pass to keep LON responsive.
  uint8_t lidarBytes[64];
  const size_t lidarCount = Serial1.read(lidarBytes, sizeof lidarBytes);
  if (pelletSensor.update(lidarBytes, lidarCount, millis())) web.updatePelletLevel(pelletSensor.reading());
  sample();
  const uint32_t ms = millis();
  if (storageOK && alarmHistory.dirty && ms-lastAlarmSave >= 1000) saveAlarms();
  auto touch = M5.Touch.getDetail();
  const bool touched = touch.wasPressed();
  const auto screenEvent = screenIdle.update(ms, touched || M5.BtnA.wasPressed() ||
                                              M5.BtnB.wasPressed() || M5.BtnC.wasPressed() ||
                                              M5.BtnPWR.wasPressed());
  if (screenEvent == ScreenIdle::Event::Sleep) {
    confirmFormat = false;
    M5.Display.sleep();
  } else if (screenEvent == ScreenIdle::Event::Wake) {
    M5.Display.wakeup();
    updateDisplay(true);
    lastDisplayCheck = ms;
  }
  const bool pressed = touched && screenEvent == ScreenIdle::Event::Pressed;
  if (pressed) {
    if (touch.y >= 214) {
      page = min(2, touch.x / 107);
      scroll = 0;
      confirmFormat = false;
    } else if (page == 1) {
      if (touch.x < 160) scroll = max(0, scroll - 3);
      else scroll = min(max(0, (int)alarmHistory.count - 1), scroll + 3);
    } else if (page == 2) {
      if (confirmFormat && touch.y >= 182 && touch.y < 209) {
        if (touch.x >= 5 && touch.x < 156) {
          confirmFormat = false;
          requestStorageFormat();
        } else if (touch.x >= 164 && touch.x < 315) {
          confirmFormat = false;
        }
      } else if (!confirmFormat && touch.y >= 170 && touch.y < 206) {
        if (touch.x >= 164 && touch.x < 315) confirmFormat = true;
        else if (touch.x >= 5 && touch.x < 156 && bus.canTransmit()) activeLon.queueClock();
      }
    }
  }

  mqttLoop();
  webLoop();
  if (!screenIdle.sleeping() && (pressed || ms-lastDisplayCheck >= 1000)) {
    updateDisplay();
    lastDisplayCheck = ms;
  }
  delay(1);
}
