# Buck Converter / Analog Signal Generator (BUCK)

A programmable DC supply on one slice: a P-FET high-side buck stage (Q1,
a DMP6023LE) takes the backplane's 12 V bus and gives 0-12 V on J2, set
over serial and regulated by the Nano on A0.

**Board:** S, 70 × 100 mm · **MCU:** Arduino Nano, socketed ·
**Generation:** G3 · details in [`slice.yaml`](slice.yaml)

**Site:** [schematic, board renders, fab outputs and case](https://feastorg.github.io/hardware/Slice_BUCK/)

## Connections

| Ref | Label on the board | What it carries |
| --- | --- | --- |
| J2 | OUT+ / GND | Output (2-pin terminal, 3.5 mm): pin 1 Vout (+), pin 2 GNDPWR (-) |

OUT+, pin 1, is the terminal toward the end of the board that carries the status LED (D1).

**J2 is an output only.** Do not connect a battery or a second supply to it without a diode in
series. Anything on J2 above the 12 V bus feeds the bus through L2 and Q1's body diode, also with
the output off.

**Put a fuse of 4 A or less in the OUT+ lead.** The board has none. If Q1 fails short, the full bus
is on J2, and neither the firmware nor the e-stop can cut it. The next revision should have a fuse
at the 12 V input.

## Ratings

| | |
|---|---|
| Input | +12 V bus through J1 (pins 2 and 9). Nothing else. |
| Output | 0-12 V on J2 (pin 1 +, pin 2 GNDPWR). In regulation up to about 11 V at 3 A; above that the stage goes to 100 % duty, 11.7 V into 4 ohm (2.9 A) in simulation. |
| Current | Up to 3 A out. At 100 % duty the bus carries the full load current, 3 A. That is half of the 6 A a Loaf supplies in all: add up the stack first, as the [Loaf's README](https://github.com/feastorg/Loaf_x004#power) shows. |
| Switching | 31.25 kHz from the Nano's D9 (Timer1). |
| Feedback | Vout through 20.0k / 10.0k to A0, so 12 V out reads 4.00 V. |

**12 V bus only.** The gate drive is the input voltage: with Q1 on, its gate sits
about 0.7 V above ground, so Vgs is about -(Vin - 0.7 V). The DMP6023LE is rated
for +/-20 V gate-source, so this stage must not be fed from a 24 V bus. A bus
clamped at 15 V still gives -14.3 V, inside the rating.

**The output is regulated by firmware, not by the hardware.** At light load the
stage runs discontinuous and the output rises toward the input at any fixed duty:
in simulation 50 % duty gives 5.8 V into 4 ohm and 10.9 V into 1 kohm. Use SETV,
which regulates on A0. R9 (1k) keeps a minimum load so low voltages stay
regulable with nothing connected. The shortest on-time the stage makes is about
0.45 us (simulation), so with nothing else connected the lowest steady output is
about 1.4 V; SETV below that holds the average by toggling between that pulse and off.

At reset, or with no sketch running, D9 floats and Q1 stays off (R3 holds Q3 off,
R4 pulls the driver to +12 V).

The e-stop gates the stage in hardware: U2 (74LVC1G17) buffers the bus E-stop,
and while it is low, open or unwired Q6 opens Q3's source, so Q1 stays off
whatever D9 does. For bench use without a backplane, feed bus pin 6 from the
Nano's 5V pin through 1 kΩ, as in the [first power-up](docs/testing.md). The BENCH
jumper JP1 on the back (silked "OPEN IN LOAF") does the same without the wire, but
then there is no stop to test; open it again before the slice goes into a loaf.

## Nano pin map

| Pin | Net | Purpose |
| --- | --- | --- |
| D2 | ESTOP_SNS | E-stop, LOW = stop: bus pin 6 through R1 (1k), R10 (100k) to GND, buffered by U2, read through R12 (1k) |
| D3 | INT | slot bus INT |
| D4 | SYNC | slot bus SYNC |
| D5 | LED | status LED D1 (WS2812B-4020) |
| D6 | BUS_REF | half of +5V: the analog comparator's + input, AIN0 |
| D7 | BUS_SNS | the 12 V bus / 3.5: the comparator's - input, AIN1 |
| D9 | switching | PWM to the gate driver (Timer1, 31.25 kHz) |
| A0 | feedback | Vout through R7 (20.0k) and R8 (10.0k): Vout / 3 |
| A3 | BUS_SNS | the same point as D7, for `bus:` in STATUS |
| A4 / A5 | I2C_DAT / I2C_CLK | slot bus I2C |

## Status

- Built: not yet built. The silkscreen title reads "G3 r1 12-2026".
- Assembly: the hand parts are A1, C5, C9, D1, J1, J2 and L2. Solder D1
  after the JLC panel's rails are off and the edge is sanded; a break-off tab sits partly in front of it. C5 and C9 are polarised: the long lead (+) goes
  in the square pad, at the "+" mark, and the stripe (-) over the filled half of the circle. A
  reversed one can burst. C5 is across the 12 V bus.
- Before the first `ON`, check R4 with a meter: power off, the Slice out of the Loaf, red lead on
  +12V (C5's +), black on Q3's drain, the single-pin side. It reads about 2.2k; 10k or more means
  that R4 is open. Q1 then does not turn off between pulses and J2 gets the full bus: about 12 V
  at any duty from 5 % up in simulation. Under `SET` the sketch does not cut this off, because it
  is below the 13 V limit. `OFF` and the e-stop still do.
- Tested: no bench records, and the firmware has not run on a board. Do the
  [first power-up](docs/testing.md) before you connect anything to J2. The switch
  stage has a SPICE check and the e-stop handling host tests (see Use).

## Use

Firmware: `firmware/slice_buck/slice_buck.ino`, a serial sketch. It does
not answer on the slot I2C bus yet, so a Loaf's controller cannot reach it: commands
come over the Nano's USB only. There is no link timeout. If the computer or its cable
fails, the output stays as it was until the e-stop, unless the bus dips (see
[below](#what-a-load-step-or-a-bus-dip-does)). Build it with `pio run` in `firmware/`;
`make -C test/host` there runs its host tests, after `pio pkg install`.

The 5 V buck starts at about 7.6 V on the bus (8.1 V at most) and stops at about 6.7 V (7.4 V at
most), so it stays off while only USB feeds the Slice. D4 keeps USB off the 12 V: on USB alone this
Slice puts no more than the diode's leakage on the bus, under 0.5 V across 1 kΩ. Unplug USB before
you switch the Loaf off all the same: other Slices may lack this diode, and then put about 4 V there.

E-stop: the sketch reads D2 on every loop pass, with no internal pull-up.
While D2 is LOW the output is off, `ON` answers `ERR: ESTOP`, and the status
LED is red. Once D2 has been HIGH for 25 ms, `ON` restarts the output; it never
restarts by itself. The mode and setpoint stay as they were.

Watchdog: a 250 ms hardware watchdog resets the Nano if the loop hangs. D9 then
floats, so Q1 goes off, and the sketch starts with the output off. A reset loses
the SETV setpoint, the SET duty and the `SETTOP` calibration. The sketch says so
on serial: a line that starts `Buck ready.` means that it has just started. Send
`SETTOP`, the setpoint and `ON` again after one. The line also names what reset the
Nano, such as `Reset: watchdog.`, but optiboot hides that from the sketch, and it
then usually says `unknown`. Recovery works with the "New Bootloader" (optiboot)
and with no bootloader. With the old one (ATmegaBOOT) the Nano may keep resetting
before it reaches the sketch, until its power is cycled: I read that in the
bootloader's source and have not tested it.

Serial at 115200 baud, one command per line. Wait for each reply before the next
command, otherwise bytes are lost: the receive buffer holds 63, and the sketch
takes no command while it prints. When the buffer has been full, the sketch turns
the output off, prints `ERR: OVERRUN`, and drops everything it receives until the
line has been idle for 100 ms. It does that because the lost bytes may have been
an `OFF`, and what is left can join up into a setpoint that was never sent. The
status LED is amber until `ON`, and the mode and setpoint stay.

A line begun before a stop was released, or before a cut-off, does not run after it.
It answers `ERR: STALE, send it again`. Half an `ON` left waiting cannot turn the
output on. Only an `OFF` always counts, however old it is, and at the end of any line,
also behind half a line that was cut: `SETV 5OFF` turns the output off. With anything but
spaces behind it, it is no `OFF`.

A line that stops for 5 s before its end is dropped then, with the answer
`ERR: line cut, send it again`, so half an `ON` or `SETV 1` cannot run later. An `OFF`
that waits like that counts then.

So do not paste a long list of commands: replies are longer than most commands, so
the sketch falls behind and the paste cuts the output off. Twenty short lines at
once did that in simulation. Even ten can, when they arrive around the
once-a-second STATUS line.

A line over 80 characters is refused. A number that is malformed or out of range
answers `ERR` and changes nothing.

| Command | Does |
|---|---|
| `ON` | Enable the output: resumes SETV regulation, or ramps up from 0 to the last SET duty. |
| `OFF` | Disable the output (D9 low, Q1 off). |
| `SETV <0-12>` | Regulate Vout to this many volts. The setpoint ramps at 5 V/s. |
| `SET <0-255>` | Open-loop duty (0-255 scaled onto the 9-bit timer); leaves SETV. Goes up in a ramp and down at once, see below. |
| `SETTOP <ohm>` | Calibrate the divider's top resistor, 17000-23000 (default 20000). The range covers 1 % resistors and a 5 V rail from 4.6 to 5.4 V, and keeps the 13 V cut-off inside A0's range. |
| `STATUS` | Print the state; also printed once a second. |

Over-voltage cut-off: the output turns off and the sketch prints `ERR: OV` if Vout
stays above 13 V for 50 ms, or more than 1 V above the SETV setpoint for 50 ms. The 50 ms
count from when the stage was still switching, or from when Vout has risen by 1 V with the
duty at 0. That covers a Q1 that has failed short or leaks, and another source on J2, also
when Vout rises slowly. Then turning the output off does not bring Vout down: switch the
12 V off.

Once the duty is at 0, each 0.1 V that Vout falls starts the count again. So an output that
only discharges, after a load has been switched off or the setpoint lowered, normally does
not trip it. The status LED is amber until `ON` restarts it. The mode and setpoint stay, so
after a trip under SETV, `ON` regulates again.

**A fault that is already there at `ON`,** also at the first one after a power-up, is
reported after about 5 s: `ON` first takes the voltage on J2 for a charged output, which
falls by 0.1 V within that time as R9 discharges it. Each `ON` starts the 5 s again. Until then the status LED is green, so
check `est_vout`: with nothing wrong it falls to the setpoint. Two limits:

- With more than 50 mF on J2 the discharge is slower, and `ERR: OV` can come without a
  fault. Discharge it, or set `SETV` near its voltage.
- A fault that holds J2 less than 1 V above the setpoint, or any under `SET`, is not seen
  below 13 V.

Under-voltage cut-off: the output turns off the same way, with `ERR: UV`, when Vout
reads

- under SETV, 0 V for 10 ms while the duty is 9 % or more;
- under SETV, under 60 % of the setpoint for 0.5 s at the highest duty that setpoint may
  have;
- under `SET`, and from SETV 8.3 up, less than 0.9 × (duty − 68) / 52 volts for three
  samples, about 4 ms, with the duty as STATUS shows it (0-511). That is 7.7 V at full
  duty and 3.3 V at `SET 128`; up to `SET 33` there is no limit. A 9.8 V bus gives more
  than that with 3 A drawn, and a load step of 3 A did not trip it in simulation.

The cause is an A0 that has lost Vout (R7 open, R8 shorted). A low 12 V is cut off before that, see
below. In simulation, with a lost A0:

| A0 lost | Load | What the load sees |
| --- | --- | --- |
| before `ON`, SETV 5 | none | up to 3.3 V |
| before `ON`, SETV 1 | none | up to 3.3 V, over 1.1 V for 0.53 s |
| while holding 5 V | none | up to 6.2 V, over 5.5 V for 56 ms |
| while holding 5 V | 5 Ω | up to 7.6 V, over 5.5 V for 9 ms |

A low setpoint is no protection: the excess is the same, and longer. Find the fault,
and take the load off J2, before you send `ON` again. A bus of 9.8 V with 3 A drawn
does not trip the cut-off at any setpoint.

**It does not catch an A0 that is stuck at another value.** Stuck between 60 % of
the setpoint and the setpoint, it lets the output go to the highest duty with no error:
at SETV 5 that is 7.6 V into 5 Ω, and near 12 V with nothing connected. Below 60 %,
the load sees that until the 0.5 s are over. It is not a protection against a short or
an overload either. Upwards `SET` has only the 13 V limit, which acts after 50 ms. It
does not need A0 to drive the output, but it cuts off when A0 reads too low. A load that
12 V would destroy needs its own over-voltage protection.

**Bus cut-off:** the output turns off when the 12 V falls under about 8.8 V, within some 20 to 50 µs, and
**stays off when the bus comes back, until `ON`.** It holds for SETV and `SET` alike. The sketch then prints
`ERR: BUS DIP`, and the LED is amber.

- **How it works.** The Nano's analog comparator compares the bus (D7) with half of +5V (D6). Its interrupt
  turns D9 off and sets a latch that every write to D9 checks. Only `ON` clears it. In a simulated Nano D9
  was off 2 to 3 µs after the comparator, and it can take about 35 µs while the LED changes colour. R15 to R17
  with C13 add 16 µs.
- **The limit is 1.75 × +5V:** 8.8 V at 5.02 V, and 8.1 to 9.4 V with all tolerances (1 % resistors, +5V of
  4.9 to 5.1 V, 40 mV of offset in the comparator, and the leakage of the pins).
- **The price: a motor that starts on the same Loaf switches the output off** if it pulls the bus under the
  limit. If that happens, give the motor its own supply, or a stronger 12 V. A bus of 10.8 V behind 0.3 Ω did
  not trip it in simulation with 3 A switched on and off, also with the limit at 9.4 V.
- **`ON` needs a bus of about 9.1 V.** Under that it answers `ERR: BUS LOW bus:8.9V, output off`, so the
  output cannot run at the edge of the limit.
- **While the output is off** nothing trips, and a dip prints nothing.
- STATUS shows the voltage as `bus:`. It is measured against +5V, so on USB alone it reads up to 15 % high.

Two more checks stand behind the comparator, for a broken D6 or D7:

- `ERR: BUS LOW vout:`, when A3 has read the bus under about 8.4 V for 3 ms.
- `ERR: BUS vout:`, when +5V falls. The buck for +5V (U1) stops when the bus is under about 6.7 V, 6.1 to 7.4 V
  with tolerances, and +5V then falls to what USB gives through the Nano's diode, 4.3 to 4.9 V. The sketch
  reads the Nano's own 1.1 V reference against +5V, and cuts off after two readings that are 2.7 % high, 2 to
  3 ms later. That needs a fall of at least 0.15 V: [testing](docs/testing.md), step 5, measures it. If this
  one comes with a good 12 V, the reading is noisy.

**If you see one of these two and not `ERR: BUS DIP`, the comparator did not work:** check R15 to R19, C13 and
C14.

**`ERR: BUS WATCH bus:12.0V` on `ON`:** A3 sees the bus, but the comparator does not agree. Check R15 to
R19, C13 and C14. If the bus was dipping at that moment, `ON` works the next time.

**`ERR: BUS DIP` after every `ON`, but `bus:` reads 12 V?** The 12 V sags only while the load draws. Measure
+12V at the moment of the trip, and look for thin wires or a supply at its limit.

**This sketch belongs to this board.** On one without R15 to R19, D6, D7 and A3 are open: `ON` then answers
`ERR: BUS LOW` or `ERR: BUS WATCH`, or starts by chance, and the output can go off at any time. No such
board has been built.

### What a load step or a bus dip does

SETV corrects the output once a millisecond, so fast changes get through. In
simulation at SETV 5:

- **3 A switched on:** Vout falls to 0.6 V and is back at 95 % after 54 ms.
- **3 A switched off, 50 Ω left:** a peak of 7.0 V, over 5.5 V for 11 ms, then a dip to 3.9 V. At
  SETV 3.3 the dip goes to 1.8 V and lasts 41 ms. With nothing left the peak is 7.8 V, over 5.5 V for
  0.17 s, as only R9 discharges C9. The peak is the energy in L2 and the ringing of the output
  filter: no firmware stops it. So do not run logic from J2 beside a load that switches 3 A.
- **A bus dip** under the limit leaves almost no peak on J2. What the cut-off does not see is a dip that stays
  above it:

  | Setting | Bus under the limit, for any time | Bus down to just above the limit |
  | --- | --- | --- |
  | SETV 2 | 2.5 V, 4 A | 3.7 V, 5 A |
  | SETV 3.3 | 4.0 V, 4 A | 5.5 V, 6 A |
  | SETV 5 | 5.4 V, 4 A | 8.5 V, 7 A |
  | SETV 8 | 8.4 V, 6 A | 13.5 V, 8 A |
  | `SET 128` | 11.4 V, 9 A | 11.4 V, 7 A |
  | SETV 12, `SET 255` | 12.1 V, 9 A | 15.9 V, 10 A |

  These are the highest peaks on J2 and in L2, with nothing, 47 Ω or 3 A on J2, for dips of 0.02 ms to 1 s,
  and with the limit at 8.2 V as well as at 8.8 V. 11.4 V is what `SET 128` gives with nothing on J2, also
  without a dip. The 9 A come from a bus that goes to 0 V and back within 0.5 ms. C9 is rated 25 V and L2
  5.5 A. The model does not let L2 saturate, so the real current is higher. Without the comparator the peaks
  went up to 9.7 V at SETV 5 and 24.6 V at SETV 12.

  **A short on the bus also pulls J2 below zero,** as C9 empties through L2 and Q1: -2.6 V at SETV 5, -4.8 V
  at SETV 8 and -7.9 V at SETV 12 in simulation, for 2 ms at most. L2 then carries 5.5, 9.4 and 14.5 A
  backwards, through Q1's body diode. The table above counts only the current toward J2. C9 and many loads
  do not take that. No cut-off prevents it. A 12 V supply that is only switched off does not do it, as C5
  holds the bus up.

C9 is 470 µF for the first of these: with 100 µF the peaks are 9.1 V and 9.9 V. After `OFF` or an
e-stop with nothing connected, C9 takes about 1 s to fall from 12 V to 1 V.

**With the USB cable out** the comparator cuts off just the same. If the bus stays away, +5V goes too and the
Nano resets. D9 then floats, R3 holds Q3 off, and Q1 stays off. The output stays off when the bus comes back,
until you send the setpoint and `ON` again.

**Switch the 12 V on before `ON`.** With no bus, `ON` answers `ERR: BUS LOW` and the output stays off, also when
the bus comes back.

**If the 12 V fails while the output is on and USB is in, the Nano goes on,** and `ERR: BUS DIP` cuts the output
off once the bus has fallen to about 8.8 V. That depends on what holds the bus up. In simulation, with C5
alone, and in brackets with 680 µF more, as on a Loaf:

| Setting | R9 alone | 47 Ω | 3 A |
| --- | --- | --- | --- |
| SETV 3.3 | 30 ms (0.14 s) | 17 ms (69 ms) | 1 ms (3 ms) |
| SETV 5 | 29 ms (0.13 s) | 11 ms (45 ms) | 1 ms (3 ms) |
| SETV 8 | 27 ms (0.12 s) | 7 ms (25 ms) | 1 ms (2 ms) |
| `SET 128` | 56 ms (0.13 s) | 8 ms (31 ms) | 1 ms (3 ms) |
| SETV 12, `SET 255` | 70 ms (0.14 s) | 9 ms (18 ms) | 1 ms (2 ms) |

All this needs the stop line to be fed. If its 5 V comes from a controller that fails with the 12 V, the stop
turns the output off, and it stays off until `ON`.

For a load that cannot take these peaks, add a clamp, or capacitance at the load. With 1 mF or
more there, switching 3 A off with nothing else drawing can end in `ERR: OV` in
simulation, because Vout stays more than 1 V high for over 50 ms. At SETV 0.5 and below
it can without that.

SETV also caps the duty at what the setpoint needs from a 9.8 V bus with 3 A drawn. On a bus between the
limit and 9.8 V a heavy load can therefore get less than its setpoint, with no error: `est_vout` shows it.
From SETV 8.3 up there is no cap.

### The duty ramp

`SET`, and `ON` after it, raise the duty by at most 5 counts of 511 per millisecond, from
the duty in use: about 0.1 s from 0 to 100 %. The last step, from about 97 % to 100 %, is
taken at once. A step from 0 to 100 % rings L2 and C9: 20.5 V on J2 and 15 A in L2 in the
SPICE check, where L2 does not saturate. L2 is rated 5.5 A, so on the board the current
would go higher. A step from 50 to 100 % gives 15 V. With the ramp the peak is 12.3 V, and
L2 carries the load current plus at most about 1 A.

- Going down, `OFF`, the e-stop and every cut-off are immediate. After one of them the
  duty is 0, nothing rises until `ON`, and the ramp then starts at 0.
- The reply `OK: PWM=` comes at once, not when the ramp is done. In STATUS, `duty:` is
  the duty in use and `target:` the one it goes to.
- The same `SET` again, or `ON` again, changes nothing. A new `SET` during a ramp goes on
  from the duty in use, or cuts it if it is above.
- From SETV to `SET` it starts at the duty that SETV had.

The switch stage has a SPICE check in `hardware/sim/`: run
`python3 hardware/sim/check.py` from the repo root with `kicad-cli` and
`ngspice` on PATH.

---

<div align="center">
  <p>
    <img src="https://img.shields.io/badge/Developed_by-UWO--FAST--et--al-orange" alt="Developed by UWO-FAST et al.">
    <img src="https://img.shields.io/badge/Powered_by-Open_Source-blue" alt="Powered by Open Source">
  </p>
</div>
