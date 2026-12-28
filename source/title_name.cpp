// SPDX-License-Identifier: GPL-3.0-or-later
#include "title_name.hpp"

#include <cstring>
#include <vector>
#include <zlib.h>

namespace title_name {

constexpr std::size_t EntrySize = 0x300, NameSize = 0x200, CompressedEntries = 32;

static bool inflateTitles(const std::uint8_t* titles, std::vector<std::uint8_t>& out)
{
    const std::size_t size = titles[0] | titles[1] << 8;
    if (!size || size > TitlesSize - 2)
        return false;
    out.assign(CompressedEntries * EntrySize, 0);
    z_stream stream = {};
    if (inflateInit2(&stream, -15) != Z_OK)
        return false;
    stream.next_in = const_cast<Bytef*>(titles + 2);
    stream.avail_in = size;
    stream.next_out = out.data();
    stream.avail_out = out.size();
    const int result = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    return result == Z_STREAM_END;
}

std::string read(const std::uint8_t (&titles)[TitlesSize], bool compressed, const std::vector<int>& preferred)
{
    std::vector<std::uint8_t> entries(titles, titles + TitlesSize);
    if (compressed && !inflateTitles(titles, entries))
        return "";
    const int count = entries.size() / EntrySize;
    const auto name = [&](int index) {
        const char* text = reinterpret_cast<const char*>(&entries[index * EntrySize]);
        return std::string(text, strnlen(text, NameSize));
    };
    for (const int index : preferred)
        if (index >= 0 && index < count && !name(index).empty())
            return name(index);
    for (int index = 0; index < count; index++)
        if (!name(index).empty())
            return name(index);
    return "";
}

} // namespace title_name
