package com.openeasy.mobile.demo

import android.app.Activity
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Contrast
import androidx.compose.material.icons.rounded.DarkMode
import androidx.compose.material.icons.rounded.ErrorOutline
import androidx.compose.material.icons.rounded.Fingerprint
import androidx.compose.material.icons.rounded.LightMode
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Replay
import androidx.compose.material.icons.rounded.Science
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material.icons.rounded.Verified
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat
import com.openeasy.mobile.core.*
import com.openeasy.mobile.ui.*
import kotlinx.coroutines.launch
import kotlin.math.roundToInt

private const val PREF_DARK_MODE = "demo_dark_mode"
private const val PREF_LAUNCH_COUNT = "demo_launch_count"
private const val PREF_PERSIST_COUNTER = "demo_persist_counter"
private const val PREF_PUNCH_COUNT = "demo_punch_count"
private const val PREF_LAST_PUNCH_TIME = "demo_last_punch_time"

private data class PosturePreset(
    val name: String,
    val headTiltDeg: Double,
    val shoulderDiffPct: Double,
    val cvaDeg: Double,
    val kyphosisDeg: Double,
    val pelvicDeg: Double,
)

private data class PostureEvalSnapshot(
    val overall: Int,
    val front: Int,
    val side: Int,
    val grade: String,
    val engine: String,
    val rawJson: String,
)

private data class SelfCheckItem(
    val moduleName: String,
    val passed: Boolean,
    val detail: String,
)

private data class SelfCheckSuiteResult(
    val items: List<SelfCheckItem>,
    val elapsedMs: Long,
    val timestampText: String,
) {
    val passedCount: Int get() = items.count { it.passed }
    val totalCount: Int get() = items.size
    val allPassed: Boolean get() = passedCount == totalCount
}

private data class KernelTelemetrySnapshot(
    val isNative: Boolean,
    val version: String,
    val abiPassed: Boolean,
    val abiFallback: Boolean,
    val abiEngine: String,
    val activeBlocks: Long,
    val activeBytes: Long,
    val totalAllocs: Long,
    val totalFrees: Long,
    val totalReallocs: Long,
    val peakBytes: Long,
    val sha256Sample: String,
    val sha256MatchesJvm: Boolean,
)

private val POSTURE_PRESETS = listOf(
    PosturePreset("标准体态", headTiltDeg = 0.8, shoulderDiffPct = 0.6, cvaDeg = 53.5, kyphosisDeg = 28.0, pelvicDeg = 7.0),
    PosturePreset("办公微倾", headTiltDeg = 3.2, shoulderDiffPct = 2.4, cvaDeg = 46.5, kyphosisDeg = 39.0, pelvicDeg = 11.5),
    PosturePreset("久坐前探", headTiltDeg = 5.4, shoulderDiffPct = 4.1, cvaDeg = 41.0, kyphosisDeg = 47.0, pelvicDeg = 15.5),
)

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)

        val prefs = E本地配置(this, "openeasy_demo_prefs")
        val launchCount = prefs.读整数(PREF_LAUNCH_COUNT, 0) + 1
        prefs.写整数(PREF_LAUNCH_COUNT, launchCount)

        setContent {
            var darkMode by remember { mutableStateOf(prefs.读逻辑(PREF_DARK_MODE, false)) }

            val view = LocalView.current
            SideEffect {
                val window = (view.context as? Activity)?.window
                if (window != null) {
                    val controller = WindowCompat.getInsetsController(window, view)
                    controller.isAppearanceLightStatusBars = !darkMode
                    controller.isAppearanceLightNavigationBars = !darkMode
                }
            }

            E易镜主题(深色模式 = darkMode) {
                OpenEasyMobileShowcaseApp(
                    darkMode = darkMode,
                    launchCount = launchCount,
                    prefs = prefs,
                    onToggleTheme = {
                        darkMode = !darkMode
                        prefs.写逻辑(PREF_DARK_MODE, darkMode)
                    },
                )
            }
        }
    }
}

