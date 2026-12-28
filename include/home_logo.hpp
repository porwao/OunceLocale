// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

/// Experiment: gives one game's logo on the HOME Menu another language.
///
/// The system stores each game's logo in its own language, and reads all of them
/// again when that language changes. This changes the language for a moment, has
/// the system read one game again, and changes the language back. Whether the
/// system then keeps that logo is what the experiment is to show.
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
        /// The logo the system gives for a game, which it stores if it has none.
        virtual std::vector<unsigned char> logo(std::uint64_t id) = 0;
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

/// Has the system read a game's logo in the language; empty for the system's own.
/// `marker` is a file that exists while the language is changed.
Report apply(System& system, const std::filesystem::path& marker, std::uint64_t id, const std::string& language);

/// Changes the language back if the app was stopped before it could. False when
/// that fails.
bool recover(System& system, const std::filesystem::path& marker);

} // namespace home_logo
