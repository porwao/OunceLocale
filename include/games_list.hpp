#pragma once

#include <borealis.hpp>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "override_store.hpp"

struct Game
{
    std::uint64_t id = 0;
    std::string name;
    std::uint32_t supported_languages = 0; ///< NACP SupportedLanguageFlag.
    std::vector<unsigned char> icon;
    std::uint32_t control_error = 0; ///< Why its name could not be read.
};

class GamesList : public brls::List
{
    private:
        bool empty = true;

        void EditGame(const Game& game);
        void PopupMenu(const Game& game, std::vector<std::uint64_t> folders);
        /// Changes one setting of the game's override and says how it went. False on failure.
        /// `set_logo` also gives the game the logo of its language on the HOME Menu.
        bool SetOption(std::uint64_t id, const std::vector<std::uint64_t>& folders, std::uint32_t supported_languages,
            const std::function<void(LocaleOverride&)>& change, const std::string& message, bool set_logo);

    public:
        void AddEntry(const Game& game, const LocaleOverride& locale);
        inline bool isEmpty() { return empty; }
};
