#include <tools_list.hpp>
#include <home_menu.hpp>
#include <utils.hpp>
#include <main_frame.hpp>

namespace i18n = brls::i18n;
using namespace i18n::literals;

ToolsList::ToolsList() :
    brls::List()
{
    resetAll = new brls::ListItem("menus/tools/reset_all"_i18n);
    resetAll->registerAction("brls/hints/ok"_i18n, brls::Key::A, [] {
        const bool ok = util::overrides().resetAll();
        home_menu::resetAll();
        util::showDialog(ok ? "menus/common/all_done"_i18n : fmt::format("menus/list/save_failed"_i18n, OverrideStore::Root));
        return true;
    });
    this->addView(resetAll);

    reload = new brls::ListItem("menus/tools/reload"_i18n);
    reload->registerAction("brls/hints/ok"_i18n, brls::Key::A, [] {
        brls::Application::pushView(new MainFrame());
        return true;
    });
    this->addView(reload);

    auto* report = new brls::ListItem("menus/tools/home_report"_i18n);
    report->registerAction("brls/hints/ok"_i18n, brls::Key::A, [] {
        const auto text = home_menu::lastReport();
        util::showDialog(text.empty() ? "menus/tools/no_report"_i18n : text);
        return true;
    });
    this->addView(report);
}
