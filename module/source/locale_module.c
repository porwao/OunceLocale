// SPDX-License-Identifier: GPL-3.0-or-later
//
// The module that gives one game its own language and region.
//
// Atmosphere overrides a game's locale by answering the `set` service in the
// system's place. kaiHEN has nothing like that, but its LayeredFS can add a
// module to a game. This one runs inside the game, before the game's main, and
// points the game's imports of the SDK's locale functions at its own answers.
//
// It rewrites the import tables rather than exporting functions with the SDK's
// names: rtld puts the module it loads last at the front of its search list, so
// the SDK's own definitions would be found first.
//
// It uses no library and touches nothing but those import slots.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../common/locale_config.h"

// The app stamps the user's choice here; see common/locale_config.h. It is
// volatile because the values that the compiler sees are not the ones it runs with.
__attribute__((section(".data.locale_config"), used, aligned(8)))
static volatile LocaleConfig g_config = {
    .magic = {'O','U','N','C','E','-','L','O','C','A','L','E','-','C','F','1'},
    .region = LOCALE_REGION_UNSET,
};

// rtld keeps its record of this module here; MOD0 points at it.
__attribute__((visibility("hidden"), aligned(16))) uint8_t g_module_object[0x400];

// ---- The SDK functions' replacements ---------------------------------------

typedef struct { uint64_t value; } LanguageCode;

static LanguageCode readCode(const volatile char* code) {
    LanguageCode out = {*(const volatile uint64_t*)code};
    return out;
}

// nn::oe::GetDesiredLanguage()
static LanguageCode getDesiredLanguage(void) { return readCode(g_config.desired_language); }

// nn::settings::GetLanguageCode(nn::settings::LanguageCode*)
static void getLanguageCode(LanguageCode* out) { *out = readCode(g_config.language); }

// nn::oe::GetRegionCode()
static int32_t getRegionCode(void) { return g_config.region; }

// nn::settings::system::GetRegionCode(nn::settings::system::RegionCode*)
static void getSystemRegionCode(int32_t* out) { *out = g_config.region; }

typedef struct {
    const char* name;
    uintptr_t replacement;  // 0: this setting is not overridden.
} Hook;

enum { HookCount = 4 };

// ---- The game's modules ----------------------------------------------------

typedef struct {
    uint64_t address, size;
    uint32_t type, attribute, permission, ipc_count, device_count, padding;
} MemoryInfo;

enum { PermissionRead = 1, PermissionWrite = 2, PermissionReadExecute = 5, MemoryTypeCodeStatic = 3 };

static uint32_t queryMemory(MemoryInfo* info, uint64_t address) {
    register uint64_t x0 __asm__("x0") = (uint64_t)info;
    register uint64_t x1 __asm__("x1") = 0;
    register uint64_t x2 __asm__("x2") = address;
    __asm__ volatile("svc 0x6" : "+r"(x0), "+r"(x1), "+r"(x2) : :
        "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13",
        "x14", "x15", "x16", "x17", "cc", "memory");
    return (uint32_t)x0;
}

/// Whether [address, address + size) lies in one region with the permission.
static bool hasPermission(uint64_t address, uint64_t size, uint32_t permission) {
    MemoryInfo info;
    return queryMemory(&info, address) == 0 && (info.permission & permission) == permission &&
           address - info.address <= info.size && size <= info.size - (address - info.address);
}

typedef struct { int64_t tag; uint64_t value; } Dynamic;
typedef struct { uint32_t name; uint8_t info, other; uint16_t section; uint64_t value, size; } Symbol;
typedef struct { uint64_t offset, info; int64_t addend; } Relocation;

enum {
    TagPltRelocationSize = 2, TagHash = 4, TagStrings = 5, TagSymbols = 6,
    TagRelocations = 7, TagRelocationSize = 8, TagPltRelocations = 23,
    TagGnuHash = 0x6ffffef5, TagSignedPlt = 0x70000003,
    RelocationAbs64 = 257, RelocationGlobDat = 1025, RelocationJumpSlot = 1026,
};

typedef struct {
    uint64_t base;
    const Symbol* symbols;
    const char* strings;
    uint32_t symbol_count;
    const Relocation *relocations, *plt_relocations;
    uint64_t relocation_count, plt_relocation_count;
} Module;

/// The number of dynamic symbols. A GNU hash table leaves the imports out, but
/// they come before the first symbol that it holds.
static uint32_t countSymbols(const uint32_t* hash, const uint32_t* gnu_hash) {
    if (hash)
        return hash[1];
    if (!gnu_hash)
        return 0;
    const uint32_t buckets = gnu_hash[0], first = gnu_hash[1], bloom_words = gnu_hash[2];
    const uint32_t* bucket = gnu_hash + 4 + bloom_words * 2;
    const uint32_t* chain = bucket + buckets;
    uint32_t last = 0;
    for (uint32_t i = 0; i < buckets; i++)
        if (bucket[i] > last)
            last = bucket[i];
    if (last < first)
        return first;
    while (!(chain[last - first] & 1))
        last++;
    return last + 1;
}

