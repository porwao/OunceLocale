// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// Tells in what state the system has one title, to find out why the HOME Menu shows it
/// as corrupted. This only reads: it changes no title, record or setting.
namespace title_check {

struct Content {
    std::uint8_t type = 0, storage = 0, rights = 0;
    std::uint32_t version = 0;
};

struct Title {
    std::uint64_t id = 0;
    std::string name;
    int event = -1, attributes = 0;
    std::uint32_t view_error = 0, flags = 0; ///< What the HOME Menu goes by.
    std::string view;                        ///< All of that, as hexadecimal digits.
    std::uint32_t stored_error = 0;          ///< 0 when the system has its name and logo stored.
    bool readable = false;                   ///< Its files can be read now.
    std::string trace;                       ///< Where they are, and the errors.
    std::vector<Content> contents;
};

/// One line with the title's state, short enough for the screen.
std::string describe(const Title& title);
/// All that is known of the title, for the file on the SD card.
std::string report(const Title& title);

/// Asks the system about this one title.
Title inspect(std::uint64_t id);

} // namespace title_check
