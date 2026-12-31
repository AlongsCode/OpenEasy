package com.openeasy.mobile.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin

/**
 * Action item descriptor for [E逐层上浮悬浮菜单] / [EStaggeredQuickFab].
 */
data class EQuickFabItem(
    val 标题: String,
    val 图标: ImageVector,
    val 高亮: Boolean = false,
    val 点击: () -> Unit
)

/** Chinese alias for [EQuickFabItem]. */
typealias E快捷菜单项 = EQuickFabItem

/**
 * Staggered Rising Liquid-Glass Pill Menu:
 * Monochrome Obsidian/Ivory circular FAB (`+ -> ×`) lifting frosted glass pills cleanly upward.
 */
@Composable
fun E逐层上浮悬浮菜单(
    已展开: Boolean,
    切换回调: () -> Unit,
    关闭回调: () -> Unit,
    菜单项列表: List<EQuickFabItem>,
    modifier: Modifier = Modifier,
    右边距: Dp = 18.dp,
    底边距: Dp = 14.dp
) {
    val palette = E当前主题
    val haptic = LocalHapticFeedback.current
    val rotation by animateFloatAsState(
        targetValue = if (已展开) 45f else 0f,
        animationSpec = spring(
            dampingRatio = Spring.DampingRatioMediumBouncy,
            stiffness = Spring.StiffnessMedium
        ),
        label = "e_fab_rot"
    )

    Box(modifier = modifier.fillMaxSize()) {
        AnimatedVisibility(
            visible = 已展开,
            enter = fadeIn(tween(180)),
            exit = fadeOut(tween(150))
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(palette.Scrim)
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null
                    ) { 关闭回调() }
            )
        }

        Column(
            modifier = Modifier
                .align(Alignment.BottomEnd)
                .padding(end = 右边距, bottom = 底边距),
            horizontalAlignment = Alignment.End,
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            菜单项列表.forEachIndexed { idx, action ->
                val reverseOrder = 菜单项列表.lastIndex - idx
                val delayMs = reverseOrder * 45
                AnimatedVisibility(
                    visible = 已展开,
                    enter = fadeIn(tween(durationMillis = 190, delayMillis = delayMs)) +
                        slideInVertically(
                            animationSpec = spring(
                                dampingRatio = 0.68f,
                                stiffness = 420f
                            ),
                            initialOffsetY = { it / 2 + 24 * (reverseOrder + 1) }
                        ) + scaleIn(
                            initialScale = 0.88f,
                            animationSpec = tween(durationMillis = 200, delayMillis = delayMs)
                        ),
                    exit = fadeOut(tween(120)) +
                        slideOutVertically(
                            animationSpec = tween(140),
                            targetOffsetY = { it / 2 }
                        ) + scaleOut(targetScale = 0.9f, animationSpec = tween(120))
                ) {
                    val isHero = action.高亮
                    Surface(
                        modifier = Modifier
                            .shadow(
                                elevation = if (palette.isDark) 6.dp else 8.dp,
                                shape = RoundedCornerShape(999.dp),
                                ambientColor = Color(0x28000000),
                                spotColor = Color(0x28000000)
                            )
                            .clip(RoundedCornerShape(999.dp))
                            .clickable {
                                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                关闭回调()
                                action.点击()
                            },
                        shape = RoundedCornerShape(999.dp),
                        color = if (isHero) palette.ActionPrimaryBg else palette.DockBg,
                        border = if (isHero) {
                            BorderStroke(1.dp, palette.BorderHighlight)
                        } else {
                            eGlassRimBorder(palette)
                        }
                    ) {
                        Row(
                            modifier = Modifier.padding(
                                start = 18.dp,
                                end = 14.dp,
                                top = 11.dp,
                                bottom = 11.dp
                            ),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(
                                text = action.标题,
                                fontSize = 13.5.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = if (isHero) palette.ActionPrimaryFg else palette.TextPrimary
                            )
                            Spacer(Modifier.width(12.dp))
                            Box(
                                modifier = Modifier
                                    .width(1.dp)
                                    .height(15.dp)
                                    .background(
                                        if (isHero) {
                                            palette.ActionPrimaryFg.copy(alpha = 0.22f)
                                        } else {
                                            palette.BorderHighlight
                                        }
                                    )
                            )
                            Spacer(Modifier.width(10.dp))
                            Icon(
                                imageVector = action.图标,
                                contentDescription = action.标题,
                                tint = if (isHero) palette.ActionPrimaryFg else palette.TextPrimary,
                                modifier = Modifier.size(18.dp)
                            )
                        }
                    }
                }
            }

            // Sleek Monochrome Obsidian / Ivory Liquid-Glass Circular FAB
            Surface(
                modifier = Modifier
                    .size(52.dp)
                    .shadow(
                        elevation = if (palette.isDark) 8.dp else 10.dp,
                        shape = CircleShape,
                        ambientColor = Color(0x36000000),
                        spotColor = Color(0x36000000)
                    )
                    .clip(CircleShape)
                    .clickable {
                        haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                        切换回调()
                    },
                shape = CircleShape,
                color = palette.ActionPrimaryBg,
                border = BorderStroke(1.dp, palette.GlassRimTop.copy(alpha = 0.35f))
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(
                        imageVector = Icons.Rounded.Add,
                        contentDescription = if (已展开) "收起快捷菜单" else "展开快捷操作",
                        tint = palette.ActionPrimaryFg,
                        modifier = Modifier
                            .size(26.dp)
                            .rotate(rotation)
                    )
                }
            }
        }
    }
}

