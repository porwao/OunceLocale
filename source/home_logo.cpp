// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_logo.hpp"

#include <cstdio>
#include <cstring>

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

Report apply(System& system, const fs::path& marker, std::uint64_t id, const std::string& language)
{
    Report report;
    const auto failed = [&](const char* step, std::uint32_t error) {
        report.step  = step;
        report.error = error;
        return report;
    };

    std::uint64_t original = 0;
    if (const auto error = system.language(original); error || !original)
        return failed("read language", error);
    report.before = system.logo(id);

    const std::uint64_t temporary = language.empty() ? original : pack(language);
    if (!temporary)
        return failed("language code", 0);
    const bool change = temporary != original;
    if (change)
    {
        // First see that the system takes the language to go back to.
        if (const auto error = system.setLanguage(original))
            return failed("set language", error);
        Marker content = { {}, original, temporary };
        std::memcpy(content.magic, Magic, sizeof(Magic));
        if (!writeMarker(marker, content))
        {
            std::error_code ec;
            fs::remove(marker, ec);
            return failed("write to the SD card", 0);
        }
    }

    std::uint32_t error = change ? system.setLanguage(temporary) : 0;
    if (error)
        failed("change language", error);
    else if ((error = system.forget(id)))
        failed("forget logo", error);
    else
        report.during = system.logo(id);

    if (change && !restore(system, marker, original))
    {
        report.outcome = Outcome::NotRestored;
        return report;
    }
    if (error)
        return report;
    report.after   = system.logo(id);
    report.outcome = Outcome::Done;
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
