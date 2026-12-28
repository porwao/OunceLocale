#include <utils.hpp>
#include <borealis.hpp>
#include <fstream>
#include <iterator>

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace util {

    OverrideStore& overrides() {
        static OverrideStore store = [] {
            std::ifstream file("romfs:/locale_module.nso", std::ios::binary);
            std::vector<std::uint8_t> module((std::istreambuf_iterator<char>(file)), {});
            if (module.empty())
                brls::Logger::error("The game module is missing from the app");
            return OverrideStore(OverrideStore::Root, std::move(module));
        }();
        return store;
    }

    void showDialog(std::string msg) {
        brls::Dialog* dialog = new brls::Dialog(msg);
        brls::GenericEvent::Callback callback = [dialog](brls::View* view) {
            dialog->close();
        };
        dialog->addButton("brls/hints/ok"_i18n, callback);
        dialog->setCancelable(true);
        dialog->open();
    }

    void showConfirmation(std::string msg, std::function<void()> confirmed) {
        brls::Dialog* dialog = new brls::Dialog(msg);
        dialog->addButton("menus/common/cancel"_i18n, [dialog](brls::View* view) {
            dialog->close();
        });
        dialog->addButton("menus/common/continue"_i18n, [dialog, confirmed](brls::View* view) {
            dialog->close(confirmed);
        });
        dialog->setCancelable(true);
        dialog->open();
    }

}
