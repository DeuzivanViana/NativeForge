/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_SPEECH_H
#define NF_SPEECH_H

/* Reading aloud and dictation, with the speech apps of the phone. No permission is needed. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Reads `text` aloud. `interrupt` drops what is being said; otherwise it waits its turn. An
 * NF_EVENT_SPOKEN comes at the end; its result is NF_UNAVAILABLE on phones without a speech engine.
 */
NF_API nf_result nf_speak(int id, const char *text, bool interrupt);

/* `language` such as "pt-BR", or NULL for the phone's. `rate` and `pitch` are 1 for normal. */
NF_API nf_result nf_speech_voice(const char *language, float rate, float pitch);

NF_API nf_result nf_speech_stop(void);
NF_API bool nf_speaking(void);

/*
 * Opens the phone's dictation screen. The NF_EVENT_HEARD has the text, or NF_UNAVAILABLE on phones
 * without a speech recognizer. `prompt` and `language` may be NULL.
 */
NF_API nf_result nf_listen(int id, const char *prompt, const char *language);

#ifdef __cplusplus
}
#endif

#endif
