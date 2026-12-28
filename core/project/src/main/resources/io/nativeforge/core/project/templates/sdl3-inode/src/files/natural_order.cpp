#include "files/natural_order.h"

#include <cstddef>

namespace inode::files {

int naturalCompare(std::string_view a, std::string_view b) {
    size_t i = 0, j = 0;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            // Compare whole numbers: skip leading zeros, then the longer number is bigger.
            size_t si = i, sj = j;
            while (si < a.size() && a[si] == '0') si++;
            while (sj < b.size() && b[sj] == '0') sj++;
            size_t ei = si, ej = sj;
            while (ei < a.size() && digit(a[ei])) ei++;
            while (ej < b.size() && digit(b[ej])) ej++;
            if (ei - si != ej - sj) return ei - si < ej - sj ? -1 : 1;
            int order = a.substr(si, ei - si).compare(b.substr(sj, ej - sj));
            if (order != 0) return order < 0 ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        char x = lower(a[i]), y = lower(b[j]);
        if (x != y) return static_cast<unsigned char>(x) < static_cast<unsigned char>(y) ? -1 : 1;
        i++;
        j++;
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    int order = a.compare(b);  // same ignoring case and zeros: fall back to bytes, so the order is total
    return order < 0 ? -1 : order > 0 ? 1 : 0;
}

}  // namespace inode::files
