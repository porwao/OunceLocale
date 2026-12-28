// SPDX-License-Identifier: GPL-3.0-or-later
#include <title_check.hpp>

#include <cstdio>

namespace title_check {

template <typename... Args>
static std::string print(const char* format, Args... args)
{
    char text[160];
    std::snprintf(text, sizeof(text), format, args...);
    return text;
}

std::string describe(const Title& title)
{
    std::string text = print("event %d", title.event);
    text += title.view_error ? print(", view error %x", title.view_error) : print(", flags %08x", title.flags);
    text += title.stored_error ? print(", not stored %x", title.stored_error) : ", stored";
    for (const auto& content : title.contents)
        text += print(", %x@%d r%d", content.type, content.storage, content.rights);
    return text + " | " + title.trace;
}

std::string report(const Title& title)
{
    auto text = print("%016llx ", static_cast<unsigned long long>(title.id)) + title.name + "\n";
    text += std::string("  files ") + (title.readable ? "ok" : "NOT READABLE") + ", " + describe(title) + "\n";
    text += print("  attributes %x, versions", title.attributes);
    for (const auto& content : title.contents)
        text += print(" %u", content.version);
    return text + "\n  view " + title.view + "\n";
}

} // namespace title_check
