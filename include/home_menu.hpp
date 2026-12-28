// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>

/// The console's side of home_logo: runs it, and says in words what came of it.
namespace home_menu {

/// Tries to show a game's logo in the language, a code of the locale catalog, on
/// the HOME Menu. Empty for the system's language. Returns a message.
std::string setLogo(std::uint64_t application_id, const std::string& language);

/// Whether setLogo has given the game another logo than the system's.
bool isChanged(std::uint64_t application_id);

/// Gives every game that setLogo has changed the system's logo again.
void resetAll();

/// What the last run of setLogo saw, from its log; empty when there was none.
std::string lastReport();

/// Changes the system's language back if an earlier run was cut short. False when
/// that fails.
bool recover();

} // namespace home_menu
