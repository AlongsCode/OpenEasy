package com.openeasy.mobile.core

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonPrimitive
import java.util.Locale
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.round

/**
 * 易镜移动核心库 — Rust MiniERT (`libopeneasy_miniert.so`) JNI 桥接与安全降级层。
 *
 * 严格与 `mobile_rt/miniert/src/jni_bridge.rs` 导出的 9 个 JNI 1.6 符号逐字节对齐：
 * - `nativeVersion(): String`
 * - `nativeAbiSelfCheck(): String`
 * - `nativeAllocStatsJson(): String`
 * - `nativeSha256Hex(data: ByteArray): String`
 * - `nativeEvalPostureScore(Float, Float, Float, Float, Float): String`
 * - `nativeLoadEdkLib(path: String): String`
 * - `nativeInvokeEdkTextCmd(handle: Long, cmdName: String, argsJson: String): String`
 * - `nativeUnloadEdkLib(handle: Long): Boolean`
 * - `nativeLoadedEdkCount(): Int`
 *
 * 当运行在未加载 `.so` 的主机 JVM 单元测试环境时，[isNativeLoaded] 为 `false`，
 * 所有中文安全包装方法自动降级至纯 Kotlin/JVM 等价实现并附带明确回退标识，不会抛出 `UnsatisfiedLinkError`。
 */
object MiniErtNative {

    /** 标识 `libopeneasy_miniert.so` 是否已成功加载。 */
    val isNativeLoaded: Boolean

    /** 若原生库加载失败，记录可读诊断信息；加载成功时为 `null`。 */
    val nativeLoadError: String?

    init {
        var loaded = false
        var error: String? = null
        try {
            System.loadLibrary("openeasy_miniert")
            loaded = true
        } catch (t: Throwable) {
            error = t.message ?: t::class.java.simpleName
        }
        isNativeLoaded = loaded
        nativeLoadError = error
    }

    /** 直接调用 Rust MiniERT 返回内核版本横幅。 */
    @JvmStatic
    external fun nativeVersion(): String

    /** 直接调用 Rust MiniERT 执行 EDK ABI 布局、分配器与自检并返回完整 JSON 报告。 */
    @JvmStatic
    external fun nativeAbiSelfCheck(): String

    /** 直接调用 Rust MiniERT 返回追踪分配器统计 JSON。 */
    @JvmStatic
    external fun nativeAllocStatsJson(): String

    /** 直接调用 Rust MiniERT 原生 SHA-256 计算 64 位小写十六进制摘要。 */
    @JvmStatic
    external fun nativeSha256Hex(data: ByteArray): String

    /** 直接调用 Rust MiniERT 原生体态生物力学评分算法并返回 JSON。 */
    @JvmStatic
    external fun nativeEvalPostureScore(
        headTiltDeg: Float,
        shoulderDiffPct: Float,
        cvaDeg: Float,
        kyphosisDeg: Float,
        pelvicDeg: Float,
    ): String

    /** 直接调用 Rust MiniERT 动态 `dlopen` 指定路径的 EDK 支持库 `.so` 并完成 `NotifyLib` 握手。 */
    @JvmStatic
    external fun nativeLoadEdkLib(path: String): String

    /** 直接调用 Rust MiniERT 执行已加载 EDK 支持库的文本命令并返回结果与零泄漏遥测 JSON。 */
    @JvmStatic
    external fun nativeInvokeEdkTextCmd(handle: Long, cmdName: String, argsJson: String): String

    /** 直接调用 Rust MiniERT 卸载指定句柄对应的 EDK 支持库（发送 `NL_FREE_LIB_DATA` 并释放句柄）。 */
    @JvmStatic
    external fun nativeUnloadEdkLib(handle: Long): Boolean

    /** 直接调用 Rust MiniERT 查询当前已动态加载的 EDK 支持库数量。 */
    @JvmStatic
    external fun nativeLoadedEdkCount(): Int

    /**
     * 安全获取 MiniERT 内核版本文本；原生库未加载时返回带 `JVM-Fallback` 标记的降级版本串。
     */
    @JvmStatic
    fun 取内核版本(): String {
        if (isNativeLoaded) {
            return try {
                nativeVersion()
            } catch (t: Throwable) {
                "OpenEasy-MiniERT-JVM-Fallback (jni-error: ${t.message})"
            }
        }
        return "OpenEasy-MiniERT-JVM-Fallback (native-not-loaded)"
    }

