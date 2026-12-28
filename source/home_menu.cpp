// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_menu.hpp"

#include <absence.hpp>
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
#include <utility>

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace home_menu {

constexpr const char* Marker = "/config/ounce-locale-switcher/language-to-restore";
/// Exists while a game is off the HOME Menu, and says what to put back.
constexpr const char* AwayNote = "/config/ounce-locale-switcher/game-to-put-back";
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

/// The version of the kaiHEN release on the SD card.
static std::string kaihenVersion()
{
    std::string text(256, '\0');
    std::FILE* file = std::fopen("/kaihen/system.json", "rb");
    text.resize(file ? std::fread(text.data(), 1, text.size(), file) : 0);
    if (file)
        std::fclose(file);
    constexpr const char* Key = "\"version\": \"";
    const auto start = text.find(Key);
    if (start == std::string::npos)
        return "?";
    const auto from = start + std::strlen(Key);
    return text.substr(from, std::min<std::size_t>(text.find('"', from) - from, 20));
}

static std::FILE* openLog(std::uint64_t id, const std::string& language, const control_files::Logos& logos)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(Log).parent_path(), ec);
    std::FILE* log = std::fopen(Log, "a");
    if (log)
        std::fprintf(log, "%s%s %016lx %s\nkaiHEN %s\nfiles %s, %zu logos\n", RunMark, APP_VERSION, id, language.c_str(),
            kaihenVersion().c_str(), control_files::lastTrace().c_str(), logos.size());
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
    // Without the game card, the system could not read the logo again.
    if (!control_files::arePresent(id))
        return;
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

/// The system's game list, which the HOME Menu follows.
class GameList : public absence::List
{
    public:
        using Entries = absence::Entries;

        explicit GameList(std::FILE* log)
            : log(log)
        {
            error = nsGetApplicationManagerInterface(&manager);
        }
        ~GameList() override
        {
            if (R_SUCCEEDED(error))
                serviceClose(&manager);
        }

        std::uint32_t hide(std::uint64_t id) override { return call(914, "hide", id); } // HideApplicationRecord
        std::uint32_t show(std::uint64_t id) override { return call(915, "show", id); } // ShowApplicationRecord
        std::uint32_t remove(std::uint64_t id) override { return call(27, "remove", id); } // DeleteApplicationRecord
        std::uint32_t add(std::uint64_t id, const Entries& entries) override
        {
            constexpr u8 Installed = 3;
            const struct {
                u8 event;
                u8 padding[7];
                u64 id;
            } in = { Installed, {}, id };
            const Result rc = R_FAILED(error) ? error : serviceDispatchIn(&manager, 16, in, // PushApplicationRecord
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
                .buffers = { { entries.data(), entries.size() * sizeof(entries[0]) } },
            );
            note("list add {} rc {:#x}", entries.size(), rc);
            return rc;
        }
        bool isListed(std::uint64_t id) override
        {
            int event;
            const bool listed = findEvent(id, event);
            note("list has it: {}", listed);
            return listed;
        }
        bool isComplete(std::uint64_t id, const Entries& entries) override
        {
            Entries now;
            const Result rc = read(id, now);
            const auto missing = home_logo::missingEntries(entries, now).size();
            note("list missing {} rc {:#x}", missing, rc);
            return R_SUCCEEDED(rc) && !missing;
        }
        bool isPresent(const Entries& entries) override
        {
            for (const auto& entry : entries)
                if (has(entry))
                    return true;
            return false;
        }
        void pause() override { svcSleepThread(500'000'000); }

