/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_PACKAGE_H
#define NF_PACKAGE_H

/* APK files: what is in them, and installing them. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nf_package {
    char label[256];        /* the name under the icon, in the user's language */
    char id[256];           /* "org.example.app" */
    char version[128];      /* "1.2.0" */
    int64_t version_code;
    int min_sdk;            /* the oldest Android API level it runs on */
    int target_sdk;
} nf_package;

/* Reads the APK at `path`. Large ones take a moment: call it from a worker thread. NF_FAILED when it is not an APK. */
NF_API nf_result nf_package_read(const char *path, nf_package *package);

/* Draws the icon of the APK at `path` as a square of `size` pixels (at most 1024) in a PNG file. */
NF_API nf_result nf_package_icon(const char *path, const char *png, int size);

/*
 * Opens the system's installer, which asks the user. Declare "Install apps" in the export settings;
 * NF_NO_PERMISSION otherwise. No event follows.
 */
NF_API nf_result nf_package_install(const char *path);

#ifdef __cplusplus
}
#endif

#endif