static bool openModule(Module* out, uint64_t base) {
    const uint64_t header = base + *(const uint32_t*)(base + 4);
    if ((header & 3) || !hasPermission(header, 8, PermissionRead))
        return false;
    const uint32_t* mod0 = (const uint32_t*)header;
    if (mod0[0] != 0x30444f4d)  // "MOD0"
        return false;

    const uint32_t *hash = NULL, *gnu_hash = NULL;
    bool signed_plt = false;
    out->base = base;
    out->symbols = NULL;
    out->strings = NULL;
    out->relocations = out->plt_relocations = NULL;
    out->relocation_count = out->plt_relocation_count = 0;
    for (const Dynamic* d = (const Dynamic*)(header + (int64_t)(int32_t)mod0[1]); d->tag; d++) {
        const uint64_t address = base + d->value;
        switch (d->tag) {
        case TagHash: hash = (const uint32_t*)address; break;
        case TagGnuHash: gnu_hash = (const uint32_t*)address; break;
        case TagStrings: out->strings = (const char*)address; break;
        case TagSymbols: out->symbols = (const Symbol*)address; break;
        case TagRelocations: out->relocations = (const Relocation*)address; break;
        case TagRelocationSize: out->relocation_count = d->value / sizeof(Relocation); break;
        case TagPltRelocations: out->plt_relocations = (const Relocation*)address; break;
        case TagPltRelocationSize: out->plt_relocation_count = d->value / sizeof(Relocation); break;
        case TagSignedPlt: signed_plt = true; break;
        default: break;
        }
    }
    if (!out->relocations)
        out->relocation_count = 0;
    // A plain pointer in a signed slot would crash the game on its first call.
    if (!out->plt_relocations || signed_plt)
        out->plt_relocation_count = 0;
    if (!out->symbols || !out->strings)
        return false;
    out->symbol_count = countSymbols(hash, gnu_hash);
    return out->symbol_count != 0;
}

static bool sameName(const char* a, const char* b) {
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static void patchSlots(const Module* module, const Relocation* relocation, uint64_t count,
                       const uint32_t* symbol, const Hook* hooks) {
    for (; count; count--, relocation++) {
        const uint32_t type = (uint32_t)relocation->info;
        const uint32_t index = (uint32_t)(relocation->info >> 32);
        if (!index || (type != RelocationJumpSlot && type != RelocationGlobDat && type != RelocationAbs64))
            continue;
        for (int i = 0; i < HookCount; i++) {
            if (symbol[i] != index)
                continue;
            uint64_t* slot = (uint64_t*)(module->base + relocation->offset);
            if (hasPermission((uint64_t)slot, sizeof(*slot), PermissionRead | PermissionWrite))
                *slot = hooks[i].replacement + relocation->addend;
        }
    }
}

static void hookModule(const Module* module, const Hook* hooks) {
    // 0 is the null symbol, which no relocation above accepts.
    uint32_t symbol[HookCount] = {0, 0, 0, 0};
    bool found = false;
    for (uint32_t index = 1; index < module->symbol_count; index++) {
        const char* name = module->strings + module->symbols[index].name;
        if (name[0] != '_' || name[1] != 'Z')
            continue;
        for (int i = 0; i < HookCount; i++) {
            if (hooks[i].replacement && sameName(name, hooks[i].name)) {
                symbol[i] = index;
                found = true;
            }
        }
    }
    if (!found)
        return;
    patchSlots(module, module->relocations, module->relocation_count, symbol, hooks);
    patchSlots(module, module->plt_relocations, module->plt_relocation_count, symbol, hooks);
}

extern const char __module_start[] __attribute__((visibility("hidden")));

/// rtld runs this (DT_INIT) once it has linked the game's modules, before the
/// game's main, while the process still has one thread.
__attribute__((visibility("hidden"), used)) void localeModuleInit(void) {
    const bool language = g_config.language[0] != 0;
    const bool desired = g_config.desired_language[0] != 0;
    const bool region = g_config.region != LOCALE_REGION_UNSET;
    if (!language && !desired && !region)
        return;
    const Hook hooks[HookCount] = {
        {"_ZN2nn2oe18GetDesiredLanguageEv", desired ? (uintptr_t)getDesiredLanguage : 0},
        {"_ZN2nn8settings15GetLanguageCodeEPNS0_12LanguageCodeE", language ? (uintptr_t)getLanguageCode : 0},
        {"_ZN2nn2oe13GetRegionCodeEv", region ? (uintptr_t)getRegionCode : 0},
        {"_ZN2nn8settings6system13GetRegionCodeEPNS1_10RegionCodeE", region ? (uintptr_t)getSystemRegionCode : 0},
    };

    MemoryInfo info;
    uint64_t address = 0;
    while (queryMemory(&info, address) == 0) {
        if (info.permission == PermissionReadExecute && (info.type & 0xff) == MemoryTypeCodeStatic &&
            info.address != (uint64_t)__module_start) {
            Module module;
            if (openModule(&module, info.address))
                hookModule(&module, hooks);
        }
        const uint64_t next = info.address + info.size;
        if (next <= address)
            break;
        address = next;
    }
}
