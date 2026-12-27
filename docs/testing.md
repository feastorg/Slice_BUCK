---
title: "Testing"
description: "First power-up and results."
---

# Testing

The board is not built, so nothing has been measured. If a step fails, switch off, do what it says, and
repeat it before you go on. Simulation and host tests: [README](../README.md#use).

- **You need** a Nano with the sketch of `firmware/slice_buck`, which has not run on a board yet (load it
  with the Nano on the desk; if the upload fails, see Watchdog in the README); a bench supply for 12 V and 3
  A with a current limit and an output switch; a meter; an oscilloscope; a thermometer for parts up to 100
  °C: a thermocouple for the meter, if it has that range, or an infrared camera; 1 kΩ on two clip leads with
  a switch, the **stop lead**; 47 Ω, 5 W or more; and for the last section three 5 Ω resistors of 50 W in
  aluminium cases, screwed to one aluminium plate of about 200 × 200 mm, a switch for 5 A DC, and a 4 A
  fuse.
- **What can hurt:** nothing protects against reversed polarity, and C5 can then burst. Nothing limits the
  output current, and the board has no fuse: a short on J2 is not a test. Take rings and watches off. L2,
  Q1, D2 and the loads get hot. Wear safety glasses. **With USB in, the output can come back by itself when
  a lost 12 V returns,** and J2 can jump, as long as no `ERR: BUS` or `ERR: UV` has come.
- **"Switch off"** means: send `OFF`, take the USB cable out, switch the 12 V off, and wait until C5 reads
  under 1 V. That can take a minute.
- **If something smokes, gets hot, or J2 does not fall: the 12 V first, at the supply's output switch, then
  USB.** The e-stop cannot cut a shorted Q1. The 12 V switch can.
- **Where to clip.** Ground is J2's GND, C5's minus, and pins 1, 5 and 10 of J1. Oscilloscope ground only
  there. "+12V" is C5's plus, "+5V" is the Nano's 5V pin.

## Before power

1. **Look.** Lay the board on something that does not conduct, with the Nano out. C5 and C9: long lead in
   the square pad, at the "+". D2: its band faces J2's side of the board; turned round, it shorts the 12 V
   as soon as Q1 is on. D4, on the back: its band faces U1. JP1, on the back at "OPEN IN LOAF", is open and
   stays open.
2. **Measure,** meter on ohms. A climbing reading can take a minute.

   | Red lead | Black lead | Good | If not |
   | --- | --- | --- | --- |
   | +12V | GND | climbs above 10 kΩ | near 0: a short, or C5 reversed. Under 10 kΩ, but not near 0: a short behind D4, see the next row |
   | D4's band end (back) | GND | climbs above 10 kΩ | near 0: a short at C1 or U1 |
   | +5V (socket, 5V) | GND | climbs above 1 kΩ | near 0: a short near U1, L1 or D1 |
   | U1 pin 1 (back, at `*`), on the pin itself | +5V | under 1 Ω | open: solder it. Without it +5V follows the 12 V and destroys D1 and U2 |
   | OUT+ | GND | about 970 Ω (calculated) | near 0: a short. 30 kΩ: R9 is open |
   | +12V | OUT+ | climbs above 10 kΩ | near 0: Q1 is shorted, and J2 would get 12 V. Do not power it |
   | +12V | Q3's single pin, the one that points toward Q4 and Q5 | about 2.2 kΩ | 10 kΩ or more: R4 is open, and Q1 would not turn off between pulses. Solder it |

## First power

Supply minus to J1 pin 1 ("GND", at the end toward L2), plus to J1 pin 2 ("12V"), **limit 0.2 A**. Check the
polarity at the wire ends with the meter first. Pin 3, beside the plus, is the bus clock: 12 V must not
touch it. Use the output switch, not a live plug. J2 empty.

3. Nano out. Set 6 V and switch on: +5V stays near 0 V. Raise it slowly to 12 V: +5V comes at 7.1 to 8.1 V
   and reads 4.95 to 5.10 V, under 0.05 A flows, J2 is at 0 V. Lower it: +5V goes at 6.1 to 7.4 V.
   - +5V above 5.2 V: the 12 V off at once, then check U1's pin 1. Supply at its limit: back to step 2.
   - +5V missing, or at other voltages: check D4, R13, R14, U1 and L1. J2 not at 0 V: Q1, Q3, Q4, Q6.
4. **The hardware stop, without firmware.** Switch off. Put a wire in the Nano's socket from D9, the 12th
   hole from the end away from "USB" on J1's side, to 5V, the 4th hole on the other side, counted from the
   same end. The stop lead is not connected, so the board is in stop. Set 12 V and switch on. **J2 stays at
   0 V.** R2 reads about 5 V at both ends, or the wire is in the wrong hole and the step proves nothing. Any
   rise on J2, even in jerks, is a failure.
   - If J2 rises: the stop does not work. Check U2 and Q6, go no further. In both cases switch off and take
     the wire out.

## USB and 12 V together

5. Switch off and put the Nano in, its USB socket over the word "USB". No stop lead, no Loaf, limit 0.5 A.
   USB in, 12 V off: +5V reads 4.3 to 4.9 V (calculated). Write it down: `ERR: BUS`, the last line
   behind the comparator, needs it at least 0.15 V below the +5V of step 3. The LED is red after a second.
   - +5V outside 4 to 5.3 V: USB out, back to step 2. LED dark: check D1.
   - **USB must not reach the 12 V.** J2 empty. USB out, and take both 12 V wires off at the supply: they
     stay in J1. Clip the stop lead's 1 kΩ, closed, between their free ends. USB in, wait 2 s, at room
     temperature: under 0.5 V between the ends, while +5V reads as before. About 4 V: D4 is shorted or
     bridged, and you go no further. In between: D4 is warm or leaks too much, so let it cool and measure
     again. Without the 1 kΩ more than 0.5 V is no fault.
   - In both cases USB out, the 1 kΩ off, and the wires back on the supply, plus and minus checked.
6. Oscilloscope on +5V, single shot, trigger at 5.3 V. Switch the 12 V on with USB in: the peak stays under
   5.5 V (5.1 V simulated), and +5V then reads 4.95 to 5.10 V. This once: normally the 12 V comes first.
   Switch the 12 V off, wait 10 s, and repeat with the trigger halfway between the two readings of +5V: it
   must fire, or the first result proves nothing.
   - Above 5.5 V: check R13 and R14, and until then never have USB and 12 V on together.

## Functions

From here on: 12 V on first, then USB. Serial at 115200, with a line end: without it a command waits 5 s and
is dropped; only `OFF` still counts. Opening the port usually resets the Nano: the output goes off and the
settings are lost, `SETTOP` too. A green LED means "no stop, no fault", not "output on". Clip the meter to
J2 and leave it there: red to OUT+, black to GND.

7. **Stop lead off,** J2 empty: `STATUS` shows `run:0 estop:1`, `ON` answers `ERR: ESTOP`, J2 stays at 0 V.
   If `ON` answers `OK: ON`: check U2, R10 and JP1.
8. Clip the stop lead, closed, from the Nano's 5V pin through its 1 kΩ to J1 pin 6 ("ESTOP"), with
   everything switched off, and check that it touches no other pin: GND is two pins from 5V. Never leave the
   1 kΩ out, and do not close JP1 instead: it would hold a whole Loaf at run. Switch on: LED green,
   `estop:0`, J2 at 0 V. If the LED stays red, measure J1 pin 6: about 4.9 V (calculated).
9. `SETV 5`, `ON`: J2 rises in about a second to 4.85 to 5.2 V, and `est_vout` reads 4.9 to 5.1 V. `SETV 2`
   gives 1.9 to 2.1 V, and `SETV 10` gives 9.7 to 10.4 V (all calculated).
   - J2 goes to 12 V, or `ERR: OV`: check R4, R7 and R8. `ERR: UV`: check the 12 V, R7, R8 and L2.
   - `ERR: BUS LOW bus:`: compare it with the meter on +12V. If they differ, check R15 to R17 and C13. If
     they agree, the supply is under 9.1 V. `ERR: BUS WATCH`: check R18, R19 and C14, then the joints of the
     Nano's D6 and D7. `ERR: BUS DIP` right after `OK: ON`: the 12 V sags, so check the supply's limit.
10. **Calibrate** at `SETV 10`: send `SETTOP` with 10000 × (J2 / `v_fb` − 1), both in volts. It lies between
    19000 and 21200, and J2 then reads 9.9 to 10.1 V. `OFF`: J2 is under 1 V in about 1.1 s (calculated).
    Write `SETTOP` down: every reset loses it.
    - Outside that range: check R7 and R8. J2 stays up: the 12 V off, then check Q1, Q3 and Q4.
11. **Over-voltage cut-off.** Set the supply to 12.5 V. `SETTOP 23000`, which makes J2 read 10 % high,
    `SET 255`, `ON`: within a second `ERR: OV` comes, the LED goes amber and J2 falls. If not: `OFF`, and
    check for 12.5 V at C5. In both cases set the supply back to 12 V.
12. **A small load.** Switch off. 47 Ω from OUT+ to GND, limit 1 A. Switch on, `SETTOP` with your value from
    step 10. `SETV 5`, `ON`: about 0.11 A, and J2 within 0.1 V of 5 V. `SETV 10`: about 0.21 A and 2 W. The
    resistor gets hot. If J2 sags, or `ERR: UV` or `ERR: BUS DIP` comes: check L2, C9 and the
    supply's limit.

## E-stop

The 47 Ω stays on. If the supply reaches its limit while the output is on, `ERR: BUS DIP` comes. Only if the
comparator fails can J2 jump when the 12 V comes back. **If J2 stays up or comes back by itself in any of
these steps: the 12 V off. Go no further until the fault is found: U2 and Q6 first, and if it only comes
back after the 12 V was away, the sketch.**

13. `SETV 5`, `ON`, then open the stop lead: J2 falls to 0 V at once, the LED goes red, and `ON` answers
    `ERR: ESTOP`. Close it and wait 10 s: the LED goes green, and **J2 stays at 0 V** until you send `ON`.
    The sketch and the hardware act together here. Step 4 is the proof for the hardware alone.
14. **Without USB:** `ON`, then take the USB cable out. J2 stays at 5 V, as there is no link timeout. Open
    the stop lead: J2 falls to 0 V. Close it: J2 stays there. If J2 falls when the cable comes out, the Nano
    has reset. That is safe: write it down and go on.
15. **The 12 V fails.** Switch off and take the 47 Ω off. Switch on. `STATUS`: `bus:` is within 0.3 V of the
    meter on +12V. Then:
    - **The limit.** `SETV 5`, `ON`, wait 3 s. Turn the supply down slowly from 12 V: at 8.1 to 9.4 V
      `ERR: BUS DIP` comes, J2 falls to 0 V and the LED is amber. Back to 12 V and wait 10 s: **J2 stays at 0
      V.** At 8 V `ON` answers `ERR: BUS LOW`. At 12 V `ON` works again.
    - **A lost bus.** `ON`, wait 3 s, and switch only the 12 V off, USB stays in: `ERR: BUS DIP` comes, with C5
      alone after about 0.03 s (simulated). On again, wait 10 s: J2 stays at 0 V until `ON`. The same with
      `SETV 3.3`, `SETV 8` and `SET 128`. At the end repeat the D4 test of step 5.
    - `ERR: BUS LOW vout:` or `ERR: BUS vout:` in place of `ERR: BUS DIP`: the comparator did not trip. Check
      R15 to R19, C13 and C14, and do not go on without it.
    - Nothing comes: send `OFF` before the 12 V comes back, or J2 can jump to over 10 V.
16. **On a Loaf** with its e-stop wired, no other Slice in it, and J2 empty. Switch off, and take the supply
    wires and the stop lead off. JP1 is open. Seat the Slice with the Loaf off and its stop pressed. Loaf
    on: LED red, J2 at 0 V. Release the stop: LED green, J2 at 0 V. USB in, `SETV 5`, `ON`, press the stop:
    J2 falls. Release it: J2 stays at 0 V. `ON` again. USB out **first**, then the Loaf off: J2 falls. Loaf
    on: J2 stays at 0 V. LED not red with the stop pressed: look at JP1.

## At its limits

Loaf off, the Slice back on the bench, everything switched off. Plus to J1 pins 2 **and** 9, minus to pins
1, 5 **and** 10, as each contact is rated 3 A. Use wires for 3 A, and check the polarity at their ends with
the meter again. Switch on the first time with the limit at 0.5 A: +5V reads 4.95 to 5.10 V. Switch off
again. The stop lead goes on. The load goes to J2: OUT+, 4 A fuse, switch, resistors, GND, with the plate
away from the board and from anything that melts. Set the limit to 3 A or a little more, switch on, and send
`SETTOP` with your value from step 10. **Before you move a resistor or close the switch:** `OFF`, open the
stop lead, and see J2 at 0 V. Close the stop lead before `ON`.

**If you have an electronic load** (constant current, 3 A, 40 W or more), it replaces the resistors, the
plate and the switch. Connect it with everything switched off: its plus to OUT+ through the 4 A fuse, its
minus to GND. **Before every `ON`, and after every stop, `OFF` or `ERR`, set it to 0 A:** at 0 V it acts
like a short, and J2 would not come up. After `ON` wait until J2 is steady, then raise the current slowly,
over a second or more. Step 17: 1, 2 and 3 A. Step 18: 3 A at both voltages, with nothing to rewire; go to 0
A before `SETV 10`. Step 19: with the 47 Ω on J2, raise it to 3 A, then switch the load off at its button.
The peak can be lower than with the switch, as the load may take longer to go off.

17. Close the switch. `SETV 5`, `ON`, with one 5 Ω, then two, then three side by side: 1, 2 and 3 A, a
    minute each. J2 stays within 0.15 V of 5 V, +12V above 11.5 V. The supply shows about 0.5, 1.0 and 1.5 A
    (calculated), or a resistor has no contact. At 3 A open the stop lead: J2 falls to 0 V, and stays there
    when you close it. `ON` again, and leave 3 A on for 10 minutes: no `ERR: BUS DIP`.
    - `ERR: UV`, `ERR: BUS DIP`, `ERR: BUS`, or +12V too low: look for thin wires and the supply's limit.
      `ERR: BUS DIP` with +12V steady above 11 V on the oscilloscope: the switching reaches D7. Write it down.
    - **How fast the bus cut-off is.** Three 5 Ω side by side, `SETV 5`, `ON`. Oscilloscope on R2's end nearer
      L2's side (D9) and on +12V, 1 V a division, 0.1 ms a division, trigger on +12V falling at 8 V. Switch the
      12 V off: +12V falls by about 7 V per ms (calculated, with C5 alone), and the last pulse on D9 comes no
      later than 0.1 ms after it has passed the limit of step 15. If +12V falls more slowly than 2 V per ms,
      the supply has large capacitors of its own, and the picture proves nothing.
18. **Heat.** First 3 A at `SETV 5`, three side by side, for 30 minutes or until nothing rises by more than
    1 °C in 5 minutes. Then `OFF`, let the plate cool, and rewire: two 5 Ω in series, the third beside that
    pair. **Three side by side at 10 V would take 6 A.** Only then `SETV 10`, `ON`, 3 A for the same time:
    the supply shows about 2.7 A (calculated). If it reaches its limit, J2 and +12V sag, with or without
    an `ERR`: `OFF`, and use `SETV 9`, about 2.2 A. The third takes 20 W, and the plate burns fingers. Stay
    beside it the whole time. **`OFF` at 100 °C on L2, Q1 or D2.** That is my limit: L2 is made for 105 °C,
    Q1's and D2's chips for 150 °C. D2 loses about 1 W at most, at 3 A and `SETV 5`, which makes its chip
    some 10 °C hotter than its band (calculated), so 100 °C suits it too. L2 should rise by about 15 °C
    (calculated). Use an infrared camera, or a thermocouple under insulating tape: Q1's tab and D2's band
    carry the switching voltage.
19. **A load that goes off.** `OFF`, let the plate cool, then three 5 Ω side by side again, and the 47 Ω
    straight from OUT+ to GND, before the switch. Send `SETV 5` and see `OK: V=5.00` before `ON`. The
    oscilloscope is on J2, single shot, trigger at 5.5 V. Open the switch: a peak of about 7 V, over 5.5 V
    for about 11 ms (simulated). Do not close it with the output on: J2 would drop under 1 V. Above 8 V:
    connect nothing to J2 that this would destroy. Then switch off, let it cool, and take the load, the 47 Ω
    and the stop lead off again.

**A board that passes this page is still not ready for** 3 A in a closed case, a short on J2, a 12 V supply
that dips under load, or running unattended: the watchdog has not been tested on it.

## Results

| What | Expected | Read | Date |
| --- | --- | --- | --- |
| Board number, sketch commit, instruments | | | |
| 3: +5V comes, reads, goes | 7.1 to 8.1 V, 4.95 to 5.10 V, 6.1 to 7.4 V | | |
| 5: +5V on USB alone | 4.3 to 4.9 V | | |
| 5: the 12 V wires on USB alone, 1 kΩ | under 0.5 V | | |
| 15: `bus:` against the meter, at 12 V | within 0.3 V | | |
| 15: +12V when `ERR: BUS DIP` comes | 8.1 to 9.4 V | | |
| 6: peak on +5V | under 5.5 V | | |
| 9: J2 at `SETV` 2, 5, 10 | 1.9 to 2.1, 4.85 to 5.2, 9.7 to 10.4 V | | |
| 10: `SETTOP` | 19000 to 21200 | | |
| 17: J2 at 5 V, 3 A | 4.85 to 5.15 V | | |
| 17: 10 minutes at 3 A | no `ERR: BUS DIP` | | |
| 17: from the limit to D9's last pulse | under 0.1 ms | | |
| 18: L2, Q1, D2 at 5 V and 10 V, 3 A | under 100 °C | | |
| 19: peak when 3 A goes off | about 7 V | | |
| 4, 7, 11, 13, 14, 15 and 16: as written | yes | | |
