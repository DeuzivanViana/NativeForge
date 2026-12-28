#pragma once

#include <vector>

#include "browser/row.h"

namespace inode::browser {

enum class SortKey { Name, Size, Date, Type };

struct RowOrder {
    SortKey key = SortKey::Name;
    bool descending = false;

    bool operator==(const RowOrder&) const = default;
};

// Folders first, then by the key; names decide between equals.
void sortRows(std::vector<Row>& rows, RowOrder order);

}  // namespace inode::browser