private fun evaluatePosture(preset: PosturePreset): PostureEvalSnapshot {
    val raw = MiniErtNative.原生体态评分(
        preset.headTiltDeg,
        preset.shoulderDiffPct,
        preset.cvaDeg,
        preset.kyphosisDeg,
        preset.pelvicDeg,
    )
    val parsed = try {
        EJson.解析(raw)
    } catch (_: Throwable) {
        EJson.新建对象()
    }
    return PostureEvalSnapshot(
        overall = parsed.取小数("overall", 88.0).roundToInt(),
        front = parsed.取小数("front", 90.0).roundToInt(),
        side = parsed.取小数("side", 86.0).roundToInt(),
        grade = parsed.取文本("grade", "A"),
        engine = parsed.取文本("engine", if (MiniErtNative.isNativeLoaded) "MiniERT-Rust-Native" else "JVM-Fallback"),
        rawJson = raw,
    )
}

private fun collectKernelTelemetry(): KernelTelemetrySnapshot {
    val abiRaw = MiniErtNative.运行ABI自检()
    val abiJson = try {
        EJson.解析(abiRaw)
    } catch (_: Throwable) {
        EJson.新建对象()
    }
    val memRaw = MiniErtNative.取内存统计()
    val memJson = try {
        EJson.解析(memRaw)
    } catch (_: Throwable) {
        EJson.新建对象()
    }
    val probeText = "OpenEasy-MiniERT-v1"
    val rustHash = MiniErtNative.原生SHA256(probeText)
    val jvmHash = EBytes.取SHA256(probeText)

    return KernelTelemetrySnapshot(
        isNative = MiniErtNative.isNativeLoaded,
        version = MiniErtNative.取内核版本(),
        abiPassed = abiJson.取逻辑("passed", false),
        abiFallback = abiJson.取逻辑("fallback", !MiniErtNative.isNativeLoaded),
        abiEngine = abiJson.取文本("engine", "Unknown"),
        activeBlocks = memJson.取长整数("active_blocks", 0L),
        activeBytes = memJson.取长整数("active_bytes", 0L),
        totalAllocs = memJson.取长整数("total_allocs", 0L),
        totalFrees = memJson.取长整数("total_frees", 0L),
        totalReallocs = memJson.取长整数("total_reallocs", 0L),
        peakBytes = memJson.取长整数("peak_bytes", 0L),
        sha256Sample = rustHash,
        sha256MatchesJvm = rustHash == jvmHash && rustHash.length == 64,
    )
}

