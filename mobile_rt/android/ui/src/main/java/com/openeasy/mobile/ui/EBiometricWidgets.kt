package com.openeasy.mobile.ui

import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * Pulsr-style breathing luminous biometric aura orb + airy thin-weight big numeral
 * paired with two generalized side-by-side Liquid Glass metric capsules.
 */
@Composable
fun E呼吸光晕评分(
    总分: Int,
    标签: String = "INDEX",
    等级: String = "",
    左指标名: String = "",
    左指标值: Int = 0,
    左副标题: String = "",
    右指标名: String = "",
    右指标值: Int = 0,
    右副标题: String = "",
    刷新键: Int = 0,
    modifier: Modifier = Modifier,
    单位: String = "分",
    变化值: Int? = null,
    左强调色: Color = E当前主题.Cyan,
    右强调色: Color = eScoreAccentColor(右指标值),
    左点击: (() -> Unit)? = null,
    右点击: (() -> Unit)? = null
) {
    val palette = E当前主题
    val primaryAccent = eScoreAccentColor(总分)
    val secondaryGlow = when {
        总分 >= 85 -> palette.Cyan
        总分 >= 72 -> Color(0xFFE0885B)
        else -> Color(0xFFE58A6C)
    }

    var targetScore by remember(刷新键) { mutableFloatStateOf(0f) }
    LaunchedEffect(总分, 刷新键) {
        targetScore = 总分.coerceIn(0, 100).toFloat()
    }
    val animScore by animateFloatAsState(
        targetValue = targetScore,
        animationSpec = tween(durationMillis = 820, easing = FastOutSlowInEasing),
        label = "e_hero_score"
    )

    val infinite = rememberInfiniteTransition(label = "e_iris_orb")
    val phase by infinite.animateFloat(
        initialValue = 0f,
        targetValue = (2.0 * PI).toFloat(),
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 5400, easing = LinearEasing),
            repeatMode = RepeatMode.Restart
        ),
        label = "e_orb_phase"
    )

    Column(
        modifier = modifier.fillMaxWidth(),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        // Organic luminous breathing aura orb with 3 layered translucent silk ribbons
        Box(
            modifier = Modifier.size(134.dp),
            contentAlignment = Alignment.Center
        ) {
            Canvas(modifier = Modifier.fillMaxSize()) {
                val cx = size.width * 0.5f
                val cy = size.height * 0.5f
                val r = size.minDimension * 0.46f
                val breathe = 1f + 0.035f * sin(phase)

                // Soft diffuse ambient aura
                drawCircle(
                    brush = Brush.radialGradient(
                        colors = listOf(
                            primaryAccent.copy(alpha = if (palette.isDark) 0.34f else 0.26f),
                            secondaryGlow.copy(alpha = if (palette.isDark) 0.16f else 0.14f),
                            Color.Transparent
                        ),
                        center = Offset(cx, cy),
                        radius = r * 1.15f * breathe
                    ),
                    radius = r * 1.15f * breathe,
                    center = Offset(cx, cy)
                )

                // Inner subtle porcelain / carbon glass halo ring
                drawCircle(
                    color = primaryAccent.copy(alpha = if (palette.isDark) 0.20f else 0.16f),
                    radius = r * 0.78f * breathe,
                    center = Offset(cx, cy),
                    style = Stroke(width = 1.2.dp.toPx())
                )

                // Flowing silk light ribbons (3 layered translucent waves)
                val waveW = r * 1.32f
                val startX = cx - waveW * 0.5f
                val endX = cx + waveW * 0.5f
                for (layer in 0..2) {
                    val shift = layer * 1.1f
                    val amp = (11f - layer * 2.5f).dp.toPx()
                    val path = Path().apply {
                        moveTo(startX, cy)
                        cubicTo(
                            cx - waveW * 0.18f, cy - amp * sin(phase + shift),
                            cx + waveW * 0.18f, cy + amp * cos(phase + shift),
                            endX, cy
                        )
                    }
                    val ribbonColor = when (layer) {
                        0 -> secondaryGlow.copy(alpha = if (palette.isDark) 0.72f else 0.65f)
                        1 -> primaryAccent.copy(alpha = if (palette.isDark) 0.88f else 0.82f)
                        else -> Color.White.copy(alpha = if (palette.isDark) 0.92f else 0.95f)
                    }
                    val glowWidth = (12f - layer * 3.5f).dp.toPx()
                    drawPath(
                        path = path,
                        color = ribbonColor.copy(alpha = ribbonColor.alpha * 0.30f),
                        style = Stroke(width = glowWidth, cap = StrokeCap.Round)
                    )
                    drawPath(
                        path = path,
                        color = ribbonColor,
                        style = Stroke(width = (3.4f - layer * 0.7f).dp.toPx(), cap = StrokeCap.Round)
                    )
                }
            }
        }

        // Airy thin-weight big score numeral (Pulsr typography cadence)
        Row(
            verticalAlignment = Alignment.Bottom,
            horizontalArrangement = Arrangement.Center
        ) {
            Text(
                text = "${animScore.roundToInt()}",
                fontSize = 58.sp,
                lineHeight = 60.sp,
                fontWeight = FontWeight.Light,
                letterSpacing = (-2.0).sp,
                color = palette.TextPrimary
            )
            if (单位.isNotBlank()) {
                Text(
                    text = 单位,
                    fontSize = 20.sp,
                    fontWeight = FontWeight.Light,
                    color = palette.TextSecondary,
                    modifier = Modifier.padding(start = 3.dp, bottom = 10.dp)
                )
            }
        }

        val subtitleLine = when {
            标签.isNotBlank() && 等级.isNotBlank() -> "$标签  ·  $等级"
            标签.isNotBlank() -> 标签
            else -> 等级
        }
        if (subtitleLine.isNotBlank() || (变化值 != null && 变化值 != 0)) {
            Spacer(Modifier.height(4.dp))
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                if (subtitleLine.isNotBlank()) {
                    Text(
                        text = subtitleLine,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Medium,
                        letterSpacing = 1.6.sp,
                        color = palette.TextSecondary
                    )
                }
                if (变化值 != null && 变化值 != 0) {
                    Text(
                        text = if (变化值 > 0) "+$变化值" else "$变化值",
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        color = if (变化值 > 0) palette.Emerald else palette.Rose
                    )
                }
            }
        }

        val showMetricCapsules =
            左指标名.isNotBlank() || 左副标题.isNotBlank() || 左指标值 > 0 ||
                右指标名.isNotBlank() || 右副标题.isNotBlank() || 右指标值 > 0

        if (showMetricCapsules) {
            Spacer(Modifier.height(14.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                ELiquidGlassMetricCapsule(
                    metricName = 左指标名,
                    metricScore = 左指标值,
                    unit = 单位,
                    subtitle = 左副标题,
                    accent = 左强调色,
                    refreshKey = 刷新键,
                    onClick = 左点击,
                    modifier = Modifier.weight(1f)
                )
                ELiquidGlassMetricCapsule(
                    metricName = 右指标名,
                    metricScore = 右指标值,
                    unit = 单位,
                    subtitle = 右副标题,
                    accent = 右强调色,
                    refreshKey = 刷新键,
                    onClick = 右点击,
                    modifier = Modifier.weight(1f)
                )
            }
        }
    }
}

