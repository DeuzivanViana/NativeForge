/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_CLIPBOARD_H
#define NF_CLIPBOARD_H

/* Text on the clipboard. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

NF_API nf_result nf_clipboard_set(const char *text);

/*
 * The text on the clipboard, to be freed with free(). NULL when there is none, or when the program
 * is not the one in front (Android 10 and newer).
 */
NF_API char *nf_clipboard_get(void);

#ifdef __cplusplus
}
#endif

#endif