    /**
     * 安全运行 MiniERT ABI 自检并返回状态描述 JSON。
     * 原生库加载时执行真实 Rust EDK ABI 自检；未加载时返回带 `"fallback":true` 的降级 JSON。
     */
    @JvmStatic
    fun 运行ABI自检(): String {
        if (isNativeLoaded) {
            return try {
                nativeAbiSelfCheck()
            } catch (t: Throwable) {
                EJson.新建对象()
                    .置键值("passed", false)
                    .置键值("fallback", true)
                    .置键值("engine", "JVM-Fallback")
                    .置键值("error", t.message ?: t::class.java.simpleName)
                    .到文本()
            }
        }
        return EJson.新建对象()
            .置键值("passed", true)
            .置键值("fallback", true)
            .置键值("engine", "JVM-Fallback")
            .置键值("reason", nativeLoadError ?: "native library unavailable on host JVM")
            .到文本()
    }

    /**
     * 安全运行 MiniERT ABI 自检并直接返回布尔结果（原生未加载时返回 `false` 以便区分真机原生验证）。
     */
    @JvmStatic
    fun 运行ABI自检是否通过(): Boolean {
        if (!isNativeLoaded) return false
        return try {
            val json = EJson.解析(nativeAbiSelfCheck())
            json.取逻辑("passed", false) || json.取逻辑("ok", false)
        } catch (_: Throwable) {
            false
        }
    }

    /**
     * 安全获取 MiniERT 内存分配统计 JSON；原生库未加载时返回带 `"fallback":true` 的 JVM 堆统计 JSON。
     */
    @JvmStatic
    fun 取内存统计(): String {
        if (isNativeLoaded) {
            return try {
                nativeAllocStatsJson()
            } catch (_: Throwable) {
                buildJvmAllocFallbackJson()
            }
        }
        return buildJvmAllocFallbackJson()
    }

    /**
     * 安全计算字节集的 SHA-256（64 位小写十六进制）；原生库加载时走 Rust 实现，未加载时无缝降级至 `EBytes.取SHA256`。
     */
    @JvmStatic
    fun 原生SHA256(数据: ByteArray): String {
        if (isNativeLoaded) {
            return try {
                nativeSha256Hex(数据)
            } catch (_: Throwable) {
                EBytes.取SHA256(数据)
            }
        }
        return EBytes.取SHA256(数据)
    }

    /** 安全计算 UTF-8 文本的 SHA-256（64 位小写十六进制）。 */
    @JvmStatic
    fun 原生SHA256(文本: String): String = 原生SHA256(EBytes.到字节集(文本))

    /**
     * 安全执行体态评分计算（`Double` 参数，与 Rust `eval_posture_score_json` 公式及 JSON 字段完全一致）。
     * 原生库未加载时以相同临床算法在 JVM 侧计算，并在 JSON 中标记 `"engine":"JVM-Fallback"` 与 `"fallback":true`。
     */
    @JvmStatic
    fun 原生体态评分(
        headTiltDeg: Double,
        shoulderDiffPct: Double,
        cvaDeg: Double,
        kyphosisDeg: Double,
        pelvicDeg: Double,
    ): String {
        if (isNativeLoaded) {
            return try {
                nativeEvalPostureScore(
                    headTiltDeg.toFloat(),
                    shoulderDiffPct.toFloat(),
                    cvaDeg.toFloat(),
                    kyphosisDeg.toFloat(),
                    pelvicDeg.toFloat(),
                )
            } catch (_: Throwable) {
                evalPostureScoreFallbackJson(
                    headTiltDeg,
                    shoulderDiffPct,
                    cvaDeg,
                    kyphosisDeg,
                    pelvicDeg,
                )
            }
        }
        return evalPostureScoreFallbackJson(
            headTiltDeg,
            shoulderDiffPct,
            cvaDeg,
            kyphosisDeg,
            pelvicDeg,
        )
    }

