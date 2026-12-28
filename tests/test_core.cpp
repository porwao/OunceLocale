// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests of the app's logic: test_core MODULE.nso SCRATCH_FOLDER
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <zlib.h>

#include "../include/absence.hpp"
#include "../include/home_logo.hpp"
#include "../include/locale_catalog.hpp"
#include "../include/override_store.hpp"
#include "../include/title_check.hpp"
#include "../include/title_name.hpp"

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(condition) \
    do { if (!(condition)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static void write(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

static std::string read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), {} };
}

static void testCatalog()
{
    using namespace locale_catalog;
    const std::uint32_t en_us = 1 << 0, en_gb = 1 << 1, ja = 1 << 2, hant = 1 << 13;
    CHECK(desiredLanguage("ja", ja | en_us) == "ja");
    CHECK(desiredLanguage("en-US", en_gb | ja) == "en-GB");
    CHECK(desiredLanguage("fr", en_us | ja) == "");
    CHECK(desiredLanguage("zh-CN", 1 << 14) == "zh-Hans");
    CHECK(desiredLanguage("zh-CN", hant) == "zh-Hant");
    CHECK(desiredLanguage("de", 0) == "de");
    CHECK(desiredLanguage("xx", 0) == "");
    CHECK(isListed("ja", ja) && !isListed("ja", en_us) && isListed("ja", 0));
    std::uint32_t titles = 0;
    for (const auto& language : languages()) {
        CHECK(std::strlen(language.code) < 8);
        if (language.canonical) {
            CHECK(!(titles >> language.title & 1));
            titles |= 1u << language.title;
        }
    }
    CHECK(titles == 0x3ffff);
    CHECK(!std::strcmp(findLanguage("zh-CN")->icon, findLanguage("zh-Hans")->icon));
    for (int value = 0; value < 6; value++)
        CHECK(findRegion(value));
    CHECK(!findRegion(-1) && !findRegion(6));
}

