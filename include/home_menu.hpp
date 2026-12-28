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
    Card,    ///< The user takes the game card out and puts it in again.
    List,    ///< The app writes the game's entry in the system's game list once more.
};

/// The way for a game. `reason` says why there is none.
Way way(std::uint64_t application_id, std::string& reason);

/// Has poll() try to show a game's logo in the language, or the system's when empty,
/// on the HOME Menu, for which the user has to press the HOME button. `done` gets a
/// message. Way::List writes to the system memory, and needs `may_write`: ask the
/// user first.
void request(std::uint64_t application_id, const std::string& language, bool may_write,
    std::function<void(const std::string&)> done);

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

} // namespace home_menu
