package io.nativeforge.feature.editor

import android.content.Context
import io.github.rosemoe.sora.langs.textmate.registry.FileProviderRegistry
import io.github.rosemoe.sora.langs.textmate.registry.GrammarRegistry
import io.github.rosemoe.sora.langs.textmate.registry.ThemeRegistry
import io.github.rosemoe.sora.langs.textmate.registry.model.GrammarDefinition
import io.github.rosemoe.sora.langs.textmate.registry.model.ThemeModel
import io.github.rosemoe.sora.langs.textmate.registry.provider.AssetsFileResolver
import io.github.rosemoe.sora.langs.textmate.registry.provider.FileResolver
import io.github.rosemoe.sora.langs.textmate.registry.reader.LanguageDefinitionReader
import org.eclipse.tm4e.core.registry.IThemeSource

/** Editor color themes bundled in `assets/textmate/themes` (VS Code theme format). */
enum class EditorTheme(val id: String, val displayName: String, val isDark: Boolean) {
    BLACK("nativeforge-black", "NativeForge Black", true),
    ONE_DARK("one-dark-pro", "One Dark Pro", true),
    DRACULA("dracula", "Dracula", true),
    MONOKAI("monokai", "Monokai", true),
    NORD("nord", "Nord", true),
    TOKYO_NIGHT("tokyo-night", "Tokyo Night", true),
    CATPPUCCIN_MOCHA("catppuccin-mocha", "Catppuccin Mocha", true),
    GRUVBOX_DARK("gruvbox-dark-medium", "Gruvbox Dark", true),
    GITHUB_DARK("github-dark-default", "GitHub Dark", true),
    SOLARIZED_DARK("solarized-dark", "Solarized Dark", true),
    AYU_DARK("ayu-dark", "Ayu Dark", true),
    NIGHT_OWL("night-owl", "Night Owl", true),
    DARK_PLUS("dark-plus", "Dark+ (VS Code)", true),
    GITHUB_DIMMED("github-dark-dimmed", "GitHub Dark Dimmed", true),
    GRUVBOX_DARK_HARD("gruvbox-dark-hard", "Gruvbox Dark Hard", true),
    CATPPUCCIN_MACCHIATO("catppuccin-macchiato", "Catppuccin Macchiato", true),
    CATPPUCCIN_FRAPPE("catppuccin-frappe", "Catppuccin Frappé", true),
    ROSE_PINE("rose-pine", "Rosé Pine", true),
    ROSE_PINE_MOON("rose-pine-moon", "Rosé Pine Moon", true),
    KANAGAWA_WAVE("kanagawa-wave", "Kanagawa Wave", true),
    KANAGAWA_DRAGON("kanagawa-dragon", "Kanagawa Dragon", true),
    EVERFOREST_DARK("everforest-dark", "Everforest Dark", true),
    PALENIGHT("material-theme-palenight", "Material Palenight", true),
    AYU_MIRAGE("ayu-mirage", "Ayu Mirage", true),
    HORIZON("horizon", "Horizon", true),
    POIMANDRES("poimandres", "Poimandres", true),
    SYNTHWAVE_84("synthwave-84", "Synthwave '84", true),
    VITESSE_DARK("vitesse-dark", "Vitesse Dark", true),
    VITESSE_BLACK("vitesse-black", "Vitesse Black", true),
    VESPER("vesper", "Vesper", true),
    MATERIAL("material-theme", "Material Theme", true),
    MATERIAL_OCEAN("material-theme-ocean", "Material Theme Ocean", true),
    MATERIAL_DARKER("material-theme-darker", "Material Theme Darker", true),
    GRUVBOX_DARK_SOFT("gruvbox-dark-soft", "Gruvbox Dark Soft", true),
    GITHUB_DARK_HIGH_CONTRAST("github-dark-high-contrast", "GitHub Dark High Contrast", true),
    DRACULA_SOFT("dracula-soft", "Dracula Soft", true),
    HOUSTON("houston", "Houston", true),
    ANDROMEDA("andromeeda", "Andromeda", true),
    LASERWAVE("laserwave", "LaserWave", true),
    GITHUB_LIGHT("github-light", "GitHub Light", false),
    ONE_LIGHT("one-light", "One Light", false),
    SOLARIZED_LIGHT("solarized-light", "Solarized Light", false),
    LIGHT_PLUS("light-plus", "Light+ (VS Code)", false),
    CATPPUCCIN_LATTE("catppuccin-latte", "Catppuccin Latte", false),
    ROSE_PINE_DAWN("rose-pine-dawn", "Rosé Pine Dawn", false),
    GRUVBOX_LIGHT("gruvbox-light-medium", "Gruvbox Light", false),
    EVERFOREST_LIGHT("everforest-light", "Everforest Light", false),
    VITESSE_LIGHT("vitesse-light", "Vitesse Light", false),
    NIGHT_OWL_LIGHT("night-owl-light", "Night Owl Light", false),
    MATERIAL_LIGHTER("material-theme-lighter", "Material Theme Lighter", false);

