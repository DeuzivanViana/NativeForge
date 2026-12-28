/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_SECRET_H
#define NF_SECRET_H

/*
 * Small secrets (keys, passwords, tokens) encrypted by the Android Keystore (since 1.3): the key that seals them is made
 * by the phone, in its secure hardware where there is one, and never leaves it. A copy of the app's files is then of no
 * use on another device. For large data, seal a random key of your own and encrypt with that one.
 */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The largest secret, and how many bytes a sealed one is longer. */
#define NF_SECRET_MAX_SIZE 4096
#define NF_SECRET_OVERHEAD 28

/*
 * Encrypts `size` bytes with the keystore key called `name`, made on first use, and writes the result to `out`; its length
 * goes to `written`. Keep that wherever you like. It may take a moment: do not call it for every frame.
 */
NF_API nf_result nf_secret_seal(const char *name, const void *data, size_t size, void *out, size_t capacity, size_t *written);

/* Decrypts what nf_secret_seal wrote. NF_FAILED when it was changed, or sealed by another installation or name. */
NF_API nf_result nf_secret_open(const char *name, const void *sealed, size_t size, void *out, size_t capacity, size_t *written);

#ifdef __cplusplus
}
#endif

#endif
