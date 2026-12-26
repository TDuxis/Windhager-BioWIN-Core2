# Modifying the M5Stack COMMU module for BioWIN

This guide documents the electrical modification of the COMMU module used in the BioWIN Core2 reference installation: M5Stack Core2, M5Stack COMMU (M011) and the SP3485 RS-485 transceiver.

This modification is required due to a limitation in the COMMU module's design. Without it, the module cannot support the bidirectional communication required by this project's firmware on the Windhager LON bus.

## 1. What changes and why

The original COMMU schematic shows U3 (SP3485EN-L/TR) with its data input (DI, pin 4) connected to GND. The selected UART transmit signal controls the driver/receiver direction via transistor Q1, rather than driving DI as an independent data signal.

Separate the data signal from the direction control:

- Disconnect U3 pin 4 (DI) from GND by desoldering it and carefully lifting it from its pad.
- Connect the isolated DI pin to the pin marked **13** on the COMMU module. This corresponds to GPIO19 on the M5Stack Core2.

## 2. SP3485 pinout

The COMMU's legacy M5Stack GPIO labels refer to the original M5Stack host, not the ESP32 GPIO numbers on Core2.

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

## 3. Physical modification

1. Switch off and disconnect the COMMU and Core2 from USB, battery power, and the boiler connection. Work on the removed module, not inside a powered boiler. Use ESD precautions.
2. Open the COMMU enclosure. Locate U3 (SP3485) using the IC marking and original schematic. Identify pin 1 from the package orientation marking; pin 4 is on the same side at the opposite end of the row.
3. Isolate U3 pin 4 (DI) from its original GND pad by carefully desoldering and lifting only pin 4.
4. With power disconnected, verify that the isolated DI pin no longer has a hard short to GND. Check adjacent pins for solder bridges.
5. Solder a short, insulated wire from the isolated DI pin to the COMMU connection marked **13** (legacy GPIO13, M5-Bus position 22, Core2 GPIO19).

## 4. Firmware configuration

The required mapping is already present in [src/Config.h](../src/Config.h):

```cpp
constexpr int RX_PIN=13, TX_PIN=19, DIR_PIN=14;
constexpr bool DIR_TX_HIGH=false;
```

Do not confuse M5-Bus position numbers or legacy silkscreen GPIO markings with the actual Core2 GPIO numbers.

## References

- [M5Stack Module COMMU (M011), original schematic and pinout](https://docs.m5stack.com/en/module/Module_COMMU) — schematic shows U3, original DI-to-GND connection and Q1 direction circuit.
- [M5Stack Core2 M5-Bus pinout](https://docs.m5stack.com/en/core/Core2)
- [MaxLinear SP3485 datasheet](https://www.maxlinear.com/ds/sp3485.pdf)
- Project owner: bidirectional COMMU bench test, 7 December 2026; final wiring corroborated by [Config.h](../src/Config.h) and direction handling in [Bus.h](../src/Bus.h).
