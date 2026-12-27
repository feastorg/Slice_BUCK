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

The bus is on no pin of the Nano. The firmware sees that it has gone from +5V: when the bus falls under about
6.7 V, U1 stops, and +5V falls to what USB gives. It reads that against the Nano's own 1.1 V reference.
