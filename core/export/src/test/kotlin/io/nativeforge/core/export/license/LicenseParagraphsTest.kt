package io.nativeforge.core.export.license

import kotlin.test.Test
import kotlin.test.assertEquals

class LicenseParagraphsTest {
    @Test
    fun `full lines of a paragraph are joined`() {
        val text = "Permission is hereby granted, free of charge, to any person obtaining a copy\nof this software and associated documentation files, to deal\nin the Software.\n\n\nSecond paragraph.\n"
        assertEquals(
            listOf(
                "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files, to deal in the Software.",
                "Second paragraph.",
            ),
            LicenseParagraphs.of(text),
        )
    }

    @Test
    fun `short lines, copyright lines, list items and indented lines keep their own line`() {
        val text = listOf(
            "MIT License",
            "Copyright (c) 2001-2020 The First Author of this library and others <first@example.com>",
            "Copyright (c) 2021 Second Author",
            "Redistributions must meet all of the following conditions, without exception:",
            "1. Source code keeps the copyright notice above, this list of conditions and",
            "- the disclaimer that follows this list, in every single copy of the program",
            "    an indented block",
        ).joinToString("\n")
        assertEquals(listOf(text), LicenseParagraphs.of(text))
    }

    @Test
    fun `Windows line ends are understood`() {
        assertEquals(listOf("One", "Two"), LicenseParagraphs.of("One\r\n\r\nTwo\r\n"))
    }
}
