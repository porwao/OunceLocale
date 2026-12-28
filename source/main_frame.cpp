#include "main_frame.hpp"
#include "about_tab.hpp"
#include "tools_list.hpp"
#include <switch.h>
#include <control_files.hpp>
#include <cstring>
#include <home_menu.hpp>
#include <locale_catalog.hpp>
#include <memory>
#include <program_info.hpp>
#include <title_name.hpp>
#include <utils.hpp>

namespace i18n = brls::i18n;
using namespace i18n::literals;

constexpr u32 MaxTitleCount = 64000;

static_assert(sizeof(NacpLanguageEntryData) == title_name::TitlesSize);

/// The system language's place in a game's title list.
static int systemTitle()
{
    const auto* language = locale_catalog::findLanguage(i18n::getCurrentLocale());
    return language ? language->title : 0;
}

/// Reads a game's name, language flags and icon.
static Result readControlData(NsApplicationControlSource source, u64 id, NsApplicationControlData& data, u64& size)
{
    // The command of firmware 19. The older one refuses most Switch 2 titles.
    Result firstError = 0;
    for (const u8 edition : { 0, 1 }) // The game, then its Switch 2 Edition.
    {
        for (const u8 icon : { 0, 1 }) // 256x256, then 174x174.
        {
            data = {};
            size = 0;
            const Result rc = nsGetApplicationControlData2(source, id,
                &data, sizeof(data), icon, edition, &size, nullptr);
            if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
                return 0;
            if (R_FAILED(rc) && !firstError)
                firstError = rc;
        }
    }

    data = {};
    size = 0;
    const Result rc = nsGetApplicationControlData(source, id, &data, sizeof(data), &size);
    if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
        return 0;
    if (firstError)
        return firstError;
    return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_BadInput);
}

/// Takes the game's name and language flags from its NACP. `chosen` comes first,
/// then the system's language.
static void readNacp(const NacpStruct& nacp, int chosen, int system, Game& game)
{
    game.name = title_name::read(reinterpret_cast<const u8 (&)[title_name::TitlesSize]>(nacp.lang_data),
        nacp.titles_data_format == 1, { chosen, system });
    game.supported_languages = nacp.supported_language_flag;
}

/// The place in title lists of the language that an override starts the game
/// in; -1 when it leaves the language alone.
static int chosenTitle(const LocaleOverride& locale)
{
    const auto* language = locale_catalog::findLanguage(locale.desired_language);
    return language ? language->title : -1;
}

/// Moves the module of an override that could get in the way of a mod's: see
/// OverrideStore::isWellPlaced.
static void replaceMisplaced(const std::vector<u64>& folders, const LocaleOverride& locale)
{
    auto& store = util::overrides();
    if (store.isWellPlaced(folders))
        return;
    const auto targets = program_info::inspect(folders);
    for (const auto& [id, modules] : targets.modules)
        store.setGameModules(id, modules);
    std::string error;
    if (!targets.ids.empty() && !store.isWellPlaced(targets.ids) && !store.save(targets.ids, locale, error))
        brls::Logger::error("Cannot move the module of {:016x}: {}", folders.front(), error);
}

MainFrame::MainFrame() : TabFrame()
{
    this->setIcon("romfs:/gui_icon.png");
    this->setTitle(std::string(APP_TITLE));

    this->setFooterText("v" + std::string(APP_VERSION));

    this->PopulatePage();

    this->registerAction("", brls::Key::B, [this]
                         { return true; });
    this->registerAction("menus/tools/reload"_i18n, brls::Key::Y, [this]
                         {
                             brls::Application::pushView(new MainFrame());
                             return true;
                         });
}

void MainFrame::PopulatePage()
{
    this->allGames = new GamesList();
    this->editedGames = new GamesList();
    this->PopulateLists();

    this->addTab("menus/main/about"_i18n, new AboutTab());
    if (!this->allGames->isEmpty())
        this->addTab("menus/main/all_games_label"_i18n, this->allGames);
    if (!this->editedGames->isEmpty())
        this->addTab("menus/main/edited_games_label"_i18n, this->editedGames);

    this->addTab("menus/main/tools"_i18n, new ToolsList());
}

void MainFrame::PopulateLists()
{
    std::vector<NsApplicationRecord> records(MaxTitleCount);
    s32 recordCount = 0;
    const Result rc = nsListApplicationRecord(records.data(), MaxTitleCount, 0, &recordCount);
    if (R_FAILED(rc))
        brls::Logger::error("Cannot list the games ({:#x})", rc);

    const int preferred = systemTitle();
    auto controlData = std::make_unique<NsApplicationControlData>();
    for (s32 i = 0; i < recordCount; i++)
    {
        Game game;
        game.id = records[i].application_id;

        const auto folders = OverrideStore::folderIds(game.id);
        const auto locale  = util::overrides().load(folders);
        if (locale)
            replaceMisplaced(folders, *locale);
        // A game with a language of its own shows its name and logo in it.
        const int chosen = locale ? chosenTitle(*locale) : -1;

        u64 controlSize = 0;
        // Asking for a logo that is changed for the HOME Menu could undo that.
        game.control_error = home_menu::isChanged(game.id)
            ? readControlData(NsApplicationControlSource_CacheOnly, game.id, *controlData, controlSize)
            : 1;
        if (game.control_error)
            game.control_error = readControlData(NsApplicationControlSource_Storage, game.id, *controlData, controlSize);
        if (!game.control_error)
        {
            readNacp(controlData->nacp, chosen, preferred, game);
            const size_t iconSize = std::min<size_t>(controlSize - sizeof(NacpStruct), sizeof(controlData->icon));
            game.icon.assign(controlData->icon, controlData->icon + iconSize);
        }
        else
            brls::Logger::error("{:016x}: cannot read the control data ({:#x})", game.id, game.control_error);

        control_files::Files files;
        if (chosen >= 0 && control_files::read(game.id, chosen, files) && !files.icon.empty())
            game.icon = files.icon;
        if (game.name.empty() && control_files::read(game.id, preferred, files))
        {
            auto nacp = std::make_unique<NacpStruct>();
            std::memcpy(nacp.get(), files.nacp.data(), sizeof(NacpStruct));
            readNacp(*nacp, chosen, preferred, game);
            if (files.icon.empty()) // No logo in the system's language: any will do.
                control_files::read(game.id, -1, files);
            if (game.icon.empty())
                game.icon = files.icon;
            if (!game.name.empty())
                game.control_error = 0;
        }
        // Still list a game that cannot be named: its override works all the same.
        if (game.name.empty())
            game.name = fmt::format("{:016X}", game.id);

        this->allGames->AddEntry(game, LocaleOverride());
        if (locale)
            this->editedGames->AddEntry(game, *locale);
    }
}
