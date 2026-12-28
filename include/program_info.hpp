// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <map>
#include <vector>

/// What can be learned about the programs of an installed game.
///
/// The game module is 64-bit code. LayeredFS would add it to a 32-bit game too,
/// and the game would then crash as it starts, so the app looks at a game's
/// main.npdm before it adds the module.
namespace program_info {

struct Targets {
    std::vector<std::uint64_t> ids;  ///< The 64-bit programs among those asked for.
    bool has_32bit = false;          ///< Some of them are 32-bit.
    bool unknown   = false;          ///< None of them could be read.
    /// The subsdk modules that each program has now, bit 0 for subsdk0.
    std::map<std::uint64_t, std::uint16_t> modules;
};

Targets inspect(const std::vector<std::uint64_t>& program_ids);

} // namespace program_info
