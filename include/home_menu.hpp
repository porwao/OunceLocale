// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <functional>
#include <string>

/// The console's side of home_logo: runs it, and says in words what came of it.
namespace home_menu {

/// Says why a game's logo cannot be shown in the language, a code of the locale
/// catalog. Empty when it is worth a try.
std::string whyNot(std::uint64_t application_id, const std::string& language);

/// How the HOME Menu can be made to load a game's logo again.
enum class Way
{
    Nothing, ///< Not now.
    Hide,    ///< The system hides the game for some seconds. For game cards too.
    Remove,  ///< The game leaves the system's game list for some seconds.
    Card,    ///< The user takes the game card out and puts it in again.
};

/// The first way to try for a game. `reason` says why there is none.
Way way(std::uint64_t application_id, std::string& reason);

/// Has poll() try to show a game's logo in the language, or the system's when empty,
/// on the HOME Menu, for which the user has to press the HOME button. All ways but
/// the last change the system's game list: ask the user first. `done` gets a message,
/// and the way to offer next when the HOME Menu has not loaded the logo.
void request(std::uint64_t application_id, const std::string& language, Way way,
    std::function<void(const std::string&, Way)> done);

/// Belongs in the main loop. Waits for the user while a request is under way.
void poll();

/// Has the HOME Menu read the game's logo again, in the system's language.
void reset(std::uint64_t application_id);

/// Whether a request has changed the game's logo since its last reset.
bool isChanged(std::uint64_t application_id);

/// Resets every game that is changed.
void resetAll();

/// What the last request saw, from its log; empty when there was none.
std::string lastReport();

/// Changes the system's language back if an earlier run was cut short. False when
/// that fails.
bool recover();

/// Puts a game back on the HOME Menu if an earlier run was cut short. False when that
/// fails. Needs the system's game list (ns).
bool recoverGame();

} // namespace home_menu