/** English alias for [E逐层上浮悬浮菜单]. */
@Composable
fun EStaggeredQuickFab(
    expanded: Boolean,
    onToggle: () -> Unit,
    onDismiss: () -> Unit,
    items: List<EQuickFabItem>,
    modifier: Modifier = Modifier,
    endPadding: Dp = 18.dp,
    bottomPadding: Dp = 14.dp
) {
    E逐层上浮悬浮菜单(
        已展开 = expanded,
        切换回调 = onToggle,
        关闭回调 = onDismiss,
        菜单项列表 = items,
        modifier = modifier,
        右边距 = endPadding,
        底边距 = bottomPadding
    )
}

/**
 * Tactile Swiss-watch-crown 24-tick radial hold-to-confirm dial.
 */
@Composable
fun E长按确认表盘(
    确认回调: () -> Unit,
    modifier: Modifier = Modifier,
    标签: String = "长按确认",
    已确认标签: String = "已确认",
    尺寸: Dp = 66.dp,
    长按毫秒: Int = 720,
    强调色: Color = E当前主题.Emerald,
    图标: ImageVector = Icons.Rounded.Check
) {
    val palette = E当前主题
    val haptic = LocalHapticFeedback.current
    val scope = rememberCoroutineScope()
    val currentOnConfirmed by rememberUpdatedState(确认回调)
    val sweepProgress = remember { Animatable(0f) }
    var confirmed by remember { mutableStateOf(false) }

    Column(
        modifier = modifier,
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(
            modifier = Modifier
                .size(尺寸)
                .pointerInput(长按毫秒) {
                    detectTapGestures(
                        onPress = {
                            confirmed = false
                            val fillJob = scope.launch {
                                if (sweepProgress.value >= 0.99f) {
                                    sweepProgress.snapTo(0f)
                                }
                                sweepProgress.animateTo(
                                    targetValue = 1f,
                                    animationSpec = tween(
                                        durationMillis = 长按毫秒,
                                        easing = LinearEasing
                                    )
                                )
                                if (sweepProgress.value >= 0.99f) {
                                    confirmed = true
                                    haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                                    currentOnConfirmed()
                                }
                            }
                            tryAwaitRelease()
                            if (!confirmed) {
                                fillJob.cancel()
                                scope.launch {
                                    sweepProgress.animateTo(
                                        targetValue = 0f,
                                        animationSpec = tween(220, easing = FastOutSlowInEasing)
                                    )
                                }
                            }
                        }
                    )
                },
            contentAlignment = Alignment.Center
        ) {
            val progress = sweepProgress.value
            Canvas(modifier = Modifier.fillMaxSize()) {
                val cx = this.size.width / 2f
                val cy = this.size.height / 2f
                val outerR = this.size.minDimension / 2f - 2.dp.toPx()
                val ringR = outerR - 5.dp.toPx()

                val tickCount = 24
                for (i in 0 until tickCount) {
                    val deg = -90f + i * (360f / tickCount)
                    val rad = deg * (PI / 180.0)
                    val active = (i.toFloat() / tickCount) <= progress
                    val inner = outerR - if (i % 6 == 0) 4.dp.toPx() else 2.5.dp.toPx()
                    drawLine(
                        color = if (active) 强调色 else palette.TextMuted.copy(alpha = 0.45f),
                        start = Offset(
                            (cx + cos(rad) * inner).toFloat(),
                            (cy + sin(rad) * inner).toFloat()
                        ),
                        end = Offset(
                            (cx + cos(rad) * outerR).toFloat(),
                            (cy + sin(rad) * outerR).toFloat()
                        ),
                        strokeWidth = if (i % 6 == 0) 1.6.dp.toPx() else 1.1.dp.toPx(),
                        cap = StrokeCap.Round
                    )
                }

                val strokeW = 3.2.dp.toPx()
                drawArc(
                    color = palette.RingTrack,
                    startAngle = -90f,
                    sweepAngle = 360f,
                    useCenter = false,
                    topLeft = Offset(cx - ringR, cy - ringR),
                    size = Size(ringR * 2f, ringR * 2f),
                    style = Stroke(width = strokeW, cap = StrokeCap.Round)
                )

                if (progress > 0.01f) {
                    drawArc(
                        color = 强调色,
                        startAngle = -90f,
                        sweepAngle = 360f * progress,
                        useCenter = false,
                        topLeft = Offset(cx - ringR, cy - ringR),
                        size = Size(ringR * 2f, ringR * 2f),
                        style = Stroke(width = strokeW, cap = StrokeCap.Round)
                    )
                }

                drawCircle(
                    color = if (confirmed) 强调色 else palette.BgSurfaceElevated,
                    radius = ringR - 4.dp.toPx(),
                    center = Offset(cx, cy)
                )
            }

            Icon(
                imageVector = 图标,
                contentDescription = 标签,
                tint = if (confirmed) Color.White else 强调色,
                modifier = Modifier.size(21.dp)
            )
        }
        Spacer(Modifier.height(3.dp))
        Text(
            text = if (confirmed) 已确认标签 else 标签,
            fontSize = 10.sp,
            fontWeight = FontWeight.SemiBold,
            color = if (confirmed) 强调色 else palette.TextMuted
        )
    }
}

