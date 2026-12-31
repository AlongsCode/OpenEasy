package com.openeasy.mobile.ui

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import androidx.compose.foundation.BorderStroke
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat

/**
 * OpenEasy Pulsr-Inspired Liquid Glass Design System Palette.
 *
 * Dual-mode architecture:
 * - Warm Porcelain Alabaster (`#F2F1EE`, default Light)
 * - True Warm Carbon (`#0E0E10`, Dark)
 *
 * 90% clean achromatic glass & stone surfaces; refined low-glare clinical accents strictly for data.
 */
@Immutable
data class ELabPalette(
    val isDark: Boolean,
    val BgCanvas: Color,
    val BgCanvasTopGlow: Color,
    val BgSurface: Color,
    val BgSurfaceElevated: Color,
    val BgSurfaceSoft: Color,
    val BorderSubtle: Color,
    val BorderHighlight: Color,
    val GlassRimTop: Color,
    val GlassRimBottom: Color,
    val InsightSurface: Color,
    val InsightBorder: Color,
    val InsightInk: Color,
    val InsightSecondary: Color,
    val ActionPrimaryBg: Color,
    val ActionPrimaryFg: Color,
    val ActionPrimarySub: Color,
    val TextPrimary: Color,
    val TextSecondary: Color,
    val TextMuted: Color,
    val Emerald: Color,
    val EmeraldBright: Color,
    val EmeraldContainer: Color,
    val Cyan: Color,
    val CyanBright: Color,
    val CyanContainer: Color,
    val Amber: Color,
    val AmberBright: Color,
    val AmberContainer: Color,
    val Rose: Color,
    val RoseBright: Color,
    val RoseContainer: Color,
    val Violet: Color,
    val VioletContainer: Color,
    val RingTrack: Color,
    val Scrim: Color,
    val DockBg: Color,
    val DockActivePill: Color,
    val IllustBgTop: Color,
    val IllustBgBottom: Color,
    val IllustBody: Color,
    val IllustGuide: Color
)

/** Chinese alias for [ELabPalette]. */
typealias E主题色板 = ELabPalette

// Convenient Chinese token accessors on ELabPalette
val ELabPalette.是否深色: Boolean get() = isDark
val ELabPalette.画布背景: Color get() = BgCanvas
val ELabPalette.画布顶光: Color get() = BgCanvasTopGlow
val ELabPalette.玻璃表面: Color get() = BgSurface
val ELabPalette.浮层表面: Color get() = BgSurfaceElevated
val ELabPalette.柔和表面: Color get() = BgSurfaceSoft
val ELabPalette.细边框: Color get() = BorderSubtle
val ELabPalette.高亮边框: Color get() = BorderHighlight
val ELabPalette.香槟底色: Color get() = InsightSurface
val ELabPalette.香槟边框: Color get() = InsightBorder
val ELabPalette.香槟主字: Color get() = InsightInk
val ELabPalette.香槟副字: Color get() = InsightSecondary
val ELabPalette.主按钮底色: Color get() = ActionPrimaryBg
val ELabPalette.主按钮前景: Color get() = ActionPrimaryFg
val ELabPalette.主按钮副色: Color get() = ActionPrimarySub
val ELabPalette.主文字: Color get() = TextPrimary
val ELabPalette.次文字: Color get() = TextSecondary
val ELabPalette.弱文字: Color get() = TextMuted
val ELabPalette.翡翠绿: Color get() = Emerald
val ELabPalette.翡翠绿浅底: Color get() = EmeraldContainer
val ELabPalette.天青蓝: Color get() = Cyan
val ELabPalette.天青蓝浅底: Color get() = CyanContainer
val ELabPalette.琥珀金: Color get() = Amber
val ELabPalette.琥珀金浅底: Color get() = AmberContainer
val ELabPalette.珊瑚红: Color get() = Rose
val ELabPalette.珊瑚红浅底: Color get() = RoseContainer
val ELabPalette.紫罗兰: Color get() = Violet
val ELabPalette.紫罗兰浅底: Color get() = VioletContainer
val ELabPalette.圆环轨道: Color get() = RingTrack
val ELabPalette.遮罩色: Color get() = Scrim
val ELabPalette.导航栏底色: Color get() = DockBg
val ELabPalette.导航选中胶囊: Color get() = DockActivePill