    /** `原生体态评分` 的 `Float` 参数便捷重载（供 Compose / Android 传感器浮点指标直接调用）。 */
    @JvmStatic
    fun 原生体态评分(
        headTiltDeg: Float,
        shoulderDiffPct: Float,
        cvaDeg: Float,
        kyphosisDeg: Float,
        pelvicDeg: Float,
    ): String = 原生体态评分(
        headTiltDeg.toDouble(),
        shoulderDiffPct.toDouble(),
        cvaDeg.toDouble(),
        kyphosisDeg.toDouble(),
        pelvicDeg.toDouble(),
    )

    /**
     * 安全动态加载指定路径的原生 EDK 支持库 `.so`（返回 JSON：`{ok, handle, name, version, commands, error}`）。
     *
     * 原生库未加载时自动降级返回带 `"ok":false`、`"fallback":true` 的结构化 JSON，不抛出 `UnsatisfiedLinkError`。
     */
    @JvmStatic
    fun 加载EDK支持库(库路径: String): String {
        if (isNativeLoaded) {
            return try {
                nativeLoadEdkLib(库路径)
            } catch (t: Throwable) {
                buildEdkLoadFallbackJson(
                    error = "jni-error: ${t.message ?: t::class.java.simpleName}",
                )
            }
        }
        return buildEdkLoadFallbackJson(
            error = nativeLoadError ?: "native library unavailable on host JVM",
        )
    }

    /**
     * 安全调用已加载 EDK 支持库的文本命令。
     *
     * 内部使用 `kotlinx.serialization.json.JsonArray` + `JsonPrimitive` 将 [参数列表] 严格序列化为 UTF-8 JSON 字符串数组。
     * 原生库未加载时自动降级返回带 `"ok":false`、`"fallback":true` 的结构化 JSON，不抛出 `UnsatisfiedLinkError`。
     */
    @JvmStatic
    @JvmOverloads
    fun 调用EDK文本命令(
        句柄: Long,
        命令名: String,
        参数列表: List<String> = emptyList(),
    ): String {
        val argsJson = serializeEdkArgsJson(参数列表)
        if (isNativeLoaded) {
            return try {
                nativeInvokeEdkTextCmd(句柄, 命令名, argsJson)
            } catch (t: Throwable) {
                buildEdkInvokeFallbackJson(
                    cmdName = 命令名,
                    argsJson = argsJson,
                    error = "jni-error: ${t.message ?: t::class.java.simpleName}",
                )
            }
        }
        return buildEdkInvokeFallbackJson(
            cmdName = 命令名,
            argsJson = argsJson,
            error = nativeLoadError ?: "native library unavailable on host JVM",
        )
    }

    /**
     * 安全卸载指定 [句柄] 对应的 EDK 支持库；原生库未加载或句柄无效时返回 `false`，不抛出 `UnsatisfiedLinkError`。
     */
    @JvmStatic
    fun 卸载EDK支持库(句柄: Long): Boolean {
        if (!isNativeLoaded || 句柄 <= 0L) return false
        return try {
            nativeUnloadEdkLib(句柄)
        } catch (_: Throwable) {
            false
        }
    }

    /**
     * 安全获取当前已动态加载的 EDK 支持库数量；原生库未加载时返回 `0`，不抛出 `UnsatisfiedLinkError`。
     */
    @JvmStatic
    fun 已加载EDK库数(): Int {
        if (!isNativeLoaded) return 0
        return try {
            nativeLoadedEdkCount()
        } catch (_: Throwable) {
            0
        }
    }

    private val edkArgsSerializer = Json {
        encodeDefaults = true
    }

    /** 将文本命令参数安全序列化为 RFC 8259 JSON 字符串数组，正确转义引号、反斜杠、控制字符并保留中文 UTF-8。 */
    internal fun serializeEdkArgsJson(参数列表: List<String>): String {
        val jsonArray = JsonArray(参数列表.map { JsonPrimitive(it) })
        return edkArgsSerializer.encodeToString(JsonArray.serializer(), jsonArray)
    }

    private fun buildEdkLoadFallbackJson(error: String): String {
        return EJson.新建对象()
            .置键值("ok", false)
            .置键值("handle", 0L)
            .置键值("name", "")
            .置键值("version", "")
            .置键值("commands", JsonArray(emptyList()))
            .置键值("error", error)
            .置键值("fallback", true)
            .置键值("engine", "JVM-Fallback")
            .到文本()
    }

