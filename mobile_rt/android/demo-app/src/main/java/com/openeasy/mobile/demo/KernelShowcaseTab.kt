package com.openeasy.mobile.demo

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.Verified
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.openeasy.mobile.ui.*

// ============================================================================
// Tab 1: 内核 — MiniERT Rust 原生核心与评分展示
// ============================================================================

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun KernelShowcaseTab(
    darkMode: Boolean,
    isRefreshing: Boolean,
    refreshKey: Int,
    selectedPresetIdx: Int,
    posture: PostureEvalSnapshot,
    telemetry: KernelTelemetrySnapshot,
    selfCheckResult: SelfCheckSuiteResult?,
    onRefresh: () -> Unit,
    onToggleTheme: () -> Unit,
    onSelectPreset: (Int) -> Unit,
    onRunSelfCheck: () -> Unit,
    onCopyHash: () -> Unit,
) {
    val palette = E当前主题

    E弹性下拉刷新(
        正在刷新 = isRefreshing,
        刷新回调 = onRefresh,
        下拉提示 = "下拉触发 MiniERT 弹性刷新",
        松手提示 = "松手重新运行 Rust ABI 遥测",
        刷新中提示 = "正在同步 MiniERT 原生内核...",
    ) {
        LazyColumn(
            modifier = Modifier
                .fillMaxSize()
                .background(eCanvasBrush(palette)),
            contentPadding = PaddingValues(start = 18.dp, end = 18.dp, bottom = 118.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            item {
                ShowcaseTopBar(
                    title = "Android 原生运行时 (实验性)",
                    eyebrow = "OPENEASY MOBILE CORE · EXPERIMENTAL",
                    isNativeLoaded = telemetry.isNative,
                    darkMode = darkMode,
                    onToggleTheme = onToggleTheme,
                    experimentalBadge = "实验性",
                )
            }

            // Breathing Luminous Hero Score computed live inside Rust MiniErtNative
            item {
                E纵向布局(
                    modifier = Modifier.fillMaxWidth(),
                    横向对齐 = Alignment.CenterHorizontally,
                ) {
                    E呼吸光晕评分(
                        总分 = posture.overall,
                        标签 = posture.engine.uppercase(),
                        等级 = "${posture.grade} 级 · ${POSTURE_PRESETS[selectedPresetIdx].name}",
                        左指标名 = "正面平衡",
                        左指标值 = posture.front,
                        左副标题 = "头倾 ${POSTURE_PRESETS[selectedPresetIdx].headTiltDeg}°",
                        右指标名 = "侧面力线",
                        右指标值 = posture.side,
                        右副标题 = "CVA ${POSTURE_PRESETS[selectedPresetIdx].cvaDeg}°",
                        刷新键 = refreshKey,
                        左强调色 = palette.天青蓝,
                        右强调色 = eScoreAccentColor(posture.side),
                        左点击 = { onSelectPreset((selectedPresetIdx + 1) % POSTURE_PRESETS.size) },
                        右点击 = { onSelectPreset((selectedPresetIdx + 2) % POSTURE_PRESETS.size) },
                    )

                    E间距(高度 = 12.dp)

                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        POSTURE_PRESETS.forEachIndexed { idx, preset ->
                            val selected = idx == selectedPresetIdx
                            E胶囊标签(
                                文字 = preset.name,
                                前景色 = if (selected) palette.主按钮前景 else palette.次文字,
                                背景色 = if (selected) palette.主按钮底色 else palette.浮层表面,
                                onClick = { onSelectPreset(idx) },
                            )
                        }
                    }
                }
            }

            // Warm Champagne Insight Card: Live Rust ABI Self-Check + Allocator Telemetry + SHA-256
            item {
                val abiStatusLine = if (telemetry.abiPassed && !telemetry.abiFallback) {
                    "EDK NotifySys 字节级 ABI 全项验证通过（NRS_MALLOC / MREALLOC / MFREE 零泄漏验证）"
                } else if (telemetry.abiPassed) {
                    "当前运行在 JVM 安全回退路径，打包含 jniLibs 后自动接入 libopeneasy_miniert.so"
                } else {
                    "ABI 自检发现异常，请检查原生库符号导出"
                }

                E香槟洞察卡(
                    标题 = "MiniERT 原生内核遥测",
                    正文 = abiStatusLine,
                    操作文字 = "复制摘要",
                    标签列表 = listOf(
                        "ABI: ${if (telemetry.abiPassed) "通过 ✓" else "失败"}",
                        "活跃块: ${telemetry.activeBlocks}",
                        "活跃字节: ${telemetry.activeBytes} B",
                        "累计分配: ${telemetry.totalAllocs} 次",
                        "峰值堆: ${telemetry.peakBytes} B",
                    ),
                    onClick = onCopyHash,
                ) {
                    Surface(
                        shape = RoundedCornerShape(14.dp),
                        color = palette.香槟主字.copy(alpha = 0.06f),
                    ) {
                        E纵向布局(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 12.dp, vertical = 10.dp),
                            间距 = 4.dp,
                        ) {
                            Text(
                                text = "内核版本 · ${telemetry.version}",
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.香槟主字,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Text(
                                text = "Rust SHA-256(\"OpenEasy-MiniERT-v1\") · ${if (telemetry.sha256MatchesJvm) "与 JVM 一致 ✓" else "待校验"}",
                                fontSize = 10.5.sp,
                                fontWeight = FontWeight.Medium,
                                color = palette.香槟副字,
                            )
                            Text(
                                text = telemetry.sha256Sample,
                                fontSize = 10.5.sp,
                                fontFamily = FontFamily.Monospace,
                                color = palette.香槟主字,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }
            }

            // Primary Obsidian / Ivory CTA: One-tap Full Core Self-Check
            item {
                E主操作按钮(
                    文字 = "一键运行全套核心自检",
                    副标题 = "实时验证 8 项能力：EMath · EText · EBytes · EDateTime · EJson · 存储 · MiniERT · EDK .so 动态加载",
                    眉标 = "FULL STACK VERIFICATION",
                    图标 = Icons.Rounded.Verified,
                    onClick = onRunSelfCheck,
                    modifier = Modifier.fillMaxWidth(),
                )
            }

            // Live Self-Check Results Card
            if (selfCheckResult != null) {
                item {
                    E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                        E纵向布局(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(18.dp),
                            间距 = 10.dp,
                        ) {
                            E横向布局(
                                modifier = Modifier.fillMaxWidth(),
                                横向排列 = Arrangement.SpaceBetween,
                            ) {
                                Text(
                                    text = "全栈自检报告 (${selfCheckResult.timestampText})",
                                    fontSize = 15.sp,
                                    fontWeight = FontWeight.Bold,
                                    color = palette.主文字,
                                )
                                E胶囊标签(
                                    文字 = "${selfCheckResult.passedCount}/${selfCheckResult.totalCount} 通过 · ${selfCheckResult.elapsedMs}ms",
                                    前景色 = if (selfCheckResult.allPassed) palette.翡翠绿 else palette.珊瑚红,
                                    背景色 = if (selfCheckResult.allPassed) palette.翡翠绿浅底 else palette.珊瑚红浅底,
                                )
                            }

                            selfCheckResult.items.forEach { item ->
                                E横向布局(
                                    modifier = Modifier.fillMaxWidth(),
                                    间距 = 10.dp,
                                    纵向对齐 = Alignment.CenterVertically,
                                ) {
                                    Icon(
                                        imageVector = if (item.passed) Icons.Rounded.CheckCircle else Icons.Rounded.ErrorOutline,
                                        contentDescription = null,
                                        tint = if (item.passed) palette.翡翠绿 else palette.珊瑚红,
                                        modifier = Modifier.size(18.dp),
                                    )
                                    E纵向布局(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = item.moduleName,
                                            fontSize = 13.sp,
                                            fontWeight = FontWeight.SemiBold,
                                            color = palette.主文字,
                                        )
                                        Text(
                                            text = item.detail,
                                            fontSize = 11.5.sp,
                                            color = palette.次文字,
                                            maxLines = 2,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