val LightPorcelainPalette = ELabPalette(
    isDark = false,
    BgCanvas = Color(0xFFF2F1EE),
    BgCanvasTopGlow = Color(0xFFFAF9F6),
    BgSurface = Color(0xEBFFFFFF),
    BgSurfaceElevated = Color(0xFFECEAE5),
    BgSurfaceSoft = Color(0xFFE3E0DA),
    BorderSubtle = Color(0x14000000),
    BorderHighlight = Color(0x24000000),
    GlassRimTop = Color(0xFFFFFFFF),
    GlassRimBottom = Color(0x14000000),
    InsightSurface = Color(0xFFEBE2CE),
    InsightBorder = Color(0xFFDCCDA8),
    InsightInk = Color(0xFF282217),
    InsightSecondary = Color(0xFF5D5340),
    ActionPrimaryBg = Color(0xFF161618),
    ActionPrimaryFg = Color(0xFFFAF9F7),
    ActionPrimarySub = Color(0xB8FAF9F7),
    TextPrimary = Color(0xFF141416),
    TextSecondary = Color(0xFF66645F),
    TextMuted = Color(0xFF96938D),
    Emerald = Color(0xFF1D9664),
    EmeraldBright = Color(0xFF167F53),
    EmeraldContainer = Color(0x1D1D9664),
    Cyan = Color(0xFF2C72B8),
    CyanBright = Color(0xFF225E9B),
    CyanContainer = Color(0x1B2C72B8),
    Amber = Color(0xFFC47A18),
    AmberBright = Color(0xFFA6620D),
    AmberContainer = Color(0x20C47A18),
    Rose = Color(0xFFC8493F),
    RoseBright = Color(0xFFB03A31),
    RoseContainer = Color(0x1CC8493F),
    Violet = Color(0xFF6C5BD0),
    VioletContainer = Color(0x1B6C5BD0),
    RingTrack = Color(0x18141416),
    Scrim = Color(0x66141416),
    DockBg = Color(0xEFFFFFFF),
    DockActivePill = Color(0xFFECEAE5),
    IllustBgTop = Color(0xFFF6F5F2),
    IllustBgBottom = Color(0xFFECEAE4),
    IllustBody = Color(0xFF1E1E22),
    IllustGuide = Color(0xFFCBC8C0)
)

/** Warm Porcelain Light theme palette (`#F2F1EE`). */
val E浅瓷白主题: E主题色板 = LightPorcelainPalette

val DarkCarbonPalette = ELabPalette(
    isDark = true,
    BgCanvas = Color(0xFF0E0E10),
    BgCanvasTopGlow = Color(0xFF18181B),
    BgSurface = Color(0xE618181B),
    BgSurfaceElevated = Color(0xFF222226),
    BgSurfaceSoft = Color(0xFF2C2C31),
    BorderSubtle = Color(0x18FFFFFF),
    BorderHighlight = Color(0x2EFFFFFF),
    GlassRimTop = Color(0x2CFFFFFF),
    GlassRimBottom = Color(0x0AFFFFFF),
    InsightSurface = Color(0xFF3A3323),
    InsightBorder = Color(0xFF554B34),
    InsightInk = Color(0xFFF4EDDE),
    InsightSecondary = Color(0xFFC8BD9E),
    ActionPrimaryBg = Color(0xFFF4F3EF),
    ActionPrimaryFg = Color(0xFF121214),
    ActionPrimarySub = Color(0xB8121214),
    TextPrimary = Color(0xFFF4F3EF),
    TextSecondary = Color(0xFF9E9C96),
    TextMuted = Color(0xFF6B6963),
    Emerald = Color(0xFF34C284),
    EmeraldBright = Color(0xFF4ED69B),
    EmeraldContainer = Color(0x2434C284),
    Cyan = Color(0xFF569BE0),
    CyanBright = Color(0xFF74B2EE),
    CyanContainer = Color(0x22569BE0),
    Amber = Color(0xFFE0A042),
    AmberBright = Color(0xFFEDB45F),
    AmberContainer = Color(0x26E0A042),
    Rose = Color(0xFFE0645B),
    RoseBright = Color(0xFFED7E76),
    RoseContainer = Color(0x26E0645B),
    Violet = Color(0xFF9586E8),
    VioletContainer = Color(0x249586E8),
    RingTrack = Color(0x22FFFFFF),
    Scrim = Color(0x99060608),
    DockBg = Color(0xEE18181C),
    DockActivePill = Color(0xFF29292E),
    IllustBgTop = Color(0xFF1F1F23),
    IllustBgBottom = Color(0xFF151518),
    IllustBody = Color(0xFFECEBE6),
    IllustGuide = Color(0xFF3B3B42)
)

/** True Warm Carbon Dark theme palette (`#0E0E10`). */
val E暖炭黑主题: E主题色板 = DarkCarbonPalette

/** CompositionLocal supplying the active [ELabPalette]. */
val LocalETheme = staticCompositionLocalOf { LightPorcelainPalette }

/** Active [ELabPalette] from the current CompositionLocal hierarchy. */
val E当前主题: E主题色板
    @Composable
    @ReadOnlyComposable
    get() = LocalETheme.current

/** English alias for [E当前主题]. */
val EThemeColors: ELabPalette
    @Composable
    @ReadOnlyComposable
    get() = LocalETheme.current

/**
 * Specular vertical-gradient liquid glass rim border.
 */
