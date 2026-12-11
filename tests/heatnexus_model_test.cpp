#include "../src/HeatNexusModel.h"
#include "../src/BioWinParameters.h"
#include <cassert>
#include <cstring>

int main() {
    char out[32];
    heatnexus::formatValue(out, sizeof out, 65.25);
    assert(!strcmp(out, "65.25"));
    heatnexus::formatValue(out, sizeof out, 0.0);
    assert(!strcmp(out, "0.00"));
    heatnexus::formatValue(out, sizeof out, 67.5, 1);
    assert(!strcmp(out, "67.5"));
    heatnexus::formatValue(out, sizeof out, 0, 0);
    assert(!strcmp(out, "0"));
    heatnexus::formatValue(out, sizeof out, NAN);
    assert(!strcmp(out, "-.-"));

    using heatnexus::Source;
    for (const auto& point : heatnexus::datapoints) {
        point.oid(out, sizeof out);
        assert(heatnexus::findDatapoint(out) == &point); // OIDs must be unique.
        if (point.source == Source::Nv) assert(heatnexus::pollsNv(point.nvIndex));
    }
    assert(heatnexus::findDatapoint("/1/60/0/0/7/0")->source == Source::Water);
    assert(heatnexus::findDatapoint("/1/60/0/0/9/0")->source == Source::Power);
    assert(heatnexus::findDatapoint("/1/60/0/0/11/0")->source == Source::Flue);
    assert(heatnexus::findDatapoint("/1/60/0/0/7/0/") == nullptr);
    unsigned advertised = 0;
    for (const unsigned id : heatnexus::menus) advertised += heatnexus::menuCount(id);
    assert(advertised == sizeof heatnexus::datapoints / sizeof *heatnexus::datapoints);
    assert(heatnexus::infoWinPhase(0x0800) == 1);
    assert(heatnexus::infoWinPhase(0x0502) == 8);
    assert(heatnexus::infoWinPhase(0x0503) == 8);
    assert(heatnexus::infoWinPhase(0x0501) == -1); // Not mapped until the InfoWIN phase is confirmed.
    assert(heatnexus::infoWinPhase(-1) == -1);

    biowin::Parameters parameters;
    const uint8_t bytes[] = {0x00, 0x7b};
    lon::Message reply{};
    reply.kind = lon::Kind::FetchReply;
    reply.key = 0x1b;
    reply.data = bytes;
    reply.len = sizeof bytes;
    parameters.observe(reply, 1000);
    const auto hours = parameters.number(0x1b, 1000);
    assert(hours.unit && hours.value == 123);
    assert(!parameters.number(0x1b, 181000).unit);
    assert(parameters.nextRead(0x1b, 1000, heatnexus::pollsNv) == 0x1c);
    assert(parameters.nextRead(0x1b, 181000, heatnexus::pollsNv) == 0x1b);
}
