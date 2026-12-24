package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.content.Intent
import android.speech.RecognizerIntent
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import java.util.Locale

/**
 * `nf/speech.h`: reads text aloud with the phone's speech engine, and takes dictation through the
 * phone's speech recognizer app (which records by itself: no microphone permission is needed).
 */
object SpeechBridge {

    private class Request(val id: Int, val text: String, val interrupt: Boolean)

    // Everything below is used on the main thread only, except [speaking].
    private var engine: TextToSpeech? = null
    private var ready = false
    private val waiting = ArrayList<Request>()
    private var language: String? = null
    private var rate = 1f
    private var pitch = 1f

    @Volatile private var speaking = false

    private val listener = object : UtteranceProgressListener() {
        override fun onStart(utteranceId: String?) {
            speaking = true
        }

        override fun onDone(utteranceId: String?) = finished(utteranceId, HostBridge.RESULT_OK)

        @Suppress("OVERRIDE_DEPRECATION")
        override fun onError(utteranceId: String?) = finished(utteranceId, HostBridge.RESULT_FAILED)

        override fun onError(utteranceId: String?, errorCode: Int) = finished(utteranceId, HostBridge.RESULT_FAILED)

        override fun onStop(utteranceId: String?, interrupted: Boolean) = finished(utteranceId, HostBridge.RESULT_CANCELLED)
    }

    private fun finished(utteranceId: String?, result: Int) {
        speaking = false
        HostBridge.post(HostBridge.EVENT_SPOKEN, utteranceId?.toIntOrNull() ?: 0, result)
    }

    /** Speaks [text]; [interrupt] drops what is being said, otherwise it waits its turn. */
    @JvmStatic
    fun speak(id: Int, text: ByteArray?, interrupt: Boolean): Int {
        val request = Request(id, text.textOrEmpty(), interrupt)
        if (request.text.isBlank()) return HostBridge.RESULT_FAILED
        return HostBridge.onMain { activity ->
            if (ready) {
                start(request)
            } else {
                waiting += request
                if (engine == null) engine = TextToSpeech(activity.applicationContext, ::onEngine)
            }
        }
    }

    /** The engine starts in the background; [status] says whether the phone has one. */
    private fun onEngine(status: Int) {
        // It can be called before the constructor returns: go through the queue once more.
        HostBridge.main.post {
            val requests = waiting.toList()
            waiting.clear()
            if (status != TextToSpeech.SUCCESS) {
                engine?.shutdown()
                engine = null
                requests.forEach { HostBridge.post(HostBridge.EVENT_SPOKEN, it.id, HostBridge.RESULT_UNAVAILABLE) }
                return@post
            }
            ready = true
            engine?.setOnUtteranceProgressListener(listener)
            applyVoice()
            requests.forEach(::start)
        }
    }

    private fun start(request: Request) {
        val mode = if (request.interrupt) TextToSpeech.QUEUE_FLUSH else TextToSpeech.QUEUE_ADD
        // Longer texts are refused by the engine.
        val text = request.text.take(TextToSpeech.getMaxSpeechInputLength() - 1)
        if (engine?.speak(text, mode, null, request.id.toString()) != TextToSpeech.SUCCESS) {
            HostBridge.post(HostBridge.EVENT_SPOKEN, request.id, HostBridge.RESULT_FAILED)
        }
    }

    private fun applyVoice() {
        val engine = engine ?: return
        engine.setSpeechRate(rate)
        engine.setPitch(pitch)
        val locale = language?.let(Locale::forLanguageTag) ?: Locale.getDefault()
        // A language without a voice leaves the engine's own one.
        if (engine.isLanguageAvailable(locale) >= TextToSpeech.LANG_AVAILABLE) engine.language = locale
    }

    /** [tag] such as `pt-BR`, or null for the phone's language; [rate] and [pitch] are 1 for normal. */
    @JvmStatic
    fun voice(tag: ByteArray?, rate: Float, pitch: Float): Int = HostBridge.onMain {
        language = tag.text()?.takeIf(String::isNotEmpty)
        this.rate = rate.coerceIn(0.1f, 4f)
        this.pitch = pitch.coerceIn(0.1f, 4f)
        if (ready) applyVoice()
    }

    @JvmStatic
    fun stop(): Int = HostBridge.onMain {
        waiting.forEach { request -> HostBridge.post(HostBridge.EVENT_SPOKEN, request.id, HostBridge.RESULT_CANCELLED) }
        waiting.clear()
        if (ready) engine?.stop()
    }

    @JvmStatic
    fun isSpeaking(): Boolean = speaking

    /** Opens the phone's dictation screen; the event has what it understood. */
    @JvmStatic
    fun listen(id: Int, prompt: ByteArray?, tag: ByteArray?): Int {
        val type = HostBridge.EVENT_HEARD
        // Phones without a speech recognizer (many without Google's apps) have no such screen.
        return HostBridge.onMain(failed = { HostBridge.post(type, id, HostBridge.RESULT_UNAVAILABLE) }) { activity ->
            val intent = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            prompt.text()?.let { intent.putExtra(RecognizerIntent.EXTRA_PROMPT, it) }
            tag.text()?.takeIf(String::isNotEmpty)?.let { intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE, it) }
            HostFragment.of(activity).start(intent) { result, data ->
                val heard = data?.getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS)?.firstOrNull()
                when {
                    result == Activity.RESULT_OK && heard != null -> HostBridge.post(type, id, HostBridge.RESULT_OK, heard)
                    result == Activity.RESULT_CANCELED || result == Activity.RESULT_OK -> HostBridge.post(type, id, HostBridge.RESULT_CANCELLED)
                    else -> HostBridge.post(type, id, HostBridge.RESULT_FAILED)
                }
            }
        }
    }
}