/** English alias for [E呼吸光晕评分]. */
@Composable
fun EPulsrScoreHero(
    score: Int,
    label: String = "INDEX",
    grade: String = "",
    leftName: String = "",
    leftValue: Int = 0,
    leftSubtitle: String = "",
    rightName: String = "",
    rightValue: Int = 0,
    rightSubtitle: String = "",
    refreshKey: Int = 0,
    modifier: Modifier = Modifier,
    unit: String = "分",
    deltaScore: Int? = null,
    leftAccent: Color = E当前主题.Cyan,
    rightAccent: Color = eScoreAccentColor(rightValue),
    onLeftClick: (() -> Unit)? = null,
    onRightClick: (() -> Unit)? = null
) {
    E呼吸光晕评分(
        总分 = score,
        标签 = label,
        等级 = grade,
        左指标名 = leftName,
        左指标值 = leftValue,
        左副标题 = leftSubtitle,
        右指标名 = rightName,
        右指标值 = rightValue,
        右副标题 = rightSubtitle,
        刷新键 = refreshKey,
        modifier = modifier,
        单位 = unit,
        变化值 = deltaScore,
        左强调色 = leftAccent,
        右强调色 = rightAccent,
        左点击 = onLeftClick,
        右点击 = onRightClick
    )
}

