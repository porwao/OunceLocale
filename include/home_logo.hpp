// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

/// Experiment: gives one game's logo on the HOME Menu another language.
///
/// The system gives a game's logo in the language that it has at that moment, and
/// the HOME Menu keeps the picture it was given. This changes the language, has the
/// system drop what it stored of the one game, and leaves the HOME Menu some time
/// to ask for the logo again before the language changes back.
namespace home_logo {

/// What the experiment needs from the system. Results are 0 on success.
class System
{
    public:
        virtual ~System() = default;
        virtual std::uint32_t language(std::uint64_t& code)   = 0;
        virtual std::uint32_t setLanguage(std::uint64_t code) = 0;
        /// Drops the system's stored name and logo of a game.
        virtual std::uint32_t forget(std::uint64_t id) = 0;
        /// The logo the system gives for a game. It stores that, also in place of
        /// a logo in another language than its own.
        virtual std::vector<unsigned char> logo(std::uint64_t id) = 0;
        /// The logo that is stored, which this leaves as it is.
        virtual std::vector<unsigned char> stored(std::uint64_t id) = 0;
};

enum class Outcome
{
    Done,        ///< The steps all worked. The logos tell what came of it.
    Refused,     ///< A step failed. The language is what it was.
    NotRestored, ///< The language could not be changed back.
};

struct Report
{
    Outcome outcome     = Outcome::Refused;
    const char* step    = ""; ///< The one that failed.
    std::uint32_t error = 0;
    std::vector<unsigned char> before, during, after; ///< The system's logo for the game.
};

/// A language code as the system has it: the text in the bytes of a number.
std::uint64_t pack(const std::string& language);
std::string unpack(std::uint64_t code);

/// One content of a game (the game, an update, ...) in the system's game list, in
/// the system's own layout.
struct ListEntry
{
    std::uint64_t id;
    std::uint32_t version;
    std::uint8_t type, install_type, padding[2];
    std::uint8_t storage, padding2[7];

    bool operator==(const ListEntry& other) const
    {
        return id == other.id && version == other.version && type == other.type && install_type == other.install_type
            && storage == other.storage;
    }
};
static_assert(sizeof(ListEntry) == 0x18);

/// The game's own entry, which can be noted once more without changing anything.
/// Null when it is not completely installed on the SD card or in the console.
const ListEntry* entryToRepeat(const std::vector<ListEntry>& entries, std::uint64_t id);

/// Whether the game is one of a game card.
bool isOnCard(const std::vector<ListEntry>& entries, std::uint64_t id);

/// The entries of `before` that `after` no longer has.
std::vector<ListEntry> missingEntries(const std::vector<ListEntry>& before, const std::vector<ListEntry>& after);

/// Whether a game's last event in the list is that of a download, a missing game card
/// or an archived game.
bool isAwayEvent(std::uint8_t last_event);

/// The time in which the system has another language. It ends with finish(), or
/// with the object.
class Swap
{
    public:
        /// `marker` is a file that exists while the language is changed.
        Swap(System& system, std::filesystem::path marker);
        ~Swap() { finish(); }
        Swap(const Swap&) = delete;
        Swap& operator=(const Swap&) = delete;

        /// Changes the language, and drops the stored logo of the game. An empty
        /// language is the system's own. False when that fails, with the language
        /// changed back.
        bool begin(std::uint64_t id, const std::string& language);
        /// Changes the language back.
        const Report& finish();

    private:
        bool fail(const char* step, std::uint32_t error);

        System& system;
        std::filesystem::path marker;
        std::uint64_t id = 0, original = 0;
        bool active = false, changed = false;
        Report report;
};

/// Changes the language back if the app was stopped before it could. False when
/// that fails.
bool recover(System& system, const std::filesystem::path& marker);

} // namespace home_logo
