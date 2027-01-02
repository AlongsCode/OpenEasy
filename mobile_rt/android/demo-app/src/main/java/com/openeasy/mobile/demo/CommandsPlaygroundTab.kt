package com.openeasy.mobile.demo

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.openeasy.mobile.core.*
import com.openeasy.mobile.ui.*
import kotlin.math.roundToInt

// ============================================================================
// Tab 2: 命令 — Interactive 易镜核心命令试验场
// ============================================================================

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun CommandsPlaygroundTab(
    darkMode: Boolean,
    isNativeLoaded: Boolean,
    launchCount: Int,
    prefs: E本地配置,
    onToggleTheme: () -> Unit,
) {
    val palette = E当前主题
    val context = LocalContext.current

    // 1. EMath interactive states
    val sampleAmounts = remember { listOf(12345.67, 100.05, 888888.88, -66.50, 0.0) }
    var amountIdx by remember { mutableIntStateOf(0) }
    var simplifiedRmb by remember { mutableStateOf(false) }
    var randomSample by remember { mutableIntStateOf(EMath.取随机数(100, 999)) }

    // 2. EText interactive states
    val textSamples = remember {
        listOf(
            "  易镜,安卓Compose,鸿蒙ArkUI,MiniERT  ",
            "  订单#2026-0815 金额¥12345.67 状态:已发货  ",
            "  OpenEasy_v26.1 / API_v26.2 / ABI_v2026  ",
        )
    }
    var textSampleIdx by remember { mutableIntStateOf(0) }

    // 3. EBytes interactive states
    val byteSamples = remember { listOf("OpenEasy 易镜 2026", "NRS_MALLOC=2024", "Android + HarmonyOS") }
    var byteSampleIdx by remember { mutableIntStateOf(0) }

    // 4. EDateTime state
    var nowMs by remember { mutableLongStateOf(EDateTime.取现行毫秒时间戳()) }

    // 5. EJson interactive build revision
    var jsonBuildRev by remember { mutableIntStateOf(1) }

    // 6. E本地配置 persisted counter
    var persistCounter by remember { mutableIntStateOf(prefs.读整数(PREF_PERSIST_COUNTER, 0)) }

    val activeAmount = sampleAmounts[amountIdx]
    val rmbText = EMath.数值到金额(activeAmount, 是否简体 = simplifiedRmb)

    val trimmedSample = EText.删首尾空(textSamples[textSampleIdx])
    val splitParts = EText.分割文本(trimmedSample, if (textSampleIdx == 0) "," else " ")
    val replacedSample = EText.子文本替换(trimmedSample, "易镜", "OpenEasy易镜")
    val regexMatches = EText.正则提取全部(trimmedSample, "[A-Za-z0-9._#-]+")

    val activePayload = byteSamples[byteSampleIdx]
    val utf8Bytes = EBytes.到字节集(activePayload)
    val b64 = EBytes.Base64编码(activePayload)
    val b64RoundTripOk = EBytes.字节集到文本(EBytes.Base64解码(b64)) == activePayload
    val hexPreview = EText.取文本左边(EBytes.Hex编码(utf8Bytes), 28)
    val shaJvm = EBytes.取SHA256(activePayload)
    val shaRust = MiniErtNative.原生SHA256(activePayload)

    val weekdayNames = remember { listOf("", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日") }
    val weekdayNum = EDateTime.取星期几(nowMs)
    val nextWeekMs = EDateTime.增减天数(nowMs, 7)

    val jsonObj = remember(jsonBuildRev, activeAmount) {
        EJson.新建对象()
            .置键值("runtime", "OpenEasy Mobile RT")
            .置键值("revision", jsonBuildRev)
            .置键值("amountText", EMath.数值到金额(activeAmount))
            .置键值("isomorphic", 0.95)
            .置键值("native", isNativeLoaded)
    }
    val jsonReparsed = remember(jsonObj) { EJson.解析(jsonObj.到文本()) }

    val screenSize = remember(context) { ESystem.取屏幕宽高Dp(context) }

    LazyColumn(
        modifier = Modifier
            .fillMaxSize()
            .background(eCanvasBrush(palette)),
        contentPadding = PaddingValues(start = 18.dp, end = 18.dp, bottom = 118.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        item {
            ShowcaseTopBar(
                title = "易镜核心命令场",
                eyebrow = "ERT · EA · 火山 三家融合命令集",
                isNativeLoaded = isNativeLoaded,
                darkMode = darkMode,
                onToggleTheme = onToggleTheme,
            )
        }

        // Card 1: EMath
        item {
            CommandSectionCard(
                title = "EMath · 数学与中文金额",
                badge = "EMath.数值到金额",
            ) {
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    sampleAmounts.forEachIndexed { idx, amt ->
                        val active = idx == amountIdx
                        E胶囊标签(
                            文字 = "$amt",
                            前景色 = if (active) palette.主按钮前景 else palette.次文字,
                            背景色 = if (active) palette.主按钮底色 else palette.浮层表面,
                            onClick = { amountIdx = idx },
                        )
                    }
                    E胶囊标签(
                        文字 = if (simplifiedRmb) "简体中文" else "财务繁体大写",
                        前景色 = palette.天青蓝,
                        背景色 = palette.天青蓝浅底,
                        onClick = { simplifiedRmb = !simplifiedRmb },
                    )
                }

                CommandResultBox(
                    label = "数值到金额($activeAmount, 是否简体=$simplifiedRmb)",
                    value = rmbText,
                )

                E横向布局(
                    modifier = Modifier.fillMaxWidth(),
                    横向排列 = Arrangement.SpaceBetween,
                ) {
                    Text(
                        text = "四舍五入=${EMath.四舍五入(activeAmount, 1)} · 十六进制(2026)=0x${EMath.取十六进制文本(2026)}",
                        fontSize = 11.5.sp,
                        color = palette.次文字,
                        modifier = Modifier.weight(1f),
                    )
                    E胶囊标签(
                        文字 = "随机数: $randomSample",
                        前景色 = palette.翡翠绿,
                        背景色 = palette.翡翠绿浅底,
                        onClick = { randomSample = EMath.取随机数(100, 999) },
                    )
                }
            }
        }

        // Card 2: EText
        item {
            CommandSectionCard(
                title = "EText · 文本与正则提取",
                badge = "1-based 语义",
            ) {
                E横向布局(间距 = 6.dp) {
                    listOf("逗号分隔", "中文订单", "版本标识").forEachIndexed { idx, label ->
                        val active = idx == textSampleIdx
                        E胶囊标签(
                            文字 = label,
                            前景色 = if (active) palette.主按钮前景 else palette.次文字,
                            背景色 = if (active) palette.主按钮底色 else palette.浮层表面,
                            onClick = { textSampleIdx = idx },
                        )
                    }
                }

                CommandResultBox(
                    label = "删首尾空 + 子文本替换 (长度=${EText.取文本长度(trimmedSample)})",
                    value = replacedSample,
                )

                Text(
                    text = "分割文本 (${splitParts.size} 项) · 合并预览：${EText.合并文本(splitParts, " | ")}",
                    fontSize = 11.5.sp,
                    color = palette.次文字,
                )

                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    regexMatches.take(6).forEach { hit ->
                        E胶囊标签(
                            文字 = "正则: $hit",
                            前景色 = palette.紫罗兰,
                            背景色 = palette.紫罗兰浅底,
                        )
                    }
                }
            }
        }

        // Card 3: EBytes + MiniErtNative SHA256
        item {
            CommandSectionCard(
                title = "EBytes · 字节集 / Base64 / SHA-256",
                badge = if (shaJvm == shaRust) "Rust≡JVM ✓" else "摘要校验",
            ) {
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    byteSamples.forEachIndexed { idx, sample ->
                        val active = idx == byteSampleIdx
                        E胶囊标签(
                            文字 = EText.取文本左边(sample, 14),
                            前景色 = if (active) palette.主按钮前景 else palette.次文字,
                            背景色 = if (active) palette.主按钮底色 else palette.浮层表面,
                            onClick = { byteSampleIdx = idx },
                        )
                    }
                }

                CommandResultBox(
                    label = "UTF-8=${EBytes.取字节集长度(utf8Bytes)}B · Base64往返=${if (b64RoundTripOk) "成功 ✓" else "失败"}",
                    value = "Base64: $b64\nHex: $hexPreview…",
                    monospace = true,
                )

                CommandResultBox(
                    label = "SHA-256 (EBytes 与 MiniErtNative 双向校验)",
                    value = shaRust,
                    monospace = true,
                )
            }
        }

        // Card 4: EDateTime
        item {
            CommandSectionCard(
                title = "EDateTime · 日期与时间计算",
                badge = weekdayNames.getOrElse(weekdayNum) { "星期$weekdayNum" },
            ) {
                CommandResultBox(
                    label = "时间到文本 · 现行毫秒时间戳 ($nowMs)",
                    value = EDateTime.时间到文本(nowMs, "yyyy年MM月dd日 HH:mm:ss"),
                )
                E横向布局(
                    modifier = Modifier.fillMaxWidth(),
                    横向排列 = Arrangement.SpaceBetween,
                ) {
                    Text(
                        text = "+7天: ${EDateTime.时间到文本(nextWeekMs, "yyyy-MM-dd")} · 间隔=${EDateTime.取时间间隔秒(nextWeekMs, nowMs)}s",
                        fontSize = 11.5.sp,
                        color = palette.次文字,
                        modifier = Modifier.weight(1f),
                    )
                    E胶囊标签(
                        文字 = "刷新时钟",
                        前景色 = palette.天青蓝,
                        背景色 = palette.天青蓝浅底,
                        图标 = Icons.Rounded.Refresh,
                        onClick = { nowMs = EDateTime.取现行毫秒时间戳() },
                    )
                }
            }
        }

        // Card 5: EJson
        item {
            CommandSectionCard(
                title = "EJson · 序列化与安全解析",
                badge = "rev #$jsonBuildRev",
            ) {
                CommandResultBox(
                    label = "EJson.新建对象().到美化文本() → EJson.解析().取整数(\"revision\")=${jsonReparsed.取整数("revision")}",
                    value = jsonObj.到美化文本(),
                    monospace = true,
                )
                E横向布局(横向排列 = Arrangement.End, modifier = Modifier.fillMaxWidth()) {
                    E胶囊标签(
                        文字 = "+ 递增构建号",
                        前景色 = palette.主按钮前景,
                        背景色 = palette.主按钮底色,
                        onClick = { jsonBuildRev++ },
                    )
                }
            }
        }

        // Card 6: E本地配置 + ESystem
        item {
            CommandSectionCard(
                title = "E本地配置 & ESystem · 持久化与设备",
                badge = "累计启动 $launchCount 次",
            ) {
                E横向布局(
                    modifier = Modifier.fillMaxWidth(),
                    横向排列 = Arrangement.SpaceBetween,
                ) {
                    E纵向布局 {
                        Text(
                            text = "持久化计数器：$persistCounter",
                            fontSize = 18.sp,
                            fontWeight = FontWeight.Bold,
                            color = palette.主文字,
                        )
                        Text(
                            text = "重启 App 后仍自动保留（SharedPreferences）",
                            fontSize = 11.5.sp,
                            color = palette.次文字,
                        )
                    }
                    E横向布局(间距 = 6.dp) {
                        E胶囊标签(
                            文字 = "+1 写入",
                            前景色 = palette.翡翠绿,
                            背景色 = palette.翡翠绿浅底,
                            onClick = {
                                persistCounter++
                                prefs.写整数(PREF_PERSIST_COUNTER, persistCounter)
                                ESystem.震动反馈(context, 14L)
                            },
                        )
                        E胶囊标签(
                            文字 = "清零",
                            前景色 = palette.珊瑚红,
                            背景色 = palette.珊瑚红浅底,
                            onClick = {
                                persistCounter = 0
                                prefs.写整数(PREF_PERSIST_COUNTER, 0)
                            },
                        )
                    }
                }

                CommandResultBox(
                    label = "ESystem 运行环境",
                    value = "设备: ${ESystem.取设备型号()} · 版本: v${ESystem.取应用版本名(context)} · 屏幕: ${screenSize.first.roundToInt()}×${screenSize.second.roundToInt()} dp",
                )

                E横向布局(横向排列 = Arrangement.End, modifier = Modifier.fillMaxWidth()) {
                    E胶囊标签(
                        文字 = "复制设备诊断",
                        前景色 = palette.天青蓝,
                        背景色 = palette.天青蓝浅底,
                        图标 = Icons.Rounded.ContentCopy,
                        onClick = {
                            val summary = "OpenEasy Mobile Demo | ${ESystem.取设备型号()} | 启动=${launchCount} | 计数=${persistCounter} | Native=${isNativeLoaded}"
                            ESystem.复制剪贴板(context, summary, "OpenEasyDiag")
                            ESystem.轻提示(context, "已复制诊断信息到剪贴板")
                        },
                    )
                }
            }
        }
    }
}

@Composable
private fun CommandSectionCard(
    title: String,
    badge: String,
    content: @Composable ColumnScope.() -> Unit,
) {
    val palette = E当前主题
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
                    text = title,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Bold,
                    color = palette.主文字,
                    modifier = Modifier.weight(1f),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                E间距(宽度 = 8.dp)
                E胶囊标签(文字 = badge)
            }
            content()
        }
    }
}

@Composable
private fun CommandResultBox(
    label: String,
    value: String,
    monospace: Boolean = false,
) {
    val palette = E当前主题
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(14.dp),
        color = palette.浮层表面,
        border = BorderStroke(1.dp, palette.细边框),
    ) {
        E纵向布局(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            间距 = 4.dp,
        ) {
            Text(
                text = label,
                fontSize = 10.5.sp,
                fontWeight = FontWeight.SemiBold,
                color = palette.弱文字,
            )
            Text(
                text = value,
                fontSize = if (monospace) 11.5.sp else 13.5.sp,
                lineHeight = 18.sp,
                fontWeight = if (monospace) FontWeight.Normal else FontWeight.SemiBold,
                fontFamily = if (monospace) FontFamily.Monospace else FontFamily.Default,
                color = palette.主文字,
            )
        }
    }
}
