// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_menu.hpp"

#include <borealis.hpp>
#include <control_files.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <home_logo.hpp>
#include <locale_catalog.hpp>
#include <memory>
#include <optional>
#include <switch.h>

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace home_menu {

constexpr const char* Marker = "/config/ounce-locale-switcher/language-to-restore";
constexpr const char* Log    = "/config/ounce-locale-switcher/home-logo.log";
/// Has a file for each game with a logo of the app's choice: the logo's checksum.
constexpr const char* Changed = "/config/ounce-locale-switcher/home-logos";

/// Starts the first line of each run in the log.
constexpr const char* RunMark = "--- ";

using Logo = std::vector<unsigned char>;

/// One of the forms in which the system gives a game's name and logo.
static Result readForm(NsApplicationControlSource source, u64 id, int form, Logo& logo)
{
    auto data = std::make_unique<NsApplicationControlData>();
    u64 size  = 0;
    const Result rc = form < 4
        ? nsGetApplicationControlData2(source, id, data.get(), sizeof(*data), form & 1, form >> 1, &size, nullptr)
        : nsGetApplicationControlData(source, id, data.get(), sizeof(*data), &size);
    logo.clear();
    if (R_SUCCEEDED(rc) && size > sizeof(NacpStruct) && size <= sizeof(*data))
        logo.assign(data->icon, data->icon + (size - sizeof(NacpStruct)));
    return rc;
}
constexpr int FormCount = 5;

/// Names the logo: the languages whose file it is, or its size and a checksum.
static std::string describe(const Logo& logo, const control_files::Logos& logos)
{
    if (logo.empty())
        return "none";
    std::string names;
    for (const auto& language : locale_catalog::languages())
    {
        const auto known = logos.find(language.title);
        if (language.canonical && known != logos.end() && known->second == logo)
            names += (names.empty() ? "" : ",") + std::string(language.code);
    }
    return names.empty() ? fmt::format("{}:{:08x}", logo.size(), crc32Calculate(logo.data(), logo.size())) : names;
}

/// Names a logo with one letter: W for that of the wanted language, S for the
/// system's, o for another language's, - for none. A digit stands for a picture
/// that is none of the game's files.
class Letters
{
    public:
        Letters(const control_files::Logos& logos, int wanted, int system)
            : logos(logos)
            , wanted(wanted)
            , system(system)
        {
        }

        char operator()(const Logo& logo)
        {
            if (logo.empty())
                return '-';
            if (is(wanted, logo))
                return 'W';
            if (is(system, logo))
                return 'S';
            for (const auto& [title, known] : logos)
                if (known == logo)
                    return 'o';
            std::size_t index = 0;
            while (index < others.size() && others[index] != logo)
                index++;
            if (index == others.size())
                others.push_back(logo);
            return index < 9 ? static_cast<char>('1' + index) : '?';
        }

        /// The same in words.
        std::string name(const Logo& logo)
        {
            const auto code = [](int title) {
                for (const auto& language : locale_catalog::languages())
                    if (language.canonical && language.title == title)
                        return std::string(language.code);
                return std::string("other");
            };
            const char letter = (*this)(logo);
            return letter == 'W' ? code(wanted)
                : letter == 'S'  ? code(system)
                : letter == 'o'  ? "other"
                : letter == '-'  ? "none"
                                 : std::string("logo ") + letter;
        }

    private:
        bool is(int title, const Logo& logo) const
        {
            const auto known = logos.find(title);
            return known != logos.end() && known->second == logo;
        }

        const control_files::Logos& logos;
        int wanted, system;
        std::vector<Logo> others;
};

class Console : public home_logo::System
{
    public:
        /// For each time that the logo was asked for: what was stored, and what
        /// the system gave, in all forms.
        std::vector<std::string> rows;

        Console(std::FILE* log, const control_files::Logos& logos, Letters& letter)
            : log(log)
            , logos(logos)
            , letter(letter)
        {
            error = setInitialize();
            if (R_SUCCEEDED(error))
            {
                error = setsysInitialize();
                if (R_FAILED(error))
                    setExit();
            }
        }
        ~Console() override
        {
            if (R_FAILED(error))
                return;
            setsysExit();
            setExit();
        }

        std::uint32_t language(std::uint64_t& code) override
        {
            const Result rc = R_FAILED(error) ? error : setGetLanguageCode(&code);
            note("language {} rc {:#x}", home_logo::unpack(code), rc);
            return rc;
        }
        std::uint32_t setLanguage(std::uint64_t code) override
        {
            const Result rc = R_FAILED(error) ? error : setsysSetLanguageCode(code);
            note("set language {} rc {:#x}", home_logo::unpack(code), rc);
            return rc;
        }
        std::uint32_t forget(std::uint64_t id) override
        {
            // InvalidateApplicationControlCache, for which libounce has no function.
            Service manager;
            Result rc = nsGetApplicationManagerInterface(&manager);
            if (R_SUCCEEDED(rc))
            {
                rc = serviceDispatchIn(&manager, 404, id);
                serviceClose(&manager);
            }
            note("forget {:016x} rc {:#x}", id, rc);
            return rc;
        }
        std::vector<unsigned char> logo(std::uint64_t id) override
        {
            // First note what is stored, as this replaces it.
            std::string row = rows.empty() ? "before " : "during ";
            readAll(NsApplicationControlSource_CacheOnly, id, row);
            row += " / ";
            auto logo = readAll(NsApplicationControlSource_Storage, id, row);
            rows.push_back(row);
            return logo;
        }
        std::vector<unsigned char> stored(std::uint64_t id) override
        {
            std::string row = "after ";
            auto logo = readAll(NsApplicationControlSource_CacheOnly, id, row);
            rows.push_back(row);
            return logo;
        }

    private:
        /// The HOME Menu may use any of the forms, so ask for each.
        Logo readAll(NsApplicationControlSource source, u64 id, std::string& row)
        {
            Logo best;
            for (int form = 0; form < FormCount; form++)
            {
                Logo logo;
                const Result rc = readForm(source, id, form, logo);
                note("logo source {} form {} rc {:#x} is {}", static_cast<int>(source), form, rc, describe(logo, logos));
                row += letter(logo);
                if (best.empty())
                    best = std::move(logo);
            }
            return best;
        }

        template <typename... Args>
        void note(const char* format, const Args&... args)
        {
            const auto line = fmt::format(format, args...);
            brls::Logger::info("{}", line);
            if (log)
            {
                std::fprintf(log, "%s\n", line.c_str());
                std::fflush(log);
            }
        }

        std::FILE* log;
        const control_files::Logos& logos;
        Letters& letter;
        Result error;
};

static std::filesystem::path changedPath(std::uint64_t id)
{
    return std::filesystem::path(Changed) / fmt::format("{:016x}", id);
}

bool isChanged(std::uint64_t id)
{
    std::error_code ec;
    return std::filesystem::exists(changedPath(id), ec);
}

static u32 checksum(const Logo& logo)
{
    return crc32Calculate(logo.data(), logo.size());
}

/// Notes that the game has this logo; none for the system's.
static void setChanged(std::uint64_t id, const Logo& logo)
{
    std::error_code ec;
    if (logo.empty())
    {
        std::filesystem::remove(changedPath(id), ec);
        return;
    }
    std::filesystem::create_directories(Changed, ec);
    if (std::FILE* file = std::fopen(changedPath(id).c_str(), "wb"))
    {
        std::fprintf(file, "%08x", checksum(logo));
        std::fclose(file);
    }
}

void resetAll()
{
    std::vector<u64> ids;
    std::error_code ec;
    for (std::filesystem::directory_iterator entry(Changed, ec), end; !ec && entry != end; entry.increment(ec))
        ids.push_back(std::strtoull(entry->path().filename().c_str(), nullptr, 16));
    for (const u64 id : ids)
        reset(id);
}

static std::FILE* openLog(std::uint64_t id, const std::string& language, const control_files::Logos& logos)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(Log).parent_path(), ec);
    std::FILE* log = std::fopen(Log, "a");
    if (log)
        std::fprintf(log, "%s%s %016lx %s\nfiles %s, %zu logos\n", RunMark, APP_VERSION, id, language.c_str(),
            control_files::lastTrace().c_str(), logos.size());
    return log;
}

