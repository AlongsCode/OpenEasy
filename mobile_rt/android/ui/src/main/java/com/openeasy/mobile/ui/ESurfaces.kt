package com.openeasy.mobile.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/**
 * 毛玻璃半透明表面卡片，带顶部微光描边与柔和阴影。
 */
@Composable
fun E毛玻璃卡片(
    modifier: Modifier = Modifier,
    圆角: Dp = 24.dp,
    形状: Shape = RoundedCornerShape(圆角),
    背景色: Color = E当前主题.BgSurface,
    边框: BorderStroke = eGlassRimBorder(),
    阴影高度: Dp = if (E当前主题.isDark) 0.dp else 2.dp,
    onClick: (() -> Unit)? = null,
    content: @Composable BoxScope.() -> Unit
) {
    if (onClick != null) {
        Surface(
            onClick = onClick,
            modifier = modifier,
            shape = 形状,
            color = 背景色,
            border = 边框,
            shadowElevation = 阴影高度
        ) {
            Box(content = content)
        }
    } else {
        Surface(
            modifier = modifier,
            shape = 形状,
            color = 背景色,
            border = 边框,
            shadowElevation = 阴影高度
        ) {
            Box(content = content)
        }
    }
}

/** English alias for [E毛玻璃卡片]. */
@Composable
fun EFrostedCard(
    modifier: Modifier = Modifier,
    shape: Shape = RoundedCornerShape(24.dp),
    containerColor: Color = E当前主题.BgSurface,
    border: BorderStroke = eGlassRimBorder(),
    shadowElevation: Dp = if (E当前主题.isDark) 0.dp else 2.dp,
    onClick: (() -> Unit)? = null,
    content: @Composable BoxScope.() -> Unit
) = E毛玻璃卡片(modifier = modifier, 形状 = shape, 背景色 = containerColor, 边框 = border, 阴影高度 = shadowElevation, onClick = onClick, content = content)

// 兼容旧版生成物名称，直接转发至 E毛玻璃卡片
@Composable
fun E液态玻璃卡片(modifier: Modifier = Modifier, 圆角: Dp = 24.dp, 形状: Shape = RoundedCornerShape(圆角), 背景色: Color = E当前主题.BgSurface, 边框: BorderStroke = eGlassRimBorder(), 阴影高度: Dp = if (E当前主题.isDark) 0.dp else 2.dp, onClick: (() -> Unit)? = null, content: @Composable BoxScope.() -> Unit) = E毛玻璃卡片(modifier = modifier, 圆角 = 圆角, 形状 = 形状, 背景色 = 背景色, 边框 = 边框, 阴影高度 = 阴影高度, onClick = onClick, content = content)

// Legacy compatibility alias forwarding to EFrostedCard
@Composable
fun ELiquidGlassCard(modifier: Modifier = Modifier, shape: Shape = RoundedCornerShape(24.dp), containerColor: Color = E当前主题.BgSurface, border: BorderStroke = eGlassRimBorder(), shadowElevation: Dp = if (E当前主题.isDark) 0.dp else 2.dp, onClick: (() -> Unit)? = null, content: @Composable BoxScope.() -> Unit) = EFrostedCard(modifier = modifier, shape = shape, containerColor = containerColor, border = border, shadowElevation = shadowElevation, onClick = onClick, content = content)

