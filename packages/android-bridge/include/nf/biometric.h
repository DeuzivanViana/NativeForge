/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_BIOMETRIC_H
#define NF_BIOMETRIC_H

/* Fingerprint, face or screen lock. Exported apps need the "Fingerprint and face" permission. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NF_OK when nf_biometric_ask can work, NF_DISABLED when nothing is set up on the phone.
 * `allow_screen_lock` also accepts the PIN, pattern or password of the phone.
 */
NF_API nf_result nf_biometric_status(bool allow_screen_lock);

/*
 * Asks the owner to identify themselves. The NF_EVENT_BIOMETRIC is NF_OK only when they were
 * recognized. This guards a screen of your program; it does not encrypt your files.
 */
NF_API nf_result nf_biometric_ask(int id, const char *title, const char *text, bool allow_screen_lock);

#ifdef __cplusplus
}
#endif

#endif
