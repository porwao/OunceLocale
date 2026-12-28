// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

/// A game's name and logo, from the control files of its installed content.
///
/// The system's own answer (ns) holds one logo, in the system's language, and
/// does not come at all for some games. The files hold every language's.
namespace control_files {

struct Files {
    std::vector<std::uint8_t> nacp;
    std::vector<unsigned char> icon; ///< A JPEG; empty when there is none for the language.
};

/// Reads the files of the game's update or else of the game itself. `title` is
/// the language's place in a game's title list; -1 takes any logo.
bool read(std::uint64_t application_id, int title, Files& files);

/// Logos by their language's place in a game's title list.
using Logos = std::map<int, std::vector<unsigned char>>;

/// Reads the logos of all languages, from the same files as read().
bool readLogos(std::uint64_t application_id, Logos& logos);

/// Whether the game or its update is there to read from: a game card may be out.
bool arePresent(std::uint64_t application_id);

/// How the last read went, for a report: where the content was ("+" for the
/// update's), and the way that worked or else the errors.
const std::string& lastTrace();

} // namespace control_files
