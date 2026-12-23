package io.nativeforge.core.common.text

import kotlin.test.Test
import kotlin.test.assertEquals

/** `|` is the caret in the texts before and after. */
class SmartIndentTest {
    private val two = Indent(2)
    private val four = Indent(4)

    /** Text after Enter. */
    private fun enter(text: String, indent: Indent = four, rules: IndentRules = IndentRules.C_LIKE): String {
        val caret = text.indexOf('|')
        val plain = text.removeRange(caret, caret + 1)
        val line = plain.take(caret).count { it == '\n' }
        val column = caret - (plain.lastIndexOf('\n', caret - 1) + 1)
        val lines = plain.split("\n")
        val result = SmartIndent(rules, indent).newLine({ lines[it] }, line, column)
        val position = caret + result.text.length - result.caretBack
        return StringBuilder(plain).insert(caret, result.text).insert(position, '|').toString()
    }

    /** Text after typing its last character before the caret. */
    private fun typed(text: String, indent: Indent = four): String {
        val caret = text.indexOf('|')
        val lines = text.removeRange(caret, caret + 1).split("\n").toMutableList()
        val line = text.take(caret).count { it == '\n' }
        val column = caret - (text.lastIndexOf('\n', caret - 1) + 1)
        val fixed = SmartIndent(IndentRules.C_LIKE, indent).typed({ lines[it] }, line, column)
        if (fixed != null) lines[line] = fixed + lines[line].trimStart()
        return lines.joinToString("\n")
    }

    @Test
    fun membersAfterAnAccessSpecifierAreIndented() {
        assertEquals("class A {\npublic:\n    |\n};", enter("class A {\npublic:|\n};"))
        assertEquals("class A {\nprivate:\n  |\n};", enter("class A {\nprivate:|\n};", two))
        assertEquals("protected: // api\n    |", enter("protected: // api|"))
        assertEquals("public slots:\n    |", enter("public slots:|"))
        assertEquals("signals:\n    |", enter("signals:|"))
    }

    @Test
    fun membersLineUpWhenTheSpecifierIsHalfIndented() {
        assertEquals("  public:\n    |", enter("  public:|", four))
        assertEquals(" public:\n  |", enter(" public:|", two))
    }

    @Test
    fun nestedClassMembersGetOneMoreStep() {
        assertEquals("    public:\n        |", enter("    public:|"))
    }

    @Test
    fun statementsAfterACaseAreIndented() {
        assertEquals("    case 1:\n        |", enter("    case 1:|"))
        assertEquals("    default:\n        |", enter("    default:|"))
        assertEquals("    case ':':\n        |", enter("    case ':':|"))
        assertEquals("    case A::B:\n        |", enter("    case A::B:|"))
    }

    @Test
    fun scopesTernariesAndGotoLabelsAreNotCases() {
        assertEquals("    std::\n    |", enter("    std::|"))
        assertEquals("    done:\n    |", enter("    done:|"))
        assertEquals("    publicity:\n    |", enter("    publicity:|"))
    }

    @Test
    fun enterBetweenBracesOpensABlock() {
        assertEquals("void f() {\n    |\n}", enter("void f() {|}"))
        assertEquals("  if (x) {\n    |\n  }", enter("  if (x) {|}", two))
        assertEquals("f(\n    |\n)", enter("f(|)"))
    }

    @Test
    fun enterAfterAnOpenBraceUsesTheTabWidth() {
        assertEquals("void f() {\n  |", enter("void f() {|", two))
        assertEquals("} else {\n    |", enter("} else {|"))
        assertEquals("{ // note\n    |", enter("{ // note|"))
        assertEquals("int main() {\n\t|", enter("int main() {|", Indent(4, tabs = true)))
    }

    @Test
    fun bracketsInTextAndCommentsDoNotIndent() {
        assertEquals("  puts(\"{\");\n  |", enter("  puts(\"{\");|"))
        assertEquals("  c = '{';\n  |", enter("  c = '{';|"))
        assertEquals("  x; // (\n  |", enter("  x; // (|"))
        assertEquals("  x; /* { */\n  |", enter("  x; /* { */|"))
        assertEquals("  puts(\"\\\"{\");\n  |", enter("  puts(\"\\\"{\");|"))
        assertEquals("  n = 1'000 + f(\n      |", enter("  n = 1'000 + f(|"))
    }

    @Test
    fun argumentsOnANewLineAreIndented() {
        assertEquals("foo(a,\n    |)", enter("foo(a,|)"))
    }

    @Test
    fun theClosingBraceGoesBackToItsBlock() {
        assertEquals("    { return 1;\n    |}", enter("    { return 1;|}"))
        assertEquals("void f() {\n    a();\n|}", enter("void f() {\n    a();|}"))
    }

    @Test
    fun aLineAboveTheCaretsTextKeepsTheIndentation() {
        assertEquals("    \n    |foo();", enter("    |foo();"))
        assertEquals("  \n  |}", enter("  |}"))
    }