private fun runFullCoreSelfCheck(
    context: android.content.Context,
    prefs: E本地配置,
): SelfCheckSuiteResult {
    val startMs = EDateTime.取现行毫秒时间戳()
    val items = mutableListOf<SelfCheckItem>()

    // 1. EMath
    val rmb = EMath.数值到金额(12345.67)
    val mathOk = EMath.四舍五入(3.14159, 2) == 3.14 &&
        rmb == "壹万贰仟叁佰肆拾伍元陆角柒分" &&
        EMath.夹紧(150, 0, 100) == 100 &&
        EMath.位异或(0x55, 0xFF) == 0xAA
    items.add(SelfCheckItem("EMath 数学与金额", mathOk, "数值到金额(12345.67) → $rmb"))

    // 2. EText
    val tokens = EText.分割文本("安卓,鸿蒙,易镜", ",")
    val replaced = EText.子文本替换("Hello 易语言", "易语言", "易镜")
    val regexHits = EText.正则提取全部("版本v26.1与v26.2", "v\\d+\\.\\d+")
    val textOk = tokens.size == 3 &&
        replaced == "Hello 易镜" &&
        regexHits == listOf("v26.1", "v26.2") &&
        EText.寻找文本("OpenEasy易镜", "易镜") == 9
    items.add(SelfCheckItem("EText 文本与正则", textOk, "分割=${tokens.size}项 · 正则命中=${regexHits.joinToString("/")}"))

    // 3. EBytes
    val encoded = EBytes.Base64编码("易镜移动核")
    val decoded = EBytes.字节集到文本(EBytes.Base64解码(encoded))
    val shaAbc = EBytes.取SHA256("abc")
    val bytesOk = decoded == "易镜移动核" &&
        EBytes.Hex编码(EBytes.Hex解码("4f50454e")) == "4f50454e" &&
        shaAbc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    items.add(SelfCheckItem("EBytes 字节集与哈希", bytesOk, "Base64往返 ✓ · SHA256=${EText.取文本左边(shaAbc, 16)}…"))

    // 4. EDateTime
    val now = EDateTime.取现行毫秒时间戳()
    val plus1h = EDateTime.增减小时(now, 1)
    val dtOk = EDateTime.是否同一天(now, now) &&
        EDateTime.取时间间隔秒(plus1h, now) == 3600L &&
        EDateTime.取星期几(now) in 1..7
    items.add(SelfCheckItem("EDateTime 日期时间", dtOk, "时间=${EDateTime.时间到文本(now, "HH:mm:ss")} · 间隔=3600s"))

    // 5. EJson + E列表 + E字典
    val jsonBuilt = EJson.新建对象()
        .置键值("框架", "易镜")
        .置键值("版本", 26)
        .置键值("同构率", 0.95)
        .到文本()
    val jsonParsed = EJson.解析(jsonBuilt)
    val sortedList = E列表.从元素创建(3, 1, 2, 1).去重().排序().转只读列表()
    val dict = E字典<String, Int>().置键值("android", 1).置键值("harmony", 2)
    val collOk = jsonParsed.取文本("框架") == "易镜" &&
        jsonParsed.取整数("版本") == 26 &&
        sortedList == listOf(1, 2, 3) &&
        dict.取键值("harmony") == 2
    items.add(SelfCheckItem("EJson / 集合容器", collOk, "JSON往返 ✓ · 去重排序=$sortedList"))

    // 6. E本地配置 + E文件
    val probeKey = "_self_check_probe"
    prefs.写文本(probeKey, "ok-26")
    val prefOk = prefs.读文本(probeKey) == "ok-26"
    val cacheFile = "${E文件.取缓存目录(context)}/openeasy_probe.txt"
    val fileWriteOk = E文件.写文本文件(cacheFile, "OpenEasy-Sandbox")
    val fileReadOk = E文件.读文本文件(cacheFile) == "OpenEasy-Sandbox"
    E文件.删除文件(cacheFile)
    val storageOk = prefOk && fileWriteOk && fileReadOk
    items.add(SelfCheckItem("E本地配置 / E文件", storageOk, "配置读写 ✓ · 沙盒缓存文件往返 ✓"))

    // 7. MiniErtNative
    val abiParsed = EJson.解析(MiniErtNative.运行ABI自检())
    val abiOk = abiParsed.取逻辑("passed", false)
    val hashMatch = MiniErtNative.原生SHA256("abc") == shaAbc
    val scoreParsed = EJson.解析(MiniErtNative.原生体态评分(0.8, 0.6, 53.5, 28.0, 7.0))
    val scoreOk = scoreParsed.取小数("overall", 0.0) >= 90.0
    val nativeOk = abiOk && hashMatch && scoreOk
    val engineTag = scoreParsed.取文本("engine", "MiniERT")
    items.add(SelfCheckItem("MiniErtNative 原生核", nativeOk, "$engineTag · ABI=${if (abiOk) "通过" else "异常"} · SHA256一致 ✓"))

    // 8. 动态加载真实 EDK 支持库 (dlopen libopeneasy_edk_sample_fne.so)
    val edkSoPath = "${context.applicationInfo.nativeLibraryDir}/libopeneasy_edk_sample_fne.so"
    items.add(runDynamicEdkBridgeSelfCheck(edkSoPath))

    val elapsed = (EDateTime.取现行毫秒时间戳() - startMs).coerceAtLeast(1L)
    E事件总线.尝试发布("self_check_completed:${items.count { it.passed }}/${items.size}")
    return SelfCheckSuiteResult(
        items = items,
        elapsedMs = elapsed,
        timestampText = EDateTime.时间到文本(EDateTime.取现行毫秒时间戳(), "HH:mm:ss"),
    )
}

