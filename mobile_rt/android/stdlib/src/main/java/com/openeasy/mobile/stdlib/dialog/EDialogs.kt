package com.openeasy.mobile.stdlib

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Error
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import kotlinx.coroutines.delay
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import com.openeasy.mobile.ui.E当前主题
import com.openeasy.mobile.ui.eGlassRimBorder
import java.util.Locale

/**
 * Pulsr Liquid Glass 风格确认弹窗。
 * 全部色彩均取自 [E当前主题] 设计令牌，自动适配浅瓷白与暖炭黑双模式。
 */
@Composable
fun E确认弹窗(
    显示: Boolean,
    标题: String,
    正文: String,
    确认文字: String = "确认",
    取消文字: String = "取消",
    确认回调: () -> Unit,
    取消回调: () -> Unit,
) {
    if (!显示) return
    val palette = E当前主题

    Dialog(
        onDismissRequest = 取消回调,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 24.dp)
                .widthIn(max = 360.dp),
            shape = RoundedCornerShape(28.dp),
            color = palette.BgSurface,
            border = eGlassRimBorder(palette),
            shadowElevation = if (palette.isDark) 0.dp else 12.dp,
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 22.dp, vertical = 22.dp),
            ) {
                if (标题.isNotBlank()) {
                    Text(
                        text = 标题,
                        fontSize = 18.sp,
                        lineHeight = 24.sp,
                        fontWeight = FontWeight.Bold,
                        color = palette.TextPrimary,
                    )
                    Spacer(Modifier.height(10.dp))
                }

                if (正文.isNotBlank()) {
                    Text(
                        text = 正文,
                        fontSize = 14.sp,
                        lineHeight = 21.sp,
                        fontWeight = FontWeight.Normal,
                        color = palette.TextSecondary,
                    )
                    Spacer(Modifier.height(22.dp))
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Surface(
                        onClick = 取消回调,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(999.dp),
                        color = palette.BgSurfaceElevated,
                        border = BorderStroke(1.dp, palette.BorderSubtle),
                    ) {
                        Box(
                            modifier = Modifier.padding(vertical = 12.dp, horizontal = 14.dp),
                            contentAlignment = Alignment.Center,
                        ) {
                            Text(
                                text = 取消文字,
                                fontSize = 14.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.TextPrimary,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }

                    Surface(
                        onClick = 确认回调,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(999.dp),
                        color = palette.ActionPrimaryBg,
                        shadowElevation = if (palette.isDark) 0.dp else 3.dp,
                    ) {
                        Box(
                            modifier = Modifier.padding(vertical = 12.dp, horizontal = 14.dp),
                            contentAlignment = Alignment.Center,
                        ) {
                            Text(
                                text = 确认文字,
                                fontSize = 14.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.ActionPrimaryFg,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }
            }
        }
    }
}

/**
 * Pulsr Liquid Glass 风格底部玻璃抽屉弹窗。
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun E底部玻璃弹窗(
    显示: Boolean,
    标题: String,
    关闭回调: () -> Unit,
    content: @Composable ColumnScope.() -> Unit,
) {
    if (!显示) return
    val palette = E当前主题
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)

    ModalBottomSheet(
        onDismissRequest = 关闭回调,
        sheetState = sheetState,
        shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
        containerColor = palette.BgSurface,
        contentColor = palette.TextPrimary,
        scrimColor = palette.Scrim,
        dragHandle = {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 12.dp, bottom = 6.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Box(
                    modifier = Modifier
                        .width(38.dp)
                        .height(4.dp)
                        .clip(CircleShape)
                        .background(palette.BorderHighlight),
                )
            }
        },
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(bottom = 20.dp),
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = 标题,
                    fontSize = 17.sp,
                    lineHeight = 23.sp,
                    fontWeight = FontWeight.Bold,
                    color = palette.TextPrimary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                Spacer(Modifier.width(12.dp))
                Surface(
                    onClick = 关闭回调,
                    shape = CircleShape,
                    color = palette.BgSurfaceElevated,
                    border = BorderStroke(1.dp, palette.BorderSubtle),
                    modifier = Modifier.size(32.dp),
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = Icons.Rounded.Close,
                            contentDescription = "关闭",
                            tint = palette.TextSecondary,
                            modifier = Modifier.size(17.dp),
                        )
                    }
                }
            }

            HorizontalDivider(
                thickness = 1.dp,
                color = palette.BorderSubtle,
            )

            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp, vertical = 16.dp),
                content = content,
            )
        }
    }
}

private data class EToastVisualStyle(
    val accent: Color,
    val container: Color,
    val icon: ImageVector,
)

/**
 * Pulsr Liquid Glass 风格顶部悬浮轻提示条。
 *
 * [类型] 语义配色映射（100% 取自 [E当前主题]）：
 * - `"success"` -> `Emerald`
 * - `"warn"` / `"warning"` -> `Amber`
 * - `"error"` -> `Rose`
 * - 其余 / `"info"` -> `Cyan`
 */
@Composable
fun E顶部轻提示(
    显示: Boolean,
    内容: String,
    类型: String = "info",
    关闭回调: (() -> Unit)? = null,
    自动关闭毫秒: Long = 2600L,
) {
    LaunchedEffect(显示, 内容, 自动关闭毫秒) {
        if (显示 && 自动关闭毫秒 > 0L && 关闭回调 != null) {
            delay(自动关闭毫秒)
            关闭回调()
        }
    }
    val palette = E当前主题
    val visual = when (类型.trim().lowercase(Locale.ROOT)) {
        "success" -> EToastVisualStyle(
            accent = palette.Emerald,
            container = palette.EmeraldContainer,
            icon = Icons.Rounded.CheckCircle,
        )
        "warn", "warning" -> EToastVisualStyle(
            accent = palette.Amber,
            container = palette.AmberContainer,
            icon = Icons.Rounded.Warning,
        )
        "error" -> EToastVisualStyle(
            accent = palette.Rose,
            container = palette.RoseContainer,
            icon = Icons.Rounded.Error,
        )
        else -> EToastVisualStyle(
            accent = palette.Cyan,
            container = palette.CyanContainer,
            icon = Icons.Rounded.Info,
        )
    }

    AnimatedVisibility(
        visible = 显示,
        enter = fadeIn(tween(180)) + slideInVertically(
            animationSpec = tween(220, easing = FastOutSlowInEasing),
            initialOffsetY = { -it },
        ),
        exit = fadeOut(tween(150)) + slideOutVertically(
            animationSpec = tween(180, easing = FastOutSlowInEasing),
            targetOffsetY = { -it },
        ),
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .statusBarsPadding()
                .padding(horizontal = 16.dp, vertical = 10.dp),
            contentAlignment = Alignment.TopCenter,
        ) {
            Surface(
                modifier = Modifier
                    .fillMaxWidth()
                    .widthIn(max = 420.dp),
                shape = RoundedCornerShape(20.dp),
                color = palette.DockBg,
                border = BorderStroke(1.dp, visual.accent.copy(alpha = 0.35f)),
                shadowElevation = if (palette.isDark) 4.dp else 8.dp,
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(
                        modifier = Modifier
                            .size(30.dp)
                            .clip(CircleShape)
                            .background(visual.container),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = visual.icon,
                            contentDescription = 类型,
                            tint = visual.accent,
                            modifier = Modifier.size(18.dp),
                        )
                    }

                    Spacer(Modifier.width(12.dp))

                    Text(
                        text = 内容,
                        fontSize = 13.5.sp,
                        lineHeight = 19.sp,
                        fontWeight = FontWeight.Medium,
                        color = palette.TextPrimary,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f),
                    )

                    if (关闭回调 != null) {
                        Spacer(Modifier.width(8.dp))
                        Box(
                            modifier = Modifier
                                .size(28.dp)
                                .clip(CircleShape)
                                .clickable(onClick = 关闭回调),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.Close,
                                contentDescription = "关闭提示",
                                tint = palette.TextMuted,
                                modifier = Modifier.size(16.dp),
                            )
                        }
                    }
                }
            }
        }
    }
}

