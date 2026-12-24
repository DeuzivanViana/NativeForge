package io.nativeforge.feature.runner.bridge

import java.io.File
import java.lang.reflect.Modifier
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/**
 * `libnfandroid.so` calls the bridge by name through JNI, where a wrong name or type only shows up
 * on the phone. This compares every call in its source with the compiled Kotlin classes, and the
 * numbers both sides share with the C headers.
 */
class BridgeSignaturesTest {

    private val library = File("../../packages/android-bridge")
    private val source = File(library, "nf_android.c").readText()

    /** HOST to "HostBridge" and so on, from the enum and the table of names in the C source. */
    private val classNames: Map<String, String> by lazy {
        val keys = Regex("enum \\{ (HOST[^\\}]*), CLASS_COUNT").find(source)!!.groupValues[1].split(", ")
        val names = Regex("PACKAGE \"(\\w+)\"").findAll(source).map { it.groupValues[1] }.toList()
        assertEquals(keys.size, names.size)
        keys.zip(names).toMap()
    }

    private fun loaded(name: String): Class<*> =
        Class.forName("io.nativeforge.feature.runner.bridge.$name", false, javaClass.classLoader)

    private fun descriptor(type: Class<*>): String = when (type) {
        Void.TYPE -> "V"
        Integer.TYPE -> "I"
        java.lang.Boolean.TYPE -> "Z"
        java.lang.Float.TYPE -> "F"
        else -> if (type.isArray) type.name.replace('.', '/') else "L${type.name.replace('.', '/')};"
    }

    private fun staticMethods(name: String): Set<String> = loaded(name).declaredMethods
        .filter { Modifier.isStatic(it.modifiers) && Modifier.isPublic(it.modifiers) }
        .map { m -> m.name + m.parameterTypes.joinToString("", "(", ")", transform = ::descriptor) + descriptor(m.returnType) }
        .toSet()

    @Test
    fun `every call of the C library exists in Kotlin with the same types`() {
        val calls = Regex("begin\\(&c, (\\w+), \"(\\w+)\", \"([^\"]+)\"\\)").findAll(source)
            .map { it.groupValues.let { (_, type, name, signature) -> type to name + signature } }
            .plus(Regex("read_ints\\(\"(\\w+)\"").findAll(source).map { "DEVICE" to it.groupValues[1] + "([I)I" })
            .toList()
        assertTrue(calls.size > 30, "found only ${calls.size} calls")
        val missing = calls.filter { (type, method) -> method !in staticMethods(classNames.getValue(type)) }
        assertEquals(emptyList(), missing)
    }

    @Test
    fun `result codes and event types match the C header`() {
        val header = File(library, "include/nf/types.h").readText()
        fun c(name: String) = Regex("\\bNF_$name = (\\d+)").find(header)?.groupValues?.get(1)?.toInt() ?: error("no NF_$name")
        val constants = loaded("HostBridge").declaredFields.filter { it.type == Integer.TYPE && Modifier.isStatic(it.modifiers) }
        val results = constants.filter { it.name.startsWith("RESULT_") }
        val events = constants.filter { it.name.startsWith("EVENT_") }
        assertEquals(6, results.size)
        assertEquals(8, events.size)
        // Compile-time constants: reading them does not start the class, which needs Android.
        val kotlin = File("src/main/kotlin/io/nativeforge/feature/runner/bridge/HostBridge.kt").readText()
        fun value(name: String) = Regex("const val $name = (\\d+)").find(kotlin)!!.groupValues[1].toInt()
        results.forEach { assertEquals(c(it.name.removePrefix("RESULT_")), value(it.name), it.name) }
        events.forEach { assertEquals(c(it.name), value(it.name), it.name) }
    }

    @Test
    fun `every function of the headers is in the library and the umbrella header has every part`() {
        val headers = File(library, "include/nf").listFiles().orEmpty().filter { it.extension == "h" }
        val declared = headers.flatMap { Regex("NF_API [^;(]*?\\b(nf_\\w+)\\(").findAll(it.readText()).map { m -> m.groupValues[1] } }
        assertTrue(declared.size > 40)
        declared.forEach { name -> assertTrue(Regex("\\b$name\\([^;{]*\\)\\s*\\{").containsMatchIn(source), "$name is not defined") }
        val umbrella = File(library, "include/nf/android.h").readText()
        headers.map { it.name }.filter { it != "android.h" && it != "jni.h" }.forEach { assertTrue("#include \"$it\"" in umbrella, it) }
    }
}
