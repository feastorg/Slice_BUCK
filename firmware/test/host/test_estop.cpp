// The e-stop on D2: LOW holds the output off, and only HIGH and a new ON
// bring it back. Also the over- and under-voltage and bus cut-offs, the serial commands and the
// watchdog.
#include <vector> // before the macros of Arduino.h
#include <Arduino.h>
#include "check.h"
#include "late_byte.h"

// Timer1, as the sketch uses it.
uint8_t TCCR1A, TCCR1B;
uint16_t ICR1, OCR1A;
enum { WGM11 = 1, COM1A1 = 7, CS10 = 0, WGM12 = 3, WGM13 = 4 };

// The Arduino builder declares a sketch's functions; here only these are used
// before they are defined.
void formatStatusPart();
void markStale();
#include "../../slice_buck/slice_buck.ino"

static const int ESTOP = 2, PWM = 9;

// The Nano's 1.1 V reference read against +5V. As on the chip, the first reading after
// another channel is wrong, and the second still has some of A0's charge in it, unless GND
// was read before.
static int rail = 224;
static int railReads;
static bool railNoise = false; // random, 1 count rms
static int noise()
{
    static uint32_t x = 1;
    double sum = 0;
    for (int i = 0; i < 12; i++)
    {
        x = x * 1103515245u + 12345u;
        sum += (x >> 8 & 0xFFFF) / 65536.0;
    }
    return railNoise ? (int)floor(sum - 6 + 0.5) : 0;
}
static bool badMux = false;
static uint16_t convertStub(uint8_t admux)
{
    static int before = -1, wrong = 0;
    const int mux = admux & 0x0F;
    badMux |= admux != (_BV(REFS0) | mux) || (mux != 0x0E && mux != 0x0F);
    const int last = before;
    before = mux;
    if (mux == 0x0F)
        return 0;
    if (last == 0x0E)
    {
        before = -1; // analogRead(A0) comes next
        railReads++;
        return rail + wrong + noise();
    }
    wrong = last == 0x0F ? 0 : 12;
    return 40;
}

static bool driving() { return (TCCR1A & _BV(COM1A1)) || hostLevel[PWM] == HIGH; }
// The status LED's last frame, green-red-blue.
static bool ledRed() { return bsc_host_led_frame[1] == 50 && bsc_host_led_frame[0] == 0; }
static bool ledAmber() { return bsc_host_led_frame[1] == 50 && bsc_host_led_frame[0] == 16; }
static bool ledGreen() { return bsc_host_led_frame[1] == 0 && bsc_host_led_frame[0] == 25; }
static bool printed(const char *s) { return Serial.out.find(s) != std::string::npos; }

static void run(int ms)
{
    while (ms--)
    {
        hostMs++;
        loop();
    }
}
static void send(const char *line)
{
    Serial.out.clear();
    Serial.in += line;
    Serial.in += "\n";
    // A command waits while a STATUS line goes out.
    for (int i = 0; i < 50 && !Serial.in.empty(); i++)
        run(1);
}
// The A0 reading for an output of this many volts, rounded down.
static void vout(float v) { hostAnalog[A0] = (int)(v / 3 * 1023 / 5); }
static bool refused(const char *line)
{
    send(line);
    return printed("ERR: ") && !printed("OK: ");
}
// The e-stop pressed for A0 reads 2 and 3, a stop shorter than four pairs of
// commands take to read, if one pass reads them all.
static int reads;
static void dipEstop(uint8_t)
{
    reads++;
    hostLevel[ESTOP] = reads >= 2 && reads < 4 ? LOW : HIGH;
}
static void boot(int level)
{
    hostLevel[ESTOP] = level;
    hostMsStep = 1;
    setup();
    hostMsStep = 0;
}

// Runs until the duty is `to`, checks that no 1 ms step is over 5 counts, but
// for the last one, from 495 or so to full on, and returns the steps it took.
static int rampTo(int to, int from)
{
    CHECK(duty >= from);
    int ms = 0;
    for (int last = duty; last != to && ms < 1000; last = duty, ms++)
    {
        run(1);
        CHECK(duty >= last && (duty <= last + 5 || (duty == 511 && last >= 491)));
    }
    return ms;
}

static int disables, enables;
static unsigned long enabledAt;
static void onDisable()
{
    disables++;
    CHECK(!hostWdtOn);
    CHECK(hostMode[PWM] == -1); // before anything else in setup()
}
static void onEnable()
{
    enables++;
    enabledAt = hostMs;
}

