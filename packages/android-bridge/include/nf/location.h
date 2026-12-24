/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_LOCATION_H
#define NF_LOCATION_H

/* Where the phone is. Needs the Location permission: ask with nf_permission_request(id, NF_LOCATION). */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nf_position {
    double latitude, longitude;  /* degrees */
    float accuracy;              /* metres; this and the fields below are NAN when unknown */
    float altitude;              /* metres above the WGS 84 ellipsoid */
    float speed;                 /* metres per second */
    float bearing;               /* degrees from north */
    int64_t time;                /* milliseconds since 1970 */
} nf_position;

/* NF_OK, NF_NO_PERMISSION, or NF_DISABLED when location is off in the phone's settings. */
NF_API nf_result nf_location_status(void);

/* Follows the position, about once per `interval_ms`. It uses the battery: stop it when done. */
NF_API nf_result nf_location_start(int interval_ms);
NF_API nf_result nf_location_stop(void);

/* The best position so far. False before the first one. Cheap: call it every frame. */
NF_API bool nf_location_get(nf_position *position);

#ifdef __cplusplus
}
#endif

#endif
