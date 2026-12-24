/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_TYPES_H
#define NF_TYPES_H

/*
 * What every part of the android-bridge library shares: result codes and events.
 *
 * The library gives C and C++ programs the Android APIs that only exist in Java. There is nothing
 * to initialize, and it works with any graphics library (SDL3, SDL2, raylib, SFML...), both in
 * NativeForge and in exported apps. In a console program there is no Android activity, so every
 * function answers NF_UNAVAILABLE.
 *
 * Functions may be called from any thread and never wait for the user. Whatever takes time (a
 * dialog, a picked file, a fingerprint) is asked for with a number of your choice and answered
 * by an event with the same number:
 *
 *     nf_dialog_input(1, "Your name", NULL, NULL, NF_INPUT_TEXT);
 *     ...
 *     nf_event event;
 *     while (nf_poll_event(&event)) {
 *         if (event.type == NF_EVENT_DIALOG && event.id == 1 && event.result == NF_OK) {
 *             printf("Hello, %s\n", event.text);
 *         }
 *     }
 *
 * All text is UTF-8.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__)
#define NF_API __attribute__((visibility("default")))
#else
#define NF_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum nf_result {
    NF_OK = 0,
    NF_CANCELLED = 1,      /* the user closed it without choosing */
    NF_FAILED = 2,         /* wrong arguments, or Android refused (see the program log) */
    NF_UNAVAILABLE = 3,    /* this phone has no such hardware or app, or there is no activity */
    NF_NO_PERMISSION = 4,  /* ask with nf_permission_request, and declare it in the export settings */
    NF_DISABLED = 5        /* turned off or not set up in the phone's settings */
} nf_result;

typedef enum nf_event_type {
    NF_EVENT_NONE = 0,
    NF_EVENT_PERMISSION = 1,    /* text: the permissions; result NF_OK or NF_NO_PERMISSION */
    NF_EVENT_DIALOG = 2,        /* text and value depend on the dialog, see nf/dialog.h */
    NF_EVENT_FILE_PICKED = 3,   /* text: path of a copy of the file */
    NF_EVENT_FILE_SAVED = 4,    /* text: path of the file that was copied out */
    NF_EVENT_SPOKEN = 5,        /* a text was read aloud, or stopped (NF_CANCELLED) */
    NF_EVENT_HEARD = 6,         /* text: what the user said */
    NF_EVENT_NOTIFICATION = 7,  /* the user tapped notification `id` */
    NF_EVENT_BIOMETRIC = 8      /* NF_OK only when the owner was recognized */
} nf_event_type;

/* Longest event text, with its final zero. Longer texts are cut at a whole character. */
#define NF_EVENT_TEXT_SIZE 8192

typedef struct nf_event {
    nf_event_type type;
    int id;            /* the number given with the request */
    nf_result result;
    int value[5];
    char text[NF_EVENT_TEXT_SIZE];
} nf_event;

/* Takes the oldest event. False when there is none. Call it in a loop once per frame. */
NF_API bool nf_poll_event(nf_event *event);

/* True when the program runs in an Android activity, so the other functions can work. */
NF_API bool nf_available(void);

/* A short English name of a result, for messages and logs. */
NF_API const char *nf_result_name(nf_result result);

#ifdef __cplusplus
}
#endif

#endif
