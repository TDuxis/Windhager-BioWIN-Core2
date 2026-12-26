# BioWIN Core2

BioWIN Core2 is firmware for an M5Stack Core2 that monitors a Windhager BioWIN pellet boiler over its LON bus. It shows live readings and alarms on the Core2 touchscreen and a local web interface, and can send readings to Home Assistant through HeatNexus. The gateway runs on your local network without a cloud account.

The reference installation uses a **BioWIN Exclusiv with a BioWIN 3.22 controller**, an **InfoWIN 2.50** display, and a **modified M5Stack Commu module** for the LON interface. The Core2 display and web interface are in Swedish.

[Download the latest release](https://github.com/TDuxis/Windhager-BioWIN-Core2/releases/latest)

## Features

- **Boiler monitoring** includes boiler and flue gas temperatures, burner state, output, pellet feed rate, operating hours, and alarms. The Core2 stores the alarm log in internal flash.
- **Pellet monitoring** estimates consumption over 24 hours and reports how much of that window had usable data. An optional TF-Luna sensor on Grove Port A measures the pellet level and supplies the `/distance` endpoint.
- **LON module discovery** records nodes heard on the bus and can actively query the configured subnet. Compatible UML heating circuits can report flow temperature, flow setpoint, pump state, and mixer command. Recognized B-PLM+ buffer modules can report the top temperature.
- **Home Assistant** can retrieve boiler and module readings through the read-only, Digest-authenticated HeatNexus API. The firmware also supports optional MQTT publishing.
- **Local administration** includes boiler clock synchronization, IP address display, and an authenticated Core2 restart button on the web **System** tab.

## Hardware and configuration

You need an M5Stack Core2, a compatible LON interface, and a USB data cable. The reference wiring uses **GPIO 13 for RX**, **GPIO 19 for TX**, and **GPIO 14 for direction**, with the direction pin low during transmission. See the [LON and sensor notes](docs/lon-mappings.md) for wiring and supported boiler profiles.

Before connecting a new installation, review [`src/Config.h`](src/Config.h). The reference LON network uses domain `0x54`, subnet `1`, boiler node `60`, and Core2 node `126`. Use a free node address for Core2 and update or remove installation-specific entries in `LON_MODULES`. The current HeatNexus API uses the reference subnet and boiler address.

Start with `ENABLE_TX=false` to verify passive reception. Enable transmission when you are ready to use active reads and discovery on the confirmed bus. Set `AUTO_CLOCK=false` if you want to disable automatic boiler clock synchronization. Review `TZ_RULE` before using clock sync on a system outside the reference time zone.

## Build and install

Clone the repository and open its root directory in [PlatformIO](https://docs.platformio.org/en/latest/core/userguide/cmd_run.html). Use a release tag if you want to build a specific release.

Create `include/WiFiCredentials.h` with your local network settings. Git ignores this file.

```cpp
#pragma once
constexpr char WIFI_SSID[] = "your-wifi-name";
constexpr char WIFI_PASSWORD[] = "your-wifi-password";
```

Connect the Core2 over USB and use the USB upload target.

```sh
pio run -e m5stack-core2 -t upload
```

Once Core2 joins Wi-Fi, open [`http://biowin-core2.local/`](http://biowin-core2.local/) or use the IP address shown on the Core2 under **System**. The serial monitor runs at 115200 baud. **Programversion** on the System page shows the Git revision used for the build.

For later updates, the OTA environment requires a reachable Core2 and matching passwords in the local `include/OTACredentials.h` and the uploader's `--auth` flag. Keep your deployment credentials out of commits.

```sh
pio run -e m5stack-core2-ota -t upload
```

## Home Assistant and HeatNexus

1. Define `HEATNEXUS_PASSWORD` in the Git-ignored `include/HeatNexusCredentials.h` as a `constexpr char` array, then build and upload the firmware.
2. Install [HeatNexus](https://github.com/xIceTea/HeatNexus/blob/main/README.en.md) and add a controller using the Core2 IP address, username `USER`, and your configured password.
3. To look for more modules, open the Core2 web interface and select **System → Sök LON-moduler**. With transmission enabled and an active bus, the scan can take several minutes. Run `heatnexus.rediscover` in Home Assistant when it completes.

Available readings depend on the installed hardware, module identification, and valid bus data. A mixer value represents the controller's command. Keep the web and API endpoints on your local network.

## Troubleshooting

| What you see | What to check |
| --- | --- |
| The `.local` name does not resolve | Open the IP address shown on the Core2 under **System**. |
| Boiler readings are missing | Check whether the valid LON frame counter is increasing, then verify the bus wiring, addresses, and boiler profile. |
| HeatNexus shows missing values | Check the same readings on the Core2 web overview. For additional modules, check the LON node list and run rediscovery after the scan. |
| Core2 becomes unreachable and later returns | On firmware with **System → Debug**, check uptime, reset reason, the latest Wi-Fi disconnect, and ping results to the network gateway. The latest failed ping is retained until Core2 restarts. |

## Technical documentation

- [How to modify the M5Stack COMMU module for BioWIN](docs/commu-modification.md)
- [HeatNexus API, datapoints, and module discovery](docs/heatnexus-api.md)
- [LON protocol mappings, clock sync, storage, and TF-Luna wiring](docs/lon-mappings.md) (Swedish)
- [Firmware releases and change history](https://github.com/TDuxis/Windhager-BioWIN-Core2/releases)

## License

Copyright (c) 2026 Thomas Nilsson.

The original project code is licensed under the GNU General Public License v3.0 (GPL-3.0-only). See [LICENSE](LICENSE) for the full license text.

Third-party libraries remain subject to their respective licenses.
