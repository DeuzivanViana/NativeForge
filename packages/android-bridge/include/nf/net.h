/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_NET_H
#define NF_NET_H

/* Downloads with the phone's own HTTPS (since 1.4): no TLS library or certificates in the program. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Called after every piece, with the bytes so far and all of them, or -1 when the server does not tell. Return false to
 * stop.
 */
typedef bool (*nf_download_progress)(int64_t done, int64_t total, void *user);

/*
 * Writes the file at `url`, which must begin with https://, to `path`, and returns when it is complete: call it on a thread
 * of its own. `progress` may be NULL and runs on the same thread. When it fails or was stopped (NF_CANCELLED) nothing is
 * left at `path`. Needs the Internet switch in the export settings.
 */
NF_API nf_result nf_download(const char *url, const char *path, nf_download_progress progress, void *user);

#ifdef __cplusplus
}
#endif

#endif
