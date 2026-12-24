/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_JNI_H
#define NF_JNI_H

/* For the APIs this library does not cover: what JNI code of your own needs to start. */

#include <jni.h>

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The JNI environment of the calling thread, attached if needed (and detached when it ends). */
NF_API JNIEnv *nf_jni_env(void);

/* The activity the program runs in, as a new local reference: DeleteLocalRef it. */
NF_API jobject nf_jni_activity(void);

#ifdef __cplusplus
}
#endif

#endif
