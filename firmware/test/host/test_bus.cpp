// The bus watch: the analog comparator's interrupt turns D9 off when the 12 V falls under the
// limit, wherever the sketch is at that moment, and only ON turns it on again.
#include <Arduino.h>
#include "check.h"

// Timer1's control register. Connecting the PWM to D9 is one of the places where the
// interrupt can come, unless interrupts are off.
enum { WGM11 = 1, COM1A1 = 7, CS10 = 0, WGM12 = 3, WGM13 = 4 };
static void mayTrip();
struct Tccr1a
{
    int v = 0;
    void operator=(int b) { v = b; }
    void operator&=(int b) { v &= b; }
    void operator|=(int b)
    {
        mayTrip();
        v |= b;
        mayTrip();
    }
    int operator&(int b) const { return v & b; }
} TCCR1A;
uint8_t TCCR1B;
uint16_t ICR1, OCR1A;

void formatStatusPart();
void markStale();
#include "../../slice_buck/slice_buck.ino"

static const int ESTOP = 2, PWM = 9;
static const int AT_12V = 702; // the bus / 3.5, against 5 V
static bool driving() { return (TCCR1A & _BV(COM1A1)) || hostLevel[PWM] == HIGH; }
static bool ledAmber() { return bsc_host_led_frame[1] == 50 && bsc_host_led_frame[0] == 16; }
static bool printed(const char *s) { return Serial.out.find(s) != std::string::npos; }
static int count(const char *s)
{
    int n = 0;
    for (size_t p = 0; (p = Serial.out.find(s, p)) != std::string::npos; p++)
        n++;
    return n;
}
static int railCounts = 224; // the 1.1 V reference against +5V
static uint16_t rail(uint8_t admux) { return (admux & 0x0F) == 0x0E ? railCounts : 0; }

// The bus dips at the place number tripAt, among all where an interrupt can come. The flag
// waits while interrupts are off, and it is over at once: the latch has to hold.
static int places, tripAt = -1;
static bool pending = false, fired = false, dipped = false;
static bool onWhileCut = false;
static void mayTrip()
{
    onWhileCut |= busCut && driving();
    if (places++ == tripAt)
        pending = dipped = true;
    if (!pending || hostIrqOff)
        return;
    pending = false;
    fired = ACSR & _BV(ACIE);
    if (fired)
        ANALOG_COMP_vect();
}
static void onRead(uint8_t) { mayTrip(); }
static void onAciClear() { pending = false; }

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
    for (int i = 0; i < 50 && !Serial.in.empty(); i++)
        run(1);
}
static void vout(float v) { hostAnalog[A0] = (int)(v / 3 * 1023 / 5); }
static void on(const char *mode, float v)
{
    hostAco = false;
    hostAnalog[A3] = AT_12V;
    vout(v);
    send("OFF");
    send(mode);
    send("ON");
    run(mode[3] == 'V' ? 2600 : 150);
}