static void testStore(const std::vector<std::uint8_t>& module, const fs::path& scratch)
{
    fs::remove_all(scratch);
    const fs::path root = scratch / "kaihen" / "contents";
    OverrideStore store(root, module);
    std::string error;

    const auto ids = OverrideStore::folderIds(0x0100f2c0115b6000);
    CHECK(ids == (std::vector<std::uint64_t> { 0x0100f2c0115b6000, 0x0400f2c0115b6000 }));
    CHECK(OverrideStore::folderIds(0x0400486024dec000) == (std::vector<std::uint64_t> { 0x0400486024dec000 }));

    // Nothing on the card yet.
    CHECK(!store.load(ids) && store.reset(ids) && store.resetAll());
    CHECK(!fs::exists(root));

    // The template itself overrides nothing.
    CHECK(OverrideStore::parse(module) && OverrideStore::parse(module)->empty());

    LocaleOverride locale;
    locale.language = "es-419";
    locale.desired_language = "es";
    CHECK(store.save(ids, locale, error));
    const fs::path first = root / "0100f2c0115b6000" / "exefs" / "subsdk7";
    CHECK(fs::exists(first) && fs::exists(root / "0400f2c0115b6000" / "exefs" / "subsdk7"));
    auto loaded = store.load(ids);
    CHECK(loaded && loaded->language == "es-419" && loaded->desired_language == "es" && loaded->region == -1);

    // Stamping changes the settings and nothing else.
    const auto stamped = read(first);
    CHECK(stamped.size() == module.size());
    std::size_t changed = 0;
    for (std::size_t i = 0; i < module.size(); i++)
        changed += static_cast<std::uint8_t>(stamped[i]) != module[i];
    CHECK(changed == 8);

    // A second save updates the same file, and leaves no temporary behind.
    locale.region = 0;
    CHECK(store.save(ids, locale, error));
    loaded = store.load(ids);
    CHECK(loaded && loaded->region == 0 && loaded->language == "es-419");
    CHECK(std::distance(fs::recursive_directory_iterator(root), {}) == 6);

    // Clearing both settings removes the override and its folders.
    CHECK(store.save(ids, {}, error) && !store.load(ids));
    CHECK(fs::is_empty(root));

    // Other mods' files are never replaced or removed.
    const fs::path modded = root / "0400f2c0115b6000";
    write(modded / "exefs" / "subsdk9", "NSO0 someone else's");
    write(modded / "exefs" / "subsdk7", "NSO0 someone else's too");
    write(modded / "romfs" / "text.bin", "mod");
    CHECK(store.save(ids, locale, error));
    CHECK(read(modded / "exefs" / "subsdk7") == "NSO0 someone else's too" && fs::exists(modded / "exefs" / "subsdk6"));
    CHECK(store.load({ 0x0400f2c0115b6000 }) && store.isWellPlaced(ids));
    // The other mod goes: the override moves, and does not double.
    fs::remove(modded / "exefs" / "subsdk7");
    CHECK(!store.isWellPlaced(ids) && store.save(ids, locale, error) && store.isWellPlaced(ids));
    CHECK(fs::exists(modded / "exefs" / "subsdk7") && !fs::exists(modded / "exefs" / "subsdk6"));
    write(root / "not-an-id" / "exefs" / "subsdk9", read(first));
    CHECK(store.resetAll() && !store.load(ids));
    CHECK(read(modded / "exefs" / "subsdk9") == "NSO0 someone else's" && read(modded / "romfs" / "text.bin") == "mod");
    CHECK(!fs::exists(root / "0100f2c0115b6000") && fs::exists(root / "not-an-id" / "exefs" / "subsdk9"));

    // No slot left: a failure that changes nothing.
    for (int slot = 6; slot < 9; slot++) // subsdk9 is there already.
        write(modded / "exefs" / ("subsdk" + std::to_string(slot)), "NSO0 other");
    error.clear();
    CHECK(!store.save({ 0x0400f2c0115b6000 }, locale, error) && !error.empty());
    CHECK(std::distance(fs::directory_iterator(modded / "exefs"), {}) == 4);
    // With the game's own modules known, a lower one will do.
    store.setGameModules(0x0400f2c0115b6000, 1 << 0 | 1 << 1 | 1 << 5);
    CHECK(store.save({ 0x0400f2c0115b6000 }, locale, error) && fs::exists(modded / "exefs" / "subsdk4"));
    CHECK(store.reset({ 0x0400f2c0115b6000 }) && !fs::exists(modded / "exefs" / "subsdk4"));

    // A missing or unusable template is reported, not written.
    OverrideStore broken(root, { 'N', 'S', 'O', '0' });
    CHECK(!broken.save({ 0x0100000000010000 }, locale, error) && !fs::exists(root / "0100000000010000"));
    CHECK(!OverrideStore::parse({}));
    fs::remove_all(scratch);
}

/// A PFS0 like a mod's exefs.nsp.
static std::string package(const std::vector<std::string>& names)
{
    std::string entries, strings;
    const auto number = [](std::uint64_t value, int bytes) {
        std::string text;
        for (int i = 0; i < bytes; i++)
            text += static_cast<char>(value >> 8 * i);
        return text;
    };
    for (const auto& name : names) {
        entries += number(0, 8) + number(4, 8) + number(strings.size(), 4) + number(0, 4);
        strings += name + '\0';
    }
    return "PFS0" + number(names.size(), 4) + number(strings.size(), 4) + number(0, 4) + entries + strings + "data";
}

