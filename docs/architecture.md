---
title: "Architecture"
description: "How the buck stage, its regulation and its e-stop work."
---

# Architecture

The [README](../README.md) holds the ratings, the pin map and the commands.

## Power path

12 V bus (J1) -> C5, C6 -> Q1 (P-FET, high side) -> L2 (220 µH) -> C9 (470 µF) -> J2. D2 carries L2's
current while Q1 is off. R9 (1 kΩ) is a minimum load. There is no fuse in this path.

The 5 V for the Nano comes from U1 (AP63205), through D4 (B340A). D4 keeps the Nano's USB power off
the bus and so off Q1 and J2. The divider that switches U1 on and off (R13, R14) sits on the bus side
of D4, so the voltages at which it starts and stops do not depend on the diode.

## Gate drive

The Nano's D9 drives Q3, which pulls the bases of Q4 and Q5 low. Q5 then pulls Q1's gate to about
0.7 V, and Q1 is on. With D9 low or floating, R4 pulls the bases up and Q4 holds the gate at the
source.

## E-stop

U2 buffers the bus e-stop and drives Q6, in series with Q3's source. With the line low or open, Q1
cannot turn on, whatever D9 does.

## Regulation

The firmware reads J2 through R7 and R8 on A0 once a millisecond and sets the duty. The hardware has
no loop and no current limit of its own. Faults and load steps faster than a millisecond are held by
L2 and C9 alone.

## Bus watch

R15, R16 and R17 divide the bus by 3.5 onto D7, and R18 and R19 halve +5V onto D6. The Nano's analog comparator
sets an interrupt when D7 falls under D6, at 1.75 × +5V on the bus. The interrupt turns D9 off without the
control loop.

- **Hysteresis.** A supply monitor that switches a load off can chatter: without the load the supply rises again
  and switches it back on. TI adds hysteresis against that (SLVA360). Newer AVRs can select it in the
  comparator (TB3211), the ATmega328P cannot. Here the latch does that work: the first crossing holds, and
  only `ON`, with the bus 0.3 V over the limit, starts again.
- **The divider's current** is 0.34 mA, over 100 times the 1 µA that each pin may leak, as TI advises
  (SLVA450B). Leakage moves the limit by less than 0.1 V.
- **Above 9.4 V it never trips, under 8.1 V it always does:** 1 % resistors, +5V of 4.9 to 5.1 V, 40 mV of
  offset and 1 µA of leakage at each pin (ATmega328P data sheet), all in the worst direction. The lowest bus
  that has to work is 10.8 V behind 0.3 Ω with 3 A drawn, 9.9 V.
- **C13** (2.2 nF, 16 µs with the divider) takes the 31 kHz ripple down and holds D7 while the ADC samples A3.
- **The divider takes the bus before D4 and beside J1,** so it sees what Q1 sees less a few millivolts.
- **D7 at 13.2 V is 3.8 V,** and it reaches +5V only at a bus of 17.6 V.
- **At reset and in the bootloader** D6, D7 and A3 are inputs, and nothing drives them.
- **The Nano out, or without +5V while the bus is on:** at most 0.5 mA flows into D7's protection diode.
  Microchip advises at most 1 mA there (AVR182). R15 and R16 keep D7 under that up to about 45 V on the bus.

| Fault | What happens |
| --- | --- |
| R15 or R16 open, R17 or C13 shorted | `ON` answers `ERR: BUS LOW`, or the output goes off at once |
| R19 open, R18 shorted | `ON` answers `ERR: BUS WATCH`, or the output goes off at once |
| D7's joint open | the comparator trips by chance or never. `ERR: BUS LOW` from A3 is left |
| R15 shorted | the limit falls to about 5 V, and `bus:` reads about 17.5 V at 12 V. D7 stays under 0.3 mA. `ERR: BUS` is left |
| R16 shorted | the limit falls to about 6.3 V, and `bus:` reads 1.4 times too high. `ERR: BUS` is left |
| C13 or C14 open | the limit still holds, but ripple and noise can switch the output off early |
| R17 open | the comparator never trips, and `bus:` reads 17.5 V. 0.3 mA into D7 at most. `ERR: BUS` is left |
| R18 open, R19 or C14 shorted | the comparator never trips. `ERR: BUS LOW` comes from A3, 3 to 4 ms after the bus has fallen under 8.4 V |

So look at `bus:` once: it has to agree with a meter.

## Sources

What the design rests on, at the makers:

- **Q1:** Diodes [DMP6023LE](https://www.diodes.com/assets/Datasheets/DMP6023LE.pdf), DS37199 Rev. 3-2.
- **D2:** Diodes [B520C to B560C](https://www.diodes.com/assets/Datasheets/B520C-B560C.pdf), DS13012 Rev. 19-2.
- **C9:** Panasonic [FR series](https://industrial.panasonic.com/cdbs/www-data/pdf/RDF0000/ABA0000C1259.pdf).
- **C5:** Nichicon [RNU series](https://www.nichicon.co.jp/english/series_items/catalog_pdf/e-rnu.pdf), CAT.8100M.
- **L2:** Bourns 1130 series, REV. 05/08.
- **U1:** Diodes [AP63205](https://www.diodes.com/assets/Datasheets/AP63200-AP63201-AP63203-AP63205.pdf),
  DS41326 Rev. 3-2.
- **The Nano's chip:** Microchip
  [ATmega328P](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU08/ProductDocuments/DataSheets/ATmega48A-PA-88A-PA-168A-PA-328-P-DS-DS40002061B.pdf),
  DS40002061B.
- **Hysteresis:** TI, [Adding Hysteresis to Supply Voltage
  Supervisor](https://www.ti.com/lit/an/slva360/slva360.pdf), SLVA360, August 2009.
- **The divider:** TI, [Optimizing Resistor Dividers at a
  Comparator](https://www.ti.com/lit/an/slva450b/slva450b.pdf), SLVA450B, April 2021.
- **The comparator:** Microchip, [Getting Started with
  AC](https://ww1.microchip.com/downloads/en/Appnotes/TB3211-Getting-Started-with-AC-90003211A.pdf), TB3211,
  DS90003211A.
- **The input diodes:** Microchip, [AVR182: Zero Cross
  Detector](https://ww1.microchip.com/downloads/en/AppNotes/Atmel-2508-Zero-Cross-Detector_ApplicationNote_AVR182.pdf),
  Atmel-2508C, September 2016.