@Composable
private fun ELiquidGlassMetricCapsule(
    metricName: String,
    metricScore: Int,
    unit: String,
    subtitle: String,
    accent: Color,
    refreshKey: Int,
    onClick: (() -> Unit)?,
    modifier: Modifier = Modifier
) {
    val palette = E当前主题
    var target by remember(refreshKey) { mutableFloatStateOf(0f) }
    LaunchedEffect(metricScore, refreshKey) {
        target = metricScore.coerceIn(0, 100) / 100f
    }
    val progress by animateFloatAsState(
        targetValue = target,
        animationSpec = tween(durationMillis = 760, easing = FastOutSlowInEasing),
        label = "e_pill_ring"
    )

    E液态玻璃卡片(
        modifier = modifier,
        形状 = RoundedCornerShape(999.dp),
        onClick = onClick
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Canvas(modifier = Modifier.size(34.dp)) {
                val strokePx = 3.6.dp.toPx()
                val pad = strokePx / 2f + 1f
                val arcSize = Size(size.width - pad * 2f, size.height - pad * 2f)
                drawArc(
                    color = palette.RingTrack,
                    startAngle = -90f,
                    sweepAngle = 360f,
                    useCenter = false,
                    topLeft = Offset(pad, pad),
                    size = arcSize,
                    style = Stroke(width = strokePx, cap = StrokeCap.Round)
                )
                drawArc(
                    color = accent,
                    startAngle = -90f,
                    sweepAngle = (360f * progress).coerceAtLeast(8f),
                    useCenter = false,
                    topLeft = Offset(pad, pad),
                    size = arcSize,
                    style = Stroke(width = strokePx, cap = StrokeCap.Round)
                )
            }
            Spacer(Modifier.width(11.dp))
            Column(modifier = Modifier.weight(1f)) {
                Row(
                    verticalAlignment = Alignment.Bottom,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Text(
                        text = "$metricScore$unit",
                        fontSize = 17.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = palette.TextPrimary,
                        maxLines = 1
                    )
                    if (metricName.isNotBlank() && subtitle.isNotBlank()) {
                        Text(
                            text = metricName,
                            fontSize = 10.5.sp,
                            fontWeight = FontWeight.SemiBold,
                            color = palette.TextSecondary,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.padding(bottom = 2.dp)
                        )
                    }
                }
                val caption = when {
                    subtitle.isNotBlank() -> subtitle
                    metricName.isNotBlank() -> metricName
                    else -> ""
                }
                if (caption.isNotBlank()) {
                    Text(
                        text = caption,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.Medium,
                        color = palette.TextMuted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }
}

/**
 * Animated circular biometric score ring with thin-weight numeral, unit, and title/subtitle.
 */
@Composable
fun E评分环(
    score: Int,
    label: String,
    unit: String = "分",
    size: Dp = 90.dp,
    accent: Color = eScoreAccentColor(score),
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    refreshKey: Int = 0,
    strokeWidth: Dp = 7.dp,
    valueFontSize: TextUnit = 24.sp,
    accentEnd: Color = accent
) {
    val palette = E当前主题
    var target by remember(refreshKey) { mutableFloatStateOf(0f) }
    LaunchedEffect(score, refreshKey) {
        target = score.coerceIn(0, 100) / 100f
    }
    val progress by animateFloatAsState(
        targetValue = target,
        animationSpec = tween(durationMillis = 800, easing = FastOutSlowInEasing),
        label = "e_ring_progress"
    )

    Column(
        modifier = modifier,
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(
            modifier = Modifier.size(size),
            contentAlignment = Alignment.Center
        ) {
            Canvas(modifier = Modifier.size(size)) {
                val strokePx = strokeWidth.toPx()
                val pad = strokePx / 2f + 2f
                val arcSize = Size(this.size.width - pad * 2f, this.size.height - pad * 2f)
                val topLeft = Offset(pad, pad)

                drawArc(
                    color = palette.RingTrack,
                    startAngle = -90f,
                    sweepAngle = 360f,
                    useCenter = false,
                    topLeft = topLeft,
                    size = arcSize,
                    style = Stroke(width = strokePx, cap = StrokeCap.Round)
                )

                drawArc(
                    brush = Brush.sweepGradient(
                        0.0f to accent,
                        0.7f to accentEnd,
                        1.0f to accent
                    ),
                    startAngle = -90f,
                    sweepAngle = (360f * progress).coerceAtLeast(5f),
                    useCenter = false,
                    topLeft = topLeft,
                    size = arcSize,
                    style = Stroke(width = strokePx, cap = StrokeCap.Round)
                )
            }

            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                Text(
                    text = "${(progress * 100f).roundToInt()}",
                    fontSize = valueFontSize,
                    fontWeight = FontWeight.Light,
                    color = palette.TextPrimary
                )
                if (unit.isNotBlank()) {
                    Text(
                        text = unit,
                        fontSize = 10.sp,
                        fontWeight = FontWeight.Medium,
                        color = palette.TextMuted
                    )
                }
            }
        }
        Spacer(Modifier.height(7.dp))
        Text(
            text = label,
            fontSize = 12.5.sp,
            fontWeight = FontWeight.SemiBold,
            color = palette.TextPrimary
        )
        if (!subtitle.isNullOrBlank()) {
            Text(
                text = subtitle,
                fontSize = 10.5.sp,
                color = palette.TextMuted
            )
        }
    }
}

/** English alias for [E评分环]. */
@Composable
fun EBiometricScoreRing(
    score: Int,
    label: String,
    unit: String = "分",
    size: Dp = 90.dp,
    accent: Color = eScoreAccentColor(score),
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    refreshKey: Int = 0,
    strokeWidth: Dp = 7.dp,
    valueFontSize: TextUnit = 24.sp,
    accentEnd: Color = accent
) {
    E评分环(
        score = score,
        label = label,
        unit = unit,
        size = size,
        accent = accent,
        modifier = modifier,
        subtitle = subtitle,
        refreshKey = refreshKey,
        strokeWidth = strokeWidth,
        valueFontSize = valueFontSize,
        accentEnd = accentEnd
    )
}

/**
 * Refined 3-zone clinical threshold gradient bar with luminous marker dot.
 * Completely domain-independent; adapts automatically to Warm Porcelain Light & Warm Carbon Dark.
 */
@Composable
fun E临床三色条(
    当前值: Float,
    最小值: Float,
    最大值: Float,
    正常阈值: Float,
    严重阈值: Float,
    越高越好: Boolean = false,
    左标签: String = "",
    中标签: String = "",
    右标签: String = "",
    状态色: Color? = null,
    modifier: Modifier = Modifier
) {
    val palette = E当前主题
    val span = (最大值 - 最小值).coerceAtLeast(0.01f)
    val fraction = ((当前值 - 最小值) / span).coerceIn(0.02f, 0.98f)
    val markerColor = 状态色 ?: if (越高越好) {
        when {
            当前值 >= 正常阈值 -> palette.Emerald
            当前值 >= 严重阈值 -> palette.Amber
            else -> palette.Rose
        }
    } else {
        when {
            当前值 <= 正常阈值 -> palette.Emerald
            当前值 <= 严重阈值 -> palette.Amber
            else -> palette.Rose
        }
    }

    Column(modifier = modifier.fillMaxWidth()) {
        Canvas(
            modifier = Modifier
                .fillMaxWidth()
                .height(18.dp)
        ) {
            val barH = 5.dp.toPx()
            val yTop = (size.height - barH) * 0.5f
            val corner = CornerRadius(barH / 2f, barH / 2f)

            val stops = if (越高越好) {
                val pSev = ((严重阈值 - 最小值) / span).coerceIn(0.15f, 0.65f)
                val pNorm = ((正常阈值 - 最小值) / span).coerceIn(pSev + 0.1f, 0.90f)
                arrayOf(
                    0.0f to palette.Rose.copy(alpha = 0.78f),
                    pSev to palette.Amber.copy(alpha = 0.78f),
                    pNorm to palette.Emerald.copy(alpha = 0.82f),
                    1.0f to palette.Emerald
                )
            } else {
                val pNorm = ((正常阈值 - 最小值) / span).coerceIn(0.12f, 0.55f)
                val pSev = ((严重阈值 - 最小值) / span).coerceIn(pNorm + 0.12f, 0.88f)
                arrayOf(
                    0.0f to palette.Emerald,
                    pNorm to palette.Emerald.copy(alpha = 0.82f),
                    pSev to palette.Amber.copy(alpha = 0.78f),
                    1.0f to palette.Rose.copy(alpha = 0.78f)
                )
            }

            drawRoundRect(
                brush = Brush.horizontalGradient(colorStops = stops),
                topLeft = Offset(0f, yTop),
                size = Size(size.width, barH),
                cornerRadius = corner
            )

            val mx = size.width * fraction
            val my = size.height * 0.5f
            drawCircle(
                color = markerColor.copy(alpha = 0.22f),
                radius = 9.dp.toPx(),
                center = Offset(mx, my)
            )
            drawCircle(
                color = if (palette.isDark) palette.BgCanvas else Color.White,
                radius = 6.5.dp.toPx(),
                center = Offset(mx, my)
            )
            drawCircle(
                color = markerColor,
                radius = 4.2.dp.toPx(),
                center = Offset(mx, my)
            )
        }

        if (左标签.isNotBlank() || 中标签.isNotBlank() || 右标签.isNotBlank()) {
            Spacer(Modifier.height(3.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(左标签, fontSize = 10.sp, color = palette.TextMuted)
                Text(中标签, fontSize = 10.sp, color = palette.TextMuted)
                Text(右标签, fontSize = 10.sp, color = palette.TextMuted)
            }
        }
    }
}

/** English alias for [E临床三色条]. */
@Composable
fun EClinicalRangeBar(
    value: Float,
    minValue: Float,
    maxValue: Float,
    normalThreshold: Float,
    severeThreshold: Float,
    higherIsBetter: Boolean = false,
    leftLabel: String = "",
    centerLabel: String = "",
    rightLabel: String = "",
    statusColor: Color? = null,
    modifier: Modifier = Modifier
) {
    E临床三色条(
        当前值 = value,
        最小值 = minValue,
        最大值 = maxValue,
        正常阈值 = normalThreshold,
        严重阈值 = severeThreshold,
        越高越好 = higherIsBetter,
        左标签 = leftLabel,
        中标签 = centerLabel,
        右标签 = rightLabel,
        状态色 = statusColor,
        modifier = modifier
    )
}
