package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** Examples that follow the API of the bundled library versions (Box2D 3, EnTT 4). */
class LibraryTemplatesTest {

    private fun generate(id: String, standard: String = "c++17") =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(Language.CPP, standard, BuildSystemKind.SINGLE))

    @Test
    fun `the EnTT example asks for C++20, which EnTT 4 needs`() {
        assertEquals("c++20", generate("ecs-particles").config.standard)
        assertEquals("c++23", generate("ecs-particles", standard = "c++23").config.standard)
    }

    @Test
    fun `the 2D physics example uses the Box2D 3 C API`() {
        val main = generate("raylib-physics").files.getValue("src/main.cpp")
        assertTrue("b2CreateWorld(&worldDef)" in main && "b2World_Step(world" in main)
        assertTrue("b2DestroyWorld(world)" in main)
        // Box2D 2.4's C++ classes are gone in 3.x.
        assertFalse("b2World world(" in main || "CreateFixture" in main || "->GetPosition()" in main)
    }
}