    private fun buildEdkInvokeFallbackJson(
        cmdName: String,
        argsJson: String,
        error: String,
    ): String {
        return EJson.新建对象()
            .置键值("ok", false)
            .置键值("command", cmdName)
            .置键值("text", "")
            .置键值("active_blocks_delta", 0L)
            .置键值("active_bytes_delta", 0L)
            .置键值("args_json", argsJson)
            .置键值("error", error)
            .置键值("fallback", true)
            .置键值("engine", "JVM-Fallback")
            .到文本()
    }

    private fun buildJvmAllocFallbackJson(): String {
        val rt = Runtime.getRuntime()
        val usedBytes = (rt.totalMemory() - rt.freeMemory()).coerceAtLeast(0L)
        return EJson.新建对象()
            .置键值("active_blocks", 0L)
            .置键值("active_bytes", usedBytes)
            .置键值("total_allocs", 0L)
            .置键值("total_frees", 0L)
            .置键值("total_reallocs", 0L)
            .置键值("peak_bytes", rt.totalMemory())
            .置键值("failed_allocs", 0L)
            .置键值("fallback", true)
            .置键值("engine", "JVM-Fallback")
            .到文本()
    }

    private fun evalPostureScoreFallbackJson(
        headTiltDeg: Double,
        shoulderDiffPct: Double,
        cvaDeg: Double,
        kyphosisDeg: Double,
        pelvicDeg: Double,
    ): String {
        val headTilt = abs(sanitize(headTiltDeg, 0.0))
        val shoulderDiff = abs(sanitize(shoulderDiffPct, 0.0))
        val cva = sanitize(cvaDeg, 50.0)
        val kyphosis = sanitize(kyphosisDeg, 32.0)
        val pelvic = sanitize(pelvicDeg, 8.0)

        val headPenalty = min(max(headTilt - 1.0, 0.0) * 3.2, 50.0)
        val shoulderPenalty = min(max(shoulderDiff - 1.0, 0.0) * 4.5, 50.0)
        val frontRaw = (100.0 - headPenalty - shoulderPenalty).coerceIn(0.0, 100.0)

        val cvaForwardPenalty = min(max(50.0 - cva, 0.0) * 2.2, 40.0)
        val cvaHyperPenalty = min(max(cva - 65.0, 0.0) * 0.8, 10.0)
        val cvaPenalty = min(cvaForwardPenalty + cvaHyperPenalty, 40.0)

        val kyphosisPenalty = when {
            kyphosis > 40.0 -> min((kyphosis - 40.0) * 1.6, 35.0)
            kyphosis < 20.0 -> min((20.0 - kyphosis) * 1.2, 35.0)
            else -> 0.0
        }

        val pelvicPenalty = when {
            pelvic > 12.0 -> min((pelvic - 12.0) * 1.8, 25.0)
            pelvic < 0.0 -> min((-pelvic) * 1.8, 25.0)
            else -> 0.0
        }

        val sideRaw = (100.0 - cvaPenalty - kyphosisPenalty - pelvicPenalty).coerceIn(0.0, 100.0)
        val overallRaw = (frontRaw * 0.45 + sideRaw * 0.55).coerceIn(0.0, 100.0)

        val front = round1(frontRaw)
        val side = round1(sideRaw)
        val overall = round1(overallRaw)

        val grade = when {
            overall >= 90.0 -> "A"
            overall >= 80.0 -> "B"
            overall >= 70.0 -> "C"
            overall >= 60.0 -> "D"
            else -> "E"
        }

        return String.format(
            Locale.ROOT,
            "{\"overall\":%.1f,\"front\":%.1f,\"side\":%.1f,\"grade\":\"%s\",\"engine\":\"JVM-Fallback\",\"fallback\":true}",
            overall,
            front,
            side,
            grade,
        )
    }

    private fun sanitize(value: Double, fallback: Double): Double {
        return if (value.isFinite()) value else fallback
    }

    private fun round1(value: Double): Double = round(value * 10.0) / 10.0
}
