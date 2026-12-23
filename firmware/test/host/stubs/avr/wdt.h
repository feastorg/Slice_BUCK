// Host stand-in: records whether the watchdog is on and counts resets.
#pragma once
#define WDTO_1S 6
inline bool hostWdtOn = false;
inline int hostWdtResets = 0;
inline void wdt_disable() { hostWdtOn = false; }
inline void wdt_enable(int) { hostWdtOn = true; }
inline void wdt_reset() { hostWdtResets++; }
