---
title: "Changelog"
description: "Hardware and firmware revision history."
---

# Changelog

## Firmware

### Unreleased
- `ERR: BUS`: the output goes off when the 12 V falls under about 6.7 V, and stays off until `ON`. Before, it
  came back by itself with the bus at low settings, and could jump to 18 V.

## Hardware

### G3 r1 (not built yet)

- D4 (B340A) in front of the 5 V buck. Before, USB put about 4 V on the 12 V bus when the 12 V was off.
  At `SETV` 5 or less and a small load the output then stayed on without an error, and jumped when the
  12 V came back.
- C5 and C9 have a polarity mark and a square + pad. Their footprint was a non-polar one.
- C9 is 470 µF (EEU-FR1E471Y) instead of 100 µF, for a lower peak when a load is switched off.