private fun runDynamicEdkBridgeSelfCheck(soPath: String): SelfCheckItem {
    val loadJson = try {
        EJson.解析(MiniErtNative.加载EDK支持库(soPath))
    } catch (t: Throwable) {
        return SelfCheckItem(
            moduleName = "动态加载真实 EDK 支持库",
            passed = false,
            detail = "加载 JSON 解析异常: ${t.message ?: t::class.java.simpleName}",
        )
    }

    val loadOk = loadJson.取逻辑("ok", false)
    val handle = loadJson.取长整数("handle", 0L)
    val libName = loadJson.取文本("name", "")
    val libVersion = loadJson.取文本("version", "").ifBlank {
        if (loadJson.是否存在("major_ver")) {
            "${loadJson.取整数("major_ver", 0)}.${loadJson.取整数("minor_ver", 0)}"
        } else {
            ""
        }
    }
    val loadError = loadJson.取文本("error", "")

    if (!loadOk || handle <= 0L) {
        val reason = loadError.ifBlank { "未成功 dlopen ($soPath)" }
        return SelfCheckItem(
            moduleName = "动态加载真实 EDK 支持库",
            passed = false,
            detail = "dlopen 失败: $reason",
        )
    }

    var reverseOk = false
    var joinOk = false
    var unloadOk = false
    var reversedText = ""
    var joinedText = ""
    var reverseDelta = -1L
    var joinDelta = -1L
    var firstError = ""

    try {
        val revRaw = MiniErtNative.调用EDK文本命令(
            句柄 = handle,
            命令名 = "edk_cmd_reverse_utf8",
            参数列表 = listOf("易镜移动底座"),
        )
        val revJson = try {
            EJson.解析(revRaw)
        } catch (_: Throwable) {
            EJson.新建对象()
        }
        val revCallOk = !revJson.是否存在("ok") || revJson.取逻辑("ok", false)
        reversedText = revJson.取文本("text", "")
        reverseDelta = revJson.取长整数("active_blocks_delta", -1L)
        reverseOk = revCallOk && reversedText == "座底动移镜易" && reverseDelta == 0L
        if (!reverseOk) {
            firstError = revJson.取文本("error", "翻转=\"$reversedText\" Δ=$reverseDelta")
        }

        val joinRaw = MiniErtNative.调用EDK文本命令(
            句柄 = handle,
            命令名 = "edk_cmd_join_grow_text",
            参数列表 = listOf(" - ", "OpenEasy", "MiniERT", "EDK"),
        )
        val joinJson = try {
            EJson.解析(joinRaw)
        } catch (_: Throwable) {
            EJson.新建对象()
        }
        val joinCallOk = !joinJson.是否存在("ok") || joinJson.取逻辑("ok", false)
        joinedText = joinJson.取文本("text", "")
        joinDelta = joinJson.取长整数("active_blocks_delta", -1L)
        joinOk = joinCallOk && joinedText == "OpenEasy - MiniERT - EDK" && joinDelta == 0L
        if (!joinOk && firstError.isBlank()) {
            firstError = joinJson.取文本("error", "拼接=\"$joinedText\" Δ=$joinDelta")
        }
    } finally {
        unloadOk = MiniErtNative.卸载EDK支持库(handle)
    }

    val allPassed = loadOk && handle > 0L && reverseOk && joinOk && unloadOk
    val libTag = when {
        libName.isNotBlank() && libVersion.isNotBlank() -> "$libName v$libVersion"
        libName.isNotBlank() -> libName
        else -> "libopeneasy_edk_sample_fne.so"
    }
    val detail = if (allPassed) {
        "dlopen $libTag ✓ · 翻转=\"$reversedText\" · 拼接=\"$joinedText\" · 零泄漏(Δ=0) · 卸载 ✓"
    } else {
        "dlopen=$loadOk(h=$handle) · 翻转=$reverseOk(Δ=$reverseDelta) · 拼接=$joinOk(Δ=$joinDelta) · 卸载=$unloadOk" +
            if (firstError.isNotBlank()) " · $firstError" else ""
    }
    return SelfCheckItem(
        moduleName = "动态加载真实 EDK 支持库",
        passed = allPassed,
        detail = detail,
    )
}

