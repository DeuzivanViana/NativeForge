/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_APP_H
#define NF_APP_H

/* Messages, links, sharing and permissions. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A small message at the bottom of the screen that goes away by itself. */
NF_API nf_result nf_toast(const char *text, bool long_time);

/* Opens a link in the app that handles it: "https://...", "geo:-15.79,-47.88", "mailto:...". */
NF_API nf_result nf_open_url(const char *url);

/* Hands text to another app of the user's choice. `title` may be NULL. */
NF_API nf_result nf_share_text(const char *title, const char *text);

/* "Share" and "Open with" for a file. `mime_type` NULL: from the file name. */
NF_API nf_result nf_share_file(const char *path, const char *mime_type);
NF_API nf_result nf_open_file(const char *path, const char *mime_type);

/*
 * NF_OK when granted, NF_NO_PERMISSION when the user can still grant it, NF_UNAVAILABLE when the app
 * does not declare it (turn it on in the export settings). Names are Android's, such as NF_CAMERA.
 */
NF_API nf_result nf_permission_status(const char *name);

/*
 * Shows Android's question for one or more permissions (separated by commas). The answer is an
 * NF_EVENT_PERMISSION: NF_OK when at least one of them is granted.
 */
NF_API nf_result nf_permission_request(int id, const char *names);

/* The phone's settings page of this app, for a permission that was refused for good. */
NF_API nf_result nf_open_app_settings(void);

#define NF_CAMERA "android.permission.CAMERA"
#define NF_MICROPHONE "android.permission.RECORD_AUDIO"
#define NF_LOCATION "android.permission.ACCESS_FINE_LOCATION,android.permission.ACCESS_COARSE_LOCATION"

#ifdef __cplusplus
}
#endif

#endif
