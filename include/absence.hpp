// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <home_logo.hpp>
#include <vector>

/// Takes one game off the system's game list for a moment, so that the HOME Menu
/// loads its logo again when it is back. The game itself and its saves are not
/// touched, and a file says what to put back while the game is away.
namespace absence {

using Entries = std::vector<home_logo::ListEntry>;

/// The system's game list. Results are 0 on success.
class List
{
    public:
        virtual ~List() = default;
        /// Hides a game that stays in the list, and shows it again.
        virtual std::uint32_t hide(std::uint64_t id) = 0;
        virtual std::uint32_t show(std::uint64_t id) = 0;
        /// Takes a game out of the list, and adds one with its contents.
        virtual std::uint32_t remove(std::uint64_t id)                      = 0;
        virtual std::uint32_t add(std::uint64_t id, const Entries& entries) = 0;
        /// Whether the HOME Menu gets the game from the list.
        virtual bool isListed(std::uint64_t id) = 0;
        /// Whether the list has all these contents for the game.
        virtual bool isComplete(std::uint64_t id, const Entries& entries) = 0;
        /// Whether the console still has the game, in the list or not.
        virtual bool isPresent(const Entries& entries) = 0;
        /// Between two attempts.
        virtual void pause() = 0;
};

enum class Kind : std::uint32_t
{
    Hidden  = 1,
    Removed = 2,
};

struct Report
{
    /// The results of the last call that took the game off, and that put it back.
    std::uint32_t off_error = 0, back_error = 0;
    bool was_off = false; ///< The game was off the list indeed.
    bool is_back = true;
};

/// The time in which the game is off the list. It ends with end(), or with the
/// object.
class Absence
{
    public:
        /// `note` is a file that exists while the game is away.
        Absence(List& list, std::filesystem::path note);
        ~Absence() { end(); }
        Absence(const Absence&) = delete;
        Absence& operator=(const Absence&) = delete;

        /// Takes the game off the list. `entries` are its contents there. False when
        /// that fails, with the game in the list as before.
        bool begin(std::uint64_t id, Kind kind, const Entries& entries);
        /// Puts the game back.
        const Report& end();

    private:
        List& list;
        std::filesystem::path note;
        std::uint64_t id = 0;
        Kind kind        = Kind::Hidden;
        Entries entries;
        bool active = false;
        Report report;
};

/// Puts a game back if the app was stopped before it could. False when that fails.
bool recover(List& list, const std::filesystem::path& note);

} // namespace absence
