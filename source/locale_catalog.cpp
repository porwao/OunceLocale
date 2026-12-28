// SPDX-License-Identifier: GPL-3.0-or-later
#include "locale_catalog.hpp"

namespace locale_catalog {

const std::vector<Language>& languages()
{
    static const std::vector<Language> list {
        { "en-US", "American English", 0, true },
        { "en-GB", "British English", 1, true },
        { "ja", "日本語", 2, true },
        { "fr", "Français", 3, true },
        { "fr-CA", "Français (Canada)", 9, true },
        { "de", "Deutsch", 4, true },
        { "it", "Italiano", 7, true },
        { "es", "Español", 6, true },
        { "es-419", "Español (Latinoamérica)", 5, true },
        { "nl", "Nederlands", 8, true },
        { "pt", "Português", 10, true },
        { "pt-BR", "Português (Brasil)", 15, true },
        { "ru", "Русский", 11, true },
        { "ko", "한국어", 12, true },
        { "zh-Hans", "简体中文", 14, true },
        { "zh-Hant", "繁體中文", 13, true },
        { "zh-CN", "简体中文", 14, false },
        { "zh-TW", "繁體中文", 13, false },
        // New on Switch 2.
        { "pl", "Polski", 16, true },
        { "th", "Thai", 17, true }, // The system's shared fonts have no Thai.
    };
    return list;
}

const std::vector<Region>& regions()
{
    static const std::vector<Region> list {
        { "jpn", 0 }, { "usa", 1 }, { "eur", 2 }, { "aus", 3 }, { "htk", 4 }, { "chn", 5 },
    };
    return list;
}

const Language* findLanguage(const std::string& code)
{
    for (const auto& language : languages())
        if (code == language.code)
            return &language;
    return nullptr;
}

const Region* findRegion(std::int32_t value)
{
    for (const auto& region : regions())
        if (value == region.value)
            return &region;
    return nullptr;
}

static bool hasTitle(int title, std::uint32_t supported_languages)
{
    return !supported_languages || (supported_languages >> title & 1);
}

bool isListed(const std::string& code, std::uint32_t supported_languages)
{
    const Language* language = findLanguage(code);
    return language && hasTitle(language->title, supported_languages);
}

std::string desiredLanguage(const std::string& code, std::uint32_t supported_languages)
{
    const Language* wanted = findLanguage(code);
    if (!wanted)
        return "";
    for (const auto& language : languages())
        if (language.canonical && language.title == wanted->title && hasTitle(language.title, supported_languages))
            return language.code;

    const std::string family = code.substr(0, code.find('-'));
    for (const auto& language : languages()) {
        const std::string other = language.code;
        if (language.canonical && other.substr(0, other.find('-')) == family && hasTitle(language.title, supported_languages))
            return other;
    }
    return "";
}

} // namespace locale_catalog
