# HeatNexus API prototype, based on release v1.0.0

Base commit b40ad8297d895f4285151107319be29846bcc675. Uses existing MonitorWeb ESP-IDF HTTP server,
snapshot and mDNS name; no second server. Existing routes /, /distance,
/api/status, /api/alarms and /api/parameters are unchanged. Only the new
/api/1.0/* namespace requires Digest authentication. GET supports one
live temperature, unknown/stale snapshot gives "-.-"; PUT is refused.
Synthetic neuron ID is derived from the gateway MAC. Advertised function
type 9 and OID /1/60/0/0/7/0, type 14, menu 155 are based on
https://github.com/xIceTea/HeatNexus/blob/main/tests/daten/anlagen/biowin-1403.json
and https://github.com/xIceTea/HeatNexus/blob/main/docs/_includes/API.md .
The function is advertised explicitly even though that fixture hides it.

Bench test using release's PlatformIO environment:
- Check http://biowin-core2.local/ and /distance before and after upload.
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/lookup/1
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/lookup/1/60/0/155
- curl --digest -u USER:123 http://biowin-core2.local/api/1.0/datapoint/1/60/0/0/7/0
- Check 401 without auth, 404 unknown OID, 405 authenticated PUT.
- Add HeatNexus manually with IP and USER/password; actual discovery unverified.

Local include/HeatNexusCredentials.h may define constexpr char
HEATNEXUS_PASSWORD[] = "your-long-password"; empty disables new API.
Default 123 is for local compatibility testing only. No TLS or replay
tracking; nonce rotates after five minutes. Do not expose to internet.
No firmware compilation or hardware test claimed.

Host test: c++ -std=c++11 -Wall -Wextra -Werror tests/heatnexus_model_test.cpp -o /tmp/heatnexus_test && /tmp/heatnexus_test