    val assetPath: String get() = "textmate/themes/$id.json"

    companion object {
        val DEFAULT = BLACK

        fun fromId(id: String?): EditorTheme = entries.firstOrNull { it.id == id || it.name == id } ?: DEFAULT
    }
}

/**
 * Registers the bundled grammars with Sora's TextMate registries. Grammars load on first use,
 * with the grammars they include ([GrammarDependencies]): opening a C file reads the C grammar,
 * not the 1.5 MB of every language. Themes also load on first use.
 */
object TextMateBootstrap {
    @Volatile private var initialized = false
    private var definitions: Map<String, GrammarDefinition> = emptyMap()
    private val loadedScopes = mutableSetOf<String>()
    private val loadedThemes = mutableSetOf<EditorTheme>()

    fun ensureInitialized(context: Context) {
        if (initialized) return
        initialize(AssetsFileResolver(context.applicationContext.assets))
    }

    /** [ensureInitialized] with any source of the asset files (tests read them from disk). */
    internal fun initialize(files: FileResolver) {
        synchronized(this) {
            if (initialized) return
            FileProviderRegistry.getInstance().addFileProvider(files)
            definitions = LanguageDefinitionReader.read("textmate/languages.json")
                .mapNotNull { definition -> definition.scopeName?.let { it to definition } }.toMap()
            initialized = true
        }
    }

    /** Registers the grammar of [scope] and the grammars it needs; call before creating its language. */
    fun ensureLanguage(scope: String) {
        synchronized(this) {
            val missing = GrammarDependencies.loadOrder(scope).filter { it !in loadedScopes && it in definitions }
            if (missing.isEmpty()) return
            GrammarRegistry.getInstance().loadGrammars(missing.map { definitions.getValue(it) })
            loadedScopes += missing
        }
    }

    fun applyTheme(theme: EditorTheme) {
        // GrammarRegistry starts listening for theme changes only when it is first created.
        // Grammars now load lazily, so in a fresh process the first editor sets its theme before
        // any grammar exists; create the registry first so it hears this theme. Otherwise the
        // first file opened after app start stays uncolored until the editor is attached again.
        GrammarRegistry.getInstance()
        synchronized(this) {
            if (theme !in loadedThemes) {
                val stream = FileProviderRegistry.getInstance().tryGetInputStream(theme.assetPath)
                    ?: error("Missing editor theme ${theme.assetPath}")
                ThemeRegistry.getInstance().loadTheme(
                    ThemeModel(IThemeSource.fromInputStream(stream, theme.assetPath, null), theme.id).apply {
                        isDark = theme.isDark
                    },
                )
                loadedThemes += theme
            }
        }
        ThemeRegistry.getInstance().setTheme(theme.id)
    }
}