    @Test
    fun theBodyOfABracelessIfIsIndentedAndTheNextLineIsNot() {
        assertEquals("  if (a)\n      |", enter("  if (a)|"))
        assertEquals("else\n    |", enter("else|"))
        assertEquals("for (;;)\n    |", enter("for (;;)|"))
        assertEquals("} else if (f(x))\n    |", enter("} else if (f(x))|"))
        assertEquals("  if (a)\n      b();\n  |", enter("  if (a)\n      b();|"))
        assertEquals("if (a)\n    for (;;)\n        b();\n|", enter("if (a)\n    for (;;)\n        b();|"))
    }

    @Test
    fun aFinishedStatementIsNotABracelessBlock() {
        assertEquals("while (x);\n|", enter("while (x);|"))
        assertEquals("iffy(a)\n|", enter("iffy(a)|"))
        assertEquals("    if (a) b();\n    |", enter("    if (a) b();|"))
        // The `if` above is not indented less than this line, so the line is not its body.
        assertEquals("if (a)\nb();\n|", enter("if (a)\nb();|"))
    }

    @Test
    fun typingAnAccessSpecifierLinesItUpWithTheClass() {
        assertEquals("class A {\npublic:", typed("class A {\n    public:|"))
        assertEquals("class A\n{\npublic:", typed("class A\n{\n    public:|"))
        assertEquals("  struct A {\n  private:", typed("  struct A {\n      private:|"))
    }

    @Test
    fun typingAnAccessSpecifierFollowsTheOnesAbove() {
        assertEquals(
            "class A {\n  public:\n    void f() {\n    }\n  private:",
            typed("class A {\n  public:\n    void f() {\n    }\n    private:|"),
        )
    }

    @Test
    fun typingACaseLinesItUpWithTheOneAbove() {
        assertEquals(
            "switch (x) {\n    case 1:\n        a();\n        break;\n    case 2:",
            typed("switch (x) {\n    case 1:\n        a();\n        break;\n        case 2:|"),
        )
        assertEquals(
            "switch (x) {\ncase 1: {\n    a();\n}\ndefault:",
            typed("switch (x) {\ncase 1: {\n    a();\n}\n    default:|"),
        )
    }

    @Test
    fun theFirstCaseStaysWhereItWasTyped() {
        assertEquals("switch (x) {\n    case 1:", typed("switch (x) {\n    case 1:|"))
    }

    @Test
    fun aCaseIgnoresTheCasesOfAnInnerSwitch() {
        assertEquals(
            "switch (x) {\ncase 1:\n    switch (y) {\n    case 7:\n        break;\n    }\ncase 2:",
            typed("switch (x) {\ncase 1:\n    switch (y) {\n    case 7:\n        break;\n    }\n    case 2:|"),
        )
    }

    @Test
    fun typingAClosingBraceLinesItUpWithItsBlock() {
        assertEquals("  if (x) {\n    a();\n  }", typed("  if (x) {\n    a();\n    }|", two))
        assertEquals("f() {\n    { }\n}", typed("f() {\n    { }\n    }|"))
        assertEquals("    }", typed("    }|"))
    }

    @Test
    fun typingAnOpeningBraceUnderAnIfLinesItUp() {
        assertEquals("  if (a)\n  {", typed("  if (a)\n      {|"))
        assertEquals("  if (a)\n  {}", typed("  if (a)\n      {|}"))
        assertEquals("  x = 1;\n  {", typed("  x = 1;\n  {|"))
    }

    @Test
    fun typingInTheMiddleOfCodeChangesNothing() {
        assertEquals("f() {\n    a ? b :", typed("f() {\n    a ? b :|"))
        assertEquals("f() {\n    a = {1}", typed("f() {\n    a = {1}|"))
    }

    @Test
    fun jsonAndOtherBracketLanguagesOpenBlocks() {
        assertEquals("  \"a\": {\n    |\n  }", enter("  \"a\": {|}", two, IndentRules.BRACKETS))
        assertEquals("public:\n|", enter("public:|", two, IndentRules.BRACKETS))
    }

    @Test
    fun pythonIndentsAfterAColon() {
        assertEquals("def f(x):\n    |", enter("def f(x):|", four, IndentRules.PYTHON))
        assertEquals("if x:  # why\n    |", enter("if x:  # why|", four, IndentRules.PYTHON))
        assertEquals("    return x\n|", enter("    return x|", four, IndentRules.PYTHON))
        assertEquals("a = \"x:\"\n|", enter("a = \"x:\"|", four, IndentRules.PYTHON))
    }

    @Test
    fun makefileRecipesStartWithATab() {
        val tabs = Indent(4, tabs = true)
        assertEquals("all: main.o\n\t|", enter("all: main.o|", tabs, IndentRules.MAKE))
        assertEquals("\tcc -o x\n\t|", enter("\tcc -o x|", tabs, IndentRules.MAKE))
        assertEquals("CC := clang\n|", enter("CC := clang|", tabs, IndentRules.MAKE))
        assertEquals("X = a:b\n|", enter("X = a:b|", tabs, IndentRules.MAKE))
    }
}