/**
 * Pulsr 风格圆角平滑动画进度条，支持左侧标签与右侧状态数值排版。
 *
 * [进度] 范围为 `0f..1f`（越界或非有限值会自动安全夹紧）。
 */
@Composable
fun E进度条(
    进度: Float,
    标签: String = "",
    右侧文字: String = "",
    modifier: Modifier = Modifier,
) {
    val palette = E当前主题
    val targetProgress = if (进度.isFinite()) 进度.coerceIn(0f, 1f) else 0f
    val animatedProgress by animateFloatAsState(
        targetValue = targetProgress,
        animationSpec = tween(durationMillis = 360, easing = FastOutSlowInEasing),
        label = "e_progress_bar",
    )

    Column(modifier = modifier.fillMaxWidth()) {
        if (标签.isNotBlank() || 右侧文字.isNotBlank()) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(
                    text = 标签,
                    fontSize = 12.5.sp,
                    lineHeight = 17.sp,
                    fontWeight = FontWeight.SemiBold,
                    color = palette.TextPrimary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                if (右侧文字.isNotBlank()) {
                    Spacer(Modifier.width(10.dp))
                    Text(
                        text = 右侧文字,
                        fontSize = 12.sp,
                        lineHeight = 16.sp,
                        fontWeight = FontWeight.SemiBold,
                        letterSpacing = 0.3.sp,
                        color = if (targetProgress >= 0.999f) palette.Emerald else palette.TextSecondary,
                        maxLines = 1,
                    )
                }
            }
            Spacer(Modifier.height(7.dp))
        }

        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(8.dp)
                .clip(RoundedCornerShape(999.dp))
                .background(palette.RingTrack),
        ) {
            if (animatedProgress > 0f) {
                val fillBrush = if (targetProgress >= 0.999f) {
                    Brush.horizontalGradient(listOf(palette.Emerald, palette.EmeraldBright))
                } else {
                    Brush.horizontalGradient(listOf(palette.Cyan, palette.Emerald))
                }
                Box(
                    modifier = Modifier
                        .fillMaxHeight()
                        .fillMaxWidth(fraction = animatedProgress)
                        .clip(RoundedCornerShape(999.dp))
                        .background(fillBrush),
                )
            }
        }
    }
}

/**
 * Pulsr Liquid Glass 风格全屏加载等待遮罩，自动拦截底层点击防止重复提交。
 */
@Composable
fun E加载等待遮罩(
    显示: Boolean,
    提示文字: String = "正在处理...",
) {
    val palette = E当前主题

    AnimatedVisibility(
        visible = 显示,
        enter = fadeIn(tween(180)),
        exit = fadeOut(tween(150)),
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(palette.Scrim)
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {},
                ),
            contentAlignment = Alignment.Center,
        ) {
            Surface(
                shape = RoundedCornerShape(24.dp),
                color = palette.BgSurface,
                border = eGlassRimBorder(palette),
                shadowElevation = if (palette.isDark) 0.dp else 10.dp,
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 28.dp, vertical = 22.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(32.dp),
                        strokeWidth = 3.dp,
                        color = palette.ActionPrimaryBg,
                        trackColor = palette.RingTrack,
                    )
                    if (提示文字.isNotBlank()) {
                        Text(
                            text = 提示文字,
                            fontSize = 13.5.sp,
                            lineHeight = 19.sp,
                            fontWeight = FontWeight.Medium,
                            color = palette.TextPrimary,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
            }
        }
    }
}
