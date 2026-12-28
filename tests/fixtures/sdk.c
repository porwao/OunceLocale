// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for the game's SDK module: the locale functions with the SDK's own
// names and signatures, answering with a system that is set to Japanese, Japan.
#include <stdint.h>
typedef struct { char code[8]; } LanguageCode;
uint8_t g_module_object[0x400] __attribute__((visibility("hidden"), aligned(16)));

LanguageCode desired(void) __asm__("_ZN2nn2oe18GetDesiredLanguageEv");
LanguageCode desired(void) { return (LanguageCode){"ja"}; }
void language(LanguageCode* out) __asm__("_ZN2nn8settings15GetLanguageCodeEPNS0_12LanguageCodeE");
void language(LanguageCode* out) { *out = (LanguageCode){"ja"}; }
int32_t region(void) __asm__("_ZN2nn2oe13GetRegionCodeEv");
int32_t region(void) { return 0; }
void systemRegion(int32_t* out) __asm__("_ZN2nn8settings6system13GetRegionCodeEPNS1_10RegionCodeE");
void systemRegion(int32_t* out) { *out = 0; }
// A neighbour that must never be redirected.
int32_t other(void) __asm__("_ZN2nn2oe16GetOperationModeEv");
int32_t other(void) { return 77; }
