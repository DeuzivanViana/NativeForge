package io.nativeforge.app.i18n

import android.content.Context
import androidx.annotation.PluralsRes
import androidx.annotation.StringRes

/**
 * Reads the app's text resources outside composables (view models, services, notifications).
 *
 * Composables use `stringResource(R.string.…)` directly. Everything else that builds a
 * user-visible message goes through this class, so the text lives in the `strings*.xml` files under `res/values`
 * and a translation only has to add a `values-<lang>` folder. Keeping the lookup in one place
 * also leaves a single spot to follow an in-app language choice later.
 *
 * Messages that come from tools (compiler, linker, Git, package archives) stay as they are.
 */
class AppStrings(context: Context) {
    private val context = context.applicationContext

    fun get(@StringRes id: Int): String = context.getString(id)

    fun get(@StringRes id: Int, vararg args: Any?): String = context.getString(id, *args)

    fun plural(@PluralsRes id: Int, count: Int, vararg args: Any?): String =
        context.resources.getQuantityString(id, count, *args)

    /** A time span such as "0:42" or "1:05:10". */
    fun duration(seconds: Long): String = android.text.format.DateUtils.formatElapsedTime(seconds)

    /** A size such as "12 MB", in the units and number format of the phone's language. */
    fun fileSize(bytes: Long): String = android.text.format.Formatter.formatShortFileSize(context, bytes)
}