std::string whyNot(std::uint64_t id, const std::string& language)
{
    control_files::Logos logos;
    // Without the files, only a try can show it.
    if (!control_files::readLogos(id, logos))
        return "";
    std::string reason;
    const auto* wanted = locale_catalog::findLanguage(language);
    const auto* system = locale_catalog::findLanguage(i18n::getCurrentLocale());
    if (!wanted || !logos.count(wanted->title))
        reason = fmt::format("menus/home/no_logo"_i18n, wanted ? wanted->name : language);
    else if (system && wanted->title != system->title && logos.count(system->title)
        && logos[system->title] == logos[wanted->title])
        reason = fmt::format("menus/home/same_logo"_i18n, wanted->name, system->name);
    if (reason.empty())
        return "";
    if (std::FILE* log = openLog(id, language, logos))
    {
        std::fprintf(log, "no other logo in this language\n");
        std::fclose(log);
    }
    return reason;
}

void reset(std::uint64_t id)
{
    const control_files::Logos none;
    Letters letters(none, -1, -1);
    Console console(nullptr, none, letters);
    if (!console.forget(id))
        setChanged(id, {});
}

/// Whether the app is on the screen. Asks the system, as libounce's own answer
/// waits for the messages that the main loop reads.
static bool isInFront()
{
    u8 state = AppletFocusState_InFocus;
    serviceDispatchOut(appletGetServiceSession_CommonStateGetter(), 9, state);
    return state != AppletFocusState_Background;
}

