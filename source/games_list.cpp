#include <games_list.hpp>
#include <home_menu.hpp>
#include <locale_catalog.hpp>
#include <memory>
#include <program_info.hpp>
#include <utils.hpp>

namespace i18n = brls::i18n;
using namespace i18n::literals;

static std::string regionName(const locale_catalog::Region& region)
{
    return i18n::getStr(std::string("menus/region/") + region.key);
}

/// The items of a list of which one is chosen.
using Choices = std::shared_ptr<std::vector<brls::ListItem*>>;

static void check(const Choices& choices, const brls::ListItem* chosen)
{
    for (auto* item : *choices)
        item->setChecked(item == chosen);
}

static std::string localeSummary(const LocaleOverride& locale)
{
    std::string text = locale.language;
    if (const auto* region = locale_catalog::findRegion(locale.region))
        text += (text.empty() ? "" : " | ") + std::string(region->key);
    return text;
}

/// Asks the user to go to the HOME Menu, says how it went after that, and offers the
/// next way when there is one.
static void showLogoOnHome(std::uint64_t id, const std::string& language, home_menu::Way way)
{
    using home_menu::Way;
    auto* dialog = new brls::Dialog(way == Way::Card ? "menus/home/press_home_card"_i18n : "menus/home/press_home"_i18n);
    dialog->setCancelable(false);
    dialog->open();
    home_menu::request(id, language, way, [=](const std::string& message, Way next) {
        dialog->close([=] {
            if (next == Way::Nothing)
                util::showDialog(message);
            else
                util::showConfirmation(message + "\n\n"
                        + (next == Way::Card ? "menus/home/offer_card"_i18n : "menus/home/offer_remove"_i18n),
                    [=] { showLogoOnHome(id, language, next); });
        });
    });
}

void GamesList::AddEntry(const Game& game, const LocaleOverride& locale)
{
    std::string details = fmt::format("{:016X}", game.id);
    if (!locale.empty())
        details += fmt::format("        ({})", localeSummary(locale));
    if (game.control_error)
        details += "        " + fmt::format("menus/list/no_name"_i18n, game.control_error);

    auto* item = new brls::ListItem(game.name, "", details);
    if (!game.icon.empty())
        item->setThumbnail(const_cast<unsigned char*>(game.icon.data()), game.icon.size());

    Game info = game;
    info.icon.clear();
    item->registerAction("menus/list/edit_locale"_i18n, brls::Key::A, [this, info] {
        EditGame(info);
        return true;
    });
    this->addView(item);
    empty = false;
}

void GamesList::EditGame(const Game& game)
{
    const auto folders = OverrideStore::folderIds(game.id);
    const auto targets = program_info::inspect(folders);
    if (!targets.ids.empty()) {
        for (const auto& [id, modules] : targets.modules)
            util::overrides().setGameModules(id, modules);
        PopupMenu(game, targets.ids);
    } else if (targets.has_32bit) {
        // The module would keep the game from starting. Clear any that is there.
        util::overrides().reset(folders);
        util::showDialog("menus/list/is_32bit"_i18n);
    } else {
        util::showConfirmation("menus/list/unknown_program"_i18n, [this, game, folders] {
            PopupMenu(game, folders);
        });
    }
}