static void testSharedFolders(const std::vector<std::uint8_t>& module, const fs::path& scratch)
{
    const std::uint64_t id = 0x0400486024dec000;
    const fs::path folder = scratch / "0400486024dec000", exefs = folder / "exefs";
    LocaleOverride locale;
    locale.language = locale.desired_language = "ja";
    std::string error;
    const auto slotFor = [&](OverrideStore& store) {
        int found = -1;
        CHECK(store.save({ id }, locale, error) && store.isWellPlaced({ id }) && store.load({ id }));
        for (int slot = 0; slot < 10; slot++)
            if (OverrideStore::parse([&] { const auto text = read(exefs / ("subsdk" + std::to_string(slot)));
                    return std::vector<std::uint8_t>(text.begin(), text.end()); }())) {
                CHECK(found == -1);
                found = slot;
            }
        return found;
    };

    fs::remove_all(scratch);
    OverrideStore store(scratch, module);
    CHECK(slotFor(store) == 7);

    // A package's modules are the mod's as much as loose files are.
    write(folder / "exefs.nsp", package({ "main", "subsdk7", "subsdk9" }));
    CHECK(!store.isWellPlaced({ id }) && slotFor(store) == 6);
    write(folder / "exefs.nsp", package({ "main", "subsdk6", "subsdk7", "subsdk8", "subsdk9" }));
    CHECK(!store.save({ id }, locale, error));
    write(folder / "exefs.nsp", package({ "subsdk", "subsdk77", "xsubsdk7" }));
    CHECK(slotFor(store) == 7);
    // Packages that are not whole do no harm. LayeredFS does not use them.
    for (const std::string& broken : { std::string("PFS0"), std::string("PFS0\xff\xff\xff\xff\xff\xff\xff\xff\0\0\0\0", 16),
             package({ "subsdk7" }).substr(0, 40), std::string() }) {
        write(folder / "exefs.nsp", broken);
        CHECK(slotFor(store) == 7);
    }
    fs::remove(folder / "exefs.nsp");

    // The game's own modules, and those that a mod hides, keep their numbers.
    store.setGameModules(id, 0xff);
    CHECK(slotFor(store) == 8);
    write(exefs / "subsdk8.stub", "");
    CHECK(slotFor(store) == 9);
    fs::remove(exefs / "subsdk8.stub");
    store.setGameModules(id, 0);

    // An override of version 2.0, which was in subsdk9, moves out of the way.
    CHECK(store.reset({ id }));
    const auto stamped = store.stamp(locale);
    write(exefs / "subsdk9", { stamped.begin(), stamped.end() });
    CHECK(store.load({ id }) && !store.isWellPlaced({ id }) && slotFor(store) == 7);
    CHECK(!fs::exists(exefs / "subsdk9"));
    // A mod that is copied over it later takes nothing away.
    write(exefs / "subsdk9", "NSO0 a mod's");
    CHECK(store.load({ id }) && store.isWellPlaced({ id }) && store.reset({ id }));
    CHECK(read(exefs / "subsdk9") == "NSO0 a mod's");
    fs::remove_all(scratch);
}

