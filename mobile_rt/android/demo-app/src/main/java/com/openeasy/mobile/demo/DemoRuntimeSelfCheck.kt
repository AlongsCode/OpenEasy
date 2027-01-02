package com.openeasy.mobile.demo

import android.content.Context
import com.openeasy.mobile.core.*
import kotlin.math.roundToInt

internal const val PREF_PERSIST_COUNTER = "demo_persist_counter"
internal const val PREF_PUNCH_COUNT = "demo_punch_count"
internal const val PREF_LAST_PUNCH_TIME = "demo_last_punch_time"

internal data class PosturePreset(
    val name: String,
    val headTiltDeg: Double,
    val shoulderDiffPct: Double,
    val cvaDeg: Double,
    val kyphosisDeg: Double,
    val pelvicDeg: Double,
)

internal data class PostureEvalSnapshot(
    val overall: Int,
    val front: Int,
    val side: Int,
    val grade: String,
    val engine: String,
    val rawJson: String,
)

internal data class SelfCheckItem(
    val moduleName: String,
    val passed: Boolean,
    val detail: String,
)

internal data class SelfCheckSuiteResult(
    val items: List<SelfCheckItem>,
    val elapsedMs: Long,
    val timestampText: String,
) {
    val passedCount: Int get() = items.count { it.passed }
    val totalCount: Int get() = items.size
    val allPassed: Boolean get() = passedCount == totalCount
}

internal data class KernelTelemetrySnapshot(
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

internal val POSTURE_PRESETS = listOf(
    PosturePreset("标准体态", headTiltDeg = 0.8, shoulderDiffPct = 0.6, cvaDeg = 53.5, kyphosisDeg = 28.0, pelvicDeg = 7.0),
    PosturePreset("办公微倾", headTiltDeg = 3.2, shoulderDiffPct = 2.4, cvaDeg = 46.5, kyphosisDeg = 39.0, pelvicDeg = 11.5),
    PosturePreset("久坐前探", headTiltDeg = 5.4, shoulderDiffPct = 4.1, cvaDeg = 41.0, kyphosisDeg = 47.0, pelvicDeg = 15.5),
)

internal fun evaluatePosture(preset: PosturePreset): PostureEvalSnapshot {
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

internal fun collectKernelTelemetry(): KernelTelemetrySnapshot {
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

internal fun runFullCoreSelfCheck(
    context: Context,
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
            参数列表 = listOf("易镜移动引擎"),
        )
        val revJson = try {
            EJson.解析(revRaw)
        } catch (_: Throwable) {
            EJson.新建对象()
        }
        val revCallOk = !revJson.是否存在("ok") || revJson.取逻辑("ok", false)
        reversedText = revJson.取文本("text", "")
        reverseDelta = revJson.取长整数("active_blocks_delta", -1L)
        reverseOk = revCallOk && reversedText == "擎引动移镜易" && reverseDelta == 0L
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
