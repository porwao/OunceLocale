// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for a game's main module. It asks the SDK for the locale in the
// ways a game can: by a call, and through a function pointer in its data.
#include <stdint.h>
typedef struct { char code[8]; } LanguageCode;
uint8_t g_module_object[0x400] __attribute__((visibility("hidden"), aligned(16)));

extern LanguageCode desired(void) __asm__("_ZN2nn2oe18GetDesiredLanguageEv");
extern void language(LanguageCode* out) __asm__("_ZN2nn8settings15GetLanguageCodeEPNS0_12LanguageCodeE");
extern int32_t region(void) __asm__("_ZN2nn2oe13GetRegionCodeEv");
extern void systemRegion(int32_t* out) __asm__("_ZN2nn8settings6system13GetRegionCodeEPNS1_10RegionCodeE");
extern int32_t other(void) __asm__("_ZN2nn2oe16GetOperationModeEv");

LanguageCode (*volatile g_desired)(void) = desired;

LanguageCode gameDesired(void) { return desired(); }
LanguageCode gameDesiredByPointer(void) { return g_desired(); }
LanguageCode gameLanguage(void) { LanguageCode out; language(&out); return out; }
int32_t gameRegion(void) { return region(); }
int32_t gameSystemRegion(void) { int32_t out = -5; systemRegion(&out); return out; }
int32_t gameOther(void) { return other(); }
