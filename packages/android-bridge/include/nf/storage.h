/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_STORAGE_H
#define NF_STORAGE_H

/*
 * The whole shared storage with fopen(), opendir() and the rest, for programs such as file managers. To let the
 * user pick a single file, nf/files.h needs no permission.
 *
 * Declare "Files and media" and "All files access" in the export settings: which of the two Android wants depends on
 * its version and on the target SDK of the app. These functions choose the right one.
 */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* NF_OK when the program may use the shared storage, NF_NO_PERMISSION when it can ask, NF_UNAVAILABLE when undeclared. */
NF_API nf_result nf_storage_access(void);

/*
 * Shows Android's question, or the settings page with the switch. The answer is an NF_EVENT_PERMISSION with
 * NF_OK or NF_NO_PERMISSION.
 */
NF_API nf_result nf_storage_request_access(int id);

typedef struct nf_volume {
    char name[128];   /* as the phone's settings call it, in the user's language */
    char path[512];   /* "/storage/emulated/0" */
    bool primary;     /* the main storage; listed first */
    bool removable;   /* an SD card or a USB drive */
    bool read_only;
} nf_volume;

/*
 * Writes up to `capacity` volumes that are mounted now to `out`. Returns how many there are, which can be more, or 0
 * without an activity. Works before the access is granted.
 */
NF_API int nf_storage_volumes(nf_volume *out, int capacity);

/* Tells the gallery and other media apps about a file that is new, changed or gone. Files only, not folders. */
NF_API nf_result nf_storage_scan(const char *path);

#ifdef __cplusplus
}
#endif

#endif
