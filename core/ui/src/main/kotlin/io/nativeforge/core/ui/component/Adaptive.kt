package io.nativeforge.core.ui.component

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.wrapContentWidth
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.max

/** Window widths where screens change their layout (Material's window size classes). */
object WindowWidths {
    /** Wider than a phone held upright: small tablets, foldables, phones on their side. */
    val Medium: Dp = 600.dp

    /** Room for two panes side by side: tablets on their side, large tablets upright. */
    val Expanded: Dp = 840.dp

    /** Widest a column of text and form fields gets before lines are too long to read comfortably. */
    val Readable: Dp = 720.dp
}

/**
 * Keeps a screen's content at most [maxWidth] wide and centred, so forms and lists don't stretch
 * across a tablet. Put it last in a chain that fills the width (after scroll and padding).
 */
fun Modifier.readableWidth(maxWidth: Dp = WindowWidths.Readable): Modifier =
    fillMaxWidth().wrapContentWidth(Alignment.CenterHorizontally).widthIn(max = maxWidth).fillMaxWidth()

/**
 * Side padding for a list that is [available] wide so that its items are at most [maxContent]
 * wide and centred, and never closer to the edge than [minimum]. Padding keeps the whole screen
 * scrollable, which a narrower list would not.
 */
fun centringPadding(available: Dp, maxContent: Dp, minimum: Dp): Dp = max(minimum, (available - maxContent) / 2)
