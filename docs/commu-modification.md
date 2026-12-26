# Modifying the M5Stack COMMU module for BioWIN

This guide documents the electrical modification used by the BioWIN Core2 reference installation: M5Stack Core2, M5Stack COMMU (M011) and the SP3485 RS-485 transceiver. Bidirectional RS-485 operation of the modified module was verified by the project owner on 7 December 2026. The firmware uses the same GPIO mapping for Windhager's LON communication.

This is a board-level modification, not a standard RS-485-to-LON adapter or a claim of compatibility with all LON networks. Check your PCB revision against the manufacturer's schematic before soldering. The exact physical solder point and board revision of the reference unit have not been photographed/documented; the instructions below specify the verified electrical connections, with a suggested way of isolating DI.

## 1. What changes and why

The original COMMU schematic shows U3 (SP3485EN-L/TR) with its data input (DI, pin 4) connected to GND. The selected UART transmit signal controls the driver/receiver direction via the transistor Q1, rather than driving DI as an independent data signal.

For BioWIN Core2, separate the data signal from the direction control:

- Disconnect U3 pin 4 (DI) from GND.
- Connect the isolated DI pin to Core2 GPIO19.
- Retain the receiver output path to Core2 GPIO13.
- Retain Q1 and the existing direction-control circuit, driven by Core2 GPIO14.

The firmware generates and captures the LON differential Manchester waveform using ESP32 RMT, rather than using a conventional UART for LON data.

## 2. Verified electrical pin mapping

The COMMU's legacy M5Stack GPIO labels refer to the original M5Stack host, not the ESP32 GPIO numbers on Core2. The physical M5-Bus header position is included to avoid confusion.

| Function (relative to Core2) | Core2 GPIO | M5-Bus position | Legacy COMMU GPIO marking | Connection on COMMU |
| --- | ---: | ---: | ---: | --- |
| RX (input) | 13 | 15 | 16 | U3 RO (pin 1), through existing receive path |
| TX (output) | 19 | 22 | 13 | U3 DI (pin 4), after isolation from GND |
| DIR (output) | 14 | 16 | 17 | Existing Q1 direction-control input |

The physical M5-Bus numbers above are the connector positions in the manufacturer's pinout, not the legacy GPIO markings. Confirm orientation and signal identity before making connections.

U3, SP3485, top view (pin 1 marker at the upper left):

```text
             SP3485
          +----------+
   RO   1 |o         | 8  VCC
   /RE  2 |          | 7  B
   DE   3 |          | 6  A
   DI   4 |          | 5  GND
          +----------+
```

Connection overview (functional circuit, not PCB artwork):

```text
                       COMMU SP3485 (U3)
 Core2 GPIO13 <------- existing receive path ---- RO  pin 1
 Core2 GPIO19 -------- new insulated wire ------ DI  pin 4
 Core2 GPIO14 -------- existing Q1 inverter ---- /RE pin 2
                                           +---- DE  pin 3

 Original GND connection to DI: DISCONNECT.
 U3 pin 5 remains connected to GND.
```

The inverted direction signal supplied by Q1 is retained:

| Core2 GPIO14 (DIR) | U3 DE and /RE (joint signal) | Mode |
| --- | --- | --- |
| HIGH | LOW | Receive; driver disabled |
| LOW | HIGH | Transmit; receiver disabled |

Do not connect Core2 GPIO14 directly to the tied DE and /RE pins unless the circuit is redesigned and the firmware polarity is changed: the existing Q1 inverter is essential to the mapping above.

## 3. Physical modification

1. Switch off and disconnect the COMMU and Core2 from USB, battery power, and the boiler connection. Work on the removed module, not inside a powered boiler. Use ESD precautions.
2. Open the COMMU enclosure. Locate U3 (SP3485) using the IC marking and the original schematic. Identify pin 1 from the package orientation marking; pin 4 is on the same side at the opposite end of the row.
3. Isolate U3 pin 4 (DI) from its original GND pad/net. One possible implementation is to carefully lift only pin 4 from its solder pad, with fine soldering tools and magnification; another is a correctly identified cut in the DI-only trace, if accessible. Do not cut a shared ground connection or disconnect U3 pin 5. The precise cut/lift method used on the project owner's module is not recorded.
4. With power disconnected, verify that the isolated DI pin no longer has a hard short to GND. Inspect adjacent pins for solder bridges.
5. Solder a short, insulated wire from the isolated DI pin to the COMMU connection marked **13** (legacy GPIO13, M5-Bus position 22, Core2 GPIO19). Verify continuity to position 22 rather than relying solely on the printed markings. Secure the wire without pulling on the lifted IC leg.
6. Verify that the existing RS485 receive routing connects RO to the COMMU marking **16**, and that the Q1 control path uses marking **17**. The original schematic uses the UART2 route for these signals; compare and verify the actual solder-link settings on your board. No additional modification of the original direction circuit is intended.
7. Inspect the work and make sure the enclosure cannot pinch the new wire. Verify the signal paths and absence of shorts between GPIO19, GND and supply rails before applying power.

## 4. Firmware configuration

The required mapping is already present in [src/Config.h](../src/Config.h):

```cpp
constexpr int RX_PIN=13, TX_PIN=19, DIR_PIN=14;
constexpr bool DIR_TX_HIGH=false;
```

Do not confuse M5-Bus position numbers or legacy silkscreen GPIO markings with the actual Core2 GPIO numbers.

## 5. Verification before connecting the boiler

Test the modified COMMU away from the boiler first. With an oscilloscope or logic analyzer, confirm that:

- GPIO14 HIGH disables U3's driver and enables its receiver.
- GPIO14 LOW enables the driver.
- GPIO19 controls DI independently of GPIO14.
- Received data appear on GPIO13.
- With a suitable RS-485 bench test setup, frames can be received and transmitted successfully in both directions.

The project owner's successful bench test used an original and a modified COMMU; the final GPIO mapping above was used for the LON firmware.

**Passive/startup behavior:** `ENABLE_TX=false` prevents the firmware from sending frames. However, the current [Bus.h](../src/Bus.h) initializes the direction GPIO only when transmission is enabled. Therefore, do not assume that this option by itself forces the physical RS485 driver into high impedance. Verify the actual DE state (LOW in receive mode), including during startup, or ensure the driver is held disabled independently when testing passively. Do not attach a driver that might be continuously enabled to an existing boiler bus.

Only connect to the boiler's identified low-voltage LON signal terminals after checking the relevant boiler documentation. Isolate power before making connections; do not connect COMMU's 5 V output to an unidentified boiler terminal. The project's hardware test establishes the COMMU logic-side mapping, not a universal A/B-to-LON+/LON− terminal mapping, bus termination or common-mode requirements for other installations. Confirm those for the specific boiler/network rather than guessing.

Once reception is established, verify the expected LON frame count and boiler readings before allowing active communication. Use a unique Core2 node address and review the configuration described in [LON communication notes](lon-mappings.md).

## References

- [M5Stack Module COMMU (M011), original schematic and pinout](https://docs.m5stack.com/en/module/Module_COMMU) — schematic shows U3, original DI-to-GND connection and Q1 direction circuit.
- [M5Stack Core2 M5-Bus pinout](https://docs.m5stack.com/en/core/Core2)
- [MaxLinear SP3485 datasheet](https://www.maxlinear.com/ds/sp3485.pdf)
- Project owner: bidirectional COMMU bench test, 7 December 2026; final wiring corroborated by [Config.h](../src/Config.h) and direction handling in [Bus.h](../src/Bus.h).
