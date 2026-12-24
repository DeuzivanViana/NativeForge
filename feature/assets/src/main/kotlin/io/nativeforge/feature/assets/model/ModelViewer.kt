package io.nativeforge.feature.assets.model

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.viewinterop.AndroidView
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.MeshInspector
import io.nativeforge.core.assets.MeshReport
import io.nativeforge.core.assets.ModelLoader
import io.nativeforge.feature.assets.Loaded
import io.nativeforge.feature.assets.Message
import io.nativeforge.feature.assets.R
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File

/** 3D model with its materials, and the tools to examine it below. */
@Composable
internal fun ModelViewer(file: File) {
    val context = LocalContext.current
    val supported = remember { ModelSurfaceView.isSupported(context) }
    if (!supported) return Message(stringResource(R.string.assets_model_needs_gles3))
    val mesh by produceState<Loaded<Mesh>>(Loaded.Loading, file) {
        value = withContext(Dispatchers.IO) {
            runCatching { ModelLoader.load(file) }.fold({ Loaded.Ready(it) }, { Loaded.Failed(it.message ?: context.getString(R.string.assets_model_read_failed)) })
        }
    }
    when (val state = mesh) {
        Loaded.Loading -> Message(stringResource(R.string.assets_loading_model))
        is Loaded.Failed -> Message(state.message)
        is Loaded.Ready -> ModelStage(file, state.value)
    }
}

@Composable
private fun ModelStage(file: File, mesh: Mesh) {
    // Printing and CAD programs, where STL files come from, draw with Z up.
    var options by remember(mesh) { mutableStateOf(ModelViewOptions(zUp = file.extension.equals("stl", ignoreCase = true))) }
    var error by remember(mesh) { mutableStateOf<String?>(null) }
    var view by remember(mesh) { mutableStateOf<ModelSurfaceView?>(null) }
    val textures = remember(mesh) { mutableStateMapOf<Int, TextureStatus>() }
    // Measured apart: large models are on the screen before this is done.
    val report by produceState<MeshReport?>(null, mesh) {
        value = withContext(Dispatchers.Default) { runCatching { MeshInspector.inspect(mesh) }.getOrNull() }
    }
    error?.let { return Message(it) }
    Column(Modifier.fillMaxSize()) {
        Box(Modifier.weight(1f).fillMaxWidth()) {
            AndroidView(
                factory = { context ->
                    ModelSurfaceView(context, mesh, onTexture = { index, status -> textures[index] = status }, onError = { error = it }).also { view = it }
                },
                update = { it.setOptions(options) },
                modifier = Modifier.fillMaxSize(),
            )
        }
        ModelTools(
            mesh = mesh,
            report = report,
            textures = textures,
            options = options,
            onOptions = { options = it },
            onLook = { view?.look(it) },
            onReset = { view?.resetCamera() },
        )
    }
}
