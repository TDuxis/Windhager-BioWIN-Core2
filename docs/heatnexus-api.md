# HeatNexus API

The gateway uses the MonitorWeb ESP-IDF HTTP server, snapshot and mDNS name
from release v1.0.0. The `/api/1.0/*` routes require Digest authentication.
All datapoints are read-only. Missing and stale values return `"-.-"`.

The neuron ID comes from the gateway MAC. Function type 9 and the standard
OIDs come from the [BioWIN fixture](https://github.com/xIceTea/HeatNexus/blob/main/tests/daten/anlagen/biowin-1403.json),
[BioWIN datapoint catalogue](https://github.com/xIceTea/HeatNexus/blob/main/custom_components/heatnexus/geraete/biowin.py)
and [HeatNexus API documentation](https://xicetea.github.io/HeatNexus/ANLEITUNG).

## Datapoints

The OIDs below are relative to `/1/60/0`. Use the full OID under
`/api/1.0/datapoint` for the live value and under `/api/1.0/lookup` for
metadata. The lookup at `/1/60/0` lists menus and counts.

| OID suffix | Value |
| --- | --- |
| `0/7/0`, `0/9/0`, `0/11/0` | Boiler temperature, power and flue gas temperature |
| `2/0/0`, `2/1/0`, `2/72/0` | Alarm code (0 = no active alarm), matching InfoWIN phase and boiler time |
| `0/8/0`, `0/45/0`, `1/7/0` | Return temperature, combustion chamber temperature and boiler setpoint |
| `2/80/0`, `2/81/0`, `20/61/0` | Burner starts, operating hours and hours until cleaning |
| `23/89/0` | Exhaust fan speed |
| `240/1/0` to `240/3/0` | Pellet feed rate, estimated use over 24 hours and data coverage |
| `240/4/0`, `240/5/0` | TF-Luna pellet height and fill percentage |
| `240/6/0` | Core2 burner status text, also at `/api/1.0/object?OID=/1/60/0/240/6/0` |
| `240/7/0` | Remaining pellet mass reported by the boiler |

Group 240 contains Core2-specific values. HeatNexus treats OIDs outside its
catalogue as factory-level datapoints and may display them as
`Datenpunkt 240/<member>`. Enable that level and the individual entities
to display them in HeatNexus. The TF-Luna level is also in `/api/status`.

The InfoWIN phase is mapped where the PMX state has a matching meaning.
The Core2 status text is also available for states without a confirmed
InfoWIN equivalent.

On BioWIN 3.22, authenticated HeatNexus polling keeps the additional
NV reads active. They use the existing LON scheduler with at most one
request per second. A datapoint needs a valid and fresh reply to show a value.

## LON module discovery

Core2 records the sender of valid frames on its configured LON domain and
subnet as soon as it starts. Open **System** on the Core2 web page and select
**Sök LON-moduler** to start a sweep. With transmission enabled and the bus
active, Core2 sends
[Query Status](https://downloads.echelon.com/support/documentation/manuals/routers/078-0018-01H_LonWorks_Router_Users_Guide.pdf#page=110)
to unheard addresses in that subnet. Probes share the boiler's existing
scheduler, with at least 2.5 seconds between module probes. One sweep can take
several minutes. The system page shows progress and the list of detected nodes.

The `/api/lon/nodes` page lists the sources heard, their last activity,
whether they answered Query Status and their program ID when known.
`complete` means the address sweep finished. A module can still be offline,
on another subnet or silent to these requests.

During the sweep Core2 attempts Query ID on detected peers. It is read-only and an installed
node may require its respond-to-query bit to have already been enabled.
Core2 leaves that bit alone and can also learn IDs from responses addressed
to other controllers.

Once the sweep is done, run `heatnexus.rediscover`. All heard
peers are listed by `/api/1.0/lookup/1` and `/api/1.0/nodes` on the configured
subnet. Enable **Read values from the LON bus** in HeatNexus options for generic LON
devices. The gateway's read-only node-number entity may need enabling in
Home Assistant. It helps locate modules whose type is still unknown.

Identified UML variants are advertised as heating circuits, with outdoor
and flow temperatures, flow setpoint, pump and mixer signal. Identified
B-PLM+ variants are advertised as buffers with the top sensor. These
mappings use [Windhager XIFs in LonScan v0.4.2](https://github.com/g3gg0/LonScan/releases/tag/v0.4.2).
An observed program ID selects the exact profile. `LON_MODULES` in `Config.h`
also records the addresses for this installation from the
[BioWIN 3.22 and InfoWIN 2.50 bus trace](https://www.mikrocontroller.net/topic/353671#6952926):
2 WVF, 10 UML C1 and 90 InfoWIN. The UML C1 fallback uses the LonScan V3.51
profile. The outdoor temperature and flow setpoint are also read passively
from the installation’s recorded selectors, `0x00` and `0x10`. During and
after a manual sweep, Core2 polls the UML temperatures, pump and mixer signal.
HeatNexus requests for those values also start targeted reads without a sweep.
The mixer value is the controller's command. `/api/lon/nodes` reports whether
the name came from the installation configuration or an observed program ID.

Bench test using release's PlatformIO environment:
- Check http://biowin-core2.local/ and /distance before and after upload.
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/lookup/1
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/lookup/1/60/0/155
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/datapoint/1/60/0/0/7/0
- Compare `/api/1.0/lookup/1/60/0/156` with the web overview, in particular
  `/api/1.0/datapoint/1/60/0/0/11/0` for flue gas temperature.
- Check 401 without auth, 404 unknown OID, 405 authenticated PUT.
- Run the `heatnexus.rediscover` action in Home Assistant and check the new
  entities. An entity may be disabled if its value was missing during discovery.

Local include/HeatNexusCredentials.h may define constexpr char
HEATNEXUS_PASSWORD[] = "your-long-password"; empty disables new API.
Default 123 is for local compatibility testing only. No TLS or replay
tracking; nonce rotates after five minutes. Do not expose to internet.
Host test: c++ -std=c++11 -Wall -Wextra -Werror tests/heatnexus_model_test.cpp -o /tmp/heatnexus_test && /tmp/heatnexus_test
