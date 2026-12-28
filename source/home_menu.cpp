// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_menu.hpp"

#include <borealis.hpp>
#include <control_files.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <home_logo.hpp>
#include <locale_catalog.hpp>
#include <memory>
#include <switch.h>

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace home_menu {

constexpr const char* Marker = "/config/ounce-locale-switcher/language-to-restore";
constexpr const char* Log    = "/config/ounce-locale-switcher/home-logo.log";
/// Has an empty file for each game with a logo of the app's choice.
constexpr const char* Changed = "/config/ounce-locale-switcher/home-logos";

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

class Console : public home_logo::System
{
    public:
        Console(std::FILE* log, const control_files::Logos& logos)
            : log(log)
            , logos(logos)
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
            // The HOME Menu may use any of the forms, so ask for each. First note
            // what is stored: asking stores what is not.
            Logo best;
            for (const auto source : { NsApplicationControlSource_CacheOnly, NsApplicationControlSource_Storage })
                for (int form = 0; form < FormCount; form++)
                {
                    Logo logo;
                    const Result rc = readForm(source, id, form, logo);
                    note("logo source {} form {} rc {:#x} is {}", static_cast<int>(source), form, rc, describe(logo, logos));
                    if (source == NsApplicationControlSource_Storage && best.empty())
                        best = std::move(logo);
                }
            return best;
        }

    private:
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
        Result error;
};

/// Keeps the HOME button and a request to close the app waiting.
class Uninterrupted
{
    public:
        Uninterrupted()
        {
            exit_locked  = R_SUCCEEDED(appletLockExit());
            home_blocked = R_SUCCEEDED(appletBeginBlockingHomeButton(0));
        }
        ~Uninterrupted()
        {
            if (home_blocked)
                appletEndBlockingHomeButton();
            if (exit_locked)
                appletUnlockExit();
        }

    private:
        bool exit_locked, home_blocked;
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

static void setChanged(std::uint64_t id, bool changed)
{
    std::error_code ec;
    if (!changed)
    {
        std::filesystem::remove(changedPath(id), ec);
        return;
    }
    std::filesystem::create_directories(Changed, ec);
    if (std::FILE* file = std::fopen(changedPath(id).c_str(), "wb"))
        std::fclose(file);
}

void resetAll()
{
    std::vector<u64> ids;
    std::error_code ec;
    for (std::filesystem::directory_iterator entry(Changed, ec), end; !ec && entry != end; entry.increment(ec))
        ids.push_back(std::strtoull(entry->path().filename().c_str(), nullptr, 16));
    for (const u64 id : ids)
        setLogo(id, "");
}

/// Another game, whose logo has to stay what it is.
static u64 findWitness(u64 id, Logo& logo)
{
    std::vector<NsApplicationRecord> records(32);
    s32 count = 0;
    if (R_FAILED(nsListApplicationRecord(records.data(), records.size(), 0, &count)))
        return 0;
    for (s32 i = 0; i < count; i++)
        for (int form = 0; records[i].application_id != id && form < FormCount; form++)
            if (R_SUCCEEDED(readForm(NsApplicationControlSource_Storage, records[i].application_id, form, logo)) && !logo.empty())
                return records[i].application_id;
    return 0;
}

static bool isSame(u64 id, const Logo& logo)
{
    Logo now;
    for (int form = 0; form < FormCount; form++)
        if (R_SUCCEEDED(readForm(NsApplicationControlSource_Storage, id, form, now)) && now == logo)
            return true;
    return false;
}

std::string setLogo(std::uint64_t id, const std::string& language)
{
    control_files::Logos logos;
    control_files::readLogos(id, logos);

    const auto* wanted = locale_catalog::findLanguage(language);
    if (logos.empty() && wanted)
        return "menus/home/no_files"_i18n;
    // Without a logo to change to, do not leave the one of an earlier choice.
    const auto stay = [id](const std::string& message) {
        if (isChanged(id))
            setLogo(id, "");
        return message;
    };
    if (wanted && !logos.count(wanted->title))
        return stay(fmt::format("menus/home/no_logo"_i18n, wanted->name));
    const auto* system = locale_catalog::findLanguage(i18n::getCurrentLocale());
    if (wanted && system && wanted->title != system->title && logos.count(system->title)
        && logos[system->title] == logos[wanted->title])
        return stay(fmt::format("menus/home/same_logo"_i18n, wanted->name, system->name));

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(Log).parent_path(), ec);
    std::FILE* log = std::fopen(Log, "a");
    if (log)
        std::fprintf(log, "--- %s: %016lx to %s\n", APP_VERSION, id, language.empty() ? "system" : language.c_str());

    Logo witnessLogo;
    const u64 witness = findWitness(id, witnessLogo);
    home_logo::Report report;
    {
        const Uninterrupted uninterrupted;
        Console console(log, logos);
        report = home_logo::apply(console, Marker, id, language);
    }
    const auto details = fmt::format("{} > {} > {}", describe(report.before, logos), describe(report.during, logos),
        describe(report.after, logos));
    if (log)
    {
        std::fprintf(log, "outcome %d step '%s' error %#x: %s\n", static_cast<int>(report.outcome), report.step,
            report.error, details.c_str());
    }
    const bool othersKept = !witness || isSame(witness, witnessLogo);
    if (log)
    {
        std::fprintf(log, "other game %016lx %s\n", witness, othersKept ? "same" : "CHANGED");
        std::fclose(log);
    }

    if (report.outcome != home_logo::Outcome::Refused)
        setChanged(id, wanted);

    switch (report.outcome)
    {
        case home_logo::Outcome::NotRestored:
            return "menus/home/not_restored"_i18n;
        case home_logo::Outcome::Refused:
            return fmt::format("menus/home/refused"_i18n, report.step, report.error);
        case home_logo::Outcome::Done:
            break;
    }
    const std::string others = othersKept ? "" : "\n\n" + "menus/home/others_changed"_i18n;
    if (!wanted)
        return "menus/home/reset_done"_i18n + others;
    // The system may make its own picture of the file's: then compare with that.
    const auto& logo = logos[wanted->title];
    const bool taken = report.during == logo || (!report.during.empty() && report.during != report.before);
    const char* result = report.after == logo || (taken && report.after == report.during) ? "menus/home/kept"
        : taken                                                                          ? "menus/home/lost"
                                                                                         : "menus/home/not_taken";
    return i18n::getStr(result) + "\n" + details + others;
}

bool recover()
{
    std::error_code ec;
    if (!std::filesystem::exists(Marker, ec))
        return true;
    const control_files::Logos none;
    Console console(nullptr, none);
    return home_logo::recover(console, Marker);
}

} // namespace home_menu