/**
 * Signature Warm Champagne insight card (`#EBE2CE` Light / `#3A3323` Dark) matching Pulsr's flagship card.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun E香槟洞察卡(
    标题: String,
    正文: String,
    modifier: Modifier = Modifier,
    操作文字: String? = null,
    标签列表: List<String> = emptyList(),
    onClick: (() -> Unit)? = null,
    底部内容: (@Composable ColumnScope.() -> Unit)? = null
) {
    val palette = E当前主题
    val cardContent: @Composable () -> Unit = {
        Column(modifier = Modifier.padding(18.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = 标题,
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Bold,
                    color = palette.InsightInk,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f)
                )
                if (!操作文字.isNullOrBlank()) {
                    Spacer(Modifier.width(8.dp))
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            text = 操作文字,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Medium,
                            color = palette.InsightSecondary
                        )
                        Icon(
                            imageVector = Icons.Rounded.ChevronRight,
                            contentDescription = null,
                            tint = palette.InsightSecondary,
                            modifier = Modifier.size(16.dp)
                        )
                    }
                }
            }

            if (正文.isNotBlank()) {
                Spacer(Modifier.height(6.dp))
                Text(
                    text = 正文,
                    fontSize = 13.sp,
                    lineHeight = 19.sp,
                    color = palette.InsightSecondary,
                    maxLines = 3,
                    overflow = TextOverflow.Ellipsis
                )
            }

            if (标签列表.isNotEmpty()) {
                Spacer(Modifier.height(10.dp))
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    标签列表.forEach { tag ->
                        Surface(
                            shape = RoundedCornerShape(999.dp),
                            color = palette.InsightInk.copy(alpha = 0.08f)
                        ) {
                            Text(
                                text = tag,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.InsightInk,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                    }
                }
            }

            if (底部内容 != null) {
                Spacer(Modifier.height(10.dp))
                底部内容()
            }
        }
    }

    if (onClick != null) {
        Surface(
            onClick = onClick,
            modifier = modifier.fillMaxWidth(),
            shape = RoundedCornerShape(24.dp),
            color = palette.InsightSurface,
            border = BorderStroke(1.dp, palette.InsightBorder),
            shadowElevation = if (palette.isDark) 0.dp else 1.dp,
            content = cardContent
        )
    } else {
        Surface(
            modifier = modifier.fillMaxWidth(),
            shape = RoundedCornerShape(24.dp),
            color = palette.InsightSurface,
            border = BorderStroke(1.dp, palette.InsightBorder),
            shadowElevation = if (palette.isDark) 0.dp else 1.dp,
            content = cardContent
        )
    }
}

/** English alias for [E香槟洞察卡]. */
@Composable
fun EChampagneInsightCard(
    title: String,
    body: String,
    modifier: Modifier = Modifier,
    actionLabel: String? = null,
    tags: List<String> = emptyList(),
    onClick: (() -> Unit)? = null,
    footer: (@Composable ColumnScope.() -> Unit)? = null
) {
    E香槟洞察卡(
        标题 = title,
        正文 = body,
        modifier = modifier,
        操作文字 = actionLabel,
        标签列表 = tags,
        onClick = onClick,
        底部内容 = footer
    )
}

/**
 * Monochrome Obsidian (`#161618` Light) / Ivory (`#F4F3EF` Dark) primary CTA button or hero action pill
 * with an optional translucent leading icon circle.
 */
