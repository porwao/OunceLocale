// SPDX-License-Identifier: GPL-3.0-or-later
#include "control_files.hpp"

#include <borealis/logger.hpp>
#include <cstdio>
#include <cstring>
#include <functional>
#include <locale_catalog.hpp>
#include <string>
#include <switch.h>

namespace control_files {

constexpr const char* Device = "gamecontrol";
constexpr std::size_t MaxFileSize = 0x100000;

static std::vector<std::uint8_t> readFile(const std::string& name)
{
    std::vector<std::uint8_t> data;
    std::FILE* file = std::fopen((std::string(Device) + ":/" + name).c_str(), "rb");
    if (!file)
        return data;
    if (!std::fseek(file, 0, SEEK_END))
    {
        const long size = std::ftell(file);
        if (size > 0 && static_cast<std::size_t>(size) <= MaxFileSize && !std::fseek(file, 0, SEEK_SET))
        {
            data.resize(size);
            if (std::fread(data.data(), 1, data.size(), file) != data.size())
                data.clear();
        }
    }
    std::fclose(file);
    return data;
}

/// Finds the newest control content of a game or update in one storage.
static Result findContent(NcmStorageId storage_id, u64 id, char (&path)[FS_MAX_PATH], u8& attributes)
{
    NcmContentMetaDatabase database;
    Result rc = ncmOpenContentMetaDatabase(&database, storage_id);
    if (R_FAILED(rc))
        return rc;
    NcmContentMetaKey key = {};
    NcmContentId content  = {};
    rc = ncmContentMetaDatabaseGetLatestContentMetaKey(&database, &key, id);
    if (R_SUCCEEDED(rc))
        rc = ncmContentMetaDatabaseGetContentIdByType(&database, &content, &key, NcmContentType_Control);
    if (R_SUCCEEDED(rc))
    {
        NcmContentInfo infos[32] = {};
        s32 count = 0;
        rc = ncmContentMetaDatabaseListContentInfo(&database, &count, infos, 32, &key, 0);
        attributes = FsContentAttributes_None;
        for (s32 i = 0; R_SUCCEEDED(rc) && i < count; i++)
            if (!std::memcmp(&infos[i].content_id, &content, sizeof(content)))
                attributes = infos[i].attr & FsContentAttributes_All;
    }
    ncmContentMetaDatabaseClose(&database);
    if (R_FAILED(rc))
        return rc;

    NcmContentStorage storage;
    rc = ncmOpenContentStorage(&storage, storage_id);
    if (R_SUCCEEDED(rc))
    {
        rc = ncmContentStorageGetPath(&storage, path, sizeof(path), &content);
        ncmContentStorageClose(&storage);
    }
    return rc;
}

/// OpenDataStorageByPath, for which libounce has no function.
static Result openStorage(FsStorage* out, const char (&path)[FS_MAX_PATH], u8 attributes)
{
    const struct {
        u8 attributes;
        u8 padding[3];
        u32 type;
    } in = { attributes, {}, FsFileSystemType_ContentControl };
    Service* session = fsGetServiceSession();
    serviceAssumeDomain(session);
    return serviceDispatchIn(session, 206, in,
        .buffer_attrs = { SfBufferAttr_HipcPointer | SfBufferAttr_In },
        .buffers = { { path, sizeof(path) } },
        .out_num_objects = 1,
        .out_objects = &out->s,
    );
}

/// Reads the files of the mounted content.
static bool readMounted(int title, Files& files)
{
    files.nacp = readFile("control.nacp");
    if (files.nacp.size() < sizeof(NacpStruct))
        return false;
    files.icon.clear();
    for (const auto& language : locale_catalog::languages())
        if (files.icon.empty() && language.canonical && (title < 0 || language.title == title))
            files.icon = readFile(std::string("icon_") + language.icon + ".dat");
    return true;
}

static bool readContent(NcmStorageId storage_id, u64 id, const std::function<bool()>& readMounted)
{
    char path[FS_MAX_PATH] = {};
    u8 attributes = 0;
    if (R_FAILED(findContent(storage_id, id, path, attributes)))
        return false;

    FsStorage storage;
    Result rc = openStorage(&storage, path, attributes);
    if (R_SUCCEEDED(rc))
    {
        rc = romfsMountFromStorage(storage, 0, Device); // Closes the storage, also on failure.
        if (R_SUCCEEDED(rc))
        {
            const bool ok = readMounted();
            romfsUnmount(Device);
            return ok;
        }
    }
    brls::Logger::error("{:016x}: cannot open the control files ({:#x})", id, rc);
    return false;
}

static bool readFirst(std::uint64_t application_id, const std::function<bool()>& readMounted)
{
    if (R_FAILED(ncmInitialize()))
        return false;
    bool ok = false;
    for (const u64 id : { application_id | 0x800, application_id }) // The update's ID, then the game's.
        for (const auto storage : { NcmStorageId_SdCard, NcmStorageId_BuiltInUser, NcmStorageId_GameCard })
            ok = ok || readContent(storage, id, readMounted);
    ncmExit();
    return ok;
}

bool read(std::uint64_t application_id, int title, Files& files)
{
    return readFirst(application_id, [&] { return readMounted(title, files); });
}

bool readLogos(std::uint64_t application_id, Logos& logos)
{
    return readFirst(application_id, [&] {
        logos.clear();
        for (const auto& language : locale_catalog::languages())
        {
            if (!language.canonical)
                continue;
            auto logo = readFile(std::string("icon_") + language.icon + ".dat");
            if (!logo.empty())
                logos[language.title] = std::move(logo);
        }
        return !logos.empty();
    });
}

} // namespace control_files
