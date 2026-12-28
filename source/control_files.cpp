// SPDX-License-Identifier: GPL-3.0-or-later
#include "control_files.hpp"

#include <algorithm>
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

using Data = std::vector<std::uint8_t>;
/// Reads one of the control files by its name; empty when there is none.
using Reader = std::function<Data(const std::string& name)>;
/// Takes what it needs from the files. False when they are of no use.
using Taker = std::function<bool(const Reader& read)>;

static std::string trace;

const std::string& lastTrace()
{
    return trace;
}

/// Where the control content of a game or update is.
struct Content
{
    char path[FS_MAX_PATH] = {};
    u8 attributes          = 0;
    u64 program_id         = 0;
};

/// Finds the newest control content in one storage. `step` tells how far it got.
static Result findContent(NcmStorageId storage_id, u64 id, Content& out, int& step)
{
    step = 0;
    NcmContentMetaDatabase database;
    Result rc = ncmOpenContentMetaDatabase(&database, storage_id);
    if (R_FAILED(rc))
        return rc;
    step                  = 1;
    NcmContentMetaKey key = {};
    NcmContentId content  = {};
    rc = ncmContentMetaDatabaseGetLatestContentMetaKey(&database, &key, id);
    if (R_SUCCEEDED(rc))
    {
        step = 2;
        rc   = ncmContentMetaDatabaseGetContentIdByType(&database, &content, &key, NcmContentType_Control);
    }
    if (R_SUCCEEDED(rc))
    {
        NcmContentInfo infos[32] = {};
        s32 count = 0;
        if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&database, &count, infos, 32, &key, 0)))
            for (s32 i = 0; i < std::min<s32>(count, 32); i++)
                if (!std::memcmp(&infos[i].content_id, &content, sizeof(content)))
                    out.attributes = infos[i].attr & FsContentAttributes_All;
    }
    ncmContentMetaDatabaseClose(&database);
    if (R_FAILED(rc))
        return rc;

    step = 3;
    NcmContentStorage storage;
    rc = ncmOpenContentStorage(&storage, storage_id);
    if (R_SUCCEEDED(rc))
    {
        rc = ncmContentStorageGetPath(&storage, out.path, sizeof(out.path), &content);
        // An update's content has the program ID of the game.
        if (R_FAILED(ncmContentStorageGetProgramId(&storage, &out.program_id, &content, static_cast<FsContentAttributes>(out.attributes))))
            out.program_id = id & ~0xfffULL;
        ncmContentStorageClose(&storage);
    }
    return rc;
}

static Data readFromFileSystem(FsFileSystem& fs, const std::string& name)
{
    // The system takes a path in a buffer of this size only.
    char path[FS_MAX_PATH] = {};
    std::snprintf(path, sizeof(path), "/%s", name.c_str());
    Data data;
    FsFile file;
    if (R_FAILED(fsFsOpenFile(&fs, path, FsOpenMode_Read, &file)))
        return data;
    s64 size = 0;
    if (R_SUCCEEDED(fsFileGetSize(&file, &size)) && size > 0 && static_cast<std::size_t>(size) <= MaxFileSize)
    {
        data.resize(size);
        u64 read = 0;
        if (R_FAILED(fsFileRead(&file, 0, data.data(), data.size(), FsReadOption_None, &read)) || read != data.size())
            data.clear();
    }
    fsFileClose(&file);
    return data;
}

