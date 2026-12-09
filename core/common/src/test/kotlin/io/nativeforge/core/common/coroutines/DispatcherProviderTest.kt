package io.nativeforge.core.common.coroutines

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlin.test.Test
import kotlin.test.assertSame

class DispatcherProviderTest {

    @Test
    fun `background work goes to io unless a provider has its own dispatcher`() {
        assertSame(Dispatchers.IO, DefaultDispatcherProvider.background)

        val test = StandardTestDispatcher()
        val provider = object : DispatcherProvider {
            override val io: CoroutineDispatcher = test
            override val default: CoroutineDispatcher = test
        }
        // Tests that swap io for a test dispatcher control background work too.
        assertSame(test, provider.background)
    }
}
