/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_PACKAGE_H
#define NF_PACKAGE_H

/* APK files and installed apps. */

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

/* ------------------------------------------------------------------ installed apps (since 1.2) */

typedef struct nf_installed {
    nf_package package;
    char path[512];   /* its APK, which every app may read */
    int parts;        /* how many APK files it has: apps from Google Play often have several, see nf_package_part */
    bool system;      /* it came with the phone */
    int64_t updated;  /* when it was installed or updated, in seconds since 1970 */
} nf_installed;

/*
 * Writes up to `capacity` installed apps to `out` and returns how many there are; `out` may be NULL to count them. It takes
 * a second or two: call it from a worker thread. From Android 11 on, an app only sees some of the others unless it
 * declares "Installed apps" in the export settings.
 */
NF_API int nf_package_installed(nf_installed *out, int capacity);

/* The path of one of the APK files of an installed app: 0 is the main one. NF_FAILED after the last. */
NF_API nf_result nf_package_part(const char *id, int index, char *path, size_t size);

/* Draws the icon of an installed app, like nf_package_icon. */
NF_API nf_result nf_package_installed_icon(const char *id, const char *png, int size);

/* Starts an app. NF_UNAVAILABLE when it has no screen to start. */
NF_API nf_result nf_package_open(const char *id);

/* The system's page of an app: permissions, storage, force stop... */
NF_API nf_result nf_package_details(const char *id);

/*
 * Has the system ask the user to uninstall an app. Declare "Installed apps" in the export settings; NF_NO_PERMISSION
 * otherwise. No event follows: look again when the program is back in front.
 */
NF_API nf_result nf_package_uninstall(const char *id);

#ifdef __cplusplus
}
#endif

#endif
