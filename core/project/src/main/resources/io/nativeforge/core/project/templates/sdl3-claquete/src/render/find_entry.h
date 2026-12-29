#pragma once

#include <algorithm>
#include <span>
#include <string_view>

namespace claquete::render {

template <typename Entry>
const Entry* findEntry(std::span<const Entry> entries, std::string_view id) {
    const auto found = std::find_if(entries.begin(), entries.end(), [id](const Entry& entry) { return entry.id == id; });
    return found == entries.end() ? nullptr : &*found;
}

}  // namespace claquete::render
