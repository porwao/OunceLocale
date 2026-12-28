// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_logo.hpp"

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <utility>

namespace home_logo {

namespace fs = std::filesystem;

/// The marker file: the language to go back to, and the one set for the moment.
struct Marker
{
    char magic[8];
    std::uint64_t original, temporary;
};
constexpr char Magic[8] = { 'L', 'O', 'G', 'O', 'L', 'A', 'N', 'G' };

std::uint64_t pack(const std::string& language)
{
    std::uint64_t code = 0;
    if (language.size() < sizeof(code))
        std::memcpy(&code, language.data(), language.size());
    return code;
}

std::string unpack(std::uint64_t code)
{
    char text[sizeof(code) + 1] = {};
    std::memcpy(text, &code, sizeof(code));
    return text;
}

static bool writeMarker(const fs::path& path, const Marker& marker)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    const bool written = std::fwrite(&marker, sizeof(marker), 1, file) == 1;
    return std::fclose(file) == 0 && written;
}

static bool readMarker(const fs::path& path, Marker& marker)
{
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    const bool read = std::fread(&marker, sizeof(marker), 1, file) == 1;
    std::fclose(file);
    return read && !std::memcmp(marker.magic, Magic, sizeof(Magic)) && marker.original;
}

/// Changes the language back, and removes the marker once that is certain.
static bool restore(System& system, const fs::path& path, std::uint64_t original)
{
    for (int attempt = 0; attempt < 3; attempt++)
    {
        std::uint64_t now = 0;
        system.setLanguage(original);
        if (!system.language(now) && now == original)
        {
            std::error_code ec;
            fs::remove(path, ec);
            return true;
        }
    }
    return false;
}

const ListEntry* entryToRepeat(const std::vector<ListEntry>& entries, std::uint64_t id)
{
    constexpr std::uint8_t Application = 0x80, Full = 0, Console = 4, SdCard = 5;
    for (const auto& entry : entries)
        if (entry.id == id && entry.type == Application && entry.install_type == Full
            && (entry.storage == Console || entry.storage == SdCard))
            return &entry;
    return nullptr;
}

bool isOnCard(const std::vector<ListEntry>& entries, std::uint64_t id)
{
    constexpr std::uint8_t GameCard = 2;
    return std::any_of(entries.begin(), entries.end(),
        [id](const ListEntry& entry) { return entry.id == id && entry.storage == GameCard; });
}

std::vector<ListEntry> missingEntries(const std::vector<ListEntry>& before, const std::vector<ListEntry>& after)
{
    std::vector<ListEntry> missing;
    for (const auto& entry : before)
        if (std::find(after.begin(), after.end(), entry) == after.end())
            missing.push_back(entry);
    return missing;
}

bool isAwayEvent(std::uint8_t last_event)
{
    return last_event == 2 || last_event == 5 || last_event == 11;
}

Swap::Swap(System& system, fs::path marker)
    : system(system)
    , marker(std::move(marker))
{
}

bool Swap::fail(const char* step, std::uint32_t error)
{
    finish();
    if (report.outcome != Outcome::NotRestored)
        report.outcome = Outcome::Refused;
    report.step  = step;
    report.error = error;
    return false;
}

bool Swap::begin(std::uint64_t game, const std::string& language)
{
    id = game;
    if (const auto error = system.language(original); error || !original)
        return fail("read language", error);
    report.before = system.logo(id);

    const std::uint64_t temporary = language.empty() ? original : pack(language);
    if (!temporary)
        return fail("language code", 0);
    if (temporary != original)
    {
        // First see that the system takes the language to go back to.
        if (const auto error = system.setLanguage(original))
            return fail("set language", error);
        Marker content = { {}, original, temporary };
        std::memcpy(content.magic, Magic, sizeof(Magic));
        if (!writeMarker(marker, content))
        {
            std::error_code ec;
            fs::remove(marker, ec);
            return fail("write to the SD card", 0);
        }
        changed = true;
        if (const auto error = system.setLanguage(temporary))
            return fail("change language", error);
    }
    if (const auto error = system.forget(id))
        return fail("forget logo", error);
    report.during = system.logo(id);
    active        = true;
    return true;
}

const Report& Swap::finish()
{
    if (changed)
    {
        changed = false;
        if (!restore(system, marker, original))
        {
            active         = false;
            report.outcome = Outcome::NotRestored;
        }
    }
    if (active)
    {
        active         = false;
        report.after   = system.stored(id); // Asking for it could undo it.
        report.outcome = Outcome::Done;
    }
    return report;
}

bool recover(System& system, const fs::path& path)
{
    std::error_code ec;
    if (!fs::exists(path, ec))
        return true;
    Marker marker;
    std::uint64_t now = 0;
    // Leave the language alone when it has been changed since.
    if (!readMarker(path, marker) || (!system.language(now) && now != marker.temporary))
    {
        fs::remove(path, ec);
        return true;
    }
    return restore(system, path, marker.original);
}

} // namespace home_logo
