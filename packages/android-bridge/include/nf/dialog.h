/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_DIALOG_H
#define NF_DIALOG_H

/* The system's dialogs. Each one is answered by one NF_EVENT_DIALOG with its `id`. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A message. NULL `ok`: "OK". NULL `cancel`: no second button. The result is NF_OK or NF_CANCELLED. */
NF_API nf_result nf_dialog_message(int id, const char *title, const char *text, const char *ok, const char *cancel);

typedef enum nf_input {
    NF_INPUT_TEXT = 0,
    NF_INPUT_LINES = 1,  /* several lines */
    NF_INPUT_NUMBER = 2,
    NF_INPUT_PASSWORD = 3
} nf_input;

/* A text field, with the phone's keyboard. The event's text is what was typed. */
NF_API nf_result nf_dialog_input(int id, const char *title, const char *hint, const char *initial, nf_input kind);

/* A list to choose from. The event's value[0] is the index and its text the item. */
NF_API nf_result nf_dialog_choose(int id, const char *title, const char *const *items, int count);

/* A calendar opened at the given day (month 1 to 12). The event's values are year, month and day. */
NF_API nf_result nf_dialog_date(int id, int year, int month, int day);

/* A clock opened at the given time. The event's values are hour (0 to 23) and minute. */
NF_API nf_result nf_dialog_time(int id, int hour, int minute);

#ifdef __cplusplus
}
#endif

#endif
