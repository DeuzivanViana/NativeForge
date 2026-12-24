package io.nativeforge.feature.exec

import android.content.Context
import android.os.Build
import io.nativeforge.core.common.process.ExecPolicy
import io.nativeforge.core.common.process.LinkerExec
import java.io.File

/** Chooses how this app starts the tools and programs in its data directory. */
object NativeExec {
    /** From this API level on, Android refuses to execute them directly to apps that also target it. */
    private const val EXEC_REFUSED = Build.VERSION_CODES.Q

    /** The library of src/main/cpp, extracted next to the app's other native libraries. */
    private const val LIBRARY = "libnativeforge_exec.so"

    fun needsLinker(context: Context): Boolean =
        Build.VERSION.SDK_INT >= EXEC_REFUSED && context.applicationInfo.targetSdkVersion >= EXEC_REFUSED

    fun policy(context: Context): ExecPolicy =
        if (needsLinker(context)) LinkerExec(File(context.applicationInfo.nativeLibraryDir, LIBRARY)) else ExecPolicy.Direct
}
