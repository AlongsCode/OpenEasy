package com.openeasy.mobile.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.Icon
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.util.Locale
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * Pulsr Liquid Glass translucent rounded text input field with specular glass rim border,
 * smooth focus highlight, optional label, and optional password masking (`PasswordVisualTransformation`).
 *
 * Uses 100% [E当前主题] semantic tokens with zero hardcoded hex colors.
 */
@Composable
fun E输入框(
    内容: String,
    变更回调: (String) -> Unit,
    modifier: Modifier = Modifier,
    标签: String = "",
    占位提示: String = "",
    密码模式: Boolean = false,
    单行: Boolean = true,
    启用: Boolean = true,
) {
    val palette = E当前主题
    val interactionSource = remember { MutableInteractionSource() }
    val isFocused by interactionSource.collectIsFocusedAsState()
    var passwordVisible by remember(密码模式) { mutableStateOf(false) }

    val labelColor by animateColorAsState(
        targetValue = if (isFocused) palette.TextPrimary else palette.TextSecondary,
        animationSpec = tween(durationMillis = 160),
        label = "e_input_label",
    )
    val containerColor by animateColorAsState(
        targetValue = if (isFocused) {
            palette.BgSurface
        } else {
            palette.BgSurfaceElevated.copy(alpha = if (palette.isDark) 0.86f else 0.72f)
        },
        animationSpec = tween(durationMillis = 180),
        label = "e_input_container",
    )
    val rimTopColor by animateColorAsState(
        targetValue = if (isFocused) {
            palette.Emerald.copy(alpha = if (palette.isDark) 0.80f else 0.70f)
        } else {
            palette.GlassRimTop
        },
        animationSpec = tween(durationMillis = 180),
        label = "e_input_rim_top",
    )
    val rimBottomColor by animateColorAsState(
        targetValue = if (isFocused) {
            palette.Emerald.copy(alpha = if (palette.isDark) 0.42f else 0.36f)
        } else {
            palette.GlassRimBottom
        },
        animationSpec = tween(durationMillis = 180),
        label = "e_input_rim_bottom",
    )

    val visualTransformation = if (密码模式 && !passwordVisible) {
        PasswordVisualTransformation()
    } else {
        VisualTransformation.None
    }

    Column(
        modifier = modifier
            .fillMaxWidth()
            .alpha(if (启用) 1f else 0.52f),
    ) {
        if (标签.isNotBlank()) {
            Text(
                text = 标签,
                fontSize = 12.sp,
                fontWeight = FontWeight.SemiBold,
                color = labelColor,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(start = 2.dp, bottom = 6.dp),
            )
        }

        Surface(
            modifier = Modifier.fillMaxWidth(),
            shape = RoundedCornerShape(16.dp),
            color = containerColor,
            border = BorderStroke(
                width = if (isFocused) 1.25.dp else 1.dp,
                brush = Brush.verticalGradient(listOf(rimTopColor, rimBottomColor)),
            ),
            shadowElevation = if (!palette.isDark && isFocused) 2.dp else 0.dp,
        ) {
            BasicTextField(
                value = 内容,
                onValueChange = 变更回调,
                enabled = 启用,
                singleLine = 单行,
                minLines = if (单行) 1 else 3,
                maxLines = if (单行) 1 else Int.MAX_VALUE,
                interactionSource = interactionSource,
                visualTransformation = visualTransformation,
                keyboardOptions = KeyboardOptions(
                    keyboardType = if (密码模式) KeyboardType.Password else KeyboardType.Text,
                ),
                cursorBrush = SolidColor(palette.Emerald),
                textStyle = TextStyle(
                    fontSize = 14.5.sp,
                    lineHeight = 20.sp,
                    fontWeight = FontWeight.Normal,
                    color = palette.TextPrimary,
                ),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 12.dp),
                decorationBox = { innerTextField ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = if (单行) Alignment.CenterVertically else Alignment.Top,
                    ) {
                        Box(
                            modifier = Modifier.weight(1f),
                            contentAlignment = if (单行) Alignment.CenterStart else Alignment.TopStart,
                        ) {
                            if (内容.isEmpty() && 占位提示.isNotBlank()) {
                                Text(
                                    text = 占位提示,
                                    fontSize = 14.5.sp,
                                    lineHeight = 20.sp,
                                    color = palette.TextMuted,
                                    maxLines = if (单行) 1 else 3,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                            innerTextField()
                        }

                        if (密码模式) {
                            Spacer(Modifier.width(8.dp))
                            Box(
                                modifier = Modifier
                                    .clip(CircleShape)
                                    .clickable(enabled = 启用) {
                                        passwordVisible = !passwordVisible
                                    }
                                    .padding(4.dp),
                                contentAlignment = Alignment.Center,
                            ) {
                                Icon(
                                    imageVector = if (passwordVisible) {
                                        Icons.Rounded.VisibilityOff
                                    } else {
                                        Icons.Rounded.Visibility
                                    },
                                    contentDescription = if (passwordVisible) "隐藏密码" else "显示密码",
                                    tint = if (isFocused) palette.TextSecondary else palette.TextMuted,
                                    modifier = Modifier.size(19.dp),
                                )
                            }
                        }
                    }
                },
            )
        }
    }
}

