// The e-stop on D2: LOW holds the output off, and only HIGH and a new ON
// bring it back. Also the over- and under-voltage cut-offs, the serial commands and the
// watchdog.
#include <Arduino.h>
#include "check.h"

// Timer1, as the sketch uses it.
uint8_t TCCR1A, TCCR1B;
uint16_t ICR1, OCR1A;
enum { WGM11 = 1, COM1A1 = 7, CS10 = 0, WGM12 = 3, WGM13 = 4 };

// The Arduino builder declares a sketch's functions; here only this one is
// used before it is defined.
void formatStatusPart();
#include "../../slice_buck/slice_buck.ino"

static const int ESTOP = 2, PWM = 9;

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
    send("ON");
    CHECK(duty == 257);

    // Regulating: a stop drops the integrator, and ON goes back to the SETV
    // setpoint, not to the SET duty from before.
    vout(0.1f);
    send("SETV 5");
    send("ON");
    run(500);
    CHECK(duty == PWM_TOP); // Vout stays low, so the loop is wound up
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
    // row, and ON goes back to regulating, not to the last SET duty.
    send("OFF");
    send("SET 255");
    send("SETV 5");
    vout(4.5f);
    send("ON");
    run(1100); // the setpoint has ramped to 5 V, and the loop is wound up
    CHECK(v_ramp == 5.0f && duty == PWM_TOP);
    Serial.out.clear();
    vout(5.99f);
    run(60);
    CHECK(driving());
    vout(0.1f);
    run(200);
    vout(6.05f);
    run(49);
    CHECK(driving());
    vout(5);
    run(1);
    vout(6.05f);
    run(49);
    CHECK(driving());
    CHECK(!printed("ERR: OV"));
    run(1);
    CHECK(!driving());
    CHECK(printed("ERR: OV"));
    run(100);
    send("STATUS");
    run(50);
    CHECK(printed("run:0 ") && printed("mode:SETV ") && printed("target:5.00V"));
    vout(0);
    send("ON");
    CHECK(regulate);
    run(30);
    CHECK(driving() && duty < 20);

    // Vout under half the setpoint at full duty, for 500 samples in a row, cuts
    // the output off: A0 has lost it, and the stage may be at 12 V.
    send("OFF");
    vout(0.1f);
    send("SETV 12");
    send("ON");
    for (int i = 0; i < 1000 && duty < PWM_TOP; i++)
        run(1);
    CHECK(duty == PWM_TOP);
    vout(6.5f); // the setpoint ramps up to 12 V
    run(3000);
    CHECK(v_ramp == 12.0f && duty == PWM_TOP && driving()); // a low bus is not a fault
    Serial.out.clear();
    vout(5.9f);
    run(499);
    CHECK(driving());
    vout(6.1f);
    run(1);
    vout(5.9f);
    run(499);
    CHECK(driving());
    CHECK(!printed("ERR"));
    run(1);
    CHECK(!driving());
    CHECK(printed("ERR: UV vout:5.8"));
    run(1);
    CHECK(ledAmber());
    run(1000);
    CHECK(!driving());
    // ON regulates again, with a new count.
    vout(0.1f);
    send("ON");
    CHECK(regulate);
    run(600);
    CHECK(driving() && duty == PWM_TOP);
    run(400);
    CHECK(!driving());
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
    // Not in SET mode, which does not regulate.
    send("SET 255");
    send("ON");
    run(2000);
    CHECK(driving() && duty == PWM_TOP);
    send("OFF");
    send("SETV 5");
    send("ON");

    // In SET mode only the 13 V limit applies, and ON restores the duty.
    send("SET 128");
    vout(12.9f);
    run(100);
    CHECK(driving());
    vout(13.1f);
    run(100);
    CHECK(!driving());
    CHECK(!regulate);
    vout(0);
    send("ON");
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
    vout(0);
    send("SETTOP 20000");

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

    // STATUS carries the state, and its longest line fits the buffer.
    hostLevel[ESTOP] = LOW;
    run(5);
    hostAnalog[A0] = 1023;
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
    return checkReport("test_estop");
}