static void testTitles()
{
    std::uint8_t titles[title_name::TitlesSize] = {};
    CHECK(title_name::read(titles, false, { 0 }).empty());
    std::strcpy(reinterpret_cast<char*>(titles + 2 * 0x300), "ゲーム");
    CHECK(title_name::read(titles, false, { 2 }) == "ゲーム" && title_name::read(titles, false, { 0 }) == "ゲーム");
    std::strcpy(reinterpret_cast<char*>(titles + 5 * 0x300), "Juego");
    CHECK(title_name::read(titles, false, { 5, 2 }) == "Juego" && title_name::read(titles, false, { -1, 2 }) == "ゲーム");
    CHECK(title_name::read(titles, false, { 4, 5 }) == "Juego");
    CHECK(title_name::read(titles, false, { 17 }) == "ゲーム" && title_name::read(titles, false, { -1 }) == "ゲーム");

    std::vector<std::uint8_t> all(32 * 0x300);
    std::strcpy(reinterpret_cast<char*>(&all[0]), "Game");
    std::strcpy(reinterpret_cast<char*>(&all[16 * 0x300]), "Gra");
    std::uint8_t packed[title_name::TitlesSize] = {};
    z_stream stream = {};
    deflateInit2(&stream, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    stream.next_in = all.data();
    stream.avail_in = all.size();
    stream.next_out = packed + 2;
    stream.avail_out = sizeof(packed) - 2;
    CHECK(deflate(&stream, Z_FINISH) == Z_STREAM_END);
    packed[0] = stream.total_out & 0xff;
    packed[1] = stream.total_out >> 8;
    deflateEnd(&stream);
    CHECK(title_name::read(packed, true, { 16 }) == "Gra" && title_name::read(packed, true, { 3 }) == "Game");
    std::memset(packed + 2, 0xff, 16);
    CHECK(title_name::read(packed, true, { 0 }).empty());
    packed[0] = packed[1] = 0xff;
    CHECK(title_name::read(packed, true, { 0 }).empty());
}

/// A system whose stored logo is the language that it was read in.
struct FakeSystem : home_logo::System
{
    std::uint64_t now = home_logo::pack("en-US");
    std::string kept = "en-US";
    fs::path marker;
    int sets = 0, fail_set_from = 1000, fail_set_to = 1000;
    bool fail_language = false, fail_forget = false, drops = false, marker_seen = false;

    std::uint32_t language(std::uint64_t& code) override { code = now; return fail_language ? 1 : 0; }
    std::uint32_t setLanguage(std::uint64_t code) override
    {
        const int call = sets++;
        if (call >= fail_set_from && call < fail_set_to)
            return 2;
        // The marker has to be there before the language is another.
        if (code != home_logo::pack("en-US"))
            marker_seen = fs::exists(marker);
        now = code;
        return 0;
    }
    std::uint32_t forget(std::uint64_t) override { if (!fail_forget) kept.clear(); return fail_forget ? 3 : 0; }
    std::vector<unsigned char> logo(std::uint64_t) override
    {
        // As seen on the console: a logo in another language is replaced.
        if (kept != home_logo::unpack(now))
            kept = home_logo::unpack(now);
        return { kept.begin(), kept.end() };
    }
    std::vector<unsigned char> stored(std::uint64_t) override
    {
        if (drops)
            kept.clear();
        return { kept.begin(), kept.end() };
    }
};

static void testGameList()
{
    using home_logo::ListEntry;
    const std::uint64_t id = 0x040077201be50000;
    const ListEntry game { id, 0, 0x80, 0, {}, 5, {} }, update { id | 0x800, 65536, 0x81, 0, {}, 4, {} };
    const std::vector<ListEntry> entries { update, game };
    CHECK(home_logo::entryToRepeat(entries, id) == &entries[1]);
    for (int kind = 0; kind < 5; kind++) {
        auto other = game;
        if (kind == 0) other.storage = 2; // A game card.
        if (kind == 1) other.storage = 0;
        if (kind == 2) other.id |= 0x1000;
        if (kind == 3) other.type = 0x81;
        if (kind == 4) other.install_type = 1;
        CHECK(!home_logo::entryToRepeat({ update, other }, id));
    }
    CHECK(!home_logo::entryToRepeat({}, id));
    auto card = game;
    card.storage = 2;
    CHECK(home_logo::isOnCard({ update, card }, id) && !home_logo::isOnCard(entries, id) && !home_logo::isOnCard({}, id));
    CHECK(home_logo::missingEntries(entries, { game, update }).empty());
    CHECK(home_logo::missingEntries(entries, { game }) == std::vector<ListEntry> { update });
    auto newer = update;
    newer.version++;
    CHECK(home_logo::missingEntries(entries, { game, newer }) == std::vector<ListEntry> { update });
    for (const int event : { 0, 1, 3, 4 }) // Started, installed, game card or installer, touched.
        CHECK(!home_logo::isAwayEvent(event));
    for (const int event : { 2, 5, 11 })
        CHECK(home_logo::isAwayEvent(event));
}

/// A game list with one game, whose calls can fail, or stop the app.
struct FakeList : absence::List
{
    struct Stopped {};
    absence::Entries listed, card;
    bool hidden = false, present = true, can_hide = true, note_seen = true;
    int calls = 0, fail_from = 1000, fail_to = 1000, stop_at = 1000, pauses = 0, adds = 0;
    fs::path note;

    bool fails()
    {
        const int call = calls++;
        if (call == stop_at)
            throw Stopped();
        return call >= fail_from && call < fail_to;
    }
    std::uint32_t hide(std::uint64_t) override
    {
        note_seen = note_seen && fs::exists(note);
        if (fails() || !can_hide)
            return 1;
        hidden = true;
        return 0;
    }
    std::uint32_t show(std::uint64_t) override { return fails() ? 2 : (hidden = false, 0); }
    std::uint32_t remove(std::uint64_t) override
    {
        note_seen = note_seen && fs::exists(note);
        return fails() ? 3 : (listed.clear(), 0);
    }
    std::uint32_t add(std::uint64_t, const absence::Entries& entries) override
    {
        if (fails())
            return 4;
        adds++;
        listed = entries;
        hidden = false;
        return 0;
    }
    bool isListed(std::uint64_t) override { return !hidden && !listed.empty(); }
    bool isComplete(std::uint64_t, const absence::Entries& entries) override
    {
        return home_logo::missingEntries(entries, listed).empty();
    }
    bool isPresent(const absence::Entries&) override { return present; }
    void pause() override { pauses++; }
};

static void testAbsence(const fs::path& scratch)
{
    using absence::Absence;
    using absence::Kind;
    fs::remove_all(scratch);
    const fs::path note = scratch / "config" / "note";
    const std::uint64_t id = 0x040077201be50000;
    const absence::Entries entries { { id | 0x800, 65536, 0x81, 0, {}, 4, {} }, { id, 0, 0x80, 0, {}, 5, {} } };
    const auto make = [&] {
        FakeList list;
        list.listed = entries;
        list.note = note;
        return list;
    };
    // Leaves the list and the note as they are when the app is stopped at a call.
    const auto stopAt = [&](FakeList& list, int call, Kind kind) {
        auto left = list;
        std::string left_note;
        list.stop_at = call;
        {
            Absence away(list, note);
            try {
                away.begin(id, kind, entries);
                away.end();
            } catch (const FakeList::Stopped&) {
            }
            left = list;
            std::ifstream file(note, std::ios::binary);
            CHECK(file.good());
            left_note.assign(std::istreambuf_iterator<char>(file), {});
        }
        list = left;
        list.stop_at = 1000;
        write(note, left_note);
    };
    const auto asBefore = [&](FakeList& list) { return list.isListed(id) && list.listed == entries && !fs::exists(note); };

    for (const auto kind : { Kind::Hidden, Kind::Removed }) {
        {
            auto list = make();
            Absence away(list, note);
            CHECK(away.begin(id, kind, entries) && !list.isListed(id) && fs::exists(note) && list.note_seen);
            CHECK(!away.begin(id, kind, entries)); // Once at a time.
            const auto report = away.end();
            CHECK(report.was_off && report.is_back && !report.off_error && !report.back_error && asBefore(list));
            CHECK(list.adds == (kind == Kind::Removed) && list.calls == 2 && !list.pauses);
            CHECK(away.end().is_back && list.calls == 2); // The second end does nothing.
        }
        {
            auto list = make(); // The end of the object puts the game back too.
            { Absence away(list, note); CHECK(away.begin(id, kind, entries)); }
            CHECK(asBefore(list));
        }
        {
            auto list = make(); // It cannot be taken off.
            list.fail_from = 0, list.fail_to = 1;
            Absence away(list, note);
            CHECK(!away.begin(id, kind, entries) && asBefore(list));
            CHECK(away.end().off_error && !away.end().was_off && away.end().is_back && !list.adds);
        }
        // Putting it back fails a number of times.
        for (int failures = 1; failures < 12; failures++) {
            auto list = make();
            list.fail_from = 1, list.fail_to = 1 + failures;
            Absence away(list, note);
            CHECK(away.begin(id, kind, entries));
            const auto report = away.end();
            CHECK(report.is_back == asBefore(list) && report.is_back == !fs::exists(note));
            if (failures < 4)
                CHECK(report.is_back);
            if (!report.is_back) {
                Absence second(list, note); // Nothing else goes away until it is back.
                CHECK(!second.begin(id, kind, entries) && fs::exists(note));
                list.fail_to = 0;
                CHECK(absence::recover(list, note) && asBefore(list));
            }
        }
        // The app is stopped at any call. The next start has the game back.
        for (int stop = 0; stop < 2; stop++) {
            auto list = make();
            stopAt(list, stop, kind);
            CHECK(absence::recover(list, note) && asBefore(list) && absence::recover(list, note));
        }
    }
    {
        auto list = make(); // The system has no way to hide it, or says it did and did not.
        list.can_hide = false;
        Absence away(list, note);
        CHECK(!away.begin(id, Kind::Hidden, entries) && asBefore(list));
    }
    {
        auto list = make(); // Without contents to put back, or without a note, nothing happens.
        Absence away(list, note);
        CHECK(!away.begin(id, Kind::Removed, {}) && !list.calls);
        write(scratch / "file", "");
        Absence noteless(list, scratch / "file" / "note");
        CHECK(!noteless.begin(id, Kind::Removed, entries) && !list.calls && list.isListed(id));
        list.listed.clear(); // Not in the list to begin with.
        CHECK(!away.begin(id, Kind::Removed, entries) && !list.calls && !fs::exists(note));
    }
    for (int state = 0; state < 3; state++) {
        auto list = make(); // What happened since the app was stopped.
        stopAt(list, 1, Kind::Removed);
        absence::Entries newer { { id, 2, 0x80, 0, {}, 5, {} } };
        if (state == 0)
            list.listed = newer; // It was updated: leave that.
        if (state == 1)
            list.present = false; // It was deleted: do not bring it back.
        if (state == 2)
            write(note, "GAMEAWAY broken");
        CHECK(absence::recover(list, note) && !fs::exists(note) && !list.adds);
        CHECK(list.listed == (state == 0 ? newer : absence::Entries {}));
    }
}

static void testHomeLogo(const fs::path& scratch)
{
    using home_logo::Outcome;
    fs::remove_all(scratch);
    const fs::path marker = scratch / "config" / "marker";
    const auto text = [](const std::vector<unsigned char>& logo) { return std::string(logo.begin(), logo.end()); };
    const auto english = home_logo::pack("en-US");
    CHECK(english == 0x53552d6e65 && home_logo::unpack(english) == "en-US" && !home_logo::pack("too-long"));
    CHECK(home_logo::unpack(home_logo::pack("zh-Hans")) == "zh-Hans");

    const auto run = [&](FakeSystem& system, const std::string& language) {
        system.marker = marker;
        home_logo::Swap swap(system, marker);
        if (swap.begin(1, language))
            CHECK(system.now == home_logo::pack(language.empty() ? "en-US" : language));
        return swap.finish();
    };
    {
        FakeSystem system;
        const auto report = run(system, "ja");
        CHECK(report.outcome == Outcome::Done && system.now == english && system.marker_seen && !fs::exists(marker));
        CHECK(text(report.before) == "en-US" && text(report.during) == "ja" && text(report.after) == "ja");
        // Back to the system's language, without a change of language.
        system.sets = 0;
        CHECK(text(run(system, "").after) == "en-US" && system.sets == 0);
    }
    {
        FakeSystem system; // One that does not keep the logo.
        system.drops = true;
        const auto report = run(system, "ja");
        CHECK(report.outcome == Outcome::Done && text(report.during) == "ja" && report.after.empty());
    }
    for (int step = 0; step < 4; step++) {
        FakeSystem system;
        system.fail_language = step == 0;
        system.fail_forget = step == 1;
        if (step >= 2)
            system.fail_set_from = step - 2, system.fail_set_to = step - 1;
        const auto report = run(system, "ja");
        CHECK(report.outcome == Outcome::Refused && *report.step && report.error);
        CHECK(system.now == english && !fs::exists(marker) && system.kept == "en-US");
    }
    {
        FakeSystem system; // No marker, no change.
        write(scratch / "file", "");
        home_logo::Swap swap(system, scratch / "file" / "marker");
        CHECK(!swap.begin(1, "ja") && swap.finish().outcome == Outcome::Refused);
        CHECK(system.now == english && system.sets == 1);
    }
    {
        FakeSystem system; // The end of the object changes the language back too.
        system.marker = marker;
        {
            home_logo::Swap swap(system, marker);
            CHECK(swap.begin(1, "ja") && system.now == home_logo::pack("ja") && fs::exists(marker));
        }
        CHECK(system.now == english && !fs::exists(marker));
    }
    {
        FakeSystem system; // Changing back works at the second attempt, or later on.
        system.fail_set_from = 2, system.fail_set_to = 3;
        CHECK(run(system, "ja").outcome == Outcome::Done && system.now == english && !fs::exists(marker));
        system = {};
        system.fail_set_from = 2;
        CHECK(run(system, "ja").outcome == Outcome::NotRestored && fs::exists(marker));
        CHECK(!home_logo::recover(system, marker) && fs::exists(marker));
        system.fail_set_from = 1000;
        CHECK(home_logo::recover(system, marker) && system.now == english && !fs::exists(marker));
        CHECK(home_logo::recover(system, marker));
    }
    {
        FakeSystem system; // The user has chosen another language in the meantime.
        system.fail_set_from = 2;
        CHECK(run(system, "ja").outcome == Outcome::NotRestored);
        system.now = home_logo::pack("fr");
        system.fail_set_from = 1000;
        CHECK(home_logo::recover(system, marker) && system.now == home_logo::pack("fr") && !fs::exists(marker));
        write(marker, "broken");
        CHECK(home_logo::recover(system, marker) && system.now == home_logo::pack("fr") && !fs::exists(marker));
    }
    fs::remove_all(scratch);
}

static void testTitleCheck()
{
    title_check::Title title;
    title.id = 0x0100abcd00010000;
    title.name = "Name";
    title.event = 3;
    title.flags = 0x301;
    title.readable = true;
    title.trace = "sd ok, way 0";
    title.view = "00ff";
    title.contents = { { 0x80, 5, 1, 0 }, { 0x81, 5, 1, 65536 } };
    CHECK(title_check::describe(title) == "event 3, flags 00000301, stored, 80@5 r1, 81@5 r1 | sd ok, way 0");
    const auto good = title_check::report(title);
    CHECK(good.find("0100abcd00010000 Name\n  files ok, event 3") == 0);
    CHECK(good.find("versions 0 65536\n  view 00ff\n") != std::string::npos);
    title.readable = false;
    title.view_error = 0x410;
    title.stored_error = 0x234;
    title.trace = std::string(500, 'x'); // Errors of any length.
    CHECK(title_check::describe(title).find("view error 410, not stored 234") != std::string::npos);
    CHECK(title_check::report(title).find("files NOT READABLE") != std::string::npos);
}

int main(int argc, char** argv)
{
    if (argc == 6) { // Stamp a module for test_module.py: MODULE OUTPUT LANGUAGE DESIRED REGION
        const auto text = read(argv[1]);
        LocaleOverride locale;
        locale.language = argv[3];
        locale.desired_language = argv[4];
        locale.region = std::atoi(argv[5]);
        const auto out = OverrideStore("", { text.begin(), text.end() }).stamp(locale);
        write(argv[2], { out.begin(), out.end() });
        return out.empty();
    }
    if (argc != 3)
        return 2;
    const auto text = read(argv[1]);
    testCatalog();
    testStore({ text.begin(), text.end() }, argv[2]);
    testSharedFolders({ text.begin(), text.end() }, argv[2]);
    testTitles();
    testGameList();
    testHomeLogo(argv[2]);
    testAbsence(argv[2]);
    testTitleCheck();
    std::printf(failures ? "%d checks failed\n" : "core: all checks passed\n", failures);
    return failures != 0;
}