struct Wait
{
    bool home_shown = false, cancelled = false;
    float before = 0, shown = 0; ///< Seconds until the HOME Menu came, and that it had.
};

/// Waits until the HOME Menu has been on the screen for some time.
static Wait waitForHome(Console& console, std::uint64_t id)
{
    constexpr float MaxBefore = 30, MaxShown = 8, AskAgain = 1;
    // GLFW lets the system stop the app behind the HOME Menu, but only once the
    // main loop has read that it went there.
    appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend);
    PadState pad;
    padInitializeDefault(&pad);
    padUpdate(&pad);

    Wait wait;
    bool asked      = false;
    const u64 start = armGetSystemTick();
    u64 home        = 0;
    const auto secondsSince = [](u64 tick) { return armTicksToNs(armGetSystemTick() - tick) / 1e9f; };
    while (true)
    {
        svcSleepThread(50'000'000);
        if (!wait.home_shown)
        {
            padUpdate(&pad);
            wait.before     = secondsSince(start);
            wait.home_shown = !isInFront();
            home            = armGetSystemTick();
            wait.cancelled  = !wait.home_shown && (padGetButtonsDown(&pad) & HidNpadButton_B);
            if (wait.cancelled || (!wait.home_shown && wait.before > MaxBefore))
                break;
            continue;
        }
        wait.shown = secondsSince(home);
        if (!asked && wait.shown > AskAgain)
        {
            // It may only look at a game that changes while it is on the screen.
            // Then have the new logo stored, if it did not ask for it.
            asked = true;
            console.forget(id);
            console.logo(id);
            console.rows.pop_back();
        }
        if (wait.shown > MaxShown || isInFront())
            break;
    }
    return wait;
}