@Composable
fun eGlassRimBorder(
    palette: ELabPalette = E当前主题,
    width: Dp = 1.dp
): BorderStroke = BorderStroke(
    width = width,
    brush = Brush.verticalGradient(listOf(palette.GlassRimTop, palette.GlassRimBottom))
)

/**
 * Subtle top-glow vertical gradient brush matching the Pulsr Porcelain / Carbon canvas.
 */
@Composable
fun eCanvasBrush(palette: ELabPalette = E当前主题): Brush = Brush.verticalGradient(
    colors = listOf(palette.BgCanvasTopGlow, palette.BgCanvas, palette.BgCanvas)
)

/**
 * Clinical semantic accent color for a 0..100 score.
 */
@Composable
@ReadOnlyComposable
fun eScoreAccentColor(score: Int): Color = when {
    score >= 85 -> E当前主题.Emerald
    score >= 72 -> E当前主题.Amber
    else -> E当前主题.Rose
}

/**
 * OpenEasy Liquid Glass Material 3 root theme provider.
 */
@Composable
fun E易镜主题(
    深色模式: Boolean = false,
    content: @Composable () -> Unit
) {
    val palette = if (深色模式) DarkCarbonPalette else LightPorcelainPalette

    val colorScheme = if (深色模式) {
        darkColorScheme(
            primary = palette.ActionPrimaryBg,
            onPrimary = palette.ActionPrimaryFg,
            primaryContainer = palette.EmeraldContainer,
            onPrimaryContainer = palette.EmeraldBright,
            secondary = palette.Cyan,
            onSecondary = Color.White,
            secondaryContainer = palette.CyanContainer,
            onSecondaryContainer = palette.CyanBright,
            tertiary = palette.Amber,
            background = palette.BgCanvas,
            onBackground = palette.TextPrimary,
            surface = palette.BgSurface,
            onSurface = palette.TextPrimary,
            surfaceVariant = palette.BgSurfaceElevated,
            onSurfaceVariant = palette.TextSecondary,
            outline = palette.BorderSubtle,
            error = palette.Rose
        )
    } else {
        lightColorScheme(
            primary = palette.ActionPrimaryBg,
            onPrimary = palette.ActionPrimaryFg,
            primaryContainer = palette.EmeraldContainer,
            onPrimaryContainer = palette.EmeraldBright,
            secondary = palette.Cyan,
            onSecondary = Color.White,
            secondaryContainer = palette.CyanContainer,
            onSecondaryContainer = palette.CyanBright,
            tertiary = palette.Amber,
            background = palette.BgCanvas,
            onBackground = palette.TextPrimary,
            surface = palette.BgSurface,
            onSurface = palette.TextPrimary,
            surfaceVariant = palette.BgSurfaceElevated,
            onSurfaceVariant = palette.TextSecondary,
            outline = palette.BorderSubtle,
            error = palette.Rose
        )
    }

    val typography = Typography(
        headlineLarge = TextStyle(
            fontSize = 28.sp,
            lineHeight = 34.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = (-0.5).sp,
            color = palette.TextPrimary
        ),
        headlineMedium = TextStyle(
            fontSize = 22.sp,
            lineHeight = 28.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = (-0.3).sp,
            color = palette.TextPrimary
        ),
        titleLarge = TextStyle(
            fontSize = 18.sp,
            lineHeight = 24.sp,
            fontWeight = FontWeight.SemiBold,
            color = palette.TextPrimary
        ),
        titleMedium = TextStyle(
            fontSize = 15.sp,
            lineHeight = 21.sp,
            fontWeight = FontWeight.SemiBold,
            color = palette.TextPrimary
        ),
        bodyLarge = TextStyle(
            fontSize = 14.sp,
            lineHeight = 21.sp,
            fontWeight = FontWeight.Normal,
            color = palette.TextPrimary
        ),
        bodyMedium = TextStyle(
            fontSize = 13.sp,
            lineHeight = 19.sp,
            fontWeight = FontWeight.Normal,
            color = palette.TextSecondary
        ),
        labelMedium = TextStyle(
            fontSize = 11.sp,
            lineHeight = 14.sp,
            fontWeight = FontWeight.SemiBold,
            letterSpacing = 0.8.sp,
            color = palette.TextSecondary
        )
    )

    val view = LocalView.current
    if (!view.isInEditMode) {
        SideEffect {
            val activity = view.context.findActivity()
            if (activity != null) {
                val controller = WindowCompat.getInsetsController(activity.window, view)
                controller.isAppearanceLightStatusBars = !深色模式
                controller.isAppearanceLightNavigationBars = !深色模式
            }
        }
    }

    CompositionLocalProvider(LocalETheme provides palette) {
        MaterialTheme(
            colorScheme = colorScheme,
            typography = typography,
            content = content
        )
    }
}

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}

/** English alias for [E易镜主题]. */
@Composable
fun ETheme(
    darkTheme: Boolean = false,
    content: @Composable () -> Unit
) {
    E易镜主题(深色模式 = darkTheme, content = content)
}
