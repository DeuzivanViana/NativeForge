package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.app.AlertDialog
import android.app.DatePickerDialog
import android.app.Dialog
import android.app.TimePickerDialog
import android.content.DialogInterface
import android.text.InputType
import android.text.format.DateFormat
import android.view.ContextThemeWrapper
import android.view.WindowManager
import android.widget.EditText
import android.widget.FrameLayout

/** `nf/dialog.h`: the system's dialogs, answered with one `EVENT_DIALOG` each. */
object DialogBridge {

    // Values of nf_input in nf/dialog.h.
    private const val INPUT_LINES = 1
    private const val INPUT_NUMBER = 2
    private const val INPUT_PASSWORD = 3

    /** The answer of one dialog: posted once, when it closes, however it closes. */
    private class Answer(private val id: Int) {
        private var result = HostBridge.RESULT_CANCELLED
        private var text = ""
        private var values = IntArray(0)

        fun set(result: Int, text: String = "", vararg values: Int) {
            this.result = result
            this.text = text
            this.values = values
        }

        fun post() = HostBridge.post(HostBridge.EVENT_DIALOG, id, result, text, *values)
    }

    private fun themeOf(): Int =
        if (DeviceBridge.darkTheme()) android.R.style.Theme_DeviceDefault_Dialog_Alert else android.R.style.Theme_DeviceDefault_Light_Dialog_Alert

    private fun show(id: Int, make: (Activity, Answer) -> Dialog): Int = HostBridge.onMain(
        failed = { HostBridge.post(HostBridge.EVENT_DIALOG, id, HostBridge.RESULT_FAILED) },
    ) { activity ->
        val answer = Answer(id)
        val dialog = make(activity, answer)
        dialog.setOnDismissListener { answer.post() }
        dialog.show()
    }

    private fun AlertDialog.Builder.cancelButton(label: String?): AlertDialog.Builder =
        if (label.isNullOrEmpty()) this else setNegativeButton(label, null)

    /** A message with one or two buttons; an empty [cancel] leaves only [ok]. */
    @JvmStatic
    fun message(id: Int, title: ByteArray?, text: ByteArray?, ok: ByteArray?, cancel: ByteArray?): Int = show(id) { activity, answer ->
        AlertDialog.Builder(activity, themeOf())
            .setTitle(title.text())
            .setMessage(text.text())
            .setPositiveButton(ok.text() ?: activity.getString(android.R.string.ok)) { _, _ -> answer.set(HostBridge.RESULT_OK) }
            .cancelButton(cancel.text())
            .create()
    }

    /** A text field of [kind], starting with [initial]. The typed text is the event's text. */
    @JvmStatic
    fun input(id: Int, title: ByteArray?, hint: ByteArray?, initial: ByteArray?, kind: Int): Int = show(id) { activity, answer ->
        val field = EditText(ContextThemeWrapper(activity, themeOf()))
        field.hint = hint.text()
        field.inputType = when (kind) {
            INPUT_LINES -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or InputType.TYPE_TEXT_FLAG_CAP_SENTENCES
            INPUT_NUMBER -> InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED
            INPUT_PASSWORD -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
            else -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_CAP_SENTENCES
        }
        if (kind == INPUT_LINES) field.maxLines = 8
        field.setText(initial.textOrEmpty())
        field.setSelection(field.text.length)
        val frame = FrameLayout(activity)
        val margin = (20 * activity.resources.displayMetrics.density).toInt()
        frame.setPadding(margin, margin / 2, margin, 0)
        frame.addView(field)
        AlertDialog.Builder(activity, themeOf())
            .setTitle(title.text())
            .setView(frame)
            .setPositiveButton(android.R.string.ok) { _, _ -> answer.set(HostBridge.RESULT_OK, field.text.toString()) }
            .setNegativeButton(android.R.string.cancel, null)
            .create()
            .also {
                field.requestFocus()
                it.window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
            }
    }

    /** A list, one item per line of [items]. The event has the item's index and text. */
    @JvmStatic
    fun choose(id: Int, title: ByteArray?, items: ByteArray?): Int {
        val labels = items.textOrEmpty().split('\n').filter(String::isNotEmpty).toTypedArray()
        if (labels.isEmpty()) return HostBridge.RESULT_FAILED
        return show(id) { activity, answer ->
            AlertDialog.Builder(activity, themeOf())
                .setTitle(title.text())
                .setItems(labels) { _, index -> answer.set(HostBridge.RESULT_OK, labels[index], index) }
                .setNegativeButton(android.R.string.cancel, null)
                .create()
        }
    }

    /** A calendar opened at the given day ([month] from 1 to 12). The event has year, month and day. */
    @JvmStatic
    fun date(id: Int, year: Int, month: Int, day: Int): Int = show(id) { activity, answer ->
        DatePickerDialog(
            activity,
            themeOf(),
            { _, y, m, d -> answer.set(HostBridge.RESULT_OK, "", y, m + 1, d) },
            year,
            month - 1,
            day,
        ).noAnswerOnCancel(answer)
    }

    /** A clock opened at [hour] and [minute], with 12 or 24 hours as the phone is set. The event has hour and minute. */
    @JvmStatic
    fun time(id: Int, hour: Int, minute: Int): Int = show(id) { activity, answer ->
        TimePickerDialog(
            activity,
            themeOf(),
            { _, h, m -> answer.set(HostBridge.RESULT_OK, "", h, m) },
            hour,
            minute,
            DateFormat.is24HourFormat(activity),
        ).noAnswerOnCancel(answer)
    }

    /** Cancelling after a tap on a value must not leave an answer set. */
    private fun AlertDialog.noAnswerOnCancel(answer: Answer): AlertDialog = apply {
        setOnCancelListener { answer.set(HostBridge.RESULT_CANCELLED) }
        setButton(DialogInterface.BUTTON_NEGATIVE, context.getString(android.R.string.cancel)) { _, _ -> answer.set(HostBridge.RESULT_CANCELLED) }
    }
}