static Data readFromRomfs(const std::string& name)
{
    Data data;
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

/// Opened, but without the files.
static Result noFiles()
{
    return MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

static Result viaFileSystem(const Content& content, u64 program_id, u8 attributes, const Taker& take)
{
    FsFileSystem fs;
    const Result rc = fsOpenFileSystemWithId(&fs, program_id, FsFileSystemType_ContentControl, content.path,
        static_cast<FsContentAttributes>(attributes));
    if (R_FAILED(rc))
        return rc;
    const bool taken = take([&fs](const std::string& name) { return readFromFileSystem(fs, name); });
    fsFsClose(&fs);
    return taken ? 0 : noFiles();
}

static Result viaStorage(const Content& content, u8 attributes, const Taker& take)
{
    FsStorage storage;
    Result rc = openStorage(&storage, content.path, attributes);
    if (R_SUCCEEDED(rc))
        rc = romfsMountFromStorage(storage, 0, Device); // Closes the storage, also on failure.
    if (R_FAILED(rc))
        return rc;
    const bool taken = take(readFromRomfs);
    romfsUnmount(Device);
    return taken ? 0 : noFiles();
}

/// Tries each way to open the files of a content.
static bool readContent(const Content& content, const Taker& take, std::string& results)
{
    constexpr int RouteCount = 5;
    for (int route = 0; route < RouteCount; route++)
    {
        Result rc = 0;
        switch (route)
        {
            case 0: rc = viaFileSystem(content, content.program_id, FsContentAttributes_All, take); break;
            case 1: rc = viaFileSystem(content, content.program_id, content.attributes, take); break;
            case 2: rc = viaFileSystem(content, 0, FsContentAttributes_All, take); break;
            case 3: rc = viaStorage(content, content.attributes, take); break;
            case 4: rc = viaStorage(content, FsContentAttributes_All, take); break;
        }
        if (R_SUCCEEDED(rc))
        {
            results = "ok, way " + std::to_string(route);
            return true;
        }
        results += fmt::format("{}{:x}", route ? " " : "", rc);
    }
    return false;
}

static bool readFirst(std::uint64_t application_id, const Taker& take)
{
    trace = "no ncm";
    if (R_FAILED(ncmInitialize()))
        return false;
    int furthest = -1;
    bool ok      = false;
    for (const u64 id : { application_id | 0x800, application_id }) // The update's ID, then the game's.
    {
        for (const auto storage : { NcmStorageId_SdCard, NcmStorageId_BuiltInUser, NcmStorageId_GameCard })
        {
            if (ok)
                break;
            Content content;
            int step        = 0;
            const Result rc = findContent(storage, id, content, step);
            std::string results;
            if (R_SUCCEEDED(rc))
            {
                step = 4;
                ok   = readContent(content, take, results);
            }
            else
                results = fmt::format("step {} {:x}", step, rc);
            const auto line = fmt::format("{}{} {}",
                storage == NcmStorageId_SdCard ? "sd" : storage == NcmStorageId_GameCard ? "card" : "nand",
                id & 0x800 ? "+" : "", results);
            brls::Logger::info("{:016x}: control files {}", application_id, line);
            // Keep the attempt that worked, or the one that got the furthest.
            if (ok || step > furthest)
            {
                furthest = step;
                trace    = line;
            }
        }
    }
    ncmExit();
    return ok;
}

bool arePresent(std::uint64_t application_id)
{
    if (R_FAILED(ncmInitialize()))
        return false;
    bool present = false;
    for (const u64 id : { application_id, application_id | 0x800 })
        for (const auto storage : { NcmStorageId_SdCard, NcmStorageId_BuiltInUser, NcmStorageId_GameCard })
        {
            Content content;
            int step = 0;
            present  = present || R_SUCCEEDED(findContent(storage, id, content, step));
        }
    ncmExit();
    return present;
}

static Data readLogo(const Reader& read, const locale_catalog::Language& language)
{
    return read(std::string("icon_") + language.icon + ".dat");
}

bool read(std::uint64_t application_id, int title, Files& files)
{
    return readFirst(application_id, [&](const Reader& read) {
        files.nacp = read("control.nacp");
        if (files.nacp.size() < sizeof(NacpStruct))
            return false;
        files.icon.clear();
        for (const auto& language : locale_catalog::languages())
            if (files.icon.empty() && language.canonical && (title < 0 || language.title == title))
                files.icon = readLogo(read, language);
        return true;
    });
}

bool readLogos(std::uint64_t application_id, Logos& logos)
{
    return readFirst(application_id, [&](const Reader& read) {
        logos.clear();
        for (const auto& language : locale_catalog::languages())
        {
            if (!language.canonical)
                continue;
            auto logo = readLogo(read, language);
            if (!logo.empty())
                logos[language.title] = std::move(logo);
        }
        return !logos.empty();
    });
}

} // namespace control_files
