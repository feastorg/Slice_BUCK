---
title: "Testing"
description: "Simulation check and first power-up."
---

# Testing

No board is built yet, so there are no bench results.

## Simulation

`python3 hardware/sim/check.py`, from the repo root with `kicad-cli` and `ngspice` on PATH, checks the
switch stage: output against duty, gate voltage, the peak when a 3 A load is switched off, and a
100 ms duty ramp. The models are generic, not the makers'.

`make -C firmware/test/host` runs the firmware's host tests, after `pio pkg install`.

## First power-up

1. Check that the "+" of C5 and C9 is at the "+" mark.
2. Leave J2 open. Feed 12 V to J1 with the current limited to 0.5 A.
3. Measure 5 V at the Nano, and 0 V at J2.
4. With this Slice alone on the Loaf and nothing on its outputs: USB in, then switch the 12 V on, with
   an oscilloscope on +5V. The peak stays under 5.5 V. This once: normally switch the Loaf on first.
5. Close JP1 (BENCH), or drive the e-stop high.
6. Send `SETV 5` and `ON`. J2 goes to 5 V in about 1 s. Compare it with `est_vout` in `STATUS`.
7. Open the e-stop. J2 falls slowly, as only R9 discharges C9.
8. Take JP1 open again before the Slice goes into a Loaf.

Not measured yet: the peak when a load is switched off, the temperature of Q1, D2 and L2 at 3 A.