int main()
{
    hostConvert = convertStub;
    hostAnalog[A3] = 689; // the bus at 11.8 V: / 3.5, against 5 V
    // The watchdog, still on after its own reset, goes off first and comes on
    // after the boot second. The start line says what a reset lost.
    hostWdtOn = true;
    hostOnWdtDisable = onDisable;
    hostOnWdtEnable = onEnable;
    // Held at power-up.
    boot(LOW);
    CHECK(disables == 1 && enables == 1);
    CHECK(enabledAt >= 1000);
    CHECK(hostWdtOn && hostWdtTimeout == WDTO_250MS);
    CHECK(hostWdtResets == 0);
    run(10);
    CHECK(hostWdtResets == 10);
    CHECK(printed("\r\nBuck ready. Reset: watchdog. Output off, SET 0, SETTOP 20000. CMDS: "));
    CHECK(MCUSR == 0);
    CHECK(!strcmp(reinterpret_cast<const char *>(resetCause(_BV(PORF) | _BV(BORF))), "power-on"));
    CHECK(!strcmp(reinterpret_cast<const char *>(resetCause(_BV(EXTRF))), "reset pin"));
    CHECK(!strcmp(reinterpret_cast<const char *>(resetCause(0)), "unknown"));
    CHECK(hostMode[ESTOP] == INPUT);
    CHECK(!driving());
    send("SET 128");
    send("ON");
    CHECK(printed("ERR: ESTOP"));
    CHECK(!driving());
    CHECK(ledRed());

    // Released: still off until ON.
    hostLevel[ESTOP] = HIGH;
    run(100);
    CHECK(!driving());
    send("ON");
    CHECK(printed("OK: ON"));
    CHECK(driving());
    CHECK(ledGreen());

    // One LOW sample stops it, open loop.
    hostLevel[ESTOP] = LOW;
    run(1);
    CHECK(!driving());
    CHECK(printed("ERR: ESTOP"));
    hostLevel[ESTOP] = HIGH;
    run(1);
    send("ON"); // inside the 25 ms release debounce
    CHECK(!driving());
    run(100);
    CHECK(!driving());

    // The stop left SET mode and its duty.
    CHECK(!regulate);
    vout(12); // what a duty gives with little load
    send("ON");
    run(60); // the duty ramps up
    CHECK(duty == 257);

    // The bus goes: U1 stops, and +5V falls from 5.02 to 4.65 V, which is what USB gives.
    // The output is off after two readings, says so, and stays off when the bus is back.
    for (const char *mode : {"SETV 2", "SETV 3.3", "SETV 5", "SETV 8", "SETV 12", "SET 60", "SET 128", "SET 255"})
        for (int gone : {2, 3, 5, 100})
        {
            const bool setv = mode[3] == 'V';
            send("OFF");
            rail = 224;
            run(50);
            vout(setv ? atof(mode + 5) : 12);
            send(mode);
            send("ON");
            run(setv ? 2600 : 150);
            CHECK(driving() || setv);
            Serial.out.clear();
            rail = 242;
            run(1);
            CHECK(enabled && !printed("ERR"));
            run(1);
            CHECK(!enabled && !driving() && duty == 0);
            CHECK(printed("ERR: BUS vout:") && printed("V, output off\r\n"));
            run(gone);
            CHECK(ledAmber());
            rail = 224;
            run(3000);
            CHECK(!enabled && !driving() && ledAmber() && regulate == setv);
            send("ON");
            run(100);
            CHECK(enabled && ledGreen());
        }
    // One reading alone does nothing, and neither do 5 counts, 2.2 %.
    vout(5);
    send("SETV 5");
    Serial.out.clear();
    for (int i = 0; i < 200; i++)
    {
        rail = i % 2 ? 224 : 242;
        run(1);
    }
    rail = 224;
    run(50);
    rail = 229;
    run(300);
    CHECK(enabled && !printed("ERR"));
    rail = 224;
    run(2100); // railRef has followed by a count, and comes back
    CHECK(railRef == 224);
    rail = 230;
    run(2);
    CHECK(!enabled && printed("ERR: BUS"));
    // While the bus is gone, ON is off again after two readings.
    rail = 242;
    send("OFF");
    run(500);
    Serial.out.clear();
    send("ON");
    run(3);
    CHECK(!enabled && printed("OK: ON") && printed("ERR: BUS"));
    // A drift over hours is no fault, up or down: 1 count in 2 s here.
    rail = 224;
    run(100);
    send("ON");
    Serial.out.clear();
    for (int i = 0; i < 40; i++)
    {
        rail += i < 20 ? 1 : -1;
        run(2000);
    }
    CHECK(enabled && !printed("ERR"));
    // A Nano that starts on USB alone takes what it finds, and then the bus comes.
    send("OFF");
    rail = 242;
    hostOnWdtDisable = hostOnWdtEnable = nullptr;
    boot(HIGH);
    CHECK(railRef == 242);
    rail = 224;
    run(100);
    CHECK(railRef == 229); // most of it at once
    run(6000);
    CHECK(railRef == 224);
    Serial.out.clear();
    run(1000);
    CHECK(railReads > 100000 && !printed("ERR")); // and nothing is said with the output off
    rail = 242;
    run(50);
    CHECK(!printed("ERR"));
    rail = 224;
    run(100);
    // A noisy reading for 5 minutes: no trip, and railRef stays in the middle. A lost bus
    // still shows within a few milliseconds.
    send("ON");
    Serial.out.clear();
    railNoise = true;
    int lowest = 999, highest = 0;
    for (int i = 0; i < 300000; i++)
    {
        run(1);
        lowest = min(lowest, (int)railRef);
        highest = max(highest, (int)railRef);
    }
    CHECK(enabled && !printed("ERR"));
    CHECK(lowest >= 221 && highest <= 227);
    rail = 242;
    run(3);
    CHECK(!enabled && printed("ERR: BUS"));
    railNoise = false;
    rail = 224;
    run(5000);
    // Half an ON from before the bus went does not run after it.
    send("ON");
    Serial.in = "O";
    run(3);
    rail = 242;
    run(3);
    rail = 224;
    run(100);
    Serial.in += "N\n";
    run(60);
    CHECK(!enabled && printed("ERR: STALE, send it again\r\n"));
    send("SET 128");

    // Regulating: a stop drops the integrator, and ON goes back to the SETV
    // setpoint, not to the SET duty from before.
    vout(2.6f);
    send("SETV 5");
    send("ON");
    run(500);
    CHECK(duty == 328); // Vout stays low, so the loop is wound up to its ceiling
    hostLevel[ESTOP] = LOW;
    run(1000);
    CHECK(!driving());
    CHECK(integ == 0.0f);
    hostLevel[ESTOP] = HIGH;
    run(100);
    CHECK(!driving());
    send("ON");
    CHECK(regulate);
    CHECK(duty < 20);

    // An over-voltage cut-off shows amber until ON.
    hostAnalog[A0] = 1023;
    run(100);
    CHECK(!driving());
    CHECK(printed("ERR: OV"));
    CHECK(ledAmber());
    hostAnalog[A0] = 0;
    send("ON");
    run(1);
    CHECK(ledGreen());

    // It trips on more than 1 V above the SETV setpoint, for 50 samples in a
    // row, also when the loop has the duty at 0 before that. ON goes back to
    // regulating, not to the last SET duty.
    send("OFF");
    send("SET 255");
    send("SETV 5");
    vout(4.5f);
    send("ON");
    run(1100); // the setpoint has ramped to 5 V, and the loop is wound up
    CHECK(v_ramp == 5.0f && duty == 328);
    Serial.out.clear();
    vout(5.99f);
    run(60);
    CHECK(enabled && duty == 0);
    vout(4.5f);
    run(500);
    CHECK(duty == 328);
    vout(6.05f);
    run(49);
    CHECK(enabled && duty == 0);
    vout(4.5f);
    run(300);
    vout(6.05f);
    run(49);
    CHECK(enabled);
    CHECK(!printed("ERR: OV"));
    run(1);
    CHECK(!enabled && !driving());
    CHECK(printed("ERR: OV"));
    run(100);
    send("STATUS");
    run(50);
    CHECK(printed("run:0 ") && printed("mode:SETV ") && printed("target:5.00V"));
    // A capacitor that discharges with the duty at 0 is not a fault, however long
    // it takes: a load switched off, or a lower setpoint.
    vout(4.5f);
    send("ON");
    run(500);
    Serial.out.clear();
    for (float v = 9.5f; v > 5.2f; v -= 0.01f)
    {
        vout(v);
        run(1);
    }
    CHECK(enabled && !printed("ERR"));
    vout(4.9f);
    run(20);
    vout(5);
    send("SETV 1");
    run(2000);
    CHECK(enabled && duty == 0 && !printed("ERR"));
    send("OFF");
    // With the duty at 0, a fall of 0.13 V is enough to say so. 0.07 V is not.
    for (float fallen : {6.47f, 6.53f})
    {
        send("SETV 5");
        vout(4.5f);
        send("ON");
        run(600);
        vout(6.6f);
        run(45);
        CHECK(enabled && duty == 0);
        vout(fallen);
        run(4);
        CHECK(enabled);
        run(30);
        CHECK(enabled == (fallen < 6.5f));
        send("OFF");
    }
    // A fall starts the count again, it does not end it: Q1 fails short, and Vout
    // rings above the bus before it stays there.
    send("SETV 5");
    vout(4.5f);
    send("ON");
    run(600);
    Serial.out.clear();
    vout(12.9f);
    run(8);
    vout(12);
    run(49);
    CHECK(enabled && duty == 0);
    run(3);
    CHECK(!enabled && printed("ERR: OV"));
    // Noise is not a fall: Vout 1.6 V over the setpoint, +-0.07 V, duty at 0.
    vout(4.5f);
    send("ON");
    run(600);
    int stayed = 0;
    for (; enabled && stayed < 300; stayed++)
    {
        vout(stayed % 2 ? 6.67f : 6.53f);
        run(1);
    }
    CHECK(!enabled && stayed < 100);
    // A slow rise: the duty is at 0 long before Vout is 1 V over. 0.02 V a sample
    // is 20 V/s. Then one that waits at 0.5 V over before it goes on.
    for (float wait : {0.0f, 0.5f})
    {
        vout(5);
        send("ON");
        run(1000);
        float v = 5;
        for (; v < 5 + wait; v += 0.02f)
        {
            vout(v);
            run(1);
        }
        run(500);
        CHECK(enabled);
        for (; enabled && v < 12; v += 0.02f)
        {
            vout(v);
            run(1);
        }
        CHECK(!enabled && v < 7.5f);
    }
    // ON into a charged output, 10 mF at 9 V, is no fault: after that ERR: OV, at a
    // lower setpoint and at a higher one, and in the first second after a reset.
    for (const char *target : {"SETV 5", "SETV 1", "SETV 11"})
        for (float from : {0.0f, 9.0f})
        {
            ovFrom = from; // 0 as after a reset
            Serial.out.clear();
            float v = 9;
            vout(v);
            send(target);
            send("ON");
            for (int i = 0; i < 3000 && v > 1; i++)
            {
                vout(v);
                run(1);
                v -= regulate && v > v_ramp ? v / 10000 : 0; // 1 kOhm on 10 mF
                if (v < v_ramp)
                    v = v_ramp;
            }
            CHECK(enabled && !printed("ERR"));
            send("OFF");
        }
    // Nor is a setpoint that is lowered while the output is charged.
    vout(9);
    send("SETV 9");
    send("ON");
    run(100);
    Serial.out.clear();
    send("SETV 2");
    for (float v = 9; v > 7; v -= 0.0009f)
    {
        vout(v + (hostMs % 2 ? 0.03f : 0)); // 2 counts of noise
        run(1);
    }
    CHECK(enabled && duty == 0 && !printed("ERR"));
    send("OFF");
    vout(4.5f);
    send("SETV 5");
    // An over-voltage that creeps past the limit while the stage still switches:
    // up 0.05 V a sample to 1.5 V over, with the loop wound up.
    vout(4);
    send("ON");
    run(1200);
    CHECK(duty == 328);
    for (float v = 5; v < 6.5f; v += 0.05f)
    {
        vout(v);
        run(1);
    }
    run(60);
    CHECK(!enabled);
    // A fault that is there at ON, as after a power-up with Q1 shorted: 12 V on J2
    // that does not fall. It is reported after 5 s, not before.
    vout(12);
    send("SETV 5");
    send("ON");
    run(1400); // the setpoint has ramped down
    Serial.out.clear();
    run(3500);
    CHECK(enabled && !printed("ERR"));
    run(700);
    CHECK(!enabled && printed("ERR: OV"));
    // Noise and a bus that moves by 0.1 V do not put it off.
    send("ON");
    for (int i = 0; i < 6600; i++)
    {
        vout(12 - (i / 700 % 2 ? 0.1f : 0) - (i % 2 ? 0.03f : 0));
        run(1);
    }
    CHECK(!enabled);
    // 50 mF that R9 discharges falls by 0.1 V often enough, down to where the
    // loop takes over.
    vout(2.6f);
    send("SETV 0.5");
    Serial.out.clear();
    send("ON");
    float charged = 2.6f;
    for (int i = 0; i < 60000 && charged > 0.5f; i++)
    {
        charged -= charged / 48400;
        vout(charged + (i % 2 ? 0.03f : 0));
        run(1);
        if (charged < 1.5f)
            break;
    }
    CHECK(enabled && !printed("ERR"));
    send("OFF");
    vout(4.5f);
    send("SETV 5");
    // Above 13 V a fall changes nothing.
    vout(4.5f);
    send("ON");
    run(600);
    vout(14.5f);
    run(25);
    vout(13.5f);
    run(24);
    CHECK(enabled);
    run(1);
    CHECK(!enabled);
    // At 0.25 V over the setpoint and more, the duty comes down four times as
    // fast: 2.5 counts per volt and ms below that, 10 above.
    send("SETV 5");
    vout(4.5f);
    send("ON");
    run(600);
    CHECK(duty == 328);
    vout(5.2f);
    run(20);
    CHECK(duty > 310);
    vout(4.5f);
    run(300);
    vout(6);
    run(20);
    CHECK(duty > 110 && duty < 140);
    vout(5);
    run(100);
    vout(0);
    send("OFF");
    send("ON");
    CHECK(regulate);
    run(30);
    CHECK(driving() && duty < 20);

    // Vout under 60 % of the setpoint at full duty, for 500 samples in a row, cuts
    // the output off: A0 has lost it, and the stage may be at 12 V.
    send("OFF");
    vout(5);
    send("SETV 8");
    send("ON");
    run(3000);
    CHECK(v_ramp == 8.0f && duty == 484 && driving());
    Serial.out.clear();
    vout(4.7f);
    run(499);
    CHECK(driving());
    vout(4.9f);
    run(1);
    vout(4.7f);
    run(499);
    CHECK(driving());
    CHECK(!printed("ERR"));
    run(1);
    CHECK(!driving());
    CHECK(printed("ERR: UV vout:4.6"));
    run(1);
    CHECK(ledAmber());
    run(1000);
    CHECK(!driving());
    // ON regulates again, with a new count. The duty stops at what the setpoint
    // needs from a 9.8 V bus with 3 A drawn, and the cut-off works there too.
    for (const auto &c : {std::pair<const char *, int>{"SETV 1", 120}, {"SETV 5", 328}, {"SETV 8.2", 494}})
    {
        const float target = atof(c.first + 5);
        vout(target * 0.62f);
        send(c.first);
        send("ON");
        CHECK(regulate);
        run(2500);
        CHECK(v_ramp == target && duty == c.second && driving());
        vout(target * 0.58f);
        run(499);
        CHECK(driving());
        run(1);
        CHECK(!driving());
    }
    // A 4 V bus with 3 A drawn, as a Nano at 4.35 V reads it: 15 % high. Vout is
    // from the simulation. It cuts off after half a second, not before.
    for (const auto &c : {std::pair<const char *, float>{"SETV 3.3", 1.54f}, {"SETV 5", 2.32f}, {"SETV 8", 3.68f}})
    {
        vout(atof(c.first + 5));
        send(c.first);
        send("ON");
        run(2500);
        vout(c.second * 5 / 4.35f);
        run(400);
        CHECK(driving());
        run(300);
        CHECK(!driving() && printed("ERR: UV"));
    }
    // The limit follows the ramped setpoint, not the target: a heavy load that
    // holds Vout at 70 % of the ramp, with the duty at its cap, is not a fault.
    vout(0);
    send("SETV 12");
    send("ON");
    int atCap = 0;
    while (v_ramp < 7.5f && enabled)
    {
        run(1);
        vout(0.7f * v_ramp);
        atCap += duty == dutyMax;
    }
    CHECK(driving() && atCap > 1000);
    send("OFF");
    // From SETV 8.3 nothing caps the duty. Then Vout under what full duty gives
    // from a low bus with 3 A drawn, 7.67 V, cuts off after 3 samples.
    vout(7.8f);
    send("SETV 12");
    send("ON");
    run(3000);
    CHECK(v_ramp == 12.0f && duty == PWM_TOP && driving()); // a low bus is not a fault
    Serial.out.clear();
    vout(7.6f);
    run(2);
    vout(7.8f);
    run(1);
    vout(7.6f);
    run(2);
    CHECK(driving() && !printed("ERR"));
    run(1);
    CHECK(!driving() && printed("ERR: UV vout:7.6"));
    run(1);
    CHECK(ledAmber());
    vout(6.5f); // the same reading under the cap is only a dip
    send("SETV 8.2");
    send("ON");
    run(400);
    CHECK(driving());
    send("OFF");
    run(1); // from here the last SETV was capped
    send("SETV 5");
    // An A0 that reads 0, or 2 counts, cuts off sooner: 10 samples in a row at 48
    // counts of duty or more. 3 counts do not.
    for (int raw : {0, 2, 3})
    {
        hostAnalog[A0] = raw;
        send("ON");
        for (int i = 0; i < 1000 && duty < 48; i++)
            run(1);
        run(9);
        CHECK(driving());
        Serial.out.clear();
        run(1);
        CHECK(driving() == (raw == 3));
        CHECK(printed("ERR: UV vout:") == (raw < 3));
        run(1);
        CHECK(ledAmber() == (raw < 3));
    }
    // Not with a sample above that in between.
    send("OFF");
    hostAnalog[A0] = 3;
    send("ON");
    run(400);
    hostAnalog[A0] = 0;
    run(9);
    hostAnalog[A0] = 3;
    run(1);
    hostAnalog[A0] = 0;
    run(9);
    CHECK(driving());
    run(1);
    CHECK(!driving());
    vout(0);
    // In SET mode each duty has its limit: 0.9 * (duty - 68) / 52 volts, none up
    // to 68 counts. 3 samples under it cut off, and ON starts from 0 again.
    vout(12);
    send("SET 255");
    send("ON");
    run(2000);
    CHECK(driving() && duty == PWM_TOP);
    for (const auto &c : {std::pair<int, float>{200, 5.76f}, {128, 3.27f}, {60, 0.90f}})
    {
        char line[12];
        snprintf(line, sizeof line, "SET %d", c.first);
        vout(12);
        send(line);
        send("ON");
        run(120);
        vout(c.second + 0.05f);
        run(100);
        CHECK(driving());
        vout(c.second - 0.05f);
        run(2);
        vout(12);
        run(1);
        vout(c.second - 0.05f);
        run(2);
        CHECK(driving());
        Serial.out.clear();
        run(1);
        CHECK(!driving() && duty == 0 && printed("ERR: UV vout:"));
        vout(12); // the bus is back: nothing until ON
        run(200);
        CHECK(!driving());
    }
    vout(0); // a duty that may give nothing with a load
    send("SET 34");
    send("ON");
    run(1000);
    CHECK(driving() && duty == 68);
    // No bus at ON, or a dead A0: off before the duty is up.
    send("OFF");
    send("SET 255");
    Serial.in = "ON\n";
    int most = 0;
    for (int i = 0; i < 200; i++)
    {
        run(1);
        most = duty > most ? duty : most;
    }
    CHECK(!driving() && most > 68 && most < 90 && printed("ERR: UV vout:0.00V"));
    vout(12);
    send("SETV 5");
    send("ON");

    // Upwards SET has the 13 V limit, and ON restores the duty.
    send("SET 128");
    vout(12.9f);
    run(100);
    CHECK(driving());
    vout(13.1f);
    run(100);
    CHECK(!driving());
    CHECK(!regulate);
    vout(12);
    send("ON");
    run(60); // the duty ramps up
    CHECK(duty == 257);

    // A number that is malformed or out of range changes nothing.
    for (const char *bad : {"SETV nan", "SETV inf", "SETV abc", "SETV 5x", "SETV -1", "SETV 12.1",
                            "SET abc", "SET 5x", "SET -5", "SET 256", "SET 99999999999", "SET 1.5"})
        CHECK(refused(bad));
    CHECK(!regulate && duty == 257);
    for (const char *bad : {"SETTOP 1", "SETTOP 16999", "SETTOP 23001", "SETTOP 20k", "SETTOP nan"})
        CHECK(refused(bad));
    CHECK(R_TOP_OHM == 20000.0f);
    send("SETV 0");
    CHECK(printed("OK: V=0.00"));
    send("SETV 12");
    CHECK(printed("OK: V=12.00"));
    send("SET 0");
    CHECK(printed("OK: PWM=0"));
    send("SET 255");
    CHECK(printed("OK: PWM=255"));

    // At the lowest SETTOP the 13 V limit is still inside A0's range.
    send("SETTOP 17000");
    CHECK(printed("OK: RTOP=17000"));
    hostAnalog[A0] = 1022;
    run(100);
    CHECK(!driving());
    CHECK(printed("ERR: OV"));
    vout(12);
    send("SETTOP 20000");

    // SET's duty goes up by 5 counts per 1 ms and down at once.
    vout(12);
    send("OFF");
    send("SETV 5"); // SET 0 would be no change
    send("SET 255");
    CHECK(duty == 0 && !driving());
    send("ON");
    CHECK(rampTo(511, 0) >= 98); // 0 to 496 in steps of 5, then full on
    CHECK(driving() && !(TCCR1A & _BV(COM1A1)));
    // Down at once, and up again from there.
    Serial.in = "SET 100\n";
    run(1);
    CHECK(duty == 200);
    send("SET 200");
    CHECK(rampTo(401, 190) >= 37);
    // The same SET again, or ON again, neither restarts the ramp nor skips it.
    send("SET 0");
    CHECK(duty == 0 && !driving());
    send("SET 255");
    run(20);
    const int before = duty;
    CHECK(before >= 100 && before < 130);
    Serial.in = "SET 255\n";
    run(1);
    CHECK(duty == before + 5);
    Serial.in = "ON\n";
    run(2);
    CHECK(duty == before + 15);
    // A new SET in a ramp: a higher one goes on from here, a lower one that is
    // still above here just ends the ramp sooner, and one below cuts it.
    Serial.in = "SET 100\n";
    run(1);
    CHECK(duty == before + 20);
    run(100);
    CHECK(duty == 200);
    send("SET 255");
    run(10);
    Serial.in = "SET 50\n";
    run(1);
    CHECK(duty == 100);
    run(100);
    CHECK(duty == 100);
    // STATUS gives the duty in use and the one it ramps to.
    send("SET 255");
    send("STATUS");
    run(10);
    CHECK(printed("mode:SET ") && printed("target:511/511 bus:11.8V\r\n"));
    CHECK(!printed("duty:511/511"));
    // Every hold ends the ramp at once. Nothing moves until ON, which starts at 0.
    for (int cut = 0; cut < 4; cut++)
    {
        send("OFF");
        send("SET 255");
        send("ON");
        run(30);
        CHECK(duty > 100 && duty < 300);
        if (cut == 0)
            hostLevel[ESTOP] = LOW;
        else if (cut == 1)
            Serial.in = "OFF\n";
        else if (cut == 2)
            vout(13.5f);
        else
            Serial.in = std::string(63, 'x');
        run(cut == 2 ? 50 : 1);
        CHECK(duty == 0 && !driving());
        run(200);
        hostLevel[ESTOP] = HIGH;
        vout(12);
        run(200);
        CHECK(duty == 0 && !driving());
        Serial.in = "ON\n";
        run(1);
        CHECK(duty <= 5);
        CHECK(rampTo(511, 0) >= 95);
    }
    // From SETV it starts at the duty that the loop had.
    vout(4.5f);
    send("SETV 5");
    run(600);
    CHECK(duty == 328);
    Serial.in = "SET 255\n";
    run(1);
    vout(12);
    CHECK(!regulate && duty == 333);
    CHECK(rampTo(511, 333) >= 32);
    vout(4.5f);
    send("SETV 5");
    run(600);
    Serial.in = "SET 100\n";
    run(1);
    CHECK(duty == 200);
    vout(12);

    // A flood of commands does not hide a stop: one line per loop pass.
    send("SET 128");
    send("ON");
    run(5);
    CHECK(driving());
    for (int i = 0; i < 4; i++)
        Serial.in += "SETV 5\nSET 128\n";
    hostOnAnalogRead = dipEstop;
    run(20);
    hostOnAnalogRead = nullptr;
    CHECK(reads >= 4 && hostLevel[ESTOP] == HIGH);
    CHECK(!driving());
    CHECK(printed("ERR: ESTOP"));
    Serial.in.clear();
    run(100);
    CHECK(!driving());

    // A line over 80 characters is refused, not cut.
    send("SET 0");
    Serial.out.clear();
    for (const std::string part : {"SET " + std::string(40, '0'), std::string(34, '0'), std::string("255\n")})
    {
        Serial.in += part;
        run(1);
    }
    CHECK(Serial.out == "ERR: line too long\r\n");
    send("SET 0001");
    CHECK(printed("OK: PWM=1"));

    // A line begun before a stop, or during one, does not run after it, whether
    // the sketch has read it or it still waits in the receive buffer. The same
    // goes for one begun before a cut-off. One begun after does run.
    send("SET 128");
    struct { const char *before, *during, *after; } split[] = {
        {"O", "", "N\n"}, {"", "O", "N\n"}, {"O", "N", "\n"}, {"ON", "", "\r\n"}, {"SET 255\nO", "", "N\n"}};
    for (int cut = 0; cut < 2; cut++) // the e-stop, then an over-voltage
        for (int unread = 0; unread < 2; unread++)
            for (const auto &l : split)
            {
                if (cut && *l.during)
                    continue; // a cut-off has no length
                send("SET 128");
                send("ON");
                CHECK(driving());
                run(5);
                Serial.out.clear();
                Serial.room = unread ? 0 : SERIAL_TX_BUFFER_SIZE - 1;
                Serial.in += l.before;
                run(3);
                if (cut)
                    vout(13.5f);
                else
                    hostLevel[ESTOP] = LOW;
                run(100);
                CHECK(!driving());
                Serial.in += l.during;
                run(3);
                vout(12);
                hostLevel[ESTOP] = HIGH;
                run(100);
                Serial.in += l.after;
                run(1);
                Serial.room = SERIAL_TX_BUFFER_SIZE - 1;
                run(60);
                CHECK(!driving());
                CHECK(printed("ERR: STALE, send it again\r\n") && !printed("OK: ON"));
                send("ON");
                CHECK(printed("OK: ON") && driving());
                send("OFF");
            }
    // A line end alone that waited through the release does not taint the next.
    Serial.room = 0;
    hostLevel[ESTOP] = LOW;
    run(2);
    Serial.in = "\n";
    hostLevel[ESTOP] = HIGH;
    run(100);
    Serial.in += "ON\n";
    Serial.room = SERIAL_TX_BUFFER_SIZE - 1;
    run(60);
    CHECK(driving());
    // A zero byte does not end a line early.
    Serial.out.clear();
    Serial.in = std::string("SET 255\0 1\n", 11);
    run(60);
    CHECK(printed("ERR: line too long\r\n") && duty == 257);
    send("OFF");
    vout(0);

    // 62 bytes waiting are safe. 63 fill the buffer, so bytes may be lost: the
    // output goes off and nothing in hand or waiting is used.
    send("SETV 5");
    send("ON");
    run(50);
    CHECK(driving());
    Serial.in = std::string(62, ' ');
    run(1);
    CHECK(driving());
    Serial.in = "\nSETV 1"; // half a line in hand
    run(2);
    Serial.out.clear();
    Serial.in = "SETV 12\nON\n" + std::string(52, '\n');
    Serial.room = 0; // and it is seen while commands wait for a reply to go out
    run(1);
    Serial.room = SERIAL_TX_BUFFER_SIZE - 1;
    CHECK(!driving());
    CHECK(printed("ERR: OVERRUN vout:"));
    CHECK(Serial.in.empty());
    run(1);
    CHECK(ledAmber());
    // Nothing is taken until the line has been idle for 100 ms.
    Serial.out.clear();
    for (int i = 0; i < 5; i++)
    {
        Serial.in = "SETV 12\nON\n";
        run(99);
    }
    CHECK(!driving());
    CHECK(v_target == 5.0f);
    CHECK(!printed("OK") && !printed("ERR"));
    run(2);
    send("2"); // the rest of the half line
    CHECK(printed("CMDS: ") && v_target == 5.0f);
    CHECK(!driving());
    send("ON");
    run(50);
    CHECK(driving() && regulate);
    CHECK(ledGreen());

    // A stop, or an overrun, that ends while bytes are still being dropped does
    // not make the first line after them an old one.
    Serial.in = std::string(63, 'x');
    hostLevel[ESTOP] = LOW;
    run(50);
    hostLevel[ESTOP] = HIGH;
    for (int i = 0; i < 60; i++)
    {
        Serial.in += "ON\n";
        run(1);
    }
    run(150);
    CHECK(!driving());
    send("ON");
    run(50);
    CHECK(printed("OK: ON\r\n") && driving());

    // An OFF counts whatever is before it in its line, a cut one or too much, and a zero
    // byte does not hide it. With more text behind it, it does nothing.
    const int fb = hostAnalog[A0];
    vout(6);
    send("SET 128"); // so that no fault cuts it off
    struct { std::string off; bool off_; } ends[] = {
        {"OFF", true}, {" off\t\r", true}, {std::string("OFF\0", 4), true}, {"OFF 1", false}, {"OFFF", false}, {"O FF", false}, {"OF", false}, {"OFFS", false}};
    for (const std::string &cut : {std::string(), std::string("SETV 5"), std::string("ON"), std::string("O"), std::string("OF"), std::string("OFF "),
                                   std::string("SET\0", 4), std::string(80, 'x'), std::string(110, '7')})
        for (const auto &e : ends)
        {
            if (cut == "O" && e.off == "OF")
                continue;
            send("ON");
            run(50);
            CHECK(driving());
            Serial.in = cut.substr(0, 50);
            run(50);
            Serial.in = cut.size() > 50 ? cut.substr(50, 40) : "";
            run(50);
            Serial.in += cut.size() > 90 ? cut.substr(90) : "";
            run(50);
            Serial.out.clear();
            Serial.in += e.off + "\n";
            run(50);
            CHECK(printed("OK: OFF\r\n") == e.off_ && driving() == !e.off_ && enabled == !e.off_);
            send("STATUS"); // the next line is a new one
            CHECK(!printed("ERR"));
        }
    // Half a line that stops for 5 s is dropped: neither its rest nor a line end runs it.
    // An OFF in it counts, also with its rest only.
    struct { const char *half, *rest, *reply; bool on; int duty; } cuts[] = {
        {"SET 140", "\n", "ERR: line cut", true, 128}, {"SET 1", "40\n", "ERR: line cut", true, 128}, {"SETV 1", "2\n", "ERR: line cut", true, 128},
        {"SETV 1", "SET 140\n", "ERR: line cut", true, 140}, {"\1OFF", "\r\n", "OK: OFF\r\n", false, 128}, {"SETV 1OFF ", "SET 140\r", "OK: OFF\r\n", false, 140},
        {"OF", "F\n", "ERR: line cut", false, 128}, {"", "SET 140\n", "OK: PWM=140", true, 140}};
    const auto type = [](const char *s) {
        Serial.in += s;
        run(60); // a STATUS line may be on its way
    };
    for (const auto &c : cuts)
        for (int gap : {4800, 5200})
        {
            if (gap == 4800 && !strncmp(c.half, "SETV 1", 6))
                continue; // the other rows are about the drop
            send("SET 128");
            send("ON");
            run(50);
            type(c.half);
            if (c.half[0] == '\1') // a line too long
                type("7777777777777777777777777777777777777777"), type("7777777777777777777777777777777777777777 OFF");
            run(4800 - 60);
            CHECK(driving());
            Serial.out.clear();
            run(gap - 4800);
            if (gap > 5000 && c.half[0])
                CHECK(printed(c.reply) && driving() == !strstr(c.reply, "OFF")); // with nothing behind it
            type(c.rest);
            run(60);
            const int now = !strcmp(c.half, "SET 1") || !strcmp(c.half, "SET 140") ? 140 : c.duty;
            CHECK(driving() == c.on && openDuty == ((gap > 5000 ? c.duty : now) * PWM_TOP + 127) / 255 && !regulate);
            if (gap > 5000)
                CHECK(printed(c.reply) && printed("ERR") == (c.reply[0] == 'E'));
            else
                CHECK(!printed("ERR"));
        }
    // A byte that is there when the 5 s end, but waits behind a reply, is not late.
    send("OFF");
    type("SET 14");
    run(4900 - 60);
    Serial.room = 0;
    run(50);
    Serial.in = "1\n";
    run(200);
    Serial.room = SERIAL_TX_BUFFER_SIZE - 1;
    run(60);
    CHECK(openDuty == (141 * PWM_TOP + 127) / 255);
    send("SET 128");
    lateByte::test(run, [] { return enabled; }, "O", "N\n", "ON\n", "SETV 1OFF");
    lateByte::cuts(run, [] { return std::vector<float>{(float)enabled, (float)regulate, v_target, (float)openDuty, R_TOP_OHM}; },
                   {"ON", "SET 200", "SETV 12", " SETV 1.5 ", "SETTOP 22000"});
    // A zero byte alone is cut too, and what is left of an old line does not make the next
    // one old.
    for (const std::string &half : {std::string(1, '\0'), std::string("SET 1")})
    {
        send("SET 128");
        Serial.in = half;
        run(60);
        hostLevel[ESTOP] = LOW;
        run(5);
        hostLevel[ESTOP] = HIGH;
        Serial.out.clear();
        run(5200);
        type("SET 140\n");
        CHECK(printed("ERR: line cut") && printed("OK: PWM=140"));
    }
    send("OFF");
    send("SETV 5");
    hostAnalog[A0] = fb;
    send("ON");
    run(50);

    // Of the lines begun before a stop was released an OFF still counts. It
    // clears nothing, and no other one does anything, a SET to 0 included.
    struct { const char *before, *after, *reply; bool off; } offs[] = {
        {"OF", "F\n", "OK: OFF\r\n", true}, {" off ", "\n", "OK: OFF\r\n", true}, {"", "OFF\r\n", "OK: OFF\r\n", true},
        {"OFF", " ON\n", "ERR: STALE", false}, {"O", "N\n", "ERR: STALE", false}, {"SET ", "0\n", "ERR: STALE", false},
        {"SETV 0", "\n", "ERR: STALE", false}, {"STAT", "US\n", "ERR: STALE", false}, {"  ", "\n", "ERR: STALE", false},
        {"OFF                                        ", "                                        \n", "OK: OFF\r\n", true},
        {"O", "NOFF\n", "OK: OFF\r\n", true}};
    for (const auto &l : offs)
    {
        send("OFF");
        run(30);
        Serial.in = l.before;
        run(5);
        hostLevel[ESTOP] = LOW;
        run(50);
        hostLevel[ESTOP] = HIGH;
        run(20);
        if (!*l.before)
            Serial.in = "O", Serial.room = 0; // unread when the release is seen
        run(30);
        Serial.room = SERIAL_TX_BUFFER_SIZE - 1;
        enabled = tripped = true; // as if something newer ran, to see what the line does
        run(5);
        CHECK(driving());
        Serial.out.clear();
        Serial.in += *l.before ? l.after : "FF\r\n";
        for (int i = 0; i < 50 && !Serial.in.empty(); i++)
            run(1);
        CHECK(printed(l.reply) && driving() == !l.off && enabled == !l.off);
        CHECK(tripped && v_target == 5.0f && regulate);
        send("STATUS"); // the next line is a new one
        CHECK(!printed("ERR"));
    }
    send("OFF"); // nor does a new one
    CHECK(tripped);

    // STATUS carries the state, and its longest line fits the buffer.
    hostLevel[ESTOP] = LOW;
    run(5);
    hostAnalog[A0] = 1023;
    hostAnalog[A3] = 1023;
    send("SETTOP 23000");
    send("SETV 12");
    v_ramp = 12.0f;
    send("STATUS");
    run(50);
    CHECK(printed(" estop:1 "));
    const size_t from = Serial.out.find("STATUS |");
    const size_t to = Serial.out.find("\r\n", from);
    CHECK(from != std::string::npos && to != std::string::npos);
    printf("longest STATUS line seen: %zu bytes\n", to + 2 - from);
    CHECK(to + 2 - from < sizeof statusOut.b);
    CHECK(!badMux);
    return checkReport("test_estop");
}
