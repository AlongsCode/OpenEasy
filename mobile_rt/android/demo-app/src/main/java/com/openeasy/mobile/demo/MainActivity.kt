package com.openeasy.mobile.demo

import android.app.Activity
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.Contrast
import androidx.compose.material.icons.rounded.DarkMode
import androidx.compose.material.icons.rounded.LightMode
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Science
import androidx.compose.material.icons.rounded.Terminal
import androidx.compose.material.icons.rounded.Verified
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.view.WindowCompat
import com.openeasy.mobile.core.*
import com.openeasy.mobile.ui.*
import kotlinx.coroutines.launch

private const val PREF_DARK_MODE = "demo_dark_mode"
private const val PREF_LAUNCH_COUNT = "demo_launch_count"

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

@Composable
internal fun OpenEasyMobileShowcaseApp(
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

        // Floating Frosted Glass Dock at Bottom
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

        // Staggered Rising Frosted Glass Quick FAB ("02 逐层上浮")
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
internal fun ShowcaseTopBar(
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

            E毛玻璃卡片(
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
