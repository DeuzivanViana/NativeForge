/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_HAPTICS_H
#define NF_HAPTICS_H

/* Vibration. Exported apps need the Vibration permission. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum nf_haptic {
    NF_HAPTIC_CLICK = 0,  /* a button */
    NF_HAPTIC_TICK = 1,   /* a step of a list or dial */
    NF_HAPTIC_HEAVY = 2,  /* something big happened */
    NF_HAPTIC_DOUBLE = 3  /* attention */
} nf_haptic;

/* A short effect, tuned by the phone's maker. */
NF_API nf_result nf_haptic_play(nf_haptic effect);

/* `strength` 1 to 255, or 0 for the phone's usual one. */
NF_API nf_result nf_vibrate(int milliseconds, int strength);

/*
 * `timings` in milliseconds, off and on by turns starting with off. `strengths` (0 to 255, one per
 * timing) may be NULL. `repeat` is the index to loop from until nf_vibrate_stop, or -1 to play once.
 */
NF_API nf_result nf_vibrate_pattern(const int *timings, const int *strengths, int count, int repeat);

NF_API nf_result nf_vibrate_stop(void);

#ifdef __cplusplus
}
#endif

#endif