        /// The first way to try for a game, and its contents. For Way::Nothing,
        /// `reason` says why not.
        Way way(u64 id, Entries& entries, std::string& reason)
        {
            const auto nothing = [&](const std::string& text) {
                reason = text;
                return Way::Nothing;
            };
            if (R_FAILED(error))
                return nothing(fmt::format("ns {:x}", error));
            // Under the HOME Menu, an applet is closed. That is no place to be with
            // the language changed.
            if (const auto type = appletGetAppletType(); type != AppletType_Application && type != AppletType_SystemApplication)
                return nothing("menus/home/applet"_i18n);
            u64 own = 0; // The app may run in the place of a game.
            if (R_FAILED(svcGetInfo(&own, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) || (own & ~0xfffULL) == id)
                return nothing("menus/home/in_use"_i18n);

            int event = -1;
            if (!findEvent(id, event))
                return nothing(fmt::format("not listed"));
            const Result rc = read(id, entries);
            note("list event {}", event);
            for (const auto& entry : entries)
                note("list entry {:016x} version {} type {:x} install {} storage {}", entry.id, entry.version, entry.type,
                    entry.install_type, entry.storage);
            if (isCardIn(id))
                return entries.empty() ? nothing(fmt::format("menus/home/not_installed"_i18n, event, 0, rc)) : Way::Hide;
            if (home_logo::isOnCard(entries, id))
                return nothing("menus/home/insert_card"_i18n);
            const auto* entry = home_logo::entryToRepeat(entries, id);
            if (R_FAILED(rc) || !entry || !has(*entry) || home_logo::isAwayEvent(event))
                return nothing(fmt::format("menus/home/not_installed"_i18n, event, entries.size(), rc));
            return Way::Hide;
        }

        /// Whether the game card in the console is the game's.
        static bool isCardIn(u64 id)
        {
            return withDatabase(NcmStorageId_GameCard, [id](NcmContentMetaDatabase& database) {
                NcmContentMetaKey key;
                return R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&database, &key, id));
            });
        }

    private:
        template <typename Question>
        static bool withDatabase(NcmStorageId storage, const Question& question)
        {
            if (R_FAILED(ncmInitialize()))
                return false;
            bool answer = false;
            NcmContentMetaDatabase database;
            if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&database, storage)))
            {
                answer = question(database);
                ncmContentMetaDatabaseClose(&database);
            }
            ncmExit();
            return answer;
        }
        /// Whether the content is there, and not only in the list.
        static bool has(const home_logo::ListEntry& entry)
        {
            return withDatabase(static_cast<NcmStorageId>(entry.storage), [&entry](NcmContentMetaDatabase& database) {
                static_assert(sizeof(NcmContentMetaKey) == 0x10);
                NcmContentMetaKey key;
                std::memcpy(&key, &entry, sizeof(key));
                bool found = false;
                return R_SUCCEEDED(ncmContentMetaDatabaseHas(&database, &found, &key)) && found;
            });
        }
        std::uint32_t call(u32 command, const char* name, u64 id)
        {
            const Result rc = R_FAILED(error) ? error : serviceDispatchIn(&manager, command, id);
            note("list {} rc {:#x}", name, rc);
            return rc;
        }
        /// Finds the game among those that the HOME Menu gets, and its last event.
        static bool findEvent(u64 id, int& event)
        {
            NsApplicationRecord records[32];
            for (s32 offset = 0, count = 0;; offset += count)
            {
                if (R_FAILED(nsListApplicationRecord(records, 32, offset, &count)) || count <= 0)
                    return false;
                for (s32 i = 0; i < count; i++)
                    if (records[i].application_id == id)
                    {
                        event = records[i].last_event;
                        return true;
                    }
            }
        }
        Result read(u64 id, Entries& entries)
        {
            entries.clear();
            if (R_FAILED(error))
                return error;
            s32 count = 0;
            Result rc = nsCountApplicationContentMeta(id, &count);
            if (R_FAILED(rc) || count <= 0)
                return rc;
            entries.resize(count);
            const struct {
                u64 offset, id;
            } in = { 0, id };
            s32 got = 0;
            rc = serviceDispatchInOut(&manager, 17, in, got, // ListApplicationRecordContentMeta
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                .buffers = { { entries.data(), entries.size() * sizeof(entries[0]) } },
            );
            if (R_SUCCEEDED(rc) && got != count)
                rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
            if (R_FAILED(rc))
                entries.clear();
            return rc;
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
        Service manager;
        Result error;
};

