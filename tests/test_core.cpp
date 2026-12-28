// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests of the app's logic: test_core MODULE.nso SCRATCH_FOLDER
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <zlib.h>

#include "../include/locale_catalog.hpp"
#include "../include/override_store.hpp"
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
    const fs::path first = root / "0100f2c0115b6000" / "exefs" / "subsdk9";
    CHECK(fs::exists(first) && fs::exists(root / "0400f2c0115b6000" / "exefs" / "subsdk9"));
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
    write(modded / "romfs" / "text.bin", "mod");
    CHECK(store.save(ids, locale, error));
    CHECK(read(modded / "exefs" / "subsdk9") == "NSO0 someone else's" && fs::exists(modded / "exefs" / "subsdk8"));
    CHECK(store.load({ 0x0400f2c0115b6000 }));
    // The other mod goes: the override stays in its slot instead of doubling.
    fs::remove(modded / "exefs" / "subsdk9");
    CHECK(store.save(ids, locale, error) && !fs::exists(modded / "exefs" / "subsdk9"));
    write(modded / "exefs" / "subsdk9", "NSO0 someone else's");
    write(root / "not-an-id" / "exefs" / "subsdk9", read(first));
    CHECK(store.resetAll() && !store.load(ids));
    CHECK(read(modded / "exefs" / "subsdk9") == "NSO0 someone else's" && read(modded / "romfs" / "text.bin") == "mod");
    CHECK(!fs::exists(root / "0100f2c0115b6000") && fs::exists(root / "not-an-id" / "exefs" / "subsdk9"));

    // No slot left: a failure that changes nothing.
    for (int slot = 6; slot < 9; slot++)
        write(modded / "exefs" / ("subsdk" + std::to_string(slot)), "NSO0 other");
    error.clear();
    CHECK(!store.save({ 0x0400f2c0115b6000 }, locale, error) && !error.empty());
    CHECK(std::distance(fs::directory_iterator(modded / "exefs"), {}) == 4);

    // A missing or unusable template is reported, not written.
    OverrideStore broken(root, { 'N', 'S', 'O', '0' });
    CHECK(!broken.save({ 0x0100000000010000 }, locale, error) && !fs::exists(root / "0100000000010000"));
    CHECK(!OverrideStore::parse({}));
    fs::remove_all(scratch);
}

static void testTitles()
{
    std::uint8_t titles[title_name::TitlesSize] = {};
    CHECK(title_name::read(titles, false, 0).empty());
    std::strcpy(reinterpret_cast<char*>(titles + 2 * 0x300), "ゲーム");
    CHECK(title_name::read(titles, false, 2) == "ゲーム" && title_name::read(titles, false, 0) == "ゲーム");
    CHECK(title_name::read(titles, false, 17) == "ゲーム" && title_name::read(titles, false, -1) == "ゲーム");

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
    CHECK(title_name::read(packed, true, 16) == "Gra" && title_name::read(packed, true, 3) == "Game");
    std::memset(packed + 2, 0xff, 16);
    CHECK(title_name::read(packed, true, 0).empty());
    packed[0] = packed[1] = 0xff;
    CHECK(title_name::read(packed, true, 0).empty());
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
    testTitles();
    std::printf(failures ? "%d checks failed\n" : "core: all checks passed\n", failures);
    return failures != 0;
}
