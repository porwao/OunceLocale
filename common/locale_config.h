// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settings that the app stamps into the game module (module/). The app
// finds this block in the module's NSO by its magic, fills it in and writes the
// result to the game's folder; the module reads it when the game starts.
#pragma once

#include <stdint.h>

#define LOCALE_CONFIG_MAGIC "OUNCE-LOCALE-CF1"
#define LOCALE_CONFIG_MAGIC_SIZE 16
#define LOCALE_REGION_UNSET (-1)

typedef struct {
    char magic[LOCALE_CONFIG_MAGIC_SIZE];
    // nn::settings::GetLanguageCode's answer. All zero: not overridden.
    char language[8];
    // nn::oe::GetDesiredLanguage's answer, always a language that the game
    // says it supports. All zero: not overridden.
    char desired_language[8];
    // The answer of the GetRegionCode functions, or LOCALE_REGION_UNSET.
    int32_t region;
    uint32_t reserved;
} LocaleConfig;

#ifdef __cplusplus
static_assert(sizeof(LocaleConfig) == 40, "the app and the module share this layout");
#else
_Static_assert(sizeof(LocaleConfig) == 40, "the app and the module share this layout");
#endif