struct Wait
{
    bool home_shown = false, complete = false;
    float before = 0, shown = 0; ///< Seconds until the HOME Menu came, and that it had.
    float card_out = 0, card_in = 0; ///< When the game card was, after the HOME Menu came.
    bool asked = false; ///< The HOME Menu asked for the logo by itself.
};

/// Waits for the HOME Menu, and then gives it a reason to load the logo.
static Wait waitForHome(Console& console, absence::Absence& away, Way way, std::uint64_t id, const absence::Entries& entries)
{
    constexpr float MaxBefore = 30, Leave = 1, Return = 4, Check = 10;
    constexpr float MaxCard = 60, AfterCard = 10, CardIsRead = 3;
    // GLFW lets the system stop the app behind the HOME Menu, but only once the
    // main loop has read that it went there.
    appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend);
    PadState pad;
    padInitializeDefault(&pad);
    padUpdate(&pad);

    Wait wait;
    int step        = 0;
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
            if (!wait.home_shown && ((padGetButtonsDown(&pad) & HidNpadButton_B) || wait.before > MaxBefore))
                return wait;
            continue;
        }
        wait.shown = secondsSince(home);
        if (way == Way::Card)
        {
            // The system notes a game card that is put in by itself, and then the
            // new logo is the stored one.
            if (!wait.card_in && ++step % 8 == 0)
            {
                const bool in = GameList::isCardIn(id);
                if (!in && !wait.card_out)
                    wait.card_out = wait.shown;
                if (in && wait.card_out > 0)
                    wait.card_in = wait.shown;
            }
            wait.complete = wait.card_in > 0 && wait.shown > wait.card_in + CardIsRead;
            if (wait.shown > (wait.card_in > 0 ? wait.card_in + AfterCard : MaxCard) || isInFront())
                break;
            continue;
        }
        if (step == 0 && wait.shown > Leave)
        {
            step = 1;
            if (!away.begin(id, way == Way::Hide ? absence::Kind::Hidden : absence::Kind::Removed, entries))
            {
                wait.complete = true;
                break;
            }
        }
        else if (step == 1 && wait.shown > Return)
        {
            step = 2;
            // From here on, a stored logo is one that the HOME Menu asked for.
            console.forget(id);
            away.end();
        }
        if (step == 2 && wait.shown > Check)
        {
            wait.complete = true;
            break;
        }
        if (isInFront())
            break;
    }
    if (away.end().is_back && step == 2)
    {
        wait.asked = !console.stored(id).empty();
        console.rows.pop_back();
    }
    // Leave the new logo stored, also when the HOME Menu did not ask.
    console.logo(id);
    console.rows.pop_back();
    return wait;
}

Way way(std::uint64_t id, std::string& reason)
{
    absence::Entries entries;
    return GameList(nullptr).way(id, entries, reason);
}

bool recoverGame()
{
    std::error_code ec;
    if (!std::filesystem::exists(AwayNote, ec))
        return true;
    GameList list(nullptr);
    return absence::recover(list, AwayNote);
}