/** English alias for [E输入框]. */
@Composable
fun EGlassTextField(
    value: String,
    onValueChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    label: String = "",
    placeholder: String = "",
    isPassword: Boolean = false,
    singleLine: Boolean = true,
    enabled: Boolean = true,
) {
    E输入框(
        内容 = value,
        变更回调 = onValueChange,
        modifier = modifier,
        标签 = label,
        占位提示 = placeholder,
        密码模式 = isPassword,
        单行 = singleLine,
        启用 = enabled,
    )
}

/**
 * Tactile Pulsr Liquid Glass toggle row with label, optional subtitle, haptic feedback,
 * and smooth animated Emerald / Muted Material 3 [Switch].
 *
 * Uses 100% [E当前主题] semantic tokens with zero hardcoded hex colors.
 */
@Composable
fun E开关(
    已开启: Boolean,
    切换回调: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    标签: String = "",
    副标题: String = "",
    启用: Boolean = true,
) {
    val palette = E当前主题
    val haptic = LocalHapticFeedback.current

    val switchColors = SwitchDefaults.colors(
        checkedThumbColor = palette.ActionPrimaryFg,
        checkedTrackColor = palette.Emerald,
        checkedBorderColor = palette.Emerald,
        uncheckedThumbColor = palette.TextMuted,
        uncheckedTrackColor = palette.BgSurfaceElevated,
        uncheckedBorderColor = palette.BorderHighlight,
        disabledCheckedThumbColor = palette.ActionPrimaryFg.copy(alpha = 0.6f),
        disabledCheckedTrackColor = palette.Emerald.copy(alpha = 0.35f),
        disabledCheckedBorderColor = palette.Emerald.copy(alpha = 0.35f),
        disabledUncheckedThumbColor = palette.TextMuted.copy(alpha = 0.45f),
        disabledUncheckedTrackColor = palette.BgSurfaceElevated.copy(alpha = 0.5f),
        disabledUncheckedBorderColor = palette.BorderSubtle,
    )

    if (标签.isBlank() && 副标题.isBlank()) {
        Switch(
            checked = 已开启,
            onCheckedChange = { next ->
                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                切换回调(next)
            },
            enabled = 启用,
            colors = switchColors,
            modifier = modifier,
        )
        return
    }

    val rimTop by animateColorAsState(
        targetValue = if (已开启) {
            palette.Emerald.copy(alpha = if (palette.isDark) 0.45f else 0.36f)
        } else {
            palette.GlassRimTop
        },
        animationSpec = tween(durationMillis = 200),
        label = "e_switch_rim_top",
    )
    val rimBottom by animateColorAsState(
        targetValue = if (已开启) {
            palette.Emerald.copy(alpha = if (palette.isDark) 0.22f else 0.18f)
        } else {
            palette.GlassRimBottom
        },
        animationSpec = tween(durationMillis = 200),
        label = "e_switch_rim_bottom",
    )

    val rowShape = RoundedCornerShape(18.dp)
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .alpha(if (启用) 1f else 0.52f),
        shape = rowShape,
        color = palette.BgSurface,
        border = BorderStroke(1.dp, Brush.verticalGradient(listOf(rimTop, rimBottom))),
        shadowElevation = if (palette.isDark) 0.dp else 1.dp,
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(rowShape)
                .toggleable(
                    value = 已开启,
                    enabled = 启用,
                    role = Role.Switch,
                    onValueChange = { next ->
                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                        切换回调(next)
                    },
                )
                .padding(horizontal = 16.dp, vertical = 12.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                if (标签.isNotBlank()) {
                    Text(
                        text = 标签,
                        fontSize = 14.5.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = palette.TextPrimary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                if (副标题.isNotBlank()) {
                    if (标签.isNotBlank()) {
                        Spacer(Modifier.height(2.dp))
                    }
                    Text(
                        text = 副标题,
                        fontSize = 12.sp,
                        lineHeight = 17.sp,
                        color = palette.TextSecondary,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }

            Spacer(Modifier.width(12.dp))

            Switch(
                checked = 已开启,
                onCheckedChange = null,
                enabled = 启用,
                colors = switchColors,
            )
        }
    }
}

/** English alias for [E开关]. */
@Composable
fun EGlassSwitch(
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    label: String = "",
    subtitle: String = "",
    enabled: Boolean = true,
) {
    E开关(
        已开启 = checked,
        切换回调 = onCheckedChange,
        modifier = modifier,
        标签 = label,
        副标题 = subtitle,
        启用 = enabled,
    )
}

/**
 * Refined Pulsr Liquid Glass slider with clean header row (`标签` + formatted value + `单位`)
 * above a Material 3 [Slider] styled with [ELabPalette.Emerald] active track and
 * [ELabPalette.RingTrack] inactive track.
 *
 * Uses 100% [E当前主题] semantic tokens with zero hardcoded hex colors.
 */
@Composable
fun E滑块(
    当前值: Float,
    变更回调: (Float) -> Unit,
    modifier: Modifier = Modifier,
    最小值: Float = 0f,
    最大值: Float = 100f,
    标签: String = "",
    单位: String = "",
    启用: Boolean = true,
) {
    val palette = E当前主题
    val safeMin = minOf(最小值, 最大值)
    val safeMax = maxOf(最小值, 最大值).let { if (it == safeMin) safeMin + 1f else it }
    val clampedValue = 当前值.coerceIn(safeMin, safeMax)
    val formattedValue = formatGlassSliderValue(clampedValue)

    Surface(
        modifier = modifier
            .fillMaxWidth()
            .alpha(if (启用) 1f else 0.52f),
        shape = RoundedCornerShape(18.dp),
        color = palette.BgSurface,
        border = eGlassRimBorder(palette),
        shadowElevation = if (palette.isDark) 0.dp else 1.dp,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 12.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                if (标签.isNotBlank()) {
                    Text(
                        text = 标签,
                        fontSize = 14.sp,
                        fontWeight = FontWeight.SemiBold,
                        color = palette.TextPrimary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f),
                    )
                    Spacer(Modifier.width(10.dp))
                } else {
                    Spacer(Modifier.weight(1f))
                }

                Surface(
                    shape = RoundedCornerShape(999.dp),
                    color = palette.EmeraldContainer,
                ) {
                    Text(
                        text = "$formattedValue$单位",
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        color = palette.Emerald,
                        maxLines = 1,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 3.dp),
                    )
                }
            }

            Spacer(Modifier.height(4.dp))

            Slider(
                value = clampedValue,
                onValueChange = { next ->
                    变更回调(next.coerceIn(safeMin, safeMax))
                },
                valueRange = safeMin..safeMax,
                enabled = 启用,
                colors = SliderDefaults.colors(
                    thumbColor = palette.Emerald,
                    activeTrackColor = palette.Emerald,
                    inactiveTrackColor = palette.RingTrack,
                    activeTickColor = palette.ActionPrimaryFg.copy(alpha = 0.5f),
                    inactiveTickColor = palette.TextMuted.copy(alpha = 0.35f),
                    disabledThumbColor = palette.TextMuted,
                    disabledActiveTrackColor = palette.Emerald.copy(alpha = 0.35f),
                    disabledInactiveTrackColor = palette.RingTrack.copy(alpha = 0.5f),
                ),
                modifier = Modifier.fillMaxWidth(),
            )
        }
    }
}

/** English alias for [E滑块]. */
@Composable
fun EGlassSlider(
    value: Float,
    onValueChange: (Float) -> Unit,
    modifier: Modifier = Modifier,
    minValue: Float = 0f,
    maxValue: Float = 100f,
    label: String = "",
    unit: String = "",
    enabled: Boolean = true,
) {
    E滑块(
        当前值 = value,
        变更回调 = onValueChange,
        modifier = modifier,
        最小值 = minValue,
        最大值 = maxValue,
        标签 = label,
        单位 = unit,
        启用 = enabled,
    )
}

private fun formatGlassSliderValue(value: Float): String {
    if (!value.isFinite()) return "0"
    val rounded = (value * 10f).roundToInt() / 10f
    return if (abs(rounded - rounded.roundToInt()) < 1e-4f) {
        rounded.roundToInt().toString()
    } else {
        String.format(Locale.ROOT, "%.1f", rounded)
    }
}
