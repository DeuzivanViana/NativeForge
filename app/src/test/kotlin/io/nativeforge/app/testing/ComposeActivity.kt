package io.nativeforge.app.testing

import android.app.Application
import android.content.ComponentName
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.runtime.Composable
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.SemanticsNodeInteraction
import androidx.compose.ui.test.performSemanticsAction
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import org.robolectric.Shadows.shadowOf

/** Shows [content] in a plain activity, for tests that use `createEmptyComposeRule`. */
fun launchComposeActivity(content: @Composable () -> Unit): ComponentActivity {
    // The app's manifest has no plain ComponentActivity; register one for the test.
    val app = ApplicationProvider.getApplicationContext<Application>()
    shadowOf(app.packageManager).addActivityIfNotPresent(ComponentName(app, ComponentActivity::class.java))
    lateinit var activity: ComponentActivity
    ActivityScenario.launch(ComponentActivity::class.java).onActivity {
        activity = it
        it.setContent(content = content)
    }
    return activity
}

/**
 * Clicks through the node's click action. Robolectric does not deliver injected touches to the
 * contents of a Material `ModalBottomSheet`, so `performClick` does nothing there.
 */
fun SemanticsNodeInteraction.clickInSheet() = performSemanticsAction(SemanticsActions.OnClick)
