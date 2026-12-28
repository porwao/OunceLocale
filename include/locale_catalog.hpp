// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// The languages and regions that a game can be given.
namespace locale_catalog {

struct Language {
    const char* code;       ///< The system's language code, as in "en-US".
    const char* name;       ///< Its name, in the language itself.
    int title;              ///< Its place in a game's title list and language flags.
    bool canonical;         ///< The code the system uses for that place.
    const char* icon;       ///< Its logo in a game's control files: icon_<this>.dat.
};

struct Region {
    const char* key;        ///< Its translation key in menus/region.
    std::int32_t value;     ///< The system's region code.
};

const std::vector<Language>& languages();
const std::vector<Region>& regions();

const Language* findLanguage(const std::string& code);
const Region* findRegion(std::int32_t value);

/// Whether a game with these language flags (NACP SupportedLanguageFlag) lists
/// the language. Games without any flags are taken to support every one.
bool isListed(const std::string& code, std::uint32_t supported_languages);

/// The language that the system would start the game in if it were set to
/// `code`: the language itself, or another variant of it (en-GB for en-US).
/// Empty when the game lists neither: its own choice is then left alone, since
/// a game can crash on a language that it never said it supports.
std::string desiredLanguage(const std::string& code, std::uint32_t supported_languages);

} // namespace locale_catalog
