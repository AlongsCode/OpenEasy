package com.openeasy.mobile.demo

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Fingerprint
import androidx.compose.material.icons.rounded.Replay
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.openeasy.mobile.core.*
import com.openeasy.mobile.ui.*

// ============================================================================
// Tab 3: 组件 — 毛玻璃原生组件库一览
// ============================================================================

@Composable
internal fun ComponentsGalleryTab(
    darkMode: Boolean,
    isNativeLoaded: Boolean,
    livePostureScore: Int,
    prefs: E本地配置,
    onToggleTheme: () -> Unit,
) {
    val palette = E当前主题
    val context = LocalContext.current

    var cvaAngle by remember { mutableFloatStateOf(52f) }
    var shoulderDiff by remember { mutableFloatStateOf(1.6f) }
    var ringRefreshKey by remember { mutableIntStateOf(0) }
    var punchCount by remember { mutableIntStateOf(prefs.读整数(PREF_PUNCH_COUNT, 0)) }
    var lastPunchTime by remember { mutableStateOf(prefs.读文本(PREF_LAST_PUNCH_TIME, "尚未打卡")) }
    var demoNickname by remember { mutableStateOf("易镜移动运行时") }
    var demoPasscode by remember { mutableStateOf("OpenEasy2026") }
    var hapticEnabled by remember { mutableStateOf(true) }
    var sampleSliderValue by remember { mutableFloatStateOf(72f) }

    LazyColumn(
        modifier = Modifier
            .fillMaxSize()
            .background(eCanvasBrush(palette)),
        contentPadding = PaddingValues(start = 18.dp, end = 18.dp, bottom = 118.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        item {
            ShowcaseTopBar(
                title = "毛玻璃组件库",
                eyebrow = "OPENEASY FROSTED UI · ZERO HARDCODED COLORS",
                isNativeLoaded = isNativeLoaded,
                darkMode = darkMode,
                onToggleTheme = onToggleTheme,
            )
        }

        // 1. E临床三色条 interactive showcase
        item {
            E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                E纵向布局(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                    间距 = 14.dp,
                ) {
                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "E临床三色条 · 动态阈值指示",
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        E胶囊标签(
                            文字 = "临床三段色",
                            前景色 = palette.翡翠绿,
                            背景色 = palette.翡翠绿浅底,
                        )
                    }

                    // Higher-is-better: CVA angle
                    E纵向布局(间距 = 6.dp) {
                        E横向布局(
                            modifier = Modifier.fillMaxWidth(),
                            横向排列 = Arrangement.SpaceBetween,
                        ) {
                            Text(
                                text = "颈椎颅椎角 CVA：${EMath.四舍五入(cvaAngle.toDouble(), 1)}°",
                                fontSize = 13.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.主文字,
                            )
                            E横向布局(间距 = 6.dp) {
                                E胶囊标签(
                                    文字 = "−3°",
                                    onClick = { cvaAngle = EMath.夹紧(cvaAngle - 3f, 36f, 62f) },
                                )
                                E胶囊标签(
                                    文字 = "+3°",
                                    onClick = { cvaAngle = EMath.夹紧(cvaAngle + 3f, 36f, 62f) },
                                )
                            }
                        }
                        E临床三色条(
                            当前值 = cvaAngle,
                            最小值 = 35f,
                            最大值 = 62f,
                            正常阈值 = 50f,
                            严重阈值 = 44f,
                            越高越好 = true,
                            左标签 = "前探警戒 35°",
                            中标签 = "临界 48°",
                            右标签 = "理想 ≥50°",
                        )
                    }

                    // Lower-is-better: Shoulder asymmetry
                    E纵向布局(间距 = 6.dp) {
                        E横向布局(
                            modifier = Modifier.fillMaxWidth(),
                            横向排列 = Arrangement.SpaceBetween,
                        ) {
                            Text(
                                text = "双肩高度差：${EMath.四舍五入(shoulderDiff.toDouble(), 1)}%",
                                fontSize = 13.sp,
                                fontWeight = FontWeight.SemiBold,
                                color = palette.主文字,
                            )
                            E横向布局(间距 = 6.dp) {
                                E胶囊标签(
                                    文字 = "−0.8%",
                                    onClick = { shoulderDiff = EMath.夹紧(shoulderDiff - 0.8f, 0f, 8f) },
                                )
                                E胶囊标签(
                                    文字 = "+0.8%",
                                    onClick = { shoulderDiff = EMath.夹紧(shoulderDiff + 0.8f, 0f, 8f) },
                                )
                            }
                        }
                        E临床三色条(
                            当前值 = shoulderDiff,
                            最小值 = 0f,
                            最大值 = 8f,
                            正常阈值 = 2.0f,
                            严重阈值 = 4.5f,
                            越高越好 = false,
                            左标签 = "平衡 0%",
                            中标签 = "轻度 2.0%",
                            右标签 = "偏斜 ≥4.5%",
                        )
                    }
                }
            }
        }

        // 2. E长按确认表盘 live punch-in counter
        item {
            E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                E横向布局(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                    横向排列 = Arrangement.SpaceBetween,
                    纵向对齐 = Alignment.CenterVertically,
                ) {
                    E纵向布局(
                        modifier = Modifier.weight(1f),
                        间距 = 6.dp,
                    ) {
                        Text(
                            text = "E长按确认表盘",
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        Text(
                            text = "24 刻度瑞士表冠阻尼长按打卡，防误触并触发系统触觉反馈",
                            fontSize = 12.sp,
                            lineHeight = 18.sp,
                            color = palette.次文字,
                        )
                        E横向布局(间距 = 8.dp) {
                            E胶囊标签(
                                文字 = "已打卡 $punchCount 次",
                                前景色 = palette.翡翠绿,
                                背景色 = palette.翡翠绿浅底,
                                图标 = Icons.Rounded.Fingerprint,
                            )
                            E胶囊标签(
                                文字 = "上次: $lastPunchTime",
                            )
                        }
                    }

                    E间距(宽度 = 14.dp)

                    E长按确认表盘(
                        确认回调 = {
                            punchCount++
                            val nowStr = EDateTime.时间到文本(EDateTime.取现行毫秒时间戳(), "HH:mm:ss")
                            lastPunchTime = nowStr
                            prefs.写整数(PREF_PUNCH_COUNT, punchCount)
                            prefs.写文本(PREF_LAST_PUNCH_TIME, nowStr)
                            ESystem.震动反馈(context, 35L)
                            ESystem.轻提示(context, "打卡成功！累计第 $punchCount 次")
                        },
                        标签 = "长按打卡",
                        已确认标签 = "已完成",
                        尺寸 = 72.dp,
                        长按毫秒 = 720,
                        强调色 = palette.翡翠绿,
                    )
                }
            }
        }

        // 3. E评分环 showcase
        item {
            E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                E纵向布局(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                    间距 = 14.dp,
                ) {
                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "E评分环 · 呼吸入场动效",
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        E胶囊标签(
                            文字 = "重播动效",
                            前景色 = palette.天青蓝,
                            背景色 = palette.天青蓝浅底,
                            图标 = Icons.Rounded.Replay,
                            onClick = { ringRefreshKey++ },
                        )
                    }

                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceEvenly,
                        纵向对齐 = Alignment.Top,
                    ) {
                        E评分环(
                            score = 95,
                            label = "双端同构",
                            unit = "%",
                            size = 86.dp,
                            accent = palette.天青蓝,
                            subtitle = "Android↔鸿蒙",
                            refreshKey = ringRefreshKey,
                        )
                        E评分环(
                            score = 100,
                            label = "ABI 对齐",
                            unit = "分",
                            size = 86.dp,
                            accent = palette.翡翠绿,
                            subtitle = "EDK NotifySys",
                            refreshKey = ringRefreshKey,
                        )
                        E评分环(
                            score = livePostureScore,
                            label = "原生体态",
                            unit = "分",
                            size = 86.dp,
                            accent = eScoreAccentColor(livePostureScore),
                            subtitle = "Rust 实算",
                            refreshKey = ringRefreshKey,
                        )
                    }
                }
            }
        }

        // 4. Frosted Glass Interactive Form Controls (E输入框 / E开关 / E滑块)
        item {
            E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                E纵向布局(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                    间距 = 12.dp,
                ) {
                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "毛玻璃交互表单控件",
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        E胶囊标签(
                            文字 = "EFormControls",
                            前景色 = palette.翡翠绿,
                            背景色 = palette.翡翠绿浅底,
                        )
                    }

                    E输入框(
                        内容 = demoNickname,
                        变更回调 = { demoNickname = it },
                        标签 = "运行时标识文本 (E输入框)",
                        占位提示 = "输入任意中文或 UTF-8 文本...",
                    )

                    E输入框(
                        内容 = demoPasscode,
                        变更回调 = { demoPasscode = it },
                        标签 = "密钥口令 (密码模式)",
                        占位提示 = "输入访问口令...",
                        密码模式 = true,
                    )

                    E开关(
                        已开启 = hapticEnabled,
                        切换回调 = {
                            hapticEnabled = it
                            if (it) ESystem.震动反馈(context, 16L)
                        },
                        标签 = "触觉反馈与零泄漏监控 (E开关)",
                        副标题 = if (hapticEnabled) "已启用 Emerald 语义态与触觉反馈" else "已静音切换为低干扰模式",
                    )

                    E滑块(
                        当前值 = sampleSliderValue,
                        变更回调 = { sampleSliderValue = it },
                        最小值 = 0f,
                        最大值 = 100f,
                        标签 = "动态阈值灵敏度 (E滑块)",
                        单位 = "%",
                    )
                }
            }
        }

        // 5. E毛玻璃卡片 & Theme Token Swatches (zero hardcoded colors)
        item {
            E毛玻璃卡片(modifier = Modifier.fillMaxWidth()) {
                E纵向布局(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(18.dp),
                    间距 = 12.dp,
                ) {
                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = "E当前主题 · 语义令牌色板",
                            fontSize = 15.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        E胶囊标签(
                            文字 = if (darkMode) "暖炭黑模式" else "浅瓷白模式",
                            前景色 = palette.主按钮前景,
                            背景色 = palette.主按钮底色,
                            onClick = onToggleTheme,
                        )
                    }

                    Text(
                        text = "全应用零硬编码色值，右下角支持「02 逐层上浮」悬浮菜单，底部为悬浮毛玻璃胶囊导航栏。",
                        fontSize = 12.sp,
                        lineHeight = 18.sp,
                        color = palette.次文字,
                    )

                    E横向布局(
                        modifier = Modifier.fillMaxWidth(),
                        横向排列 = Arrangement.SpaceBetween,
                    ) {
                        ThemeSwatch("翡翠绿", palette.翡翠绿)
                        ThemeSwatch("天青蓝", palette.天青蓝)
                        ThemeSwatch("琥珀金", palette.琥珀金)
                        ThemeSwatch("珊瑚红", palette.珊瑚红)
                        ThemeSwatch("香槟金", palette.香槟底色)
                    }
                }
            }
        }
    }
}

@Composable
private fun ThemeSwatch(name: String, color: Color) {
    val palette = E当前主题
    E纵向布局(
        横向对齐 = Alignment.CenterHorizontally,
        间距 = 5.dp,
    ) {
        Box(
            modifier = Modifier
                .size(34.dp)
                .clip(CircleShape)
                .background(color),
        )
        Text(
            text = name,
            fontSize = 10.5.sp,
            fontWeight = FontWeight.Medium,
            color = palette.次文字,
        )
    }
}