/// `way` becomes the one to offer next.
static std::string setLogo(std::uint64_t id, const std::string& language, Way& way)
{
    if (isChanged(id))
        reset(id);
    control_files::Logos logos;
    control_files::readLogos(id, logos);
    const auto* wanted = locale_catalog::findLanguage(language);
    const auto* system = locale_catalog::findLanguage(i18n::getCurrentLocale());
    std::FILE* log     = openLog(id, language.empty() ? "system" : language, logos);
    const auto finish  = [log](const std::string& message) {
        if (log)
            std::fclose(log);
        return message;
    };

    const Way chosen = std::exchange(way, Way::Nothing);
    GameList list(log);
    absence::Entries entries;
    std::string reason;
    if (!absence::recover(list, AwayNote))
        reason = "menus/home/not_back"_i18n;
    if (!reason.empty() || list.way(id, entries, reason) == Way::Nothing)
    {
        if (log)
            std::fprintf(log, "left alone: %s\n", reason.c_str());
        return finish(fmt::format("menus/home/left_alone"_i18n, reason));
    }

    Letters letters(logos, wanted ? wanted->title : -1, system ? system->title : -1);
    Console console(log, logos, letters);
    home_logo::Swap swap(console, Marker);
    absence::Absence away(list, AwayNote);
    Wait wait;
    if (swap.begin(id, language))
        wait = waitForHome(console, away, chosen, id, entries);
    const auto& moved  = away.end();
    const auto& report = swap.finish();
    if (!wait.home_shown)
        reset(id);
    else if (!language.empty())
        setChanged(id, report.during);

    const auto details = letters.name(report.before) + " > " + letters.name(report.during) + " > " + letters.name(report.after);
    if (log)
    {
        std::fprintf(log, "logo names %s\n", details.c_str());
        if (report.outcome != home_logo::Outcome::Done)
            std::fprintf(log, "outcome %d step '%s' error %#x\n", static_cast<int>(report.outcome), report.step, report.error);
        for (const auto& row : console.rows)
            std::fprintf(log, "%s\n", row.c_str());
        if (chosen == Way::Card)
            std::fprintf(log, "home %.1f+%.1f: card out %.1f in %.1f\n", wait.before, wait.shown, wait.card_out, wait.card_in);
        else
            std::fprintf(log, "home %.1f+%.1f: %s %x %s, back %x %s, asked %s\n", wait.before, wait.shown,
                chosen == Way::Hide ? "hide" : "remove", moved.off_error, moved.was_off ? "off" : "NOT OFF", moved.back_error,
                moved.is_back ? "yes" : "NO", wait.asked ? "yes" : "no");
    }

    if (!moved.is_back)
        return finish("menus/home/not_back"_i18n);
    if (report.outcome == home_logo::Outcome::NotRestored)
        return finish("menus/home/not_restored"_i18n);
    if (report.outcome == home_logo::Outcome::Refused)
        return finish(fmt::format("menus/home/refused"_i18n, report.step, report.error));
    if (!wait.complete)
        return finish(chosen == Way::Card ? "menus/home/no_card"_i18n : "menus/home/no_home"_i18n);
    if (!language.empty() && (report.during.empty() || report.during == report.before))
        return finish("menus/home/same_picture"_i18n + "\n" + details);
    if (chosen == Way::Card || (chosen == Way::Remove && wait.asked))
        return finish("menus/home/done"_i18n);
    // Whether the HOME Menu has the new logo, only the user can see. Offer what is
    // known to work for game cards, or to other tools.
    if (chosen == Way::Hide)
        way = GameList::isCardIn(id) ? Way::Card : Way::Remove;
    return finish(wait.asked ? "menus/home/look"_i18n : "menus/home/not_loaded"_i18n);
}

struct Request
{
    std::uint64_t id;
    std::string language;
    Way way;
    std::function<void(const std::string&, Way)> done;
    int frames; ///< To let the message to the user come up first.
};
static std::optional<Request> pending;

void request(std::uint64_t id, const std::string& language, Way way, std::function<void(const std::string&, Way)> done)
{
    pending = Request { id, language, way, std::move(done), 20 };
}

void poll()
{
    if (!pending || pending->frames-- > 0)
        return;
    const auto current = std::move(*pending);
    pending.reset();
    Way way            = current.way;
    const auto message = setLogo(current.id, current.language, way);
    current.done(message, way);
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
            for (const char* start : { "logo ", "language ", "set language ", "forget ", "list " })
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
