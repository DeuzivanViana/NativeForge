#include "browser/row_order.h"

#include <algorithm>

#include "files/natural_order.h"
#include "files/path.h"

namespace inode::browser {
namespace {

template <typename Value>
int compare(Value a, Value b) {
    return a < b ? -1 : a > b ? 1 : 0;
}

int compareBy(SortKey key, const Row& a, const Row& b) {
    switch (key) {
        case SortKey::Name: return 0;
        case SortKey::Size: return compare(a.size, b.size);
        case SortKey::Date: return compare(a.modified, b.modified);
        case SortKey::Type: return files::extensionOf(a.name).compare(files::extensionOf(b.name));
    }
    return 0;
}

}  // namespace

void sortRows(std::vector<Row>& rows, RowOrder order) {
    std::stable_sort(rows.begin(), rows.end(), [order](const Row& a, const Row& b) {
        if (a.directory != b.directory) return a.directory;
        int result = compareBy(order.key, a, b);
        if (result == 0) result = files::naturalCompare(a.name, b.name);
        return order.descending ? result > 0 : result < 0;
    });
}

}  // namespace inode::browser