int main()
{
    hostConvert = rail;
    hostLevel[ESTOP] = HIGH;
    hostAnalog[A3] = AT_12V;
    hostMsStep = 1;
    setup();
    hostMsStep = 0;
    CHECK(!(ACSR & _BV(ACIE)) && hostMode[6] == INPUT && hostMode[7] == INPUT);
    CHECK((ACSR & _BV(ACIS1)) && (ACSR & _BV(ACIS0)) && DIDR1 == 3);
    run(50);

    // Not armed while the output is off: a dip then is nobody's fault.
    hostOnAnalogRead = onRead;
    hostOnInterrupts = mayTrip;
    hostOnAciClear = onAciClear;
    pending = true;
    run(5);
    CHECK(!busCut && !tripped && !pending);

    // Armed by ON, and not any more after OFF, a stop or another cut-off.
    on("SET 128", 12);
    CHECK(driving() && (ACSR & _BV(ACIE)));
    send("OFF");
    CHECK(!driving() && !(ACSR & _BV(ACIE)));
    on("SET 128", 12);
    hostLevel[ESTOP] = LOW;
    run(5);
    CHECK(!driving() && !(ACSR & _BV(ACIE)));
    hostLevel[ESTOP] = HIGH;
    run(100);

    // The interrupt alone has D9 off, before loop() runs again. Then it says so, once, and
    // stays off although the bus is back, in every mode, until ON.
    for (const char *mode : {"SETV 2", "SETV 5", "SETV 8", "SETV 12", "SET 128", "SET 255"})
    {
        on(mode, mode[3] == 'V' ? atof(mode + 5) : 12);
        CHECK(enabled);
        applyDuty(200);
        CHECK(driving());
        Serial.out.clear();
        pending = true;
        mayTrip();
        CHECK(!driving() && busCut);
        applyDuty(300);
        CHECK(!driving() && duty == 0);
        applyDuty(511);
        CHECK(!driving() && duty == 0);
        run(3000);
        CHECK(!driving() && !enabled && tripped && ledAmber());
        CHECK(count("ERR: ") == 1 && count("ERR: BUS DIP vout:") == 1);
        send("SET 255");
        run(200);
        CHECK(!driving() && busCut);
        on(mode, mode[3] == 'V' ? atof(mode + 5) : 12);
        CHECK(printed("OK: ON") && enabled && !busCut && !tripped);
    }

    // Wherever it comes in 5 ms of a ramp, with a STATUS line and a command in between, and
    // up to full on: D9 is off at the end, one ERR, and nothing turns it on again.
    for (const char *mode : {"SET 128", "SET 255"})
    {
        int k = 0;
        for (fired = true; fired; k++)
        {
            on(mode, 12);
            send("SET 1");
            run(20);
            send(mode);
            run(mode[4] == '2' ? 95 : 10);
            CHECK(enabled && driving());
            statusWanted = true;
            Serial.in += "SET 200\n";
            Serial.out.clear();
            places = 0;
            fired = false;
            tripAt = k;
            run(5);
            tripAt = -1;
            if (!fired)
                break; // past the last place
            run(300);
            CHECK(!driving() && !enabled && busCut && tripped);
            CHECK(count("ERR: ") == 1 + count("ERR: STALE") && count("ERR: BUS DIP") == 1);
        }
        printf("%s: the dip came in %d places\n", mode, k);
        CHECK(k > 10);
    }

    // The same with an ON on its way. A dip before it was read ends in ERR: BUS DIP and off;
    // one behind the arming too. Never in an output that is on with the latch set.
    for (bool first : {false, true}) // an ON to an output that is on, and one that is off
        for (int k = 0;; k++)
        {
            on("SET 128", 12);
            if (first)
                send("OFF");
            run(5);
            Serial.out.clear();
            Serial.in += "ON\n";
            places = 0;
            fired = dipped = false;
            tripAt = k;
            run(3);
            tripAt = -1;
            if (!dipped)
                break;
            CHECK(first || fired); // never lost while the output is on
            run(100);
            CHECK(driving() == enabled && enabled == !fired);
            CHECK(count("ERR: BUS DIP") == (fired ? 1 : 0));
        }

    // ON with the bus under the limit: refused, and nothing is on for a moment. At 9.0 V too,
    // where the comparator does not trip yet, but might at the next ripple.
    for (int raw : {0, 400, 511, 529})
    {
        on("SETV 5", 5);
        send("OFF");
        run(100);
        hostAnalog[A3] = raw;
        hostAco = raw < 512;
        send("ON");
        CHECK(printed("ERR: BUS LOW bus:") && printed("V, output off\r\n") && !printed("OK: ON"));
        CHECK(!enabled && !driving() && !(ACSR & _BV(ACIE)));
        run(50);
        CHECK(ledAmber() && !driving());
    }
    send("ON");
    CHECK(printed("ERR: BUS LOW bus:9.0V"));
    hostAnalog[A3] = 530;
    send("ON");
    CHECK(printed("OK: ON") && enabled);
    // A3 fine, but the comparator says low: D7 or D6 is broken. That has a word of its own.
    hostAnalog[A3] = AT_12V;
    hostAco = true;
    send("OFF");
    send("ON");
    CHECK(printed("ERR: BUS WATCH bus:12.0V, output off\r\n") && !printed("BUS LOW") && !enabled);
    CHECK(!(ACSR & _BV(ACIE)) && tripped);
    hostAco = false;

    // D6 has lost its half of +5V, so the comparator never trips: A3 still sees a low bus,
    // with three readings in a row, not two.
    on("SETV 5", 5);
    hostAnalog[A3] = 489;
    run(2);
    hostAnalog[A3] = 490;
    run(1);
    hostAnalog[A3] = 489;
    Serial.out.clear();
    run(2);
    CHECK(enabled && !printed("ERR"));
    run(1);
    CHECK(!enabled && !driving() && tripped && printed("ERR: BUS LOW vout:"));
    hostAnalog[A3] = AT_12V;
    run(1000);
    CHECK(!driving());

    // Low readings from before ON do not count: the bus was away, is back for the ON, and
    // three more are needed after it.
    hostAnalog[A3] = 100;
    run(50);
    hostAnalog[A3] = AT_12V;
    Serial.out.clear();
    handleLine(String("ON"), false);
    CHECK(printed("OK: ON"));
    hostAnalog[A3] = 489;
    controlStep();
    controlStep();
    CHECK(enabled);
    controlStep();
    CHECK(!enabled && printed("ERR: BUS LOW vout:"));

    // A lost bus that both second checks see in the same step is reported once, by A3.
    on("SETV 5", 5);
    Serial.out.clear();
    hostAnalog[A3] = 100;
    controlStep();
    railCounts = 242;
    controlStep();
    CHECK(enabled);
    controlStep();
    CHECK(!enabled && count("ERR: ") == 1 && printed("ERR: BUS LOW vout:"));
    railCounts = 224;
    hostAnalog[A3] = AT_12V;
    run(20000);

    // A dip just before a second ON is read: the ON reports it, and does not say OK.
    on("SETV 5", 5);
    Serial.out.clear();
    pending = true;
    mayTrip();
    handleLine(String("ON"), false);
    CHECK(printed("ERR: BUS DIP") && !printed("OK: ON") && !enabled && !driving());

    // ON again with the bus between the limit and 9.1 V: that is for the start only.
    on("SETV 5", 5);
    hostAnalog[A3] = 515;
    send("ON");
    CHECK(printed("OK: ON") && enabled && (ACSR & _BV(ACIE)));
    hostAnalog[A3] = AT_12V;

    // STATUS shows the bus in both modes.
    send("STATUS");
    run(20);
    CHECK(printed("V bus:12.0V\r\n"));
    send("SET 0");
    send("STATUS");
    run(20);
    CHECK(printed("/511 bus:12.0V\r\n"));
    CHECK(!onWhileCut); // at no place at all
    return checkReport("test_bus");
}
