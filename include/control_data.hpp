// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <switch.h>

/// A game's name, language flags and icon, as the system gives them.
namespace control_data {

Result read(NsApplicationControlSource source, u64 id, NsApplicationControlData& data, u64& size);

} // namespace control_data
