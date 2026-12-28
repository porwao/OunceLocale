// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// Reads a game's name from its NACP.
///
/// Games made for firmware 21 or later can compress their titles, to fit 32
/// languages in the place of 16. libounce's nacpGetLanguageEntry takes the
/// compressed bytes for a name, so the app reads the titles itself.
namespace title_name {

constexpr std::size_t TitlesSize = 0x3000;

/// The name in the first of the title list's entries `preferred` that has one,
/// or else in any. Empty when the titles have none or cannot be read.
std::string read(const std::uint8_t (&titles)[TitlesSize], bool compressed, const std::vector<int>& preferred);

} // namespace title_name
