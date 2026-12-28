package io.nativeforge.core.ui.theme

import androidx.compose.ui.graphics.Color

/** Semantic colors for diagnostics, used by build output and the problems list. */
data class DiagnosticColors(val error: Color, val warning: Color, val note: Color, val success: Color)

/**
 * Colors of one app theme. Surfaces go from [background] (darkest in dark themes)
 * through [panel] and [raised] to [overlay], like VS Code's editor, side bar,
 * widget and menu colors.
 */
data class AppPalette(
    val isDark: Boolean,
    val background: Color,
    val panel: Color,
    val raised: Color,
    val overlay: Color,
    val border: Color,
    val text: Color,
    val textMuted: Color,
    val accent: Color,
    val onAccent: Color,
    val accentContainer: Color,
    val secondary: Color,
    val tertiary: Color,
    val error: Color,
    val warning: Color,
    val success: Color,
) {
    val diagnostics: DiagnosticColors get() = DiagnosticColors(error, warning, accent, success)
}

/**
 * App themes selectable in Settings. [editorThemeId] is the editor theme that
 * matches it, applied when the user picks this theme (and changeable afterwards).
 */
enum class AppTheme(val displayName: String, val editorThemeId: String, val palette: AppPalette) {
    BLACK(
        "Black", "nativeforge-black",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0A0A0A), raised = Color(0xFF141414), overlay = Color(0xFF1E1E1E),
            border = Color(0xFF262626), text = Color(0xFFE6E6E6), textMuted = Color(0xFF8C8C8C),
            accent = Color(0xFF61AFEF), onAccent = Color(0xFF000000), accentContainer = Color(0xFF0F2A40),
            secondary = Color(0xFFC678DD), tertiary = Color(0xFF98C379),
            error = Color(0xFFE06C75), warning = Color(0xFFE5C07B), success = Color(0xFF98C379),
        ),
    ),
    ONE_DARK(
        "One Dark", "one-dark-pro",
        AppPalette(
            isDark = true,
            background = Color(0xFF282C34), panel = Color(0xFF21252B), raised = Color(0xFF2C313A), overlay = Color(0xFF353B45),
            border = Color(0xFF181A1F), text = Color(0xFFD7DAE0), textMuted = Color(0xFF8B929E),
            accent = Color(0xFF61AFEF), onAccent = Color(0xFF1B1F27), accentContainer = Color(0xFF2B4A66),
            secondary = Color(0xFFC678DD), tertiary = Color(0xFF98C379),
            error = Color(0xFFE06C75), warning = Color(0xFFE5C07B), success = Color(0xFF98C379),
        ),
    ),
    DRACULA(
        "Dracula", "dracula",
        AppPalette(
            isDark = true,
            background = Color(0xFF282A36), panel = Color(0xFF21222C), raised = Color(0xFF343746), overlay = Color(0xFF424450),
            border = Color(0xFF191A21), text = Color(0xFFF8F8F2), textMuted = Color(0xFF9EA3BF),
            accent = Color(0xFFBD93F9), onAccent = Color(0xFF21222C), accentContainer = Color(0xFF44385E),
            secondary = Color(0xFFFF79C6), tertiary = Color(0xFF50FA7B),
            error = Color(0xFFFF5555), warning = Color(0xFFF1FA8C), success = Color(0xFF50FA7B),
        ),
    ),
    MONOKAI(
        "Monokai", "monokai",
        AppPalette(
            isDark = true,
            background = Color(0xFF272822), panel = Color(0xFF1E1F1C), raised = Color(0xFF34352F), overlay = Color(0xFF414339),
            border = Color(0xFF171814), text = Color(0xFFF8F8F2), textMuted = Color(0xFF90908A),
            accent = Color(0xFFA6E22E), onAccent = Color(0xFF1E1F1C), accentContainer = Color(0xFF3B4A1A),
            secondary = Color(0xFFF92672), tertiary = Color(0xFF66D9EF),
            error = Color(0xFFF92672), warning = Color(0xFFE6DB74), success = Color(0xFFA6E22E),
        ),
    ),
    NORD(
        "Nord", "nord",
        AppPalette(
            isDark = true,
            background = Color(0xFF2E3440), panel = Color(0xFF272C36), raised = Color(0xFF3B4252), overlay = Color(0xFF434C5E),
            border = Color(0xFF222730), text = Color(0xFFECEFF4), textMuted = Color(0xFF9BA3B4),
            accent = Color(0xFF88C0D0), onAccent = Color(0xFF2E3440), accentContainer = Color(0xFF3B5563),
            secondary = Color(0xFFB48EAD), tertiary = Color(0xFFA3BE8C),
            error = Color(0xFFBF616A), warning = Color(0xFFEBCB8B), success = Color(0xFFA3BE8C),
        ),
    ),
    TOKYO_NIGHT(
        "Tokyo Night", "tokyo-night",
        AppPalette(
            isDark = true,
            background = Color(0xFF1A1B26), panel = Color(0xFF16161E), raised = Color(0xFF232433), overlay = Color(0xFF2F3149),
            border = Color(0xFF101014), text = Color(0xFFC0CAF5), textMuted = Color(0xFF787C99),
            accent = Color(0xFF7AA2F7), onAccent = Color(0xFF16161E), accentContainer = Color(0xFF2A3A63),
            secondary = Color(0xFFBB9AF7), tertiary = Color(0xFF9ECE6A),
            error = Color(0xFFF7768E), warning = Color(0xFFE0AF68), success = Color(0xFF9ECE6A),
        ),
    ),
    CATPPUCCIN(
        "Catppuccin Mocha", "catppuccin-mocha",
        AppPalette(
            isDark = true,
            background = Color(0xFF1E1E2E), panel = Color(0xFF181825), raised = Color(0xFF313244), overlay = Color(0xFF45475A),
            border = Color(0xFF11111B), text = Color(0xFFCDD6F4), textMuted = Color(0xFF9399B2),
            accent = Color(0xFFCBA6F7), onAccent = Color(0xFF1E1E2E), accentContainer = Color(0xFF45385F),
            secondary = Color(0xFFF5C2E7), tertiary = Color(0xFFA6E3A1),
            error = Color(0xFFF38BA8), warning = Color(0xFFF9E2AF), success = Color(0xFFA6E3A1),
        ),
    ),
    GRUVBOX(
        "Gruvbox Dark", "gruvbox-dark-medium",
        AppPalette(
            isDark = true,
            background = Color(0xFF282828), panel = Color(0xFF1D2021), raised = Color(0xFF32302F), overlay = Color(0xFF3C3836),
            border = Color(0xFF141617), text = Color(0xFFEBDBB2), textMuted = Color(0xFFA89984),
            accent = Color(0xFFFABD2F), onAccent = Color(0xFF1D2021), accentContainer = Color(0xFF5A4A1C),
            secondary = Color(0xFFD3869B), tertiary = Color(0xFFB8BB26),
            error = Color(0xFFFB4934), warning = Color(0xFFFABD2F), success = Color(0xFFB8BB26),
        ),
    ),
    SOLARIZED_DARK(
        "Solarized Dark", "solarized-dark",
        AppPalette(
            isDark = true,
            background = Color(0xFF002B36), panel = Color(0xFF00212B), raised = Color(0xFF073642), overlay = Color(0xFF0B4452),
            border = Color(0xFF001A21), text = Color(0xFFEEE8D5), textMuted = Color(0xFF93A1A1),
            accent = Color(0xFF268BD2), onAccent = Color(0xFFFDF6E3), accentContainer = Color(0xFF0E4A6E),
            secondary = Color(0xFFD33682), tertiary = Color(0xFF859900),
            error = Color(0xFFDC322F), warning = Color(0xFFB58900), success = Color(0xFF859900),
        ),
    ),
    DARK_PLUS(
        "Dark+", "dark-plus",
        AppPalette(
            isDark = true,
            background = Color(0xFF1E1E1E), panel = Color(0xFF181818), raised = Color(0xFF252526), overlay = Color(0xFF2D2D30),
            border = Color(0xFF2B2B2B), text = Color(0xFFD4D4D4), textMuted = Color(0xFF9D9D9D),
            accent = Color(0xFF3794FF), onAccent = Color(0xFF000000), accentContainer = Color(0xFF094771),
            secondary = Color(0xFFC586C0), tertiary = Color(0xFF4EC9B0),
            error = Color(0xFFF14C4C), warning = Color(0xFFCCA700), success = Color(0xFF89D185),
        ),
    ),
    GITHUB_DARK(
        "GitHub Dark", "github-dark-default",
        AppPalette(
            isDark = true,
            background = Color(0xFF0D1117), panel = Color(0xFF010409), raised = Color(0xFF161B22), overlay = Color(0xFF21262D),
            border = Color(0xFF30363D), text = Color(0xFFE6EDF3), textMuted = Color(0xFF8B949E),
            accent = Color(0xFF58A6FF), onAccent = Color(0xFF0D1117), accentContainer = Color(0xFF16304F),
            secondary = Color(0xFFD2A8FF), tertiary = Color(0xFF7EE787),
            error = Color(0xFFFF7B72), warning = Color(0xFFD29922), success = Color(0xFF3FB950),
        ),
    ),
    GITHUB_DIMMED(
        "GitHub Dimmed", "github-dark-dimmed",
        AppPalette(
            isDark = true,
            background = Color(0xFF22272E), panel = Color(0xFF1C2128), raised = Color(0xFF2D333B), overlay = Color(0xFF373E47),
            border = Color(0xFF444C56), text = Color(0xFFADBAC7), textMuted = Color(0xFF8D96A0),
            accent = Color(0xFF539BF5), onAccent = Color(0xFF1C2128), accentContainer = Color(0xFF263C5A),
            secondary = Color(0xFFDCBDFB), tertiary = Color(0xFF8DDB8C),
            error = Color(0xFFF47067), warning = Color(0xFFC69026), success = Color(0xFF57AB5A),
        ),
    ),
    GRUVBOX_HARD(
        "Gruvbox Hard", "gruvbox-dark-hard",
        AppPalette(
            isDark = true,
            background = Color(0xFF1D2021), panel = Color(0xFF141617), raised = Color(0xFF282828), overlay = Color(0xFF3C3836),
            border = Color(0xFF32302F), text = Color(0xFFEBDBB2), textMuted = Color(0xFFA89984),
            accent = Color(0xFF83A598), onAccent = Color(0xFF1D2021), accentContainer = Color(0xFF2E4246),
            secondary = Color(0xFFD3869B), tertiary = Color(0xFFB8BB26),
            error = Color(0xFFFB4934), warning = Color(0xFFFABD2F), success = Color(0xFFB8BB26),
        ),
    ),
    CATPPUCCIN_MACCHIATO(
        "Catppuccin Macchiato", "catppuccin-macchiato",
        AppPalette(
            isDark = true,
            background = Color(0xFF24273A), panel = Color(0xFF1E2030), raised = Color(0xFF363A4F), overlay = Color(0xFF494D64),
            border = Color(0xFF181926), text = Color(0xFFCAD3F5), textMuted = Color(0xFF939AB7),
            accent = Color(0xFFC6A0F6), onAccent = Color(0xFF24273A), accentContainer = Color(0xFF4A3F66),
            secondary = Color(0xFFF5BDE6), tertiary = Color(0xFFA6DA95),
            error = Color(0xFFED8796), warning = Color(0xFFEED49F), success = Color(0xFFA6DA95),
        ),
    ),
    CATPPUCCIN_FRAPPE(
        "Catppuccin Frappé", "catppuccin-frappe",
        AppPalette(
            isDark = true,
            background = Color(0xFF303446), panel = Color(0xFF292C3C), raised = Color(0xFF414559), overlay = Color(0xFF51576D),
            border = Color(0xFF232634), text = Color(0xFFC6D0F5), textMuted = Color(0xFF949CBB),
            accent = Color(0xFFCA9EE6), onAccent = Color(0xFF303446), accentContainer = Color(0xFF55466B),
            secondary = Color(0xFFF4B8E4), tertiary = Color(0xFFA6D189),
            error = Color(0xFFE78284), warning = Color(0xFFE5C890), success = Color(0xFFA6D189),
        ),
    ),
    ROSE_PINE(
        "Rosé Pine", "rose-pine",
        AppPalette(
            isDark = true,
            background = Color(0xFF191724), panel = Color(0xFF1F1D2E), raised = Color(0xFF26233A), overlay = Color(0xFF403D52),
            border = Color(0xFF2A273F), text = Color(0xFFE0DEF4), textMuted = Color(0xFF908CAA),
            accent = Color(0xFFC4A7E7), onAccent = Color(0xFF191724), accentContainer = Color(0xFF403D52),
            secondary = Color(0xFFEBBCBA), tertiary = Color(0xFF9CCFD8),
            error = Color(0xFFEB6F92), warning = Color(0xFFF6C177), success = Color(0xFF9CCFD8),
        ),
    ),
    ROSE_PINE_MOON(
        "Rosé Pine Moon", "rose-pine-moon",
        AppPalette(
            isDark = true,
            background = Color(0xFF232136), panel = Color(0xFF2A273F), raised = Color(0xFF393552), overlay = Color(0xFF44415A),
            border = Color(0xFF1E1C2E), text = Color(0xFFE0DEF4), textMuted = Color(0xFF908CAA),
            accent = Color(0xFFC4A7E7), onAccent = Color(0xFF232136), accentContainer = Color(0xFF4A4565),
            secondary = Color(0xFFEA9A97), tertiary = Color(0xFF9CCFD8),
            error = Color(0xFFEB6F92), warning = Color(0xFFF6C177), success = Color(0xFF9CCFD8),
        ),
    ),
    KANAGAWA(
        "Kanagawa Wave", "kanagawa-wave",
        AppPalette(
            isDark = true,
            background = Color(0xFF1F1F28), panel = Color(0xFF16161D), raised = Color(0xFF2A2A37), overlay = Color(0xFF363646),
            border = Color(0xFF2A2A37), text = Color(0xFFDCD7BA), textMuted = Color(0xFF938AA9),
            accent = Color(0xFF7E9CD8), onAccent = Color(0xFF16161D), accentContainer = Color(0xFF2D4F67),
            secondary = Color(0xFF957FB8), tertiary = Color(0xFF98BB6C),
            error = Color(0xFFFF5D62), warning = Color(0xFFFF9E3B), success = Color(0xFF98BB6C),
        ),
    ),
    KANAGAWA_DRAGON(
        "Kanagawa Dragon", "kanagawa-dragon",
        AppPalette(
            isDark = true,
            background = Color(0xFF181616), panel = Color(0xFF0D0C0C), raised = Color(0xFF282727), overlay = Color(0xFF393836),
            border = Color(0xFF1D1C19), text = Color(0xFFC5C9C5), textMuted = Color(0xFFA6A69C),
            accent = Color(0xFF8BA4B0), onAccent = Color(0xFF0D0C0C), accentContainer = Color(0xFF2D4F67),
            secondary = Color(0xFF8992A7), tertiary = Color(0xFF87A987),
            error = Color(0xFFC4746E), warning = Color(0xFFC4B28A), success = Color(0xFF87A987),
        ),
    ),
    EVERFOREST(
        "Everforest Dark", "everforest-dark",
        AppPalette(
            isDark = true,
            background = Color(0xFF2D353B), panel = Color(0xFF232A2E), raised = Color(0xFF343F44), overlay = Color(0xFF3D484D),
            border = Color(0xFF1E2326), text = Color(0xFFD3C6AA), textMuted = Color(0xFF9DA9A0),
            accent = Color(0xFFA7C080), onAccent = Color(0xFF2D353B), accentContainer = Color(0xFF425047),
            secondary = Color(0xFFD699B6), tertiary = Color(0xFF83C092),
            error = Color(0xFFE67E80), warning = Color(0xFFDBBC7F), success = Color(0xFFA7C080),
        ),
    ),
    PALENIGHT(
        "Material Palenight", "material-theme-palenight",
        AppPalette(
            isDark = true,
            background = Color(0xFF292D3E), panel = Color(0xFF232635), raised = Color(0xFF32374D), overlay = Color(0xFF3A3F58),
            border = Color(0xFF1F2233), text = Color(0xFFBABED8), textMuted = Color(0xFF8A90B5),
            accent = Color(0xFF82AAFF), onAccent = Color(0xFF292D3E), accentContainer = Color(0xFF3C4366),
            secondary = Color(0xFFC792EA), tertiary = Color(0xFFC3E88D),
            error = Color(0xFFF07178), warning = Color(0xFFFFCB6B), success = Color(0xFFC3E88D),
        ),
    ),
    AYU_DARK(
        "Ayu Dark", "ayu-dark",
        AppPalette(
            isDark = true,
            background = Color(0xFF10141C), panel = Color(0xFF0D1017), raised = Color(0xFF141821), overlay = Color(0xFF1C212B),
            border = Color(0xFF1B1F29), text = Color(0xFFBFBDB6), textMuted = Color(0xFF7A8293),
            accent = Color(0xFFE6B450), onAccent = Color(0xFF0D1017), accentContainer = Color(0xFF3D3420),
            secondary = Color(0xFFFF8F40), tertiary = Color(0xFFAAD94C),
            error = Color(0xFFD95757), warning = Color(0xFFFFB454), success = Color(0xFF70BF56),
        ),
    ),
    AYU_MIRAGE(
        "Ayu Mirage", "ayu-mirage",
        AppPalette(
            isDark = true,
            background = Color(0xFF242936), panel = Color(0xFF1F2430), raised = Color(0xFF282E3B), overlay = Color(0xFF323A4C),
            border = Color(0xFF171B24), text = Color(0xFFCCCAC2), textMuted = Color(0xFF8A9199),
            accent = Color(0xFFFFCC66), onAccent = Color(0xFF1F2430), accentContainer = Color(0xFF4A4330),
            secondary = Color(0xFFFFA659), tertiary = Color(0xFFD5FF80),
            error = Color(0xFFFF6666), warning = Color(0xFFFFD173), success = Color(0xFF87D96C),
        ),
    ),
    NIGHT_OWL(
        "Night Owl", "night-owl",
        AppPalette(
            isDark = true,
            background = Color(0xFF011627), panel = Color(0xFF01111D), raised = Color(0xFF0B2942), overlay = Color(0xFF13344F),
            border = Color(0xFF122D42), text = Color(0xFFD6DEEB), textMuted = Color(0xFF809AB0),
            accent = Color(0xFF82AAFF), onAccent = Color(0xFF011627), accentContainer = Color(0xFF1D3B53),
            secondary = Color(0xFFC792EA), tertiary = Color(0xFFADDB67),
            error = Color(0xFFEF5350), warning = Color(0xFFFFCB6B), success = Color(0xFFC5E478),
        ),
    ),
    HORIZON(
        "Horizon", "horizon",
        AppPalette(
            isDark = true,
            background = Color(0xFF1C1E26), panel = Color(0xFF16161C), raised = Color(0xFF232530), overlay = Color(0xFF2E303E),
            border = Color(0xFF2E303E), text = Color(0xFFD5D8DA), textMuted = Color(0xFF8C8FA8),
            accent = Color(0xFFE95378), onAccent = Color(0xFF1C1E26), accentContainer = Color(0xFF4A2433),
            secondary = Color(0xFFB877DB), tertiary = Color(0xFFFAB795),
            error = Color(0xFFF43E5C), warning = Color(0xFFFAC29A), success = Color(0xFF27D797),
        ),
    ),
    POIMANDRES(
        "Poimandres", "poimandres",
        AppPalette(
            isDark = true,
            background = Color(0xFF1B1E28), panel = Color(0xFF171922), raised = Color(0xFF252B37), overlay = Color(0xFF303340),
            border = Color(0xFF12141C), text = Color(0xFFA6ACCD), textMuted = Color(0xFF7F86A8),
            accent = Color(0xFF5DE4C7), onAccent = Color(0xFF1B1E28), accentContainer = Color(0xFF25403F),
            secondary = Color(0xFFADD7FF), tertiary = Color(0xFFFFFAC2),
            error = Color(0xFFD0679D), warning = Color(0xFFFFFAC2), success = Color(0xFF5DE4C7),
        ),
    ),
    SYNTHWAVE_84(
        "Synthwave '84", "synthwave-84",
        AppPalette(
            isDark = true,
            background = Color(0xFF262335), panel = Color(0xFF241B2F), raised = Color(0xFF2A2139), overlay = Color(0xFF34294F),
            border = Color(0xFF171520), text = Color(0xFFF0EFF5), textMuted = Color(0xFF9097C6),
            accent = Color(0xFFFF7EDB), onAccent = Color(0xFF262335), accentContainer = Color(0xFF463465),
            secondary = Color(0xFF36F9F6), tertiary = Color(0xFF72F1B8),
            error = Color(0xFFFE4450), warning = Color(0xFFFEDE5D), success = Color(0xFF72F1B8),
        ),
    ),
    VITESSE_DARK(
        "Vitesse Dark", "vitesse-dark",
        AppPalette(
            isDark = true,
            background = Color(0xFF121212), panel = Color(0xFF0E0E0E), raised = Color(0xFF1A1A1A), overlay = Color(0xFF242424),
            border = Color(0xFF222222), text = Color(0xFFDBD7CA), textMuted = Color(0xFF959490),
            accent = Color(0xFF4D9375), onAccent = Color(0xFF121212), accentContainer = Color(0xFF1F3329),
            secondary = Color(0xFFC98A7D), tertiary = Color(0xFF80A665),
            error = Color(0xFFCB7676), warning = Color(0xFFD4976C), success = Color(0xFF4D9375),
        ),
    ),
    VITESSE_BLACK(
        "Vitesse Black", "vitesse-black",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF080808), raised = Color(0xFF121212), overlay = Color(0xFF1E1E1E),
            border = Color(0xFF191919), text = Color(0xFFDBD7CA), textMuted = Color(0xFF959490),
            accent = Color(0xFF4D9375), onAccent = Color(0xFF000000), accentContainer = Color(0xFF1A2E24),
            secondary = Color(0xFFC98A7D), tertiary = Color(0xFF80A665),
            error = Color(0xFFCB7676), warning = Color(0xFFD4976C), success = Color(0xFF4D9375),
        ),
    ),
    VESPER(
        "Vesper", "vesper",
        AppPalette(
            isDark = true,
            background = Color(0xFF101010), panel = Color(0xFF0A0A0A), raised = Color(0xFF1C1C1C), overlay = Color(0xFF282828),
            border = Color(0xFF232323), text = Color(0xFFF0F0F0), textMuted = Color(0xFFA0A0A0),
            accent = Color(0xFFFFC799), onAccent = Color(0xFF101010), accentContainer = Color(0xFF3D3024),
            secondary = Color(0xFF99FFE4), tertiary = Color(0xFFFFCFA8),
            error = Color(0xFFFF8080), warning = Color(0xFFFFC799), success = Color(0xFF99FFE4),
        ),
    ),
    MATERIAL(
        "Material", "material-theme",
        AppPalette(
            isDark = true,
            background = Color(0xFF263238), panel = Color(0xFF1E272C), raised = Color(0xFF2E3C43), overlay = Color(0xFF37474F),
            border = Color(0xFF1A2327), text = Color(0xFFEEFFFF), textMuted = Color(0xFF8FA6B0),
            accent = Color(0xFF80CBC4), onAccent = Color(0xFF263238), accentContainer = Color(0xFF2B4B4A),
            secondary = Color(0xFFC792EA), tertiary = Color(0xFFC3E88D),
            error = Color(0xFFF07178), warning = Color(0xFFFFCB6B), success = Color(0xFFC3E88D),
        ),
    ),
    MATERIAL_OCEAN(
        "Material Ocean", "material-theme-ocean",
        AppPalette(
            isDark = true,
            background = Color(0xFF0F111A), panel = Color(0xFF090B10), raised = Color(0xFF1A1C25), overlay = Color(0xFF232634),
            border = Color(0xFF1F2233), text = Color(0xFFBABED8), textMuted = Color(0xFF7E86B0),
            accent = Color(0xFF82AAFF), onAccent = Color(0xFF0F111A), accentContainer = Color(0xFF1F2D4F),
            secondary = Color(0xFFC792EA), tertiary = Color(0xFFC3E88D),
            error = Color(0xFFF07178), warning = Color(0xFFFFCB6B), success = Color(0xFFC3E88D),
        ),
    ),
    MATERIAL_DARKER(
        "Material Darker", "material-theme-darker",
        AppPalette(
            isDark = true,
            background = Color(0xFF212121), panel = Color(0xFF1A1A1A), raised = Color(0xFF2A2A2A), overlay = Color(0xFF333333),
            border = Color(0xFF292929), text = Color(0xFFEEFFFF), textMuted = Color(0xFF8F8F8F),
            accent = Color(0xFFFF9800), onAccent = Color(0xFF212121), accentContainer = Color(0xFF4A3518),
            secondary = Color(0xFFC792EA), tertiary = Color(0xFFC3E88D),
            error = Color(0xFFF07178), warning = Color(0xFFFFCB6B), success = Color(0xFFC3E88D),
        ),
    ),
    GRUVBOX_SOFT(
        "Gruvbox Soft", "gruvbox-dark-soft",
        AppPalette(
            isDark = true,
            background = Color(0xFF32302F), panel = Color(0xFF282828), raised = Color(0xFF3C3836), overlay = Color(0xFF504945),
            border = Color(0xFF1D2021), text = Color(0xFFEBDBB2), textMuted = Color(0xFFA89984),
            accent = Color(0xFF8EC07C), onAccent = Color(0xFF282828), accentContainer = Color(0xFF3E4A36),
            secondary = Color(0xFFD3869B), tertiary = Color(0xFFFE8019),
            error = Color(0xFFFB4934), warning = Color(0xFFFABD2F), success = Color(0xFFB8BB26),
        ),
    ),
    GITHUB_HIGH_CONTRAST(
        "GitHub High Contrast", "github-dark-high-contrast",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0C10), panel = Color(0xFF010409), raised = Color(0xFF272B33), overlay = Color(0xFF343A45),
            border = Color(0xFF7A828E), text = Color(0xFFF0F3F6), textMuted = Color(0xFF9EA7B3),
            accent = Color(0xFF71B7FF), onAccent = Color(0xFF0A0C10), accentContainer = Color(0xFF1B3A5C),
            secondary = Color(0xFFCB9EFF), tertiary = Color(0xFF26CD4D),
            error = Color(0xFFFF9492), warning = Color(0xFFF0B72F), success = Color(0xFF26CD4D),
        ),
    ),
    DRACULA_SOFT(
        "Dracula Soft", "dracula-soft",
        AppPalette(
            isDark = true,
            background = Color(0xFF282A36), panel = Color(0xFF222430), raised = Color(0xFF343746), overlay = Color(0xFF424450),
            border = Color(0xFF191A21), text = Color(0xFFF6F6F4), textMuted = Color(0xFFA3A6BF),
            accent = Color(0xFFBF9EEE), onAccent = Color(0xFF21222C), accentContainer = Color(0xFF46395F),
            secondary = Color(0xFFF286C4), tertiary = Color(0xFF62E884),
            error = Color(0xFFEE6666), warning = Color(0xFFE7EE98), success = Color(0xFF62E884),
        ),
    ),
    HOUSTON(
        "Houston", "houston",
        AppPalette(
            isDark = true,
            background = Color(0xFF17191E), panel = Color(0xFF111317), raised = Color(0xFF23262D), overlay = Color(0xFF343841),
            border = Color(0xFF0B0C0F), text = Color(0xFFEEF0F9), textMuted = Color(0xFF8B92A6),
            accent = Color(0xFF4BF3C8), onAccent = Color(0xFF17191E), accentContainer = Color(0xFF1D4740),
            secondary = Color(0xFFACAFFF), tertiary = Color(0xFF54B9FF),
            error = Color(0xFFF4587E), warning = Color(0xFFFBC23B), success = Color(0xFF4BF3C8),
        ),
    ),
    ANDROMEDA(
        "Andromeda", "andromeeda",
        AppPalette(
            isDark = true,
            background = Color(0xFF23262E), panel = Color(0xFF1B1D23), raised = Color(0xFF2B2F38), overlay = Color(0xFF363A45),
            border = Color(0xFF15171C), text = Color(0xFFD5CED9), textMuted = Color(0xFF8F8A99),
            accent = Color(0xFF00E8C6), onAccent = Color(0xFF1B1D23), accentContainer = Color(0xFF154A45),
            secondary = Color(0xFFC74DED), tertiary = Color(0xFFFFE66D),
            error = Color(0xFFEE5D43), warning = Color(0xFFF39C12), success = Color(0xFF96E072),
        ),
    ),
    LASERWAVE(
        "LaserWave", "laserwave",
        AppPalette(
            isDark = true,
            background = Color(0xFF27212E), panel = Color(0xFF1F1A24), raised = Color(0xFF322A3B), overlay = Color(0xFF3D3448),
            border = Color(0xFF1A161F), text = Color(0xFFFFFFFF), textMuted = Color(0xFF9D93A8),
            accent = Color(0xFFEB64B9), onAccent = Color(0xFF27212E), accentContainer = Color(0xFF512649),
            secondary = Color(0xFF40B4C4), tertiary = Color(0xFF74DFC4),
            error = Color(0xFFFF3E7B), warning = Color(0xFFFFE261), success = Color(0xFF74DFC4),
        ),
    ),
    CORE(
        "Core", "core-theme",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0A0A), panel = Color(0xFF111213), raised = Color(0xFF17181A), overlay = Color(0xFF1E2023),
            border = Color(0xFF1C1E21), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF80CBC4), onAccent = Color(0xFF0A0A0A), accentContainer = Color(0xFF283A38),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_BLACK(
        "Core Black", "core-theme-black",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0C0D0E), raised = Color(0xFF131416), overlay = Color(0xFF1A1C1F),
            border = Color(0xFF17181B), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF80CBC4), onAccent = Color(0xFF000000), accentContainer = Color(0xFF203331),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_MIDNIGHT(
        "Core Midnight", "core-theme-midnight",
        AppPalette(
            isDark = true,
            background = Color(0xFF090C11), panel = Color(0xFF0E131C), raised = Color(0xFF131824), overlay = Color(0xFF18202F),
            border = Color(0xFF171E2C), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF7FB4CA), onAccent = Color(0xFF090C11), accentContainer = Color(0xFF26363F),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_OCEAN(
        "Core Ocean", "core-theme-ocean",
        AppPalette(
            isDark = true,
            background = Color(0xFF070E11), panel = Color(0xFF0C181C), raised = Color(0xFF102025), overlay = Color(0xFF152930),
            border = Color(0xFF13272D), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF6FC2C6), onAccent = Color(0xFF070E11), accentContainer = Color(0xFF213B3E),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_FOREST(
        "Core Forest", "core-theme-forest",
        AppPalette(
            isDark = true,
            background = Color(0xFF090F0C), panel = Color(0xFF101914), raised = Color(0xFF14201A), overlay = Color(0xFF1B2A22),
            border = Color(0xFF192720), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF8FC2A2), onAccent = Color(0xFF090F0C), accentContainer = Color(0xFF2A3C32),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_MOSS(
        "Core Moss", "core-theme-moss",
        AppPalette(
            isDark = true,
            background = Color(0xFF0E0F0A), panel = Color(0xFF171811), raised = Color(0xFF1D2016), overlay = Color(0xFF26291D),
            border = Color(0xFF24271B), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFFB5C27A), onAccent = Color(0xFF0E0F0A), accentContainer = Color(0xFF383C26),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_MOCHA(
        "Core Mocha", "core-theme-mocha",
        AppPalette(
            isDark = true,
            background = Color(0xFF100D0A), panel = Color(0xFF191511), raised = Color(0xFF211B16), overlay = Color(0xFF2B231C),
            border = Color(0xFF28211B), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFFD8A657), onAccent = Color(0xFF100D0A), accentContainer = Color(0xFF42331D),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_ROSE(
        "Core Rose", "core-theme-rose",
        AppPalette(
            isDark = true,
            background = Color(0xFF0F0A0B), panel = Color(0xFF191113), raised = Color(0xFF201518), overlay = Color(0xFF2A1C1F),
            border = Color(0xFF271A1D), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFFD6909F), onAccent = Color(0xFF0F0A0B), accentContainer = Color(0xFF412C30),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_PLUM(
        "Core Plum", "core-theme-plum",
        AppPalette(
            isDark = true,
            background = Color(0xFF0D0A0F), panel = Color(0xFF161019), raised = Color(0xFF1D1521), overlay = Color(0xFF251B2B),
            border = Color(0xFF231928), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFFB49CD6), onAccent = Color(0xFF0D0A0F), accentContainer = Color(0xFF372E41),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_DUSK(
        "Core Dusk", "core-theme-dusk",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0A12), panel = Color(0xFF10101C), raised = Color(0xFF141424), overlay = Color(0xFF1A1A2F),
            border = Color(0xFF19192C), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF9AA5E6), onAccent = Color(0xFF0A0A12), accentContainer = Color(0xFF2E3147),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_SLATE(
        "Core Slate", "core-theme-slate",
        AppPalette(
            isDark = true,
            background = Color(0xFF14161A), panel = Color(0xFF1B1E23), raised = Color(0xFF20242A), overlay = Color(0xFF272C33),
            border = Color(0xFF252A31), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF8EB3CF), onAccent = Color(0xFF14161A), accentContainer = Color(0xFF323D47),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_GRAPHITE(
        "Core Graphite", "core-theme-graphite",
        AppPalette(
            isDark = true,
            background = Color(0xFF191919), panel = Color(0xFF212121), raised = Color(0xFF282828), overlay = Color(0xFF303030),
            border = Color(0xFF2D2D2D), text = Color(0xFFD9D9D9), textMuted = Color(0xFF85868C),
            accent = Color(0xFF80CBC4), onAccent = Color(0xFF191919), accentContainer = Color(0xFF334644),
            secondary = Color(0xFFA178C4), tertiary = Color(0xFFA3C679),
            error = Color(0xFFC85E60), warning = Color(0xFFD5B05F), success = Color(0xFFA3C679),
        ),
    ),
    CORE_ONYX(
        "Core Onyx", "core-theme-onyx",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0C0C0C), raised = Color(0xFF131313), overlay = Color(0xFF1B1B1B),
            border = Color(0xFF161616), text = Color(0xFFDCDCDC), textMuted = Color(0xFF8A8A8A),
            accent = Color(0xFFA9B7C6), onAccent = Color(0xFF000000), accentContainer = Color(0xFF2A2E32),
            secondary = Color(0xFFA797C2), tertiary = Color(0xFF9DB898),
            error = Color(0xFFC9A3A3), warning = Color(0xFFCDBD8C), success = Color(0xFF9DB898),
        ),
    ),
    CORE_AURORA(
        "Core Aurora", "core-theme-aurora",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF070E11), raised = Color(0xFF0B161B), overlay = Color(0xFF101E25),
            border = Color(0xFF0D191E), text = Color(0xFFDDE4E8), textMuted = Color(0xFF7E8D95),
            accent = Color(0xFF7FD8C6), onAccent = Color(0xFF000000), accentContainer = Color(0xFF203632),
            secondary = Color(0xFFB79CF2), tertiary = Color(0xFF97E0A8),
            error = Color(0xFFF0A3C0), warning = Color(0xFFE9D48C), success = Color(0xFF97E0A8),
        ),
    ),
    CORE_GLACIER(
        "Core Glacier", "core-theme-glacier",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF070B11), raised = Color(0xFF0B121C), overlay = Color(0xFF0F1927),
            border = Color(0xFF0C141F), text = Color(0xFFDCE6F0), textMuted = Color(0xFF7E8A95),
            accent = Color(0xFF8CC8F0), onAccent = Color(0xFF000000), accentContainer = Color(0xFF23323C),
            secondary = Color(0xFF9AA6F0), tertiary = Color(0xFFC2E2B2),
            error = Color(0xFFB5C6E0), warning = Color(0xFF9FE3DC), success = Color(0xFFC2E2B2),
        ),
    ),
    CORE_JADE(
        "Core Jade", "core-theme-jade",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF08100D), raised = Color(0xFF0C1A14), overlay = Color(0xFF11241C),
            border = Color(0xFF0E1D17), text = Color(0xFFDDE6E0), textMuted = Color(0xFF7E9586),
            accent = Color(0xFF6CCBA2), onAccent = Color(0xFF000000), accentContainer = Color(0xFF1B3328),
            secondary = Color(0xFF9DB8E8), tertiary = Color(0xFFADD67C),
            error = Color(0xFFD9BA78), warning = Color(0xFFE6D08E), success = Color(0xFFADD67C),
        ),
    ),
    CORE_AMETHYST(
        "Core Amethyst", "core-theme-amethyst",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0D0810), raised = Color(0xFF140C1A), overlay = Color(0xFF1C1124),
            border = Color(0xFF170E1D), text = Color(0xFFE2DDE8), textMuted = Color(0xFF897E95),
            accent = Color(0xFFB894F4), onAccent = Color(0xFF000000), accentContainer = Color(0xFF2E253D),
            secondary = Color(0xFFD78DE2), tertiary = Color(0xFFA9E0B4),
            error = Color(0xFFF0A9C8), warning = Color(0xFFF0D192), success = Color(0xFFA9E0B4),
        ),
    ),
    CORE_SUMI(
        "Core Sumi", "core-theme-sumi",
        AppPalette(
            isDark = true,
            background = Color(0xFF090908), panel = Color(0xFF121110), raised = Color(0xFF181716), overlay = Color(0xFF211F1D),
            border = Color(0xFF1E1C1A), text = Color(0xFFE2DCD2), textMuted = Color(0xFF958D7E),
            accent = Color(0xFFD9805F), onAccent = Color(0xFF090908), accentContainer = Color(0xFF3D271E),
            secondary = Color(0xFFA887B8), tertiary = Color(0xFF9DB78A),
            error = Color(0xFFD98463), warning = Color(0xFFD7B46B), success = Color(0xFF9DB78A),
        ),
    ),
    CORE_SAKURA(
        "Core Sakura", "core-theme-sakura",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0809), panel = Color(0xFF130F10), raised = Color(0xFF1A1416), overlay = Color(0xFF231B1E),
            border = Color(0xFF1F191B), text = Color(0xFFE8DEE2), textMuted = Color(0xFF957E87),
            accent = Color(0xFFE8A0B8), onAccent = Color(0xFF0A0809), accentContainer = Color(0xFF422E35),
            secondary = Color(0xFFC7A4E2), tertiary = Color(0xFFA9D2A2),
            error = Color(0xFFF0B4A2), warning = Color(0xFFE9D0A2), success = Color(0xFFA9D2A2),
        ),
    ),
    CORE_EMBER(
        "Core Ember", "core-theme-ember",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0908), panel = Color(0xFF13100E), raised = Color(0xFF1A1614), overlay = Color(0xFF231E1B),
            border = Color(0xFF201B18), text = Color(0xFFE8DED6), textMuted = Color(0xFF95887E),
            accent = Color(0xFFF0A35E), onAccent = Color(0xFF0A0908), accentContainer = Color(0xFF44301E),
            secondary = Color(0xFFD9806A), tertiary = Color(0xFFBCC67C),
            error = Color(0xFFE4AB8C), warning = Color(0xFFF2D58C), success = Color(0xFFBCC67C),
        ),
    ),
    CORE_VELVET(
        "Core Velvet", "core-theme-velvet",
        AppPalette(
            isDark = true,
            background = Color(0xFF0B0708), panel = Color(0xFF140E0F), raised = Color(0xFF1B1314), overlay = Color(0xFF251A1B),
            border = Color(0xFF211719), text = Color(0xFFE8DCDE), textMuted = Color(0xFF957E82),
            accent = Color(0xFFE0B470), onAccent = Color(0xFF0B0708), accentContainer = Color(0xFF403222),
            secondary = Color(0xFFBC86B4), tertiary = Color(0xFFB9CA92),
            error = Color(0xFFE2A292), warning = Color(0xFFEFD7A2), success = Color(0xFFB9CA92),
        ),
    ),
    CORE_CORAL(
        "Core Coral", "core-theme-coral",
        AppPalette(
            isDark = true,
            background = Color(0xFF080A0A), panel = Color(0xFF0E1213), raised = Color(0xFF14191A), overlay = Color(0xFF1B2223),
            border = Color(0xFF181F20), text = Color(0xFFDEE6E8), textMuted = Color(0xFF7E9195),
            accent = Color(0xFFFF9E80), onAccent = Color(0xFF080A0A), accentContainer = Color(0xFF462F28),
            secondary = Color(0xFFF08C8C), tertiary = Color(0xFFA2D892),
            error = Color(0xFFF2AA92), warning = Color(0xFFF0D07C), success = Color(0xFFA2D892),
        ),
    ),
    CORE_IR_SEAFOAM(
        "Core IR Seafoam", "core-theme-ir-seafoam",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFBDBFFA), onAccent = Color(0xFF000000), accentContainer = Color(0xFF2F303E),
            secondary = Color(0xFFE1BDE9), tertiary = Color(0xFF00FFC2),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_DUNE(
        "Core IR Dune", "core-theme-ir-dune",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFF82D5DD), onAccent = Color(0xFF000000), accentContainer = Color(0xFF203537),
            secondary = Color(0xFFA2D3F6), tertiary = Color(0xFFFEC200),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_LAGOON(
        "Core IR Lagoon", "core-theme-ir-lagoon",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFDBB6E6), onAccent = Color(0xFF000000), accentContainer = Color(0xFF372E3A),
            secondary = Color(0xFFF1BACE), tertiary = Color(0xFF00EAFE),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_PEACH(
        "Core IR Peach", "core-theme-ir-peach",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFF98D6B1), onAccent = Color(0xFF000000), accentContainer = Color(0xFF26362C),
            secondary = Color(0xFF93DBDA), tertiary = Color(0xFFFF986D),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_BLOSSOM(
        "Core IR Blossom", "core-theme-ir-blossom",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFEEB1CA), onAccent = Color(0xFF000000), accentContainer = Color(0xFF3C2C32),
            secondary = Color(0xFFF5BCB2), tertiary = Color(0xFF5FC2FF),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_OLIVE(
        "Core IR Olive", "core-theme-ir-olive",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFC5CB91), onAccent = Color(0xFF000000), accentContainer = Color(0xFF313324),
            secondary = Color(0xFFADD9B5), tertiary = Color(0xFFFE8EB6),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_SALMON(
        "Core IR Salmon", "core-theme-ir-salmon",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFF4B3AA), onAccent = Color(0xFF000000), accentContainer = Color(0xFF3D2D2A),
            secondary = Color(0xFFEBC39E), tertiary = Color(0xFFA0B2FE),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_SAND(
        "Core IR Sand", "core-theme-ir-sand",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFDAC38B), onAccent = Color(0xFF000000), accentContainer = Color(0xFF363123),
            secondary = Color(0xFFC1D4A4), tertiary = Color(0xFFFE8CEB),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_AMBER(
        "Core IR Amber", "core-theme-ir-amber",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFFE7BC8F), onAccent = Color(0xFF000000), accentContainer = Color(0xFF3A2F24),
            secondary = Color(0xFFD1CF9C), tertiary = Color(0xFFDB96FE),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_IR_FROST(
        "Core IR Frost", "core-theme-ir-frost",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0E0E0E), raised = Color(0xFF141414), overlay = Color(0xFF1C1C1C),
            border = Color(0xFF1A1A1A), text = Color(0xFFF6F3E8), textMuted = Color(0xFF8F8D87),
            accent = Color(0xFF97CFE8), onAccent = Color(0xFF000000), accentContainer = Color(0xFF26343A),
            secondary = Color(0xFFB9CCF4), tertiary = Color(0xFFE3ED68),
            error = Color(0xFFFF6C60), warning = Color(0xFFFFFFB6), success = Color(0xFFA8FF60),
        ),
    ),
    CORE_BLOOD(
        "Core Blood", "core-theme-blood",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0A0A), panel = Color(0xFF131211), raised = Color(0xFF1A1716), overlay = Color(0xFF241D1D),
            border = Color(0xFF1F1C1B), text = Color(0xFFE3E1DD), textMuted = Color(0xFF9A9791),
            accent = Color(0xFFDC1F3A), onAccent = Color(0xFF0A0A0A), accentContainer = Color(0xFF3E0F16),
            secondary = Color(0xFFFF8FB1), tertiary = Color(0xFFD1BC8C),
            error = Color(0xFFFF4258), warning = Color(0xFFD1BC8C), success = Color(0xFF9CCB7E),
        ),
    ),
    CORE_BLOOD_BLACK(
        "Core Blood Black", "core-theme-blood-black",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0D0C0C), raised = Color(0xFF151212), overlay = Color(0xFF1E1818),
            border = Color(0xFF191616), text = Color(0xFFE3E1DD), textMuted = Color(0xFF9A9791),
            accent = Color(0xFFDC1F3A), onAccent = Color(0xFF000000), accentContainer = Color(0xFF37080E),
            secondary = Color(0xFFFF8FB1), tertiary = Color(0xFFD1BC8C),
            error = Color(0xFFFF4258), warning = Color(0xFFD1BC8C), success = Color(0xFF9CCB7E),
        ),
    ),
    CORE_BLOOD_ARTERIAL(
        "Core Blood Arterial", "core-theme-blood-arterial",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0D0C0C), raised = Color(0xFF151212), overlay = Color(0xFF1E1818),
            border = Color(0xFF191616), text = Color(0xFFF1E6E3), textMuted = Color(0xFF9C8D8D),
            accent = Color(0xFFFF4258), onAccent = Color(0xFF000000), accentContainer = Color(0xFF401016),
            secondary = Color(0xFFC5B0CE), tertiary = Color(0xFFFFE6A3),
            error = Color(0xFFFF5E90), warning = Color(0xFFFFE6A3), success = Color(0xFFA6DB8A),
        ),
    ),
    CORE_BLOOD_CLOT(
        "Core Blood Clot", "core-theme-blood-clot",
        AppPalette(
            isDark = true,
            background = Color(0xFF0D0809), panel = Color(0xFF170E10), raised = Color(0xFF1E1215), overlay = Color(0xFF291A1D),
            border = Color(0xFF25161A), text = Color(0xFFDCCBC8), textMuted = Color(0xFF8F7A79),
            accent = Color(0xFFD04A5C), onAccent = Color(0xFF0D0809), accentContainer = Color(0xFF3E181E),
            secondary = Color(0xFFB58BA0), tertiary = Color(0xFFC9A878),
            error = Color(0xFFE8586A), warning = Color(0xFFC9A878), success = Color(0xFF9DB586),
        ),
    ),
    CORE_BLOOD_BONE(
        "Core Blood Bone", "core-theme-blood-bone",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0D0C0C), raised = Color(0xFF151212), overlay = Color(0xFF1E1818),
            border = Color(0xFF191616), text = Color(0xFFE3E1DD), textMuted = Color(0xFF9A9791),
            accent = Color(0xFFDC1F3A), onAccent = Color(0xFF000000), accentContainer = Color(0xFF37080E),
            secondary = Color(0xFF8F8B84), tertiary = Color(0xFFC9C2B2),
            error = Color(0xFFFF4258), warning = Color(0xFFC9C2B2), success = Color(0xFFA9B89A),
        ),
    ),
    CORE_BLOOD_MOON(
        "Core Blood Moon", "core-theme-blood-moon",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF0B0D10), raised = Color(0xFF111419), overlay = Color(0xFF191D23),
            border = Color(0xFF15181D), text = Color(0xFFDFE2E6), textMuted = Color(0xFF87909A),
            accent = Color(0xFFF0384F), onAccent = Color(0xFF000000), accentContainer = Color(0xFF3C0E14),
            secondary = Color(0xFFA9A4DC), tertiary = Color(0xFFE0C48A),
            error = Color(0xFFFF5A6E), warning = Color(0xFFE0C48A), success = Color(0xFF9CCB9A),
        ),
    ),
    CORE_ABYSS(
        "Core Abyss", "core-theme-abyss",
        AppPalette(
            isDark = true,
            background = Color(0xFF0A0A0A), panel = Color(0xFF101315), raised = Color(0xFF161B1E), overlay = Color(0xFF1D2428),
            border = Color(0xFF1A1F22), text = Color(0xFFDCE6E8), textMuted = Color(0xFF879599),
            accent = Color(0xFF5FB8CF), onAccent = Color(0xFF0A0A0A), accentContainer = Color(0xFF1F363B),
            secondary = Color(0xFFC3A5DC), tertiary = Color(0xFF93CDB0),
            error = Color(0xFFF07C7C), warning = Color(0xFFE6B673), success = Color(0xFF93CDB0),
        ),
    ),
    CORE_ABYSS_BLACK(
        "Core Abyss Black", "core-theme-abyss-black",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF090D0F), raised = Color(0xFF0F1518), overlay = Color(0xFF161E22),
            border = Color(0xFF12181B), text = Color(0xFFDCE6E8), textMuted = Color(0xFF849499),
            accent = Color(0xFF5FB8CF), onAccent = Color(0xFF000000), accentContainer = Color(0xFF182E34),
            secondary = Color(0xFFC3A5DC), tertiary = Color(0xFF93CDB0),
            error = Color(0xFFF07C7C), warning = Color(0xFFE6B673), success = Color(0xFF93CDB0),
        ),
    ),
    CORE_ABYSS_REEF(
        "Core Abyss Reef", "core-theme-abyss-reef",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF090D0F), raised = Color(0xFF0F1518), overlay = Color(0xFF161E22),
            border = Color(0xFF12181B), text = Color(0xFFE4F1F3), textMuted = Color(0xFF849499),
            accent = Color(0xFF35CBEA), onAccent = Color(0xFF000000), accentContainer = Color(0xFF0D333A),
            secondary = Color(0xFFD3A0FF), tertiary = Color(0xFF7FE3B4),
            error = Color(0xFFFF7A85), warning = Color(0xFFFFCB6B), success = Color(0xFF7FE3B4),
        ),
    ),
    CORE_ABYSS_DRIFT(
        "Core Abyss Drift", "core-theme-abyss-drift",
        AppPalette(
            isDark = true,
            background = Color(0xFF080D10), panel = Color(0xFF0E161A), raised = Color(0xFF141E23), overlay = Color(0xFF1C2930),
            border = Color(0xFF172228), text = Color(0xFFCBD6D9), textMuted = Color(0xFF82939A),
            accent = Color(0xFF74A9BA), onAccent = Color(0xFF080D10), accentContainer = Color(0xFF23343A),
            secondary = Color(0xFFB3A0C6), tertiary = Color(0xFF97BBA6),
            error = Color(0xFFD98585), warning = Color(0xFFCDAE82), success = Color(0xFF97BBA6),
        ),
    ),
    CORE_ABYSS_PEARL(
        "Core Abyss Pearl", "core-theme-abyss-pearl",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF090D0F), raised = Color(0xFF0F1518), overlay = Color(0xFF161E22),
            border = Color(0xFF12181B), text = Color(0xFFDCE6E8), textMuted = Color(0xFF849499),
            accent = Color(0xFF5FB8CF), onAccent = Color(0xFF000000), accentContainer = Color(0xFF182E34),
            secondary = Color(0xFF8D9DA4), tertiary = Color(0xFFC9D3D0),
            error = Color(0xFFE58A8A), warning = Color(0xFFCFC4AE), success = Color(0xFFA9BFB4),
        ),
    ),
    CORE_ABYSS_LANTERN(
        "Core Abyss Lantern", "core-theme-abyss-lantern",
        AppPalette(
            isDark = true,
            background = Color(0xFF000000), panel = Color(0xFF090D0F), raised = Color(0xFF0F1518), overlay = Color(0xFF161E22),
            border = Color(0xFF12181B), text = Color(0xFFEAE6DC), textMuted = Color(0xFF849499),
            accent = Color(0xFF4FB3C8), onAccent = Color(0xFF000000), accentContainer = Color(0xFF142D32),
            secondary = Color(0xFFA8C98F), tertiary = Color(0xFFF2C063),
            error = Color(0xFFF2806E), warning = Color(0xFFF2C063), success = Color(0xFFA8C98F),
        ),
    ),
    LIGHT(
        "Light", "github-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFFFFFF), panel = Color(0xFFF6F8FA), raised = Color(0xFFEFF2F5), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFD0D7DE), text = Color(0xFF1F2328), textMuted = Color(0xFF59636E),
            accent = Color(0xFF0969DA), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFDDF4FF),
            secondary = Color(0xFF8250DF), tertiary = Color(0xFF1A7F37),
            error = Color(0xFFCF222E), warning = Color(0xFF9A6700), success = Color(0xFF1A7F37),
        ),
    ),
    SOLARIZED_LIGHT(
        "Solarized Light", "solarized-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFDF6E3), panel = Color(0xFFEEE8D5), raised = Color(0xFFE6DFC8), overlay = Color(0xFFFDF6E3),
            border = Color(0xFFD9D2BC), text = Color(0xFF073642), textMuted = Color(0xFF657B83),
            accent = Color(0xFF268BD2), onAccent = Color(0xFFFDF6E3), accentContainer = Color(0xFFCFE3F2),
            secondary = Color(0xFFD33682), tertiary = Color(0xFF859900),
            error = Color(0xFFDC322F), warning = Color(0xFFB58900), success = Color(0xFF859900),
        ),
    ),
    ONE_LIGHT(
        "One Light", "one-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFAFAFA), panel = Color(0xFFF0F0F1), raised = Color(0xFFE5E5E6), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFDBDBDC), text = Color(0xFF383A42), textMuted = Color(0xFF696C77),
            accent = Color(0xFF4078F2), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFDCE6FD),
            secondary = Color(0xFFA626A4), tertiary = Color(0xFF50A14F),
            error = Color(0xFFE45649), warning = Color(0xFF986801), success = Color(0xFF50A14F),
        ),
    ),
    LIGHT_PLUS(
        "Light+", "light-plus",
        AppPalette(
            isDark = false,
            background = Color(0xFFFFFFFF), panel = Color(0xFFF3F3F3), raised = Color(0xFFE8E8E8), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFE5E5E5), text = Color(0xFF1F1F1F), textMuted = Color(0xFF616161),
            accent = Color(0xFF005FB8), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFDCEBFA),
            secondary = Color(0xFFAF00DB), tertiary = Color(0xFF098658),
            error = Color(0xFFE51400), warning = Color(0xFFBF8803), success = Color(0xFF388A34),
        ),
    ),
    CATPPUCCIN_LATTE(
        "Catppuccin Latte", "catppuccin-latte",
        AppPalette(
            isDark = false,
            background = Color(0xFFEFF1F5), panel = Color(0xFFE6E9EF), raised = Color(0xFFDCE0E8), overlay = Color(0xFFEFF1F5),
            border = Color(0xFFCCD0DA), text = Color(0xFF4C4F69), textMuted = Color(0xFF6C6F85),
            accent = Color(0xFF8839EF), onAccent = Color(0xFFEFF1F5), accentContainer = Color(0xFFE3D6FA),
            secondary = Color(0xFFEA76CB), tertiary = Color(0xFF40A02B),
            error = Color(0xFFD20F39), warning = Color(0xFFDF8E1D), success = Color(0xFF40A02B),
        ),
    ),
    ROSE_PINE_DAWN(
        "Rosé Pine Dawn", "rose-pine-dawn",
        AppPalette(
            isDark = false,
            background = Color(0xFFFAF4ED), panel = Color(0xFFFFFAF3), raised = Color(0xFFF2E9E1), overlay = Color(0xFFFFFAF3),
            border = Color(0xFFDFDAD9), text = Color(0xFF575279), textMuted = Color(0xFF797593),
            accent = Color(0xFF907AA9), onAccent = Color(0xFFFAF4ED), accentContainer = Color(0xFFEAE2F0),
            secondary = Color(0xFFD7827E), tertiary = Color(0xFF56949F),
            error = Color(0xFFB4637A), warning = Color(0xFFEA9D34), success = Color(0xFF286983),
        ),
    ),
    GRUVBOX_LIGHT(
        "Gruvbox Light", "gruvbox-light-medium",
        AppPalette(
            isDark = false,
            background = Color(0xFFFBF1C7), panel = Color(0xFFF2E5BC), raised = Color(0xFFEBDBB2), overlay = Color(0xFFFBF1C7),
            border = Color(0xFFD5C4A1), text = Color(0xFF3C3836), textMuted = Color(0xFF7C6F64),
            accent = Color(0xFF076678), onAccent = Color(0xFFFBF1C7), accentContainer = Color(0xFFD3E2D4),
            secondary = Color(0xFF8F3F71), tertiary = Color(0xFF79740E),
            error = Color(0xFF9D0006), warning = Color(0xFFB57614), success = Color(0xFF79740E),
        ),
    ),
    EVERFOREST_LIGHT(
        "Everforest Light", "everforest-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFDF6E3), panel = Color(0xFFF4F0D9), raised = Color(0xFFEFEBD4), overlay = Color(0xFFFDF6E3),
            border = Color(0xFFE0DCC7), text = Color(0xFF5C6A72), textMuted = Color(0xFF7A8478),
            accent = Color(0xFF3A94C5), onAccent = Color(0xFFFDF6E3), accentContainer = Color(0xFFDCE9EF),
            secondary = Color(0xFFDF69BA), tertiary = Color(0xFF35A77C),
            error = Color(0xFFF85552), warning = Color(0xFFDFA000), success = Color(0xFF8DA101),
        ),
    ),
    VITESSE_LIGHT(
        "Vitesse Light", "vitesse-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFFFFFF), panel = Color(0xFFF7F7F7), raised = Color(0xFFF0F0F0), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFE8E8E8), text = Color(0xFF393A34), textMuted = Color(0xFF727269),
            accent = Color(0xFF1C6B48), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFDDEEE5),
            secondary = Color(0xFFAB5E3F), tertiary = Color(0xFF2F798A),
            error = Color(0xFFAB5959), warning = Color(0xFFA65E2B), success = Color(0xFF1E754F),
        ),
    ),
    NIGHT_OWL_LIGHT(
        "Night Owl Light", "night-owl-light",
        AppPalette(
            isDark = false,
            background = Color(0xFFFBFBFB), panel = Color(0xFFF0F0F0), raised = Color(0xFFE6E9EC), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFD9D9D9), text = Color(0xFF403F53), textMuted = Color(0xFF6A6A78),
            accent = Color(0xFF4876D6), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFDDE6F7),
            secondary = Color(0xFF994CC3), tertiary = Color(0xFF0C969B),
            error = Color(0xFFDE3D3B), warning = Color(0xFFC96765), success = Color(0xFF08916A),
        ),
    ),
    MATERIAL_LIGHTER(
        "Material Lighter", "material-theme-lighter",
        AppPalette(
            isDark = false,
            background = Color(0xFFFAFAFA), panel = Color(0xFFF2F2F2), raised = Color(0xFFEAEAEA), overlay = Color(0xFFFFFFFF),
            border = Color(0xFFD3E1E8), text = Color(0xFF37474F), textMuted = Color(0xFF6E828C),
            accent = Color(0xFF00838F), onAccent = Color(0xFFFFFFFF), accentContainer = Color(0xFFD5EEF0),
            secondary = Color(0xFF7C4DFF), tertiary = Color(0xFF91B859),
            error = Color(0xFFE53935), warning = Color(0xFFF76D47), success = Color(0xFF6A9A35),
        ),
    );

    companion object {
        val DEFAULT = BLACK

        /** The theme saved as [name]. Settings from before Core Theme got its name say `NANQUIM`. */
        fun fromName(name: String?): AppTheme {
            val current = name?.replace(Regex("^NANQUIM(?=_|$)"), "CORE")
            return entries.firstOrNull { it.name == current } ?: DEFAULT
        }
    }
}
