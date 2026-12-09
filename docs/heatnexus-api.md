# HeatNexus compatibility prototype (step 1)

Read-only HTTP API for the configured BioWIN 3.22 / node 60. No changes
to LON TX or clock settings. The gateway exposes one live, already decoded
value; it does not invent boiler status, measurements or other devices.
A missing or stale (30 s) temperature returns "-.-". Node identity is a
synthetic stable gateway identifier derived from its ESP32 MAC.

Sources: [HeatNexus API](https://github.com/xIceTea/HeatNexus/blob/main/docs/_includes/API.md),
[1403 fixture](https://github.com/xIceTea/HeatNexus/blob/main/tests/daten/anlagen/biowin-1403.json),
[BioWIN function type 9](https://github.com/xIceTea/HeatNexus/blob/main/custom_components/heatnexus/geraete/biowin.py).
The fixture has a hidden boiler function; this prototype deliberately
advertises it explicitly for discovery. The menu 155 and OID
/1/60/0/0/7/0 use the fixture's temperature metadata.

## Bench test
1. Build/upload the existing m5stack-core2 PlatformIO environment.
2. Connect Wi-Fi using existing local credentials. The serial monitor
   prints the API URL once the HTTP task starts.
3. From a LAN terminal, replace IP with the gateway IP:
   `curl --digest -u USER:123 http://IP/api/1.0/lookup/1`
   `curl --digest -u USER:123 http://IP/api/1.0/lookup/1/60/0/155`
   `curl --digest -u USER:123 http://IP/api/1.0/datapoint/1/60/0/0/7/0`
4. Check unauthenticated GET returns 401, unknown OID 404, authenticated
   PUT 405, no LON value "-.-", and live temperature matches the display.
5. Add HeatNexus manually using the IP and USER/password. Full discovery
   may probe unsupported endpoints; they intentionally return 404.
   Home Assistant compatibility is not yet verified.

Default password 123 is only for local testing. To override, create local
include/HeatNexusCredentials.h with
`constexpr char HEATNEXUS_PASSWORD[] = "your-long-password";`
(use an empty string to disable the API). Do not expose port 80 to the
internet. Digest is authentication, not encryption. No mDNS/DHCP discovery
emulation, writes, or other datapoints in this prototype.

Host test: `c++ -std=c++11 -Wall -Wextra -Werror tests/heatnexus_model_test.cpp -o /tmp/heatnexus_test && /tmp/heatnexus_test`.
