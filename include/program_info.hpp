// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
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
};

Targets inspect(const std::vector<std::uint64_t>& program_ids);

} // namespace program_info
