#include "platform/icon_art.h"

#include <string_view>

namespace inode::platform {
namespace {

using ui::Icon;

// Lines on a 24 x 24 grid. Class-free on purpose: only what every SVG reader knows.
constexpr std::string_view linesOf(Icon icon) {
    switch (icon) {
        case Icon::Menu: return R"(<path d="M4 7H20M4 12H14M4 17H20"/>)";
        case Icon::Search: return R"(<circle cx="11" cy="11" r="6.5"/><path d="M16 16L20.5 20.5"/>)";
        case Icon::TwoPanes: return R"(<rect x="3.5" y="4.5" width="7" height="15" rx="2.2"/><rect x="13.5" y="4.5" width="7" height="15" rx="2.2"/>)";
        case Icon::More: return R"(<g fill="#fff"><circle cx="12" cy="5.5" r="0.9"/><circle cx="12" cy="12" r="0.9"/><circle cx="12" cy="18.5" r="0.9"/></g>)";
        case Icon::Previous: return R"(<path d="M14.5 5.5L8 12L14.5 18.5"/>)";
        case Icon::Next: return R"(<path d="M9.5 5.5L16 12L9.5 18.5"/>)";
        case Icon::Add: return R"(<path d="M12 5V19M5 12H19"/>)";
        case Icon::Swap: return R"(<path d="M4 8.5H19M15.5 5L19 8.5L15.5 12M20 15.5H5M8.5 12L5 15.5L8.5 19"/>)";
        case Icon::Up: return R"(<path d="M12 19V6M6 11.5L12 5.5L18 11.5"/>)";
        case Icon::Close: return R"(<path d="M6 6L18 18M18 6L6 18"/>)";
        case Icon::Check: return R"(<path stroke-width="2.4" d="M5.5 12.5L10 17L18.5 7.5"/>)";
        case Icon::ArrowRight: return R"(<path d="M5 12H19M13 6L19 12L13 18"/>)";
        case Icon::Folder: return R"(<path d="M3.5 8V17A2.5 2.5 0 0 0 6 19.5H18A2.5 2.5 0 0 0 20.5 17V9.5A2.5 2.5 0 0 0 18 7H12L10.2 5.1A2 2 0 0 0 8.8 4.5H6A2.5 2.5 0 0 0 3.5 7Z"/>)";
        case Icon::NewFolder: return R"(<path d="M3.5 8V17A2.5 2.5 0 0 0 6 19.5H18A2.5 2.5 0 0 0 20.5 17V9.5A2.5 2.5 0 0 0 18 7H12L10.2 5.1A2 2 0 0 0 8.8 4.5H6A2.5 2.5 0 0 0 3.5 7Z"/><path d="M12 10.5V16M9.2 13.2H14.8"/>)";
        case Icon::NewFile: return R"(<path d="M13.5 3.5H7.5A2.5 2.5 0 0 0 5 6V18A2.5 2.5 0 0 0 7.5 20.5H16.5A2.5 2.5 0 0 0 19 18V9ZM13.5 3.5V9H19"/><path d="M12 11.5V17M9.2 14.2H14.8"/>)";
        case Icon::File: return R"(<path d="M13.5 3.5H7.5A2.5 2.5 0 0 0 5 6V18A2.5 2.5 0 0 0 7.5 20.5H16.5A2.5 2.5 0 0 0 19 18V9ZM13.5 3.5V9H19"/>)";
        case Icon::Text: return R"(<path d="M4 6H20M4 10.5H20M4 15H15M4 19.5H11"/>)";
        case Icon::Hex: return R"(<path d="M9 4L7 20M17 4L15 20M4.5 9H20.5M3.5 15H19.5"/>)";
        case Icon::Picture: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="3"/><circle cx="8.8" cy="9.5" r="1.5"/><path d="M4 17L9.5 12.8L13 15.5L16 12.5L20 16"/>)";
        case Icon::Archive: return R"(<rect x="3.5" y="4.5" width="17" height="5" rx="1.8"/><path d="M5 9.5V17A2.5 2.5 0 0 0 7.5 19.5H16.5A2.5 2.5 0 0 0 19 17V9.5M10 13H14"/>)";
        case Icon::Package: return R"(<path d="M12 3.5L19.5 7.5V16.5L12 20.5L4.5 16.5V7.5ZM4.5 7.5L12 11.7L19.5 7.5M12 11.7V20.5"/>)";
        case Icon::Copy: return R"(<rect x="8.5" y="8.5" width="12" height="12" rx="2.8"/><path d="M15.5 8.5V6A2.5 2.5 0 0 0 13 3.5H6A2.5 2.5 0 0 0 3.5 6V13A2.5 2.5 0 0 0 6 15.5H8.5"/>)";
        case Icon::Move: return R"(<path d="M3.5 12.5V7A2.5 2.5 0 0 1 6 4.5H8.8L11.3 7H18A2.5 2.5 0 0 1 20.5 9.5V17A2.5 2.5 0 0 1 18 19.5H11M3.5 17H13M10 13.8L13.2 17L10 20.2"/>)";
        case Icon::Rename: return R"(<path d="M15.5 4.8L19.2 8.5L8.7 19H5V15.3ZM12.8 7.5L16.5 11.2"/>)";
        case Icon::Delete: return R"(<path d="M4.5 7H19.5M9 7V5.5A1.5 1.5 0 0 1 10.5 4H13.5A1.5 1.5 0 0 1 15 5.5V7M6.5 7L7.3 18A2.2 2.2 0 0 0 9.5 20H14.5A2.2 2.2 0 0 0 16.7 18L17.5 7M10.2 11V16M13.8 11V16"/>)";
        case Icon::DeleteForever: return R"(<path d="M4.5 7H19.5M9 7V5.5A1.5 1.5 0 0 1 10.5 4H13.5A1.5 1.5 0 0 1 15 5.5V7M6.5 7L7.3 18A2.2 2.2 0 0 0 9.5 20H14.5A2.2 2.2 0 0 0 16.7 18L17.5 7M10 11.3L14 15.7M14 11.3L10 15.7"/>)";
        case Icon::Restore: return R"(<path d="M4.5 5V10H9.5M4.9 10A7.8 7.8 0 1 1 4.6 14.5"/>)";
        case Icon::Share: return R"(<circle cx="17.5" cy="5.8" r="2.5"/><circle cx="6" cy="12" r="2.5"/><circle cx="17.5" cy="18.2" r="2.5"/><path d="M8.2 10.8L15.3 7M8.2 13.2L15.3 17"/>)";
        case Icon::OpenWith: return R"(<path d="M13.5 4.5H19.5V10.5M19.5 4.5L11.5 12.5M10 5.5H7A2.5 2.5 0 0 0 4.5 8V17A2.5 2.5 0 0 0 7 19.5H16A2.5 2.5 0 0 0 18.5 17V14"/>)";
        case Icon::Info: return R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 11.2V16.2M12 7.8V8"/>)";
        case Icon::Checksum: return R"(<path d="M12 3.5L19 6V11.5C19 16 16 19.2 12 20.5C8 19.2 5 16 5 11.5V6ZM8.8 12L11.2 14.4L15.4 9.8"/>)";
        case Icon::Bookmark: return R"(<path d="M8.5 4H15.5A2 2 0 0 1 17.5 6V20L12 16L6.5 20V6A2 2 0 0 1 8.5 4Z"/>)";
        case Icon::Bookmarked: return R"(<path fill="#fff" d="M8.5 4H15.5A2 2 0 0 1 17.5 6V20L12 16L6.5 20V6A2 2 0 0 1 8.5 4Z"/>)";
        case Icon::Compress: return R"(<path d="M4 9.5H20M4 14.5H20M12 2.5V7M9.5 5L12 7.2L14.5 5M12 21.5V17M9.5 19L12 16.8L14.5 19"/>)";
        case Icon::Extract: return R"(<path d="M12 15.5V4M7.5 8.2L12 3.8L16.5 8.2M4.5 14V17.5A2.5 2.5 0 0 0 7 20H17A2.5 2.5 0 0 0 19.5 17.5V14"/>)";
        case Icon::Install: return R"(<path d="M12 4V15M7.5 10.8L12 15.2L16.5 10.8M4.5 14V17.5A2.5 2.5 0 0 0 7 20H17A2.5 2.5 0 0 0 19.5 17.5V14"/>)";
        case Icon::SelectAll: return R"(<rect x="4" y="4" width="16" height="16" rx="3.5"/><path d="M8 12.2L11 15.2L16.2 9.2"/>)";
        case Icon::Invert: return R"(<rect x="4" y="4" width="16" height="16" rx="3.5"/><path fill="#fff" stroke="none" d="M12 4H16.5A3.5 3.5 0 0 1 20 7.5V16.5A3.5 3.5 0 0 1 16.5 20H12Z"/>)";
        case Icon::Sort: return R"(<path d="M7.5 5V19M4.2 15.7L7.5 19L10.8 15.7M13.5 6.5H20.5M13.5 12H18.5M13.5 17.5H16.5"/>)";
        case Icon::Eye: return R"(<path d="M2.5 12C5 7.5 8.2 5.5 12 5.5C15.8 5.5 19 7.5 21.5 12C19 16.5 15.8 18.5 12 18.5C8.2 18.5 5 16.5 2.5 12Z"/><circle cx="12" cy="12" r="2.8"/>)";
        case Icon::Refresh: return R"(<path d="M19.5 4.8V9.8H14.5M19.1 9.8A7.8 7.8 0 1 0 19.6 14"/>)";
        case Icon::GoTo: return R"(<path d="M5 8L9 12L5 16M12 17H19.5"/>)";
        case Icon::Mirror: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="3"/><path d="M12 4.5V19.5M15 12H17.5M6.5 12H9"/>)";
        case Icon::Storage: return R"(<rect x="6" y="2.8" width="12" height="18.4" rx="3"/><path d="M10.5 18H13.5"/>)";
        case Icon::SdCard: return R"(<path d="M10 3.5H16A2.5 2.5 0 0 1 18.5 6V18A2.5 2.5 0 0 1 16 20.5H8A2.5 2.5 0 0 1 5.5 18V8ZM10.5 7V10M13 7V10M15.5 7V10"/>)";
        case Icon::RecycleBin: return R"(<path d="M4.5 7H19.5M9 7V5.5A1.5 1.5 0 0 1 10.5 4H13.5A1.5 1.5 0 0 1 15 5.5V7M6.5 7L7.3 18A2.2 2.2 0 0 0 9.5 20H14.5A2.2 2.2 0 0 0 16.7 18L17.5 7M9.8 13.2L12 11L14.2 13.2M12 11.3V16"/>)";
        case Icon::Undo: return R"(<path d="M8.5 5L4.5 9L8.5 13M4.5 9H14A5 5 0 0 1 14 19H9"/>)";
        case Icon::Redo: return R"(<path d="M15.5 5L19.5 9L15.5 13M19.5 9H10A5 5 0 0 0 10 19H15"/>)";
        case Icon::Paste: return R"(<path d="M9 5H7.5A2.5 2.5 0 0 0 5 7.5V18A2.5 2.5 0 0 0 7.5 20.5H16.5A2.5 2.5 0 0 0 19 18V7.5A2.5 2.5 0 0 0 16.5 5H15M9 12H15M9 16H13"/><rect x="9" y="3.2" width="6" height="3.8" rx="1.4"/>)";
        case Icon::Save: return R"(<path d="M4.5 7A2.5 2.5 0 0 1 7 4.5H15.5L19.5 8.5V17A2.5 2.5 0 0 1 17 19.5H7A2.5 2.5 0 0 1 4.5 17ZM8.5 4.5V8.5H14V4.5M8 19.5V13.5H16V19.5"/>)";
        case Icon::Apps: return R"(<rect x="4" y="4" width="6.5" height="6.5" rx="2"/><rect x="13.5" y="4" width="6.5" height="6.5" rx="2"/><rect x="4" y="13.5" width="6.5" height="6.5" rx="2"/><circle cx="16.8" cy="16.8" r="3.3"/>)";
        case Icon::Launch: return R"(<path d="M8 5.5L18.5 12L8 18.5Z"/>)";
        case Icon::Settings: return R"(<path d="M4 7H10M15 7H20M4 17H9M14 17H20"/><circle cx="12.5" cy="7" r="2.4"/><circle cx="11.5" cy="17" r="2.4"/>)";
        case Icon::Top: return R"(<path d="M5 4.5H19M12 20V9M7 13.5L12 8.5L17 13.5"/>)";
        case Icon::Bottom: return R"(<path d="M5 19.5H19M12 4V15M7 10.5L12 15.5L17 10.5"/>)";
    }
    return {};
}

}  // namespace

std::string svgOf(Icon icon) {
    std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">)"
                      R"(<g fill="none" stroke="#fff" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">)";
    svg += linesOf(icon);
    svg += "</g></svg>";
    return svg;
}

}  // namespace inode::platform
