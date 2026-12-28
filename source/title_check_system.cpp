// SPDX-License-Identifier: GPL-3.0-or-later
#include <title_check.hpp>

#include <switch.h>

#include <algorithm>
#include <cstring>
#include <memory>

#include <control_data.hpp>
#include <control_files.hpp>
#include <title_name.hpp>

namespace title_check {

static std::string readName(const NacpStruct& nacp)
{
    return title_name::read(reinterpret_cast<const u8 (&)[title_name::TitlesSize]>(nacp.lang_data),
        nacp.titles_data_format == 1, {});
}

/// The title's own entry in the system's game list.
static void readRecord(Title& title)
{
    NsApplicationRecord records[32];
    for (s32 offset = 0, count = 0;; offset += count)
    {
        if (R_FAILED(nsListApplicationRecord(records, 32, offset, &count)) || count <= 0)
            return;
        for (s32 i = 0; i < count; i++)
            if (records[i].application_id == title.id)
            {
                title.event      = records[i].last_event;
                title.attributes = records[i].attributes;
                return;
            }
    }
}

Title inspect(std::uint64_t id)
{
    Title title;
    title.id = id;
    readRecord(title);

    NsApplicationView view = {};
    title.view_error       = nsGetApplicationView(&view, &title.id, 1);
    title.flags            = view.flags;
    const auto* bytes      = reinterpret_cast<const u8*>(&view);
    for (std::size_t i = 0; i < sizeof(view); i++)
        for (const int digit : { bytes[i] >> 4, bytes[i] & 0xf })
            title.view += "0123456789abcdef"[digit];

    NsApplicationContentMetaStatus contents[8] = {};
    s32 count                                  = 0;
    if (R_SUCCEEDED(nsListApplicationContentMetaStatus(title.id, 0, contents, 8, &count)))
        for (s32 i = 0; i < std::min(count, 8); i++)
            title.contents.push_back({ contents[i].meta_type, contents[i].storageID, contents[i].rights_check, contents[i].version });

    // Only what is stored: any other source can have the system store it anew.
    auto stored        = std::make_unique<NsApplicationControlData>();
    u64 size           = 0;
    title.stored_error = control_data::read(NsApplicationControlSource_CacheOnly, title.id, *stored, size);
    if (!title.stored_error)
        title.name = readName(stored->nacp);

    control_files::Files files;
    title.readable = control_files::read(title.id, -1, files);
    title.trace    = control_files::lastTrace();
    if (title.name.empty() && title.readable)
    {
        std::memcpy(&stored->nacp, files.nacp.data(), sizeof(NacpStruct));
        title.name = readName(stored->nacp);
    }
    return title;
}

} // namespace title_check