void GamesList::PopupMenu(const Game& game, std::vector<std::uint64_t> folders)
{
    const auto current = util::overrides().load(folders).value_or(LocaleOverride());
    const auto id = game.id;
    const auto supported = game.supported_languages;
    auto* appView = new brls::TabFrame();

    auto* languageList = new brls::List();
    const auto languageItems = std::make_shared<std::vector<brls::ListItem*>>();
    auto* systemItem = new brls::ListItem("menus/language/system_default"_i18n);
    systemItem->setChecked(current.language.empty());
    systemItem->registerAction("menus/list/select_language"_i18n, brls::Key::A, [this, id, folders, supported, languageItems, systemItem] {
        if (SetOption(id, folders, supported, [](LocaleOverride& locale) { locale.language.clear(); },
                "menus/list/set_language_to"_i18n + "menus/language/system_default"_i18n, true))
            check(languageItems, systemItem);
        return true;
    });
    languageItems->push_back(systemItem);
    languageList->addView(systemItem);
    // First the languages that the game lists, then the others.
    for (const bool listed : { true, false }) {
        bool first = true;
        for (const auto& language : locale_catalog::languages()) {
            if (locale_catalog::isListed(language.code, supported) != listed)
                continue;
            if (!listed && first)
                languageList->addView(new brls::Header("menus/language/not_listed"_i18n));
            first = false;
            const std::string code = language.code;
            const std::string name = fmt::format("{} ({})", language.name, code);
            auto* item = new brls::ListItem(name);
            item->setChecked(current.language == code);
            item->registerAction("menus/list/select_language"_i18n, brls::Key::A, [this, id, folders, supported, languageItems, item, code, name] {
                if (SetOption(id, folders, supported, [code](LocaleOverride& locale) { locale.language = code; },
                        "menus/list/set_language_to"_i18n + name, true))
                    check(languageItems, item);
                return true;
            });
            languageItems->push_back(item);
            languageList->addView(item);
        }
    }

    auto* regionList = new brls::List();
    const auto regionItems = std::make_shared<std::vector<brls::ListItem*>>();
    const auto addRegion = [&](const std::string& name, std::int32_t value) {
        auto* item = new brls::ListItem(name);
        item->setChecked(current.region == value);
        item->registerAction("menus/list/select_region"_i18n, brls::Key::A, [this, id, folders, supported, regionItems, item, name, value] {
            if (SetOption(id, folders, supported, [value](LocaleOverride& locale) { locale.region = value; },
                    "menus/list/set_region_to"_i18n + name, false))
                check(regionItems, item);
            return true;
        });
        regionItems->push_back(item);
        regionList->addView(item);
    };
    addRegion("menus/language/system_default"_i18n, -1);
    for (const auto& region : locale_catalog::regions())
        addRegion(regionName(region), region.value);

    auto* toolsList = new brls::List();
    auto* resetItem = new brls::ListItem("menus/list/reset_settings"_i18n);
    resetItem->registerAction("brls/hints/ok"_i18n, brls::Key::A, [id, languageItems, regionItems] {
        const bool ok = util::overrides().reset(OverrideStore::folderIds(id));
        if (ok) {
            check(languageItems, languageItems->front());
            check(regionItems, regionItems->front());
        }
        std::string text = ok ? "menus/list/settings_cleared"_i18n : fmt::format("menus/list/save_failed"_i18n, OverrideStore::Root);
        util::showDialog(text);
        return true;
    });
    toolsList->addView(resetItem);

    toolsList->addView(new brls::Header("menus/home/title"_i18n));
    auto* logoItem = new brls::ListItem("menus/home/set"_i18n);
    logoItem->registerAction("brls/hints/ok"_i18n, brls::Key::A, [id] {
        const auto locale   = util::overrides().load(OverrideStore::folderIds(id));
        const auto language = locale ? locale->desired_language : "";
        std::string reason;
        const auto way     = home_menu::way(id, reason);
        const auto why_not = language.empty() || way == home_menu::Way::Nothing ? "" : home_menu::whyNot(id, language);
        if (language.empty() && !home_menu::isChanged(id))
            util::showDialog("menus/home/choose_first"_i18n);
        else if (way == home_menu::Way::Nothing)
            util::showDialog(fmt::format("menus/home/left_alone"_i18n, reason));
        else if (!why_not.empty())
            util::showDialog(why_not);
        else
            util::showConfirmation("menus/home/confirm"_i18n, [id, language, way] { showLogoOnHome(id, language, way); });
        return true;
    });
    toolsList->addView(logoItem);

    appView->addTab("menus/list/language"_i18n, languageList);
    appView->addTab("menus/list/region"_i18n, regionList);
    appView->addTab("menus/list/tools"_i18n, toolsList);
    brls::PopupFrame::open(game.name, appView, "", "");
}

bool GamesList::SetOption(std::uint64_t id, const std::vector<std::uint64_t>& folders, std::uint32_t supported_languages,
    const std::function<void(LocaleOverride&)>& change, const std::string& message, bool set_logo)
{
    auto locale = util::overrides().load(folders).value_or(LocaleOverride());
    change(locale);
    locale.desired_language = locale_catalog::desiredLanguage(locale.language, supported_languages);
    std::string error;
    // An override goes to the programs that were found, but is removed from
    // every folder: it may be from a time when they could not be told apart.
    if (!util::overrides().save(locale.empty() ? OverrideStore::folderIds(id) : folders, locale, error)) {
        util::showDialog(fmt::format("menus/list/save_failed"_i18n, error));
        return false;
    }
    std::string text = message;
    if (!locale.language.empty() && locale.desired_language.empty())
        text += "\n\n" + "menus/language/may_not_apply"_i18n;
    if (set_logo && !locale.desired_language.empty())
        text += "\n\n" + "menus/home/offer"_i18n;
    util::showDialog(text);
    return true;
}