@Composable
fun E主操作按钮(
    文字: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    副标题: String? = null,
    眉标: String? = null,
    图标: ImageVector? = null,
    圆角: Dp = if (副标题 != null || 眉标 != null) 24.dp else 999.dp,
    启用: Boolean = true
) {
    val palette = E当前主题
    val isHeroStyle = 副标题 != null || 眉标 != null

    Surface(
        onClick = onClick,
        enabled = 启用,
        modifier = modifier.alpha(if (启用) 1f else 0.45f),
        shape = RoundedCornerShape(圆角),
        color = palette.ActionPrimaryBg,
        shadowElevation = if (palette.isDark) 0.dp else 4.dp
    ) {
        if (isHeroStyle) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 18.dp, vertical = 16.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                if (图标 != null) {
                    Box(
                        modifier = Modifier
                            .size(44.dp)
                            .clip(CircleShape)
                            .background(palette.ActionPrimaryFg.copy(alpha = 0.14f)),
                        contentAlignment = Alignment.Center
                    ) {
                        Icon(
                            imageVector = 图标,
                            contentDescription = 文字,
                            tint = palette.ActionPrimaryFg,
                            modifier = Modifier.size(22.dp)
                        )
                    }
                    Spacer(Modifier.width(14.dp))
                }
                Column(modifier = Modifier.weight(1f)) {
                    if (!眉标.isNullOrBlank()) {
                        Text(
                            text = 眉标,
                            fontSize = 10.sp,
                            fontWeight = FontWeight.SemiBold,
                            letterSpacing = 1.4.sp,
                            color = palette.ActionPrimarySub,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                        Spacer(Modifier.height(2.dp))
                    }
                    Text(
                        text = 文字,
                        fontSize = 17.5.sp,
                        fontWeight = FontWeight.Bold,
                        color = palette.ActionPrimaryFg,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    if (!副标题.isNullOrBlank()) {
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = 副标题,
                            fontSize = 11.5.sp,
                            color = palette.ActionPrimarySub,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }
        } else {
            Row(
                modifier = Modifier.padding(horizontal = 20.dp, vertical = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.Center
            ) {
                if (图标 != null) {
                    Box(
                        modifier = Modifier
                            .size(30.dp)
                            .clip(CircleShape)
                            .background(palette.ActionPrimaryFg.copy(alpha = 0.14f)),
                        contentAlignment = Alignment.Center
                    ) {
                        Icon(
                            imageVector = 图标,
                            contentDescription = 文字,
                            tint = palette.ActionPrimaryFg,
                            modifier = Modifier.size(17.dp)
                        )
                    }
                    Spacer(Modifier.width(10.dp))
                }
                Text(
                    text = 文字,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = palette.ActionPrimaryFg,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
    }
}

/** English alias for [E主操作按钮]. */
@Composable
fun EPrimaryActionButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    eyebrow: String? = null,
    icon: ImageVector? = null,
    cornerRadius: Dp = if (subtitle != null || eyebrow != null) 24.dp else 999.dp,
    enabled: Boolean = true
) {
    E主操作按钮(
        文字 = text,
        onClick = onClick,
        modifier = modifier,
        副标题 = subtitle,
        眉标 = eyebrow,
        图标 = icon,
        圆角 = cornerRadius,
        启用 = enabled
    )
}

/**
 * Clean tactile pill badge for status labels, streaks, or compact tags.
 */
@Composable
fun E胶囊标签(
    文字: String,
    modifier: Modifier = Modifier,
    前景色: Color = E当前主题.TextSecondary,
    背景色: Color = E当前主题.BgSurfaceElevated,
    边框: BorderStroke? = null,
    图标: ImageVector? = null,
    onClick: (() -> Unit)? = null
) {
    val pillContent: @Composable () -> Unit = {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.5.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp)
        ) {
            if (图标 != null) {
                Icon(
                    imageVector = 图标,
                    contentDescription = null,
                    tint = 前景色,
                    modifier = Modifier.size(14.dp)
                )
            }
            Text(
                text = 文字,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.SemiBold,
                color = 前景色,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
    }

    if (onClick != null) {
        Surface(
            onClick = onClick,
            modifier = modifier,
            shape = RoundedCornerShape(999.dp),
            color = 背景色,
            border = 边框,
            content = pillContent
        )
    } else {
        Surface(
            modifier = modifier,
            shape = RoundedCornerShape(999.dp),
            color = 背景色,
            border = 边框,
            content = pillContent
        )
    }
}

/** English alias for [E胶囊标签]. */
@Composable
fun EPillBadge(
    text: String,
    modifier: Modifier = Modifier,
    contentColor: Color = E当前主题.TextSecondary,
    containerColor: Color = E当前主题.BgSurfaceElevated,
    border: BorderStroke? = null,
    icon: ImageVector? = null,
    onClick: (() -> Unit)? = null
) {
    E胶囊标签(
        文字 = text,
        modifier = modifier,
        前景色 = contentColor,
        背景色 = containerColor,
        边框 = border,
        图标 = icon,
        onClick = onClick
    )
}

/**
 * Declarative vertical layout alias (`Column`) for OpenEasy UI emitter.
 */
@Composable
fun E纵向布局(
    modifier: Modifier = Modifier,
    间距: Dp = 0.dp,
    纵向排列: Arrangement.Vertical = if (间距 > 0.dp) Arrangement.spacedBy(间距) else Arrangement.Top,
    横向对齐: Alignment.Horizontal = Alignment.Start,
    content: @Composable ColumnScope.() -> Unit
) {
    Column(
        modifier = modifier,
        verticalArrangement = 纵向排列,
        horizontalAlignment = 横向对齐,
        content = content
    )
}

/**
 * Declarative horizontal layout alias (`Row`) for OpenEasy UI emitter.
 */
@Composable
fun E横向布局(
    modifier: Modifier = Modifier,
    间距: Dp = 0.dp,
    横向排列: Arrangement.Horizontal = if (间距 > 0.dp) Arrangement.spacedBy(间距) else Arrangement.Start,
    纵向对齐: Alignment.Vertical = Alignment.CenterVertically,
    content: @Composable RowScope.() -> Unit
) {
    Row(
        modifier = modifier,
        horizontalArrangement = 横向排列,
        verticalAlignment = 纵向对齐,
        content = content
    )
}

/**
 * Declarative stacked layout alias (`Box`) for OpenEasy UI emitter.
 */
@Composable
fun E层叠布局(
    modifier: Modifier = Modifier,
    对齐: Alignment = Alignment.TopStart,
    content: @Composable BoxScope.() -> Unit
) {
    Box(
        modifier = modifier,
        contentAlignment = 对齐,
        content = content
    )
}

/**
 * Declarative spacer alias (`Spacer`) for OpenEasy UI emitter.
 */
@Composable
fun E间距(
    高度: Dp = 0.dp,
    宽度: Dp = 0.dp
) {
    val spacerModifier = when {
        高度 > 0.dp && 宽度 > 0.dp -> Modifier.size(width = 宽度, height = 高度)
        高度 > 0.dp -> Modifier.height(高度)
        宽度 > 0.dp -> Modifier.width(宽度)
        else -> Modifier
    }
    Spacer(modifier = spacerModifier)
}
