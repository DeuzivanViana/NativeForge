/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_NOTIFY_H
#define NF_NOTIFY_H

/* Notifications. Exported apps need the Notifications permission (asked for on Android 13+). */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* NF_OK when notifications show up, NF_NO_PERMISSION when the user has to allow them. */
NF_API nf_result nf_notify_status(void);

/* Asks the user to allow notifications. The answer is an NF_EVENT_PERMISSION. */
NF_API nf_result nf_notify_request(int id);

/*
 * Shows a notification, or replaces the one with the same `id`. A tap brings the program back and
 * sends an NF_EVENT_NOTIFICATION, also when the program had ended and the tap started it.
 */
NF_API nf_result nf_notify(int id, const char *title, const char *text);

/* One with a progress bar that cannot be swiped away: 0 to 100, or negative for "working". */
NF_API nf_result nf_notify_progress(int id, const char *title, const char *text, int percent);

NF_API nf_result nf_notify_cancel(int id);

#ifdef __cplusplus
}
#endif

#endif
