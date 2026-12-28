// SPDX-License-Identifier: GPL-3.0-or-later
#include "absence.hpp"

#include <cstdio>
#include <cstring>
#include <utility>

namespace absence {

namespace fs = std::filesystem;

/// The start of the note. The game's contents follow.
struct Header
{
    char magic[8];
    std::uint64_t id;
    std::uint32_t kind, count;
};
constexpr char Magic[8]            = { 'G', 'A', 'M', 'E', 'A', 'W', 'A', 'Y' };
constexpr std::uint32_t MaxEntries = 4096;

static bool readNote(const fs::path& path, std::uint64_t& id, Kind& kind, Entries& entries)
{
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    Header header;
    bool read = std::fread(&header, sizeof(header), 1, file) == 1 && !std::memcmp(header.magic, Magic, sizeof(Magic))
        && header.count > 0 && header.count <= MaxEntries
        && (header.kind == std::uint32_t(Kind::Hidden) || header.kind == std::uint32_t(Kind::Removed));
    if (read)
    {
        id   = header.id;
        kind = static_cast<Kind>(header.kind);
        entries.resize(header.count);
        read = std::fread(entries.data(), sizeof(entries[0]), entries.size(), file) == entries.size();
    }
    std::fclose(file);
    return read;
}

/// Writes the note, and reads it again: the game depends on it.
static bool writeNote(const fs::path& path, std::uint64_t id, Kind kind, const Entries& entries)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    Header header = { {}, id, std::uint32_t(kind), std::uint32_t(entries.size()) };
    std::memcpy(header.magic, Magic, sizeof(Magic));
    bool written = std::fwrite(&header, sizeof(header), 1, file) == 1
        && std::fwrite(entries.data(), sizeof(entries[0]), entries.size(), file) == entries.size();
    written = std::fclose(file) == 0 && written;

    std::uint64_t noted_id = 0;
    Kind noted_kind        = Kind::Hidden;
    Entries noted;
    return written && readNote(path, noted_id, noted_kind, noted) && noted_id == id && noted_kind == kind && noted == entries;
}

/// Has the game in the list again, whatever state it is in.
static bool putBack(List& list, std::uint64_t id, Kind kind, const Entries& entries, std::uint32_t& error)
{
    for (int attempt = 0; attempt < 4; attempt++)
    {
        if (attempt)
            list.pause();
        if (kind == Kind::Hidden)
        {
            error = list.show(id);
            // Showing it should do. After that, treat it as one that was removed.
            if (attempt < 2 && !list.isListed(id))
                continue;
        }
        if (list.isListed(id) && (kind == Kind::Hidden || list.isComplete(id, entries)))
            return true;
        error = list.add(id, entries);
        if (list.isListed(id) && list.isComplete(id, entries))
            return true;
    }
    return false;
}

static void removeNote(const fs::path& path)
{
    std::error_code ec;
    fs::remove(path, ec);
}

Absence::Absence(List& list, fs::path note)
    : list(list)
    , note(std::move(note))
{
}

bool Absence::begin(std::uint64_t game, Kind how, const Entries& contents)
{
    std::error_code ec;
    // An earlier note is about a game that is still away.
    if (active || contents.empty() || contents.size() > MaxEntries || fs::exists(note, ec) || !list.isListed(game))
        return false;
    id      = game;
    kind    = how;
    entries = contents;
    if (!writeNote(note, id, kind, entries))
    {
        removeNote(note);
        return false;
    }
    active           = true;
    report.off_error = kind == Kind::Hidden ? list.hide(id) : list.remove(id);
    report.was_off   = !list.isListed(id);
    if (report.was_off)
        return true;
    end();
    return false;
}

const Report& Absence::end()
{
    if (active)
    {
        active         = false;
        report.is_back = putBack(list, id, kind, entries, report.back_error);
        if (report.is_back)
            removeNote(note);
    }
    return report;
}

bool recover(List& list, const fs::path& note)
{
    std::error_code ec;
    if (!fs::exists(note, ec))
        return true;
    std::uint64_t id = 0;
    Kind kind        = Kind::Hidden;
    Entries entries;
    if (readNote(note, id, kind, entries))
    {
        if (kind == Kind::Hidden)
            list.show(id);
        // It can have been updated since, or put back by the system: any entry will do.
        // Do not add a game that has been deleted since.
        std::uint32_t error = 0;
        if (!list.isListed(id) && list.isPresent(entries) && !putBack(list, id, kind, entries, error))
            return false;
    }
    removeNote(note);
    return true;
}

} // namespace absence
