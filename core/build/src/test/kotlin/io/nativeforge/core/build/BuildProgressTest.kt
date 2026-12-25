package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessSpec
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class BuildProgressTest {
    private fun step(name: String) = BuildStep(name, ProcessSpec(listOf(name), File(".")))
    private fun out(line: String) = BuildEvent.Output(OutputStream.STDOUT, line)
    private fun fold(vararg events: BuildEvent) = events.fold(BuildProgress(), BuildProgress::after)

    @Test
    fun `nothing is known while the build is planned`() {
        val progress = fold(out("Everything is up to date."))
        assertNull(progress.fraction)
        assertNull(progress.current)
    }

    @Test
    fun `parallel compile steps show from the moment they are launched`() {
        val a = step("Compiling a.c")
        val b = step("Compiling b.c")
        val launched = fold(BuildEvent.StepLaunched(0, 3, a), BuildEvent.StepLaunched(1, 3, b))
        assertEquals("[1/3] Compiling b.c", launched.current)
        assertEquals(0f, launched.fraction)

        // The held output of a step comes when it ends, with its StepStarted.
        val done = listOf(BuildEvent.StepStarted(1, 3, b), out("warning"), BuildEvent.StepFinished(b, 0)).fold(launched, BuildProgress::after)
        assertEquals("[2/3] Compiling a.c", done.current)
        assertEquals(1f / 3, done.fraction)
    }

    @Test
    fun `Ninja's own counter moves the bar inside CMake's build step`() {
        val configure = step("Configuring with CMake")
        val build = step("Building")
        val configuring = fold(BuildEvent.StepStarted(0, 2, configure), out("-- Detecting CXX compiler ABI info"))
        assertEquals("Configuring with CMake: Detecting CXX compiler ABI info", configuring.current)
        assertEquals(0f, configuring.fraction)

        val building = listOf(BuildEvent.StepFinished(configure, 0), BuildEvent.StepStarted(1, 2, build), out("[3/12] Building CXX object main.cpp.o"))
            .fold(configuring, BuildProgress::after)
        assertEquals("[3/12] Building CXX object main.cpp.o", building.current)
        assertEquals(0.625f, building.fraction)
    }

    @Test
    fun `Make's percentages count, other output does not`() {
        val make = step("Running make")
        val started = fold(BuildEvent.StepStarted(0, 1, make), out("cc -c main.c"))
        assertNull(started.fraction, "one step without a counter can take any time")
        assertEquals("[1/1] Running make", started.current)

        val progress = listOf(out("[ 45%] Building C object main.c.o"), out("main.c:1: warning: x"), out("[0/0] odd")).fold(started, BuildProgress::after)
        assertEquals(0.45f, progress.fraction)
        assertEquals("[45%] Building C object main.c.o", progress.current)
    }
}