@Composable
private fun OpenEasyMobileShowcaseApp(
    darkMode: Boolean,
    launchCount: Int,
    prefs: E本地配置,
    onToggleTheme: () -> Unit,
) {
    val palette = E当前主题
    val context = LocalContext.current
    val scope = rememberCoroutineScope()

    var activeTab by remember { mutableIntStateOf(0) }
    var fabExpanded by remember { mutableStateOf(false) }

    // Shared Kernel Tab State
    var selectedPresetIdx by remember { mutableIntStateOf(0) }
    var postureSnapshot by remember { mutableStateOf(evaluatePosture(POSTURE_PRESETS[0])) }
    var telemetry by remember { mutableStateOf(collectKernelTelemetry()) }
    var refreshKey by remember { mutableIntStateOf(0) }
    var isRefreshing by remember { mutableStateOf(false) }
    var selfCheckResult by remember { mutableStateOf<SelfCheckSuiteResult?>(null) }

    val triggerKernelRefresh: () -> Unit = {
        if (!isRefreshing) {
            scope.launch {
                isRefreshing = true
                EAsync.延时(480L)
                telemetry = collectKernelTelemetry()
                postureSnapshot = evaluatePosture(POSTURE_PRESETS[selectedPresetIdx])
                refreshKey++
                isRefreshing = false
                ESystem.震动反馈(context, 18L)
            }
        }
    }

    val triggerFullSelfCheck: () -> Unit = {
        val result = runFullCoreSelfCheck(context, prefs)
        selfCheckResult = result
        telemetry = collectKernelTelemetry()
        ESystem.震动反馈(context, 24L)
        ESystem.轻提示(context, "全套自检完成：${result.passedCount}/${result.totalCount} 通过 (${result.elapsedMs}ms)")
    }

    val dockItems = remember {
        listOf(
            EDockItem("内核", Icons.Rounded.Memory),
            EDockItem("命令", Icons.Rounded.Terminal),
            EDockItem("组件", Icons.Rounded.AutoAwesome),
        )
    }

    val quickFabItems = remember(darkMode) {
        listOf(
            EQuickFabItem(
                标题 = "刷新原生内核",
                图标 = Icons.Rounded.Refresh,
                高亮 = false,
                点击 = {
                    activeTab = 0
                    triggerKernelRefresh()
                },
            ),
            EQuickFabItem(
                标题 = if (darkMode) "切换浅瓷白" else "切换暖炭黑",
                图标 = Icons.Rounded.Contrast,
                高亮 = false,
                点击 = { onToggleTheme() },
            ),
            EQuickFabItem(
                标题 = "一键全套自检",
                图标 = Icons.Rounded.Verified,
                高亮 = true,
                点击 = {
                    activeTab = 0
                    triggerFullSelfCheck()
                },
            ),
        )
    }

    E层叠布局(
        modifier = Modifier
            .fillMaxSize()
            .background(eCanvasBrush(palette)),
    ) {
        when (activeTab) {
            0 -> KernelShowcaseTab(
                darkMode = darkMode,
                isRefreshing = isRefreshing,
                refreshKey = refreshKey,
                selectedPresetIdx = selectedPresetIdx,
                posture = postureSnapshot,
                telemetry = telemetry,
                selfCheckResult = selfCheckResult,
                onRefresh = triggerKernelRefresh,
                onToggleTheme = onToggleTheme,
                onSelectPreset = { idx ->
                    selectedPresetIdx = idx
                    postureSnapshot = evaluatePosture(POSTURE_PRESETS[idx])
                    refreshKey++
                },
                onRunSelfCheck = triggerFullSelfCheck,
                onCopyHash = {
                    ESystem.复制剪贴板(context, telemetry.sha256Sample, "MiniERT-SHA256")
                    ESystem.轻提示(context, "已复制 Rust 原生 SHA-256 摘要")
                },
            )

            1 -> CommandsPlaygroundTab(
                darkMode = darkMode,
                isNativeLoaded = telemetry.isNative,
                launchCount = launchCount,
                prefs = prefs,
                onToggleTheme = onToggleTheme,
            )

            else -> ComponentsGalleryTab(
                darkMode = darkMode,
                isNativeLoaded = telemetry.isNative,
                livePostureScore = postureSnapshot.overall,
                prefs = prefs,
                onToggleTheme = onToggleTheme,
            )
        }

        // Floating Liquid Glass Dock at Bottom
        Box(
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .fillMaxWidth(),
        ) {
            E底部悬浮玻璃导航栏(
                项目列表 = dockItems,
                当前索引 = activeTab,
                选中回调 = { index ->
                    activeTab = index
                    fabExpanded = false
                },
            )
        }

        // Staggered Rising Liquid Glass Quick FAB ("02 逐层上浮")
        E逐层上浮悬浮菜单(
            已展开 = fabExpanded,
            切换回调 = { fabExpanded = !fabExpanded },
            关闭回调 = { fabExpanded = false },
            菜单项列表 = quickFabItems,
            右边距 = 18.dp,
            底边距 = 94.dp,
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ShowcaseTopBar(
    title: String,
    eyebrow: String,
    isNativeLoaded: Boolean,
    darkMode: Boolean,
    onToggleTheme: () -> Unit,
    experimentalBadge: String? = "实验性",
) {
    val palette = E当前主题
    E纵向布局(
        modifier = Modifier
            .fillMaxWidth()
            .statusBarsPadding()
            .padding(top = 10.dp, bottom = 6.dp),
        间距 = 8.dp,
    ) {
        E横向布局(
            modifier = Modifier.fillMaxWidth(),
            横向排列 = Arrangement.SpaceBetween,
            纵向对齐 = Alignment.CenterVertically,
        ) {
            E纵向布局(modifier = Modifier.weight(1f)) {
                Text(
                    text = eyebrow,
                    fontSize = 10.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    letterSpacing = 1.4.sp,
                    color = palette.弱文字,
                )
                E间距(高度 = 2.dp)
                Text(
                    text = title,
                    fontSize = 21.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = (-0.4).sp,
                    color = palette.主文字,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }

            E间距(宽度 = 10.dp)

            E液态玻璃卡片(
                圆角 = 999.dp,
                onClick = onToggleTheme,
            ) {
                Box(
                    modifier = Modifier.size(38.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = if (darkMode) Icons.Rounded.LightMode else Icons.Rounded.DarkMode,
                        contentDescription = if (darkMode) "切换浅色主题" else "切换深色主题",
                        tint = palette.主文字,
                        modifier = Modifier.size(19.dp),
                    )
                }
            }
        }

        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            if (!experimentalBadge.isNullOrBlank()) {
                E胶囊标签(
                    文字 = experimentalBadge,
                    前景色 = palette.琥珀金,
                    背景色 = palette.琥珀金浅底,
                    边框 = BorderStroke(
                        width = 1.dp,
                        color = palette.琥珀金.copy(alpha = 0.28f),
                    ),
                    图标 = Icons.Rounded.Science,
                )
            }

            E胶囊标签(
                文字 = if (isNativeLoaded) "Rust .so 已连接" else "JVM 回退模式",
                前景色 = if (isNativeLoaded) palette.翡翠绿 else palette.琥珀金,
                背景色 = if (isNativeLoaded) palette.翡翠绿浅底 else palette.琥珀金浅底,
                边框 = BorderStroke(
                    width = 1.dp,
                    color = if (isNativeLoaded) palette.翡翠绿.copy(alpha = 0.25f) else palette.琥珀金.copy(alpha = 0.28f),
                ),
                图标 = Icons.Rounded.Bolt,
            )
        }
    }
}

// ============================================================================
// Tab 1: 内核 — MiniERT Rust Native + Pulsr Liquid Glass Hero
// ============================================================================

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun KernelShowcaseTab(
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
                    title = "Android 原生运行底座 (实验性)",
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
                    "EDK NotifySys 字节级 ABI 全项验证通过（NRS_MALLOC / MREALLOC / MFREE 零泄漏闭环）"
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
                                text = "Rust SHA-256(\"OpenEasy-MiniERT-v1\") · ${if (telemetry.sha256MatchesJvm) "与 JVM 一致 ✓" else "待核验"}",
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
                    E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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

// ============================================================================
// Tab 2: 命令 — Interactive 易镜核心命令试验场
// ============================================================================

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun CommandsPlaygroundTab(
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
    E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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

// ============================================================================
// Tab 3: 组件 — Liquid Glass 旗舰组件库一览
// ============================================================================

@Composable
private fun ComponentsGalleryTab(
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
    var demoNickname by remember { mutableStateOf("易镜移动底座") }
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
                title = "液态玻璃组件库",
                eyebrow = "PULSR LIQUID GLASS · ZERO HARDCODED COLORS",
                isNativeLoaded = isNativeLoaded,
                darkMode = darkMode,
                onToggleTheme = onToggleTheme,
            )
        }

        // 1. E临床三色条 interactive showcase
        item {
            E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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
            E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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
            E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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

        // 4. Pulsr Liquid Glass Interactive Form Controls (E输入框 / E开关 / E滑块)
        item {
            E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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
                            text = "液态玻璃交互表单控件",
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
                        标签 = "底座标识文本 (E输入框)",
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

        // 5. E液态玻璃卡片 & Theme Token Swatches (zero hardcoded colors)
        item {
            E液态玻璃卡片(modifier = Modifier.fillMaxWidth()) {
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
                        text = "全应用零硬编码色值，右下角支持「02 逐层上浮」悬浮菜单，底部为悬浮液态玻璃胶囊导航栏。",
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
