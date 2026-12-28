#include "viewers/viewers.h"

namespace inode::viewers {

std::vector<ui::FileHandler> builtInViewers() { return {imageViewer(), textViewer(), hexViewer()}; }

}  // namespace inode::viewers
