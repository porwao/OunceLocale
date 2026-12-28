// SPDX-License-Identifier: GPL-3.0-or-later
#include "program_info.hpp"

#include <borealis/logger.hpp>
#include <cstring>
#include <string>
#include <switch.h>

namespace program_info {

enum class Kind { Unknown, Bit32, Bit64 };

static Kind readKind(std::uint64_t program_id, NcmStorageId storage, const char* path, std::uint16_t& modules)
{
    // kaiHEN gives homebrew a clone of the system Loader's fsp-ldr session.
    FsCodeInfo code_info;
    FsFileSystem code;
    Result rc = fsldrOpenCodeFileSystem(&code_info, program_id, storage, path, FsContentAttributes_All, &code);
    if (R_FAILED(rc)) {
        brls::Logger::error("{:016x}: cannot open the code ({:#x})", program_id, rc);
        return Kind::Unknown;
    }
    Kind kind = Kind::Unknown;
    FsFile npdm;
    rc = fsFsOpenFile(&code, "/main.npdm", FsOpenMode_Read, &npdm);
    if (R_SUCCEEDED(rc)) {
        std::uint8_t meta[0x10] = {};
        u64 size = 0;
        rc = fsFileRead(&npdm, 0, meta, sizeof(meta), FsReadOption_None, &size);
        // The flags at 0xc: bit 0 marks a 64-bit process.
        if (R_SUCCEEDED(rc) && size == sizeof(meta) && !std::memcmp(meta, "META", 4))
            kind = meta[0xc] & 1 ? Kind::Bit64 : Kind::Bit32;
        fsFileClose(&npdm);
    }
    modules = 0;
    for (int slot = 0; slot < 10; slot++) {
        // Loader loads them up to the first one that is missing, but a name
        // after a gap is taken all the same.
        const std::string name = "/subsdk" + std::to_string(slot);
        FsFile module;
        if (R_SUCCEEDED(fsFsOpenFile(&code, name.c_str(), FsOpenMode_Read, &module))) {
            modules |= 1 << slot;
            fsFileClose(&module);
        }
    }
    fsFsClose(&code);
    return kind;
}

static Kind inspectProgram(std::uint64_t program_id, std::uint16_t& modules)
{
    for (const auto storage : { NcmStorageId_GameCard, NcmStorageId_SdCard, NcmStorageId_BuiltInUser }) {
        LrLocationResolver resolver;
        if (R_FAILED(lrOpenLocationResolver(storage, &resolver)))
            continue;
        char path[FS_MAX_PATH] = {};
        const Result rc = lrLrResolveProgramPath(&resolver, program_id, path);
        serviceClose(&resolver.s);
        if (R_SUCCEEDED(rc)) {
            const Kind kind = readKind(program_id, storage, path, modules);
            if (kind != Kind::Unknown)
                return kind;
        }
    }
    return Kind::Unknown;
}

Targets inspect(const std::vector<std::uint64_t>& program_ids)
{
    Targets targets;
    if (R_SUCCEEDED(lrInitialize())) {
        if (R_SUCCEEDED(fsldrInitialize())) {
            for (const auto id : program_ids) {
                std::uint16_t modules = 0;
                const Kind kind = inspectProgram(id, modules);
                if (kind == Kind::Bit64) {
                    targets.ids.push_back(id);
                    targets.modules[id] = modules;
                }
                targets.has_32bit |= kind == Kind::Bit32;
            }
            fsldrExit();
        }
        lrExit();
    }
    targets.unknown = targets.ids.empty() && !targets.has_32bit;
    return targets;
}

} // namespace program_info
