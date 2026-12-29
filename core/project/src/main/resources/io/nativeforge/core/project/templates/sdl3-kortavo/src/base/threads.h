#pragma once

#ifdef __linux__  // Android too
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace kortavo {

// For threads whose work can wait, such as making thumbnails: the screen, the sound and the preview go before them.
inline void stepBack() {
#ifdef __linux__
    setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);  // on Linux a thread has a priority of its own
#endif
}

}  // namespace kortavo
