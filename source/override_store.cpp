// SPDX-License-Identifier: GPL-3.0-or-later
#include "override_store.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../common/locale_config.h"

namespace fs = std::filesystem;

namespace {

// Our modules are a few KiB. A larger subsdk is another mod's: do not read it.
constexpr std::uintmax_t MaxModuleSize = 0x10000;
// LayeredFS gives a mod's modules the next free slots whatever their numbers
// are, but a number that the game itself uses would replace the game's module.
// Games count up from 0, so count down from 9 and stop well above them.
constexpr int LastSlot = 9, FirstSlot = 6;

std::vector<std::uint8_t> readFile(const fs::path& path)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > MaxModuleSize)
        return {};
    std::vector<std::uint8_t> data(size);
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file)
        return {};
    const bool ok = std::fread(data.data(), 1, data.size(), file) == data.size();
    std::fclose(file);
    if (!ok)
        data.clear();
    return data;
}

bool writeFile(const fs::path& path, const std::vector<std::uint8_t>& data)
{
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    const bool written = std::fwrite(data.data(), 1, data.size(), file) == data.size();
    return std::fclose(file) == 0 && written;
}

/// Where the settings are in a module, or its size when it has none.
std::size_t findConfig(const std::vector<std::uint8_t>& module)
{
    if (module.size() < 0x100 || std::memcmp(module.data(), "NSO0", 4))
        return module.size();
    const auto found = std::search(module.begin(), module.end(), LOCALE_CONFIG_MAGIC,
        LOCALE_CONFIG_MAGIC + LOCALE_CONFIG_MAGIC_SIZE);
    if (static_cast<std::size_t>(module.end() - found) < sizeof(LocaleConfig))
        return module.size();
    return found - module.begin();
}

std::string readCode(const char (&code)[8])
{
    return std::string(code, strnlen(code, sizeof(code)));
}

fs::path slotPath(const fs::path& folder, int slot)
{
    return folder / "exefs" / ("subsdk" + std::to_string(slot));
}

void removeIfEmpty(const fs::path& folder)
{
    std::error_code ec;
    if (fs::is_directory(folder, ec) && fs::is_empty(folder, ec) && !ec)
        fs::remove(folder, ec);
}

bool isFolderId(const std::string& name)
{
    return name.size() == 16 && name.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
}

} // namespace

OverrideStore::OverrideStore(fs::path root, std::vector<std::uint8_t> module_template)
    : root(std::move(root))
    , module_template(std::move(module_template))
{
}

std::vector<std::uint64_t> OverrideStore::folderIds(std::uint64_t application_id)
{
    const std::uint64_t id = application_id & ~0xfffull;
    if (id >> 56 == 0x01)
        return { id, (id & 0x00ffffffffffffffull) | 0x0400000000000000ull };
    return { id };
}

fs::path OverrideStore::folder(std::uint64_t id) const
{
    char name[17];
    std::snprintf(name, sizeof(name), "%016llx", static_cast<unsigned long long>(id));
    return root / name;
}

std::vector<std::uint8_t> OverrideStore::stamp(const LocaleOverride& locale) const
{
    std::vector<std::uint8_t> module = module_template;
    const std::size_t offset = findConfig(module);
    if (offset == module.size() || locale.language.size() > 7 || locale.desired_language.size() > 7)
        return {};
    LocaleConfig config = {};
    std::memcpy(config.magic, LOCALE_CONFIG_MAGIC, LOCALE_CONFIG_MAGIC_SIZE);
    std::memcpy(config.language, locale.language.data(), locale.language.size());
    std::memcpy(config.desired_language, locale.desired_language.data(), locale.desired_language.size());
    config.region = locale.region < 0 ? LOCALE_REGION_UNSET : locale.region;
    std::memcpy(&module[offset], &config, sizeof(config));
    return module;
}

std::optional<LocaleOverride> OverrideStore::parse(const std::vector<std::uint8_t>& module)
{
    const std::size_t offset = findConfig(module);
    if (offset == module.size())
        return std::nullopt;
    LocaleConfig config;
    std::memcpy(&config, &module[offset], sizeof(config));
    LocaleOverride locale;
    locale.language = readCode(config.language);
    locale.desired_language = readCode(config.desired_language);
    locale.region = config.region;
    return locale;
}

std::optional<LocaleOverride> OverrideStore::load(const std::vector<std::uint64_t>& ids) const
{
    for (const auto id : ids)
        for (int slot = LastSlot; slot >= FirstSlot; slot--)
            if (auto locale = parse(readFile(slotPath(folder(id), slot))))
                return locale;
    return std::nullopt;
}

bool OverrideStore::save(const std::vector<std::uint64_t>& ids, const LocaleOverride& locale, std::string& error)
{
    if (locale.empty()) {
        error = "SD";
        return reset(ids);
    }
    const auto module = stamp(locale);
    if (module.empty()) {
        error = "locale_module.nso";
        return false;
    }
    for (const auto id : ids) {
        const fs::path target = folder(id);
        std::error_code ec;
        fs::path path;
        for (int slot = LastSlot; slot >= FirstSlot; slot--) {
            const fs::path candidate = slotPath(target, slot);
            if (fs::exists(candidate, ec)) {
                if (!parse(readFile(candidate)))
                    continue; // Another mod's.
                path = candidate;
                break;
            }
            if (path.empty())
                path = candidate;
        }
        if (path.empty()) {
            error = (target / "exefs" / "subsdk*").string();
            return false;
        }
        // The new file is complete before the old one goes. It waits outside
        // exefs/, where LayeredFS would show it to Loader.
        const fs::path temporary = target / "locale-switcher.tmp";
        fs::create_directories(path.parent_path(), ec);
        if (!writeFile(temporary, module)) {
            fs::remove(temporary, ec);
            resetFolder(target);
            error = temporary.string();
            return false;
        }
        // Horizon's rename does not replace a file.
        fs::remove(path, ec);
        fs::rename(temporary, path, ec);
        if (ec) {
            error = path.string();
            fs::remove(temporary, ec);
            return false;
        }
    }
    return true;
}

bool OverrideStore::resetFolder(const fs::path& folder)
{
    bool ok = true;
    for (int slot = LastSlot; slot >= FirstSlot; slot--) {
        const fs::path path = slotPath(folder, slot);
        std::error_code ec;
        if (parse(readFile(path)) && !fs::remove(path, ec))
            ok = false;
    }
    removeIfEmpty(folder / "exefs");
    removeIfEmpty(folder);
    return ok;
}

bool OverrideStore::reset(const std::vector<std::uint64_t>& ids)
{
    bool ok = true;
    for (const auto id : ids)
        ok &= resetFolder(folder(id));
    return ok;
}

bool OverrideStore::resetAll()
{
    // The names first: removing folders while listing them can skip some.
    std::vector<fs::path> folders;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (isFolderId(it->path().filename().string()))
            folders.push_back(it->path());
    bool ok = !ec || !fs::exists(root);
    for (const auto& path : folders)
        ok &= resetFolder(path);
    return ok;
}
