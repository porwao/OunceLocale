#include <switch.h>
#include <borealis.hpp>
#include "home_menu.hpp"
#include "main_frame.hpp"
#include "screen.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

int main(int argc, char* argv[])
{
    // Init the app
    if (!brls::Application::init(APP_TITLE))
    {
        brls::Logger::error("Unable to init Borealis application");
        return EXIT_FAILURE;
    }
    screen::fill();
    const bool recovered = home_menu::recover(); // Before anything reads the language.
    i18n::loadTranslations();
    
    // Setup verbose logging on PC
#ifndef __SWITCH__
    brls::Logger::setLogLevel(brls::LogLevel::DEBUG);
#endif

    romfsInit();
    nsInitialize();

    brls::Logger::setLogLevel(brls::LogLevel::DEBUG);
    brls::Logger::debug("Start");

    const bool is_back = home_menu::recoverGame(); // Before the list is read.
    brls::Application::pushView(new MainFrame());
    if (!is_back)
        util::showDialog("menus/home/not_back"_i18n);
    if (!recovered)
        util::showDialog("menus/home/not_restored"_i18n);

    while (brls::Application::mainLoop())
        home_menu::poll();

    nsExit();
    romfsExit();

    return EXIT_SUCCESS;
}
