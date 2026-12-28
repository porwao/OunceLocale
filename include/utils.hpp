#pragma once

#include <functional>
#include <string>

#include "override_store.hpp"

namespace util {

    /// The overrides on the SD card. Loads the game module from the app's RomFS on first use.
    OverrideStore& overrides();
    void showDialog(std::string msg);
    /// Asks before it goes on; B or the cancel button does nothing.
    void showConfirmation(std::string msg, std::function<void()> confirmed);

}
