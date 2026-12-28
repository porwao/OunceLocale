#include "main_frame.hpp"
#include "about_tab.hpp"
#include "tools_list.hpp"
#include <switch.h>
#include <locale_catalog.hpp>
#include <memory>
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
static Result readControlData(u64 id, NsApplicationControlData& data, u64& size)
{
    // The command of firmware 19. The older one refuses most Switch 2 titles.
    Result firstError = 0;
    for (const u8 edition : { 0, 1 }) // The game, then its Switch 2 Edition.
    {
        for (const u8 icon : { 0, 1 }) // 256x256, then 174x174.
        {
            data = {};
            size = 0;
            const Result rc = nsGetApplicationControlData2(NsApplicationControlSource_Storage, id,
                &data, sizeof(data), icon, edition, &size, nullptr);
            if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
                return 0;
            if (R_FAILED(rc) && !firstError)
                firstError = rc;
        }
    }

    data = {};
    size = 0;
    const Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, id, &data, sizeof(data), &size);
    if (R_SUCCEEDED(rc) && size >= sizeof(NacpStruct))
        return 0;
    if (firstError)
        return firstError;
    return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_BadInput);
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

        u64 controlSize = 0;
        const Result controlRc = readControlData(game.id, *controlData, controlSize);
        if (R_SUCCEEDED(controlRc))
        {
            const NacpStruct& nacp = controlData->nacp;
            game.name = title_name::read(reinterpret_cast<const u8 (&)[title_name::TitlesSize]>(nacp.lang_data),
                nacp.titles_data_format == 1, preferred);
            game.supported_languages = nacp.supported_language_flag;
            const size_t iconSize = std::min<size_t>(controlSize - sizeof(NacpStruct), sizeof(controlData->icon));
            game.icon.assign(controlData->icon, controlData->icon + iconSize);
        }
        else
        {
            brls::Logger::error("{:016x}: cannot read the control data ({:#x})", game.id, controlRc);
            game.control_error = controlRc;
        }
        // Still list a game that cannot be named: its override works all the same.
        if (game.name.empty())
            game.name = fmt::format("{:016X}", game.id);

        const auto locale = util::overrides().load(OverrideStore::folderIds(game.id));
        this->allGames->AddEntry(game, LocaleOverride());
        if (locale)
            this->editedGames->AddEntry(game, *locale);
    }
}
