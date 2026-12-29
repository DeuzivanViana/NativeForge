#include "platform/icon_art.h"

#include <string_view>

namespace kortavo::platform {
namespace {

using ui::Icon;

// Lines on a 24 x 24 grid. Free of classes and styles on purpose: only what every SVG reader knows.
constexpr std::string_view linesOf(Icon icon) {
    switch (icon) {
        case Icon::Add: return R"(<path d="M12 5V19M5 12H19"/>)";
        case Icon::Back: return R"(<path d="M14.5 5.5L8 12L14.5 18.5"/>)";
        case Icon::Previous: return R"(<path d="M15.5 6L9.5 12L15.5 18M6 6.5V17.5"/>)";
        case Icon::Reverse: return R"(<path fill="#fff" d="M11 6.5L4 12L11 17.5ZM19.5 6.5L12.5 12L19.5 17.5Z"/>)";
        case Icon::Steady: return R"(<path d="M4 8V5.5A1.5 1.5 0 0 1 5.5 4H8M16 4H18.5A1.5 1.5 0 0 1 20 5.5V8M20 16V18.5A1.5 1.5 0 0 1 18.5 20H16M8 20H5.5A1.5 1.5 0 0 1 4 18.5V16M12 8V16M8 12H16"/>)";
        case Icon::Level: return R"(<path d="M4 19.5H20M6.5 16V10M10.2 16V5M13.8 16V8M17.5 16V12"/>)";
        case Icon::Grip: return R"(<path d="M6 9H18M6 15H18"/>)";
        case Icon::Search: return R"(<circle cx="10.8" cy="10.8" r="6"/><path d="M15.4 15.4L20 20"/>)";
        case Icon::Points: return R"(<path d="M6.5 17C6.5 9 11 6.5 17 6.5"/><rect x="3.8" y="16" width="5" height="5" rx="1"/><rect x="16" y="3.8" width="5" height="5" rx="1"/><path d="M6.5 6.5H11M4 6.5H6.5"/>)";
        case Icon::Corner: return R"(<path d="M5 19V6H18"/><rect fill="#fff" x="3" y="4" width="4" height="4"/>)";
        case Icon::Smooth: return R"(<path d="M5 20C5 11 9 6.5 19 6.5M4 10.5L10.5 4"/><circle fill="#fff" cx="7.4" cy="10.6" r="1.8"/>)";
        case Icon::Contour: return R"(<path d="M9 4H15L20 12L15 20H9L4 12Z"/><circle cx="12" cy="12" r="2.8"/>)";
        case Icon::Select: return R"(<rect stroke-dasharray="3 2.6" x="4" y="4" width="16" height="16" rx="2"/><circle fill="#fff" cx="12" cy="12" r="1.6"/>)";
        case Icon::Next: return R"(<path d="M8.5 6L14.5 12L8.5 18M18 6.5V17.5"/>)";
        case Icon::Close: return R"(<path d="M6 6L18 18M18 6L6 18"/>)";
        case Icon::Check: return R"(<path stroke-width="2.4" d="M5.5 12.5L10 17L18.5 7.5"/>)";
        case Icon::More: return R"(<g fill="#fff"><circle cx="12" cy="5.5" r="0.9"/><circle cx="12" cy="12" r="0.9"/><circle cx="12" cy="18.5" r="0.9"/></g>)";
        case Icon::Play: return R"(<path fill="#fff" d="M8 5.5L18.5 12L8 18.5Z"/>)";
        case Icon::Pause: return R"(<path stroke-width="3.4" d="M8.5 6.5V17.5M15.5 6.5V17.5"/>)";
        case Icon::Undo: return R"(<path d="M8.5 5L4.5 9L8.5 13M4.5 9H14A5 5 0 0 1 14 19H9"/>)";
        case Icon::Redo: return R"(<path d="M15.5 5L19.5 9L15.5 13M19.5 9H10A5 5 0 0 0 10 19H15"/>)";
        case Icon::Expand: return R"(<path d="M9 4.5H4.5V9M15 4.5H19.5V9M9 19.5H4.5V15M15 19.5H19.5V15"/>)";
        case Icon::Shrink: return R"(<path d="M4.5 9H9V4.5M19.5 9H15V4.5M4.5 15H9V19.5M19.5 15H15V19.5"/>)";
        case Icon::Export: return R"(<path d="M12 15.5V4M7.5 8.2L12 3.8L16.5 8.2M4.5 14V17.5A2.5 2.5 0 0 0 7 20H17A2.5 2.5 0 0 0 19.5 17.5V14"/>)";
        case Icon::Share: return R"(<circle cx="17.5" cy="5.8" r="2.5"/><circle cx="6" cy="12" r="2.5"/><circle cx="17.5" cy="18.2" r="2.5"/><path d="M8.2 10.8L15.3 7M8.2 13.2L15.3 17"/>)";
        case Icon::Save: return R"(<path d="M12 4V15M7.5 10.8L12 15.2L16.5 10.8M4.5 14V17.5A2.5 2.5 0 0 0 7 20H17A2.5 2.5 0 0 0 19.5 17.5V14"/>)";
        case Icon::Settings: return R"(<path d="M4 7H10M15 7H20M4 17H9M14 17H20"/><circle cx="12.5" cy="7" r="2.4"/><circle cx="11.5" cy="17" r="2.4"/>)";
        case Icon::Split: return R"(<path d="M12 3.5V20.5M8.5 6.5H5.5A1.5 1.5 0 0 0 4 8V16A1.5 1.5 0 0 0 5.5 17.5H8.5M15.5 6.5H18.5A1.5 1.5 0 0 1 20 8V16A1.5 1.5 0 0 1 18.5 17.5H15.5"/>)";
        case Icon::Delete: return R"(<path d="M4.5 7H19.5M9 7V5.5A1.5 1.5 0 0 1 10.5 4H13.5A1.5 1.5 0 0 1 15 5.5V7M6.5 7L7.3 18A2.2 2.2 0 0 0 9.5 20H14.5A2.2 2.2 0 0 0 16.7 18L17.5 7M10.2 11V16M13.8 11V16"/>)";
        case Icon::Duplicate: return R"(<rect x="8.5" y="8.5" width="12" height="12" rx="2.8"/><path d="M15.5 8.5V6A2.5 2.5 0 0 0 13 3.5H6A2.5 2.5 0 0 0 3.5 6V13A2.5 2.5 0 0 0 6 15.5H8.5"/>)";
        case Icon::Replace: return R"(<path d="M4 8.5H19M15.5 5L19 8.5L15.5 12M20 15.5H5M8.5 12L5 15.5L8.5 19"/>)";
        case Icon::Speed: return R"(<path d="M5.2 17.5A8.5 8.5 0 1 1 18.8 17.5M12 13.2L15.8 8.8"/><circle cx="12" cy="13.2" r="1.2"/>)";
        case Icon::Volume: return R"(<path d="M4 9.5V14.5H7.5L12 18.5V5.5L7.5 9.5ZM15.2 9.2A4 4 0 0 1 15.2 14.8M17.8 6.6A7.6 7.6 0 0 1 17.8 17.4"/>)";
        case Icon::Mute: return R"(<path d="M4 9.5V14.5H7.5L12 18.5V5.5L7.5 9.5ZM15.5 9.5L20 14.5M20 9.5L15.5 14.5"/>)";
        case Icon::Fade: return R"(<path d="M4 18.5L20 5.5V18.5Z"/>)";
        case Icon::Animation: return R"(<path d="M3.5 8H7M2.5 12H6M3.5 16H7"/><rect x="10" y="6" width="11" height="12" rx="2.6"/>)";
        case Icon::Filter: return R"(<circle cx="12" cy="8.6" r="5"/><circle cx="8.4" cy="14.8" r="5"/><circle cx="15.6" cy="14.8" r="5"/>)";
        case Icon::Adjust: return R"(<path d="M4 7H10M15 7H20M4 17H8M13 17H20"/><circle cx="12.5" cy="7" r="2.4"/><circle cx="10.5" cy="17" r="2.4"/>)";
        case Icon::Crop: return R"(<path d="M7 2.8V17H21.2M2.8 7H17V21.2"/>)";
        case Icon::Mask: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2.8"/><circle fill="#fff" cx="12" cy="12" r="3.8"/>)";
        case Icon::Key: return R"(<circle cx="12" cy="7.2" r="3.2"/><path d="M5.5 20V18.5A5 5 0 0 1 10.5 13.5H13.5A5 5 0 0 1 18.5 18.5V20"/><path stroke-dasharray="1.6 2.6" d="M3 20V3H21V20"/>)";
        case Icon::Blend: return R"(<circle cx="9" cy="12" r="5.8"/><circle cx="15" cy="12" r="5.8"/>)";
        case Icon::Opacity: return R"(<path d="M12 3.8C15.5 8 18 10.8 18 14A6 6 0 0 1 6 14C6 10.8 8.5 8 12 3.8Z"/>)";
        case Icon::Keyframe: return R"(<path d="M12 4.5L19.5 12L12 19.5L4.5 12ZM12 9.2V14.8M9.2 12H14.8"/>)";
        case Icon::KeyframeOn: return R"(<path fill="#fff" d="M12 4.5L19.5 12L12 19.5L4.5 12Z"/>)";
        case Icon::Transform: return R"(<path d="M13.5 4.5H19.5V10.5M19.5 4.5L13 11M10.5 19.5H4.5V13.5M4.5 19.5L11 13"/>)";
        case Icon::Freeze: return R"(<path d="M12 3V21M4.2 7.5L19.8 16.5M19.8 7.5L4.2 16.5M9.6 4.6L12 7L14.4 4.6M9.6 19.4L12 17L14.4 19.4"/>)";
        case Icon::Detach: return R"(<path d="M4 6.5H20M4 6.5V11.5H20V6.5M6 18V16M9 19V15M12 20V14M15 19V15M18 18V16"/>)";
        case Icon::Lift: return R"(<rect x="4" y="14.5" width="16" height="5" rx="1.8"/><path d="M12 11.5V4M8.5 7.3L12 3.8L15.5 7.3"/>)";
        case Icon::Drop: return R"(<rect x="4" y="14.5" width="16" height="5" rx="1.8"/><path d="M12 3.8V11.3M8.5 8L12 11.5L15.5 8"/>)";
        case Icon::Transition: return R"(<path fill="#fff" d="M4 6.5L11 12L4 17.5ZM20 6.5L13 12L20 17.5Z"/>)";
        case Icon::Style: return R"(<path d="M4 18.5L9.2 5.5L14.4 18.5M5.8 14.2H12.6"/><circle cx="17.7" cy="15.6" r="2.9"/><path d="M20.6 12.7V18.5"/>)";
        case Icon::Font: return R"(<path d="M5 19L12 4.5L19 19M7.6 14H16.4"/>)";
        case Icon::Align: return R"(<path d="M4 6H20M7 10.5H17M4 15H20M7 19.5H17"/>)";
        case Icon::Words: return R"(<path d="M4 8H9M12 8H20M4 16H13M16 16H20"/>)";
        case Icon::Media: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="3"/><path fill="#fff" d="M10 9L15 12L10 15Z"/>)";
        case Icon::Music: return R"(<path d="M9 17.5V6L19 4V15.5"/><circle cx="6.6" cy="17.5" r="2.4"/><circle cx="16.6" cy="15.5" r="2.4"/>)";
        case Icon::Text: return R"(<path d="M5 7.5V5H19V7.5M12 5V19M9 19H15"/>)";
        case Icon::Sticker: return R"(<path d="M20 12.5V8A4 4 0 0 0 16 4H8A4 4 0 0 0 4 8V16A4 4 0 0 0 8 20H12.5ZM20 12.5H16.5A4 4 0 0 0 12.5 16.5V20"/>)";
        case Icon::Overlay: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2.8"/><rect fill="#fff" x="11.5" y="11.5" width="6" height="5" rx="1.2"/>)";
        case Icon::Caption: return R"(<rect x="3.5" y="5" width="17" height="14" rx="3"/><path d="M7 12H10M13 12H17M7 15.5H14M16.4 15.5H17"/>)";
        case Icon::Effect: return R"(<circle cx="12" cy="12" r="3.6"/><path d="M12 3V5.2M12 18.8V21M3 12H5.2M18.8 12H21M5.6 5.6L7.2 7.2M16.8 16.8L18.4 18.4M18.4 5.6L16.8 7.2M7.2 16.8L5.6 18.4"/>)";
        case Icon::Ratio: return R"(<rect x="4" y="9.5" width="16" height="10" rx="2"/><path d="M8 6.5V6A2 2 0 0 1 10 4H14A2 2 0 0 1 16 6V6.5"/>)";
        case Icon::Background: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2.8"/><path d="M4 16L10.5 5M8.5 19L17 5M15 19L20 10.5"/>)";
        case Icon::Voice: return R"(<rect x="9" y="3.5" width="6" height="10.5" rx="3"/><path d="M5.8 11.5A6.2 6.2 0 0 0 18.2 11.5M12 17.8V20.5"/>)";
        case Icon::Beat: return R"(<path d="M3 12H6.5L9 5.5L13 18.5L15.5 12H21"/>)";
        case Icon::Link: return R"(<path d="M10 14L14 10M8.5 11L6.4 13.1A3.2 3.2 0 0 0 10.9 17.6L13 15.5M15.5 13L17.6 10.9A3.2 3.2 0 0 0 13.1 6.4L11 8.5"/>)";
        case Icon::Unlink: return R"(<path d="M8.5 11L6.4 13.1A3.2 3.2 0 0 0 10.9 17.6L13 15.5M15.5 13L17.6 10.9A3.2 3.2 0 0 0 13.1 6.4L11 8.5M5 5L19 19"/>)";
        case Icon::Eye: return R"(<path d="M2.5 12C5 7.5 8.2 5.5 12 5.5C15.8 5.5 19 7.5 21.5 12C19 16.5 15.8 18.5 12 18.5C8.2 18.5 5 16.5 2.5 12Z"/><circle cx="12" cy="12" r="2.8"/>)";
        case Icon::EyeOff: return R"(<path d="M2.5 12C5 7.5 8.2 5.5 12 5.5C15.8 5.5 19 7.5 21.5 12C19 16.5 15.8 18.5 12 18.5C8.2 18.5 5 16.5 2.5 12ZM4.5 19.5L19.5 4.5"/>)";
        case Icon::Edit: return R"(<path d="M15.5 4.8L19.2 8.5L8.7 19H5V15.3ZM12.8 7.5L16.5 11.2"/>)";
        case Icon::Paste: return R"(<path d="M9 5H7.5A2.5 2.5 0 0 0 5 7.5V18A2.5 2.5 0 0 0 7.5 20.5H16.5A2.5 2.5 0 0 0 19 18V7.5A2.5 2.5 0 0 0 16.5 5H15"/><rect x="9" y="3.2" width="6" height="3.8" rx="1.4"/>)";
        case Icon::Film: return R"(<path d="M3.8 10.5H20.2V17.5A2.5 2.5 0 0 1 17.7 20H6.3A2.5 2.5 0 0 1 3.8 17.5ZM3.8 10.5L3.3 7.4L19 3.8L19.9 7L3.8 10.5M8 6.4L10.4 9.1M13 5.2L15.4 7.9"/>)";
        case Icon::Picture: return R"(<rect x="3.5" y="4.5" width="17" height="15" rx="3"/><circle cx="8.8" cy="9.5" r="1.5"/><path d="M4 17L9.5 12.8L13 15.5L16 12.5L20 16"/>)";
        case Icon::Flip: return R"(<path d="M12 3.5V20.5M9 7L3.5 17H9ZM15 7L20.5 17H15Z"/>)";
        case Icon::Snapshot: return R"(<path d="M4 9A2.5 2.5 0 0 1 6.5 6.5H8L9.5 4.5H14.5L16 6.5H17.5A2.5 2.5 0 0 1 20 9V16.5A2.5 2.5 0 0 1 17.5 19H6.5A2.5 2.5 0 0 1 4 16.5Z"/><circle cx="12" cy="12.6" r="3.4"/>)";
        case Icon::Import: return R"(<path d="M12 4V15M7.5 10.8L12 15.2L16.5 10.8M4.5 14V17.5A2.5 2.5 0 0 0 7 20H17A2.5 2.5 0 0 0 19.5 17.5V14"/>)";
        case Icon::Listen: return R"(<path d="M4 10.5V13.5M8 7.5V16.5M12 4.5V19.5M16 8V16M20 10.5V13.5"/>)";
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

}  // namespace kortavo::platform
