#pragma once

#include <string>

#include "browser/row.h"
#include "files/listing.h"

namespace inode::browser {

// The row and the facts of a file on disk, the same in every place that shows such files.
Row rowOf(const files::Item& item, const std::string& path);
Facts factsOf(const std::string& path);

}  // namespace inode::browser