/** English alias for [E长按确认表盘]. */
@Composable
fun EHoldToConfirmDial(
    onConfirmed: () -> Unit,
    modifier: Modifier = Modifier,
    label: String = "长按确认",
    confirmedLabel: String = "已确认",
    size: Dp = 66.dp,
    holdDurationMillis: Int = 720,
    accent: Color = E当前主题.Emerald,
    icon: ImageVector = Icons.Rounded.Check
) {
    E长按确认表盘(
        确认回调 = onConfirmed,
        modifier = modifier,
        标签 = label,
        已确认标签 = confirmedLabel,
        尺寸 = size,
        长按毫秒 = holdDurationMillis,
        强调色 = accent,
        图标 = icon
    )
}

/**
 * Navigation item descriptor for [E底部悬浮玻璃导航栏] / [EFloatingGlassDock].
 */
data class EDockItem(
    val 标题: String,
    val 图标: ImageVector
)

/** Chinese alias for [EDockItem]. */
typealias E导航项 = EDockItem

/**
 * Pulsr-style Floating Liquid Glass Capsule (`999.dp`) Bottom Navigation Bar
 * with soft circular active lens pill.
 */
@Composable
fun E底部悬浮玻璃导航栏(
    项目列表: List<EDockItem>,
    当前索引: Int,
    选中回调: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    val palette = E当前主题
    Box(
        modifier = modifier
            .fillMaxWidth()
            .background(Color.Transparent)
            .navigationBarsPadding()
            .padding(horizontal = 18.dp, vertical = 10.dp)
    ) {
        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(999.dp),
            color = palette.DockBg,
            border = eGlassRimBorder(palette),
            shadowElevation = if (palette.isDark) 4.dp else 10.dp
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 6.dp, vertical = 5.dp),
                horizontalArrangement = Arrangement.SpaceEvenly,
                verticalAlignment = Alignment.CenterVertically
            ) {
                项目列表.forEachIndexed { idx, item ->
                    val isSelected = idx == 当前索引
                    val pillBg by animateColorAsState(
                        targetValue = if (isSelected) palette.DockActivePill else Color.Transparent,
                        animationSpec = tween(durationMillis = 180),
                        label = "e_dock_pill"
                    )
                    Column(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(999.dp))
                            .background(pillBg)
                            .clickable { 选中回调(idx) }
                            .padding(vertical = 8.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        Icon(
                            imageVector = item.图标,
                            contentDescription = item.标题,
                            tint = if (isSelected) palette.TextPrimary else palette.TextMuted,
                            modifier = Modifier.size(21.dp)
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = item.标题,
                            fontSize = 10.5.sp,
                            fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium,
                            color = if (isSelected) palette.TextPrimary else palette.TextMuted
                        )
                    }
                }
            }
        }
    }
}

/** English alias for [E底部悬浮玻璃导航栏]. */
@Composable
fun EFloatingGlassDock(
    items: List<EDockItem>,
    selectedIndex: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    E底部悬浮玻璃导航栏(
        项目列表 = items,
        当前索引 = selectedIndex,
        选中回调 = onSelect,
        modifier = modifier
    )
}
