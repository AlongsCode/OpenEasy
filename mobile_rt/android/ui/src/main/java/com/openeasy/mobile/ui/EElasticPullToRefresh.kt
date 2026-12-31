package com.openeasy.mobile.ui

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.nestedscroll.NestedScrollConnection
import androidx.compose.ui.input.nestedscroll.NestedScrollSource
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Velocity
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.sin

/**
 * Elastic Satin Membrane & Unfolding Bionic Spine Pull-to-Refresh container.
 *
 * Visual polish:
 * - `.clipToBounds()` prevents header overflow when idle
 * - Warm Porcelain pearl silk tension folds (Light) & Warm Carbon satin folds (Dark)
 * - Real-time horizontal finger X tracking shifts the pull apex smoothly
 * - Unfolding 5-node bionic spine + haptic threshold tick + clean text clearance (zero overlap)
 */
@Composable
fun E弹性下拉刷新(
    正在刷新: Boolean,
    刷新回调: () -> Unit,
    modifier: Modifier = Modifier,
    下拉提示: String = "下拉触发弹性刷新",
    松手提示: String = "松手立即刷新",
    刷新中提示: String = "正在同步数据...",
    content: @Composable () -> Unit
) {
    val palette = E当前主题
    val density = LocalDensity.current
    val haptic = LocalHapticFeedback.current
    val scope = rememberCoroutineScope()

    val currentIsRefreshing by rememberUpdatedState(正在刷新)
    val currentOnRefresh by rememberUpdatedState(刷新回调)

    val triggerPx = with(density) { 104.dp.toPx() }
    val maxPullPx = with(density) { 176.dp.toPx() }
    val refreshingHoldPx = with(density) { 86.dp.toPx() }

    val pullOffset = remember { Animatable(0f) }
    var dragCenterFraction by remember { mutableFloatStateOf(0.5f) }
    var thresholdCrossed by remember { mutableStateOf(false) }

    LaunchedEffect(正在刷新) {
        if (正在刷新) {
            pullOffset.animateTo(
                targetValue = refreshingHoldPx,
                animationSpec = spring(
                    dampingRatio = Spring.DampingRatioMediumBouncy,
                    stiffness = Spring.StiffnessMediumLow
                )
            )
        } else {
            thresholdCrossed = false
            pullOffset.animateTo(
                targetValue = 0f,
                animationSpec = spring(
                    dampingRatio = 0.58f,
                    stiffness = Spring.StiffnessLow
                )
            )
        }
    }

    val nestedScrollConnection = remember(triggerPx, maxPullPx, refreshingHoldPx) {
        object : NestedScrollConnection {
            override fun onPreScroll(available: Offset, source: NestedScrollSource): Offset {
                if (source == NestedScrollSource.UserInput && available.y < 0f && pullOffset.value > 0f) {
                    val consumedY = available.y.coerceAtLeast(-pullOffset.value)
                    scope.launch {
                        pullOffset.snapTo((pullOffset.value + consumedY).coerceAtLeast(0f))
                    }
                    return Offset(0f, consumedY)
                }
                return Offset.Zero
            }

            override fun onPostScroll(
                consumed: Offset,
                available: Offset,
                source: NestedScrollSource
            ): Offset {
                if (source == NestedScrollSource.UserInput && available.y > 0f && !currentIsRefreshing) {
                    val current = pullOffset.value
                    val resistance = (1f - (current / maxPullPx).coerceIn(0f, 0.88f)) * 0.62f
                    val next = (current + available.y * resistance).coerceIn(0f, maxPullPx)
                    if (next >= triggerPx && !thresholdCrossed) {
                        thresholdCrossed = true
                        haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                    } else if (next < triggerPx * 0.92f && thresholdCrossed) {
                        thresholdCrossed = false
                    }
                    scope.launch {
                        pullOffset.snapTo(next)
                    }
                    return Offset(0f, available.y)
                }
                return Offset.Zero
            }

            override suspend fun onPreFling(available: Velocity): Velocity {
                if (pullOffset.value > 0f && !currentIsRefreshing) {
                    if (pullOffset.value >= triggerPx) {
                        currentOnRefresh()
                        pullOffset.animateTo(
                            targetValue = refreshingHoldPx,
                            animationSpec = spring(
                                dampingRatio = Spring.DampingRatioMediumBouncy,
                                stiffness = Spring.StiffnessMediumLow
                            )
                        )
                    } else {
                        thresholdCrossed = false
                        pullOffset.animateTo(
                            targetValue = 0f,
                            animationSpec = spring(
                                dampingRatio = 0.56f,
                                stiffness = Spring.StiffnessLow
                            )
                        )
                    }
                    return Velocity(0f, available.y)
                }
                return Velocity.Zero
            }
        }
    }

    val offsetPx = pullOffset.value
    val clampedProgress = (offsetPx / triggerPx).coerceIn(0f, 1f)

    val infinite = rememberInfiniteTransition(label = "e_refresh_pulse")
    val pulsePhase by infinite.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 950, easing = LinearEasing),
            repeatMode = RepeatMode.Restart
        ),
        label = "e_pulse"
    )

    Box(
        modifier = modifier
            .fillMaxSize()
            .clipToBounds()
            .background(palette.BgCanvas)
            .pointerInput(Unit) {
                awaitPointerEventScope {
                    while (true) {
                        val event = awaitPointerEvent(PointerEventPass.Initial)
                        val pt = event.changes.firstOrNull { it.pressed }
                        if (pt != null && size.width > 0) {
                            val rawFrac = (pt.position.x / size.width.toFloat()).coerceIn(0.28f, 0.72f)
                            dragCenterFraction = dragCenterFraction * 0.65f + rawFrac * 0.35f
                        } else if (event.changes.none { it.pressed }) {
                            dragCenterFraction = 0.5f
                        }
                    }
                }
            }
            .nestedScroll(nestedScrollConnection)
    ) {
        val sheetRadius = (clampedProgress * 26f).dp
        val pageScale = 1f - clampedProgress * 0.015f
        Box(
            modifier = Modifier
                .fillMaxSize()
                .graphicsLayer {
                    translationY = offsetPx
                    scaleX = pageScale
                    scaleY = 1f - clampedProgress * 0.008f
                }
                .clip(RoundedCornerShape(topStart = sheetRadius, topEnd = sheetRadius))
        ) {
            content()
        }

        if (offsetPx > 2f || 正在刷新) {
            val headerHeightDp = with(density) { offsetPx.coerceAtLeast(1f).toDp() }
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(headerHeightDp)
                    .align(Alignment.TopCenter),
                contentAlignment = Alignment.BottomCenter
            ) {
                Canvas(modifier = Modifier.fillMaxSize()) {
                    val w = size.width
                    val apexX = w * dragCenterFraction
                    val apexY = size.height.coerceAtLeast(12f)
                    val ready = clampedProgress >= 0.98f || 正在刷新
                    val spineAccent = if (ready) palette.Emerald else palette.TextPrimary

                    val membraneTop = if (palette.isDark) Color(0xFF222226) else Color(0xFFE4E1DA)
                    val membraneMid = if (palette.isDark) Color(0xFF18181B) else Color(0xFFF6F5F2)
                    val membraneTip = if (palette.isDark) Color(0xFF2A2A30) else Color(0xFFFFFFFF)
                    val foldShadow = if (palette.isDark) Color(0x36FFFFFF) else Color(0x20141416)
                    val foldSpecular = if (palette.isDark) Color(0x18FFFFFF) else Color(0xC0FFFFFF)
                    val rimColor = if (ready) {
                        palette.Emerald
                    } else if (palette.isDark) {
                        Color(0x45FFFFFF)
                    } else {
                        Color(0x2E141416)
                    }

                    // 1. Elastic satin membrane silhouette
                    val membranePath = Path().apply {
                        moveTo(0f, 0f)
                        lineTo(w, 0f)
                        lineTo(w, apexY * 0.12f)
                        cubicTo(
                            w * 0.78f, apexY * 0.18f,
                            apexX + w * 0.22f, apexY * 0.95f,
                            apexX, apexY
                        )
                        cubicTo(
                            apexX - w * 0.22f, apexY * 0.95f,
                            w * 0.22f, apexY * 0.18f,
                            0f, apexY * 0.12f
                        )
                        close()
                    }
                    drawPath(
                        path = membranePath,
                        brush = Brush.verticalGradient(
                            colors = listOf(membraneTop, membraneMid, membraneTip),
                            startY = 0f,
                            endY = apexY
                        )
                    )

                    // 2. Sculpted pearl silk / warm carbon tension folds converging on pull apex
                    val foldCount = 5
                    for (i in 1..foldCount) {
                        val spread = i * 0.095f * w
                        val factor = (1f - i * 0.14f).coerceAtLeast(0.18f) * clampedProgress
                        val leftFold = Path().apply {
                            moveTo((apexX - spread * 1.48f).coerceAtLeast(8f), 2f)
                            quadraticTo(
                                apexX - spread * 0.52f,
                                apexY * (0.44f + i * 0.055f),
                                apexX - 8.dp.toPx() * (i * 0.32f),
                                apexY * 0.86f
                            )
                        }
                        drawPath(
                            path = leftFold,
                            color = foldShadow.copy(alpha = foldShadow.alpha * factor),
                            style = Stroke(width = (2.6f - i * 0.3f).dp.toPx(), cap = StrokeCap.Round)
                        )
                        drawPath(
                            path = leftFold,
                            color = foldSpecular.copy(alpha = foldSpecular.alpha * factor * 0.7f),
                            style = Stroke(width = 1.dp.toPx(), cap = StrokeCap.Round)
                        )
                        val rightFold = Path().apply {
                            moveTo((apexX + spread * 1.48f).coerceAtMost(w - 8f), 2f)
                            quadraticTo(
                                apexX + spread * 0.52f,
                                apexY * (0.44f + i * 0.055f),
                                apexX + 8.dp.toPx() * (i * 0.32f),
                                apexY * 0.86f
                            )
                        }
                        drawPath(
                            path = rightFold,
                            color = foldShadow.copy(alpha = foldShadow.alpha * factor),
                            style = Stroke(width = (2.6f - i * 0.3f).dp.toPx(), cap = StrokeCap.Round)
                        )
                    }

                    // 3. Crisp specular contour rim
                    val rimPath = Path().apply {
                        moveTo(0f, apexY * 0.12f)
                        cubicTo(
                            w * 0.22f, apexY * 0.18f,
                            apexX - w * 0.22f, apexY * 0.95f,
                            apexX, apexY
                        )
                        cubicTo(
                            apexX + w * 0.22f, apexY * 0.95f,
                            w * 0.78f, apexY * 0.18f,
                            w, apexY * 0.12f
                        )
                    }
                    drawPath(
                        path = rimPath,
                        brush = Brush.horizontalGradient(
                            colors = listOf(Color.Transparent, rimColor, rimColor, Color.Transparent)
                        ),
                        style = Stroke(width = 1.5.dp.toPx(), cap = StrokeCap.Round)
                    )

                    // 4. Minimal Dynamic Capsule Pill anchor
                    val pillW = 54.dp.toPx() * (1f + clampedProgress * 0.22f)
                    val pillH = 6.dp.toPx()
                    drawRoundRect(
                        color = if (palette.isDark) Color(0xFF060608) else Color(0xFF1C1C1E),
                        topLeft = Offset(apexX - pillW / 2f, 6.dp.toPx()),
                        size = Size(pillW, pillH),
                        cornerRadius = CornerRadius(pillH / 2f, pillH / 2f)
                    )

                    // 5. Unfolding Articulated Bionic Spine (leaves >= 24dp bottom clearance for zero text overlap)
                    val spineTop = 18.dp.toPx()
                    val spineBottom = (apexY - 34.dp.toPx()).coerceAtLeast(spineTop + 4f)
                    if (spineBottom > spineTop + 10.dp.toPx()) {
                        drawLine(
                            color = spineAccent.copy(alpha = 0.24f),
                            start = Offset(apexX, spineTop),
                            end = Offset(apexX, spineBottom),
                            strokeWidth = 1.2.dp.toPx(),
                            pathEffect = PathEffect.dashPathEffect(floatArrayOf(5f, 5f))
                        )
                        val vertebrae = 5
                        val swayAmp = if (ready) 0f else (1f - clampedProgress) * 12.dp.toPx()
                        for (v in 0 until vertebrae) {
                            val t = v.toFloat() / (vertebrae - 1).toFloat()
                            val y = spineTop + (spineBottom - spineTop) * t
                            val lateralWave = if (正在刷新) {
                                sin((pulsePhase * 2f * PI + v * 0.9).toFloat()) * 3.5.dp.toPx()
                            } else {
                                sin((t * PI).toFloat()) * swayAmp * (if (v % 2 == 0) 1f else -0.6f)
                            }
                            val nodeW = (16f - abs(v - 2) * 2.2f).dp.toPx() * (0.65f + 0.35f * clampedProgress)
                            val nodeH = 3.6.dp.toPx()
                            drawRoundRect(
                                color = spineAccent.copy(alpha = 0.38f + 0.58f * clampedProgress),
                                topLeft = Offset(apexX + lateralWave - nodeW / 2f, y - nodeH / 2f),
                                size = Size(nodeW, nodeH),
                                cornerRadius = CornerRadius(nodeH / 2f, nodeH / 2f)
                            )
                        }
                        drawCircle(
                            color = spineAccent,
                            radius = 3.6.dp.toPx() * clampedProgress.coerceAtLeast(0.4f),
                            center = Offset(apexX, spineBottom + 5.dp.toPx())
                        )
                    }
                }

                if (headerHeightDp >= 58.dp || 正在刷新) {
                    val label = when {
                        正在刷新 -> 刷新中提示
                        clampedProgress >= 0.98f -> 松手提示
                        else -> 下拉提示
                    }
                    Text(
                        text = label,
                        fontSize = 11.sp,
                        lineHeight = 14.sp,
                        fontWeight = FontWeight.Medium,
                        color = if (clampedProgress >= 0.98f || 正在刷新) palette.Emerald else palette.TextSecondary,
                        modifier = Modifier.padding(bottom = 5.dp)
                    )
                }
            }
        }
    }
}

/** English alias for [E弹性下拉刷新]. */
@Composable
fun EElasticPullToRefresh(
    isRefreshing: Boolean,
    onRefresh: () -> Unit,
    modifier: Modifier = Modifier,
    pullLabel: String = "下拉触发弹性刷新",
    releaseLabel: String = "松手立即刷新",
    refreshingLabel: String = "正在同步数据...",
    content: @Composable () -> Unit
) {
    E弹性下拉刷新(
        正在刷新 = isRefreshing,
        刷新回调 = onRefresh,
        modifier = modifier,
        下拉提示 = pullLabel,
        松手提示 = releaseLabel,
        刷新中提示 = refreshingLabel,
        content = content
    )
}