static std::string setLogo(std::uint64_t id, const std::string& language)
{
    if (isChanged(id))
        reset(id);
    control_files::Logos logos;
    control_files::readLogos(id, logos);
    const auto* wanted = locale_catalog::findLanguage(language);
    const auto* system = locale_catalog::findLanguage(i18n::getCurrentLocale());
    std::FILE* log     = openLog(id, language, logos);

    Letters letters(logos, wanted ? wanted->title : -1, system ? system->title : -1);
    Console console(log, logos, letters);
    home_logo::Swap swap(console, Marker);
    Wait wait;
    Result touched = 0;
    if (swap.begin(id, language))
    {
        // As when a game is started: the HOME Menu puts it first.
        touched = nsTouchApplication(id);
        wait    = waitForHome(console, id);
    }
    const auto& report = swap.finish();
    if (wait.home_shown)
        setChanged(id, report.during);
    else
        reset(id);

    const auto details = letters.name(report.before) + " > " + letters.name(report.during) + " > " + letters.name(report.after);
    if (log)
    {
        std::fprintf(log, "logo names %s\n", details.c_str());
        if (report.outcome != home_logo::Outcome::Done)
            std::fprintf(log, "outcome %d step '%s' error %#x\n", static_cast<int>(report.outcome), report.step, report.error);
        for (const auto& row : console.rows)
            std::fprintf(log, "%s\n", row.c_str());
        std::fprintf(log, "home %s %.1f + %.1f s, touch %x\n", wait.home_shown ? "yes" : "no", wait.before, wait.shown, touched);
        std::fclose(log);
    }

    if (report.outcome == home_logo::Outcome::NotRestored)
        return "menus/home/not_restored"_i18n;
    if (report.outcome == home_logo::Outcome::Refused)
        return fmt::format("menus/home/refused"_i18n, report.step, report.error);
    if (!wait.home_shown)
        return "menus/home/no_home"_i18n;
    if (report.during.empty() || report.during == report.before)
        return "menus/home/same_picture"_i18n + "\n" + details;
    return "menus/home/done"_i18n + "\n" + details;
}

struct Request
{
    std::uint64_t id;
    std::string language;
    std::function<void(const std::string&)> done;
    int frames; ///< To let the message to the user come up first.
};
static std::optional<Request> pending;

void request(std::uint64_t id, const std::string& language, std::function<void(const std::string&)> done)
{
    pending = Request { id, language, std::move(done), 20 };
}

void poll()
{
    if (!pending || pending->frames-- > 0)
        return;
    const auto current = std::move(*pending);
    pending.reset();
    current.done(setLogo(current.id, current.language));
}

/// Whether the game's changed logo is still the stored one, in a word.
static std::string storedNow(u64 id)
{
    unsigned expected = 0;
    std::FILE* file   = std::fopen(changedPath(id).c_str(), "rb");
    if (!file)
        return "";
    const bool known = std::fscanf(file, "%x", &expected) == 1;
    std::fclose(file);
    if (!known)
        return "";
    const control_files::Logos none;
    Letters letters(none, -1, -1);
    Console console(nullptr, none, letters);
    const auto logo = console.stored(id);
    return logo.empty() ? "none" : checksum(logo) == expected ? "NEW" : "old";
}

std::string lastReport()
{
    std::FILE* file = std::fopen(Log, "r");
    if (!file)
        return "";
    std::string report;
    char line[512];
    while (std::fgets(line, sizeof(line), file))
    {
        const std::string text = line;
        if (!text.compare(0, std::strlen(RunMark), RunMark))
            report = text.substr(std::strlen(RunMark));
        else
        {
            bool detail = false; // One of the steps.
            for (const char* start : { "logo ", "language ", "set language ", "forget " })
                detail = detail || !text.compare(0, std::strlen(start), start);
            if (!detail)
                report += text;
        }
    }
    std::fclose(file);
    while (!report.empty() && report.back() == '\n')
        report.pop_back();
    const auto space = report.find(' ');
    const u64 id     = space == std::string::npos ? 0 : std::strtoull(report.c_str() + space, nullptr, 16);
    if (const auto now = id ? storedNow(id) : ""; !now.empty())
        report += "\nstored now: " + now;
    return report;
}

bool recover()
{
    std::error_code ec;
    if (!std::filesystem::exists(Marker, ec))
        return true;
    const control_files::Logos none;
    Letters letters(none, -1, -1);
    Console console(nullptr, none, letters);
    return home_logo::recover(console, Marker);
}

} // namespace home_menu
