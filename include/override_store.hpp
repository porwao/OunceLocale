// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

/// The locale that a game is given in place of the system's.
struct LocaleOverride {
    std::string language;          ///< Empty: the system's.
    std::string desired_language;  ///< See locale_catalog::desiredLanguage.
    std::int32_t region = -1;      ///< -1: the system's.

    bool empty() const { return language.empty() && region < 0; }
};

/// The overrides on the SD card.
///
/// kaiHEN has no locale setting, so each override is a copy of the game module
/// (module/) with the locale stamped into it, saved as one more subsdk in the
/// game's folder: <root>/<folder ID>/exefs/subsdkN. LayeredFS loads it with the
/// game. The file is also the only record of the override.
class OverrideStore {
  public:
    static constexpr const char* Root = "/kaihen/contents";

    OverrideStore(std::filesystem::path root, std::vector<std::uint8_t> module_template);

    /// The folder IDs that LayeredFS may read for an application, which are the
    /// program IDs it can run with. A Switch 1 game with a Switch 2 Edition is
    /// installed under its 01 ID but runs with the same ID starting with 04.
    static std::vector<std::uint64_t> folderIds(std::uint64_t application_id);

    /// Tells which subsdk modules a program has of its own (bit 0 for subsdk0),
    /// so that the app's never takes the place of one.
    void setGameModules(std::uint64_t id, std::uint16_t slots);

    /// The first override found in the folders.
    std::optional<LocaleOverride> load(const std::vector<std::uint64_t>& ids) const;

    /// Writes the override to every folder. An empty one removes it instead.
    /// Never replaces a file that belongs to another mod. False, with a reason
    /// in `error`, when any folder could not be written.
    bool save(const std::vector<std::uint64_t>& ids, const LocaleOverride& locale, std::string& error);

    /// Whether every override in the folders is where save() would put it now.
    /// It is not when an earlier version of the app chose another slot, or when
    /// a mod that came later has a module of the same name.
    bool isWellPlaced(const std::vector<std::uint64_t>& ids) const;

    /// Removes the override, and the folders that it leaves empty. Files of
    /// other mods stay. False when a file could not be removed.
    bool reset(const std::vector<std::uint64_t>& ids);
    bool resetAll();

    /// The module with the locale stamped into it; empty without a usable template.
    std::vector<std::uint8_t> stamp(const LocaleOverride& locale) const;
    /// The locale stamped into a module, or nothing when it is not this app's.
    static std::optional<LocaleOverride> parse(const std::vector<std::uint8_t>& module);

  private:
    std::filesystem::path folder(std::uint64_t id) const;
    bool resetFolder(const std::filesystem::path& folder);
    /// The slot for the app's module in a folder; -1 when others have them all.
    int bestSlot(std::uint64_t id) const;

    std::filesystem::path root;
    std::vector<std::uint8_t> module_template;
    std::map<std::uint64_t, std::uint16_t> game_modules;
};
