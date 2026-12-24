/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_FILES_H
#define NF_FILES_H

/* The system's file picker: every folder and cloud drive the user can see, with no permission. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lets the user pick a file ("image/" followed by "*", "application/pdf"; NULL for any). The NF_EVENT_FILE_PICKED
 * has the path of a copy in the cache, which lasts until the next run: move it to keep it.
 */
NF_API nf_result nf_file_pick(int id, const char *mime_type);

/* Lets the user choose where to save a copy of `path`. `name` is a suggestion and may be NULL. */
NF_API nf_result nf_file_save(int id, const char *path, const char *mime_type, const char *name);

#ifdef __cplusplus
}
#endif

#endif
