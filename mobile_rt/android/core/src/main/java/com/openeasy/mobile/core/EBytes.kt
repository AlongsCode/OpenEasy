package com.openeasy.mobile.core

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.charset.Charset
import java.security.MessageDigest
import java.util.Base64

/**
 * 易镜移动核心库 — 字节集、编解码与摘要工具集。
 *
 * 设计说明：
 * - 全部基于纯 JVM 标准库（`java.util.Base64`、`java.security.MessageDigest`，Android 8+ API 26 原生内置），
 *   确保在 Android 真机与本地 JVM JUnit 单元测试中行为完全一致。
 * - `取字节集中间`、`寻找字节集`、`子字节集替换` 的起始位置均为 **1-based**（第 1 个字节位置为 `1`）。
 * - `寻找字节集` 未找到时返回 **`0`**（找到时返回 `>= 1` 的 1-based 位置）。
 */
object EBytes {

    private val HEX_LOWER = "0123456789abcdef".toCharArray()
    private val HEX_UPPER = "0123456789ABCDEF".toCharArray()

    /** 将文本按指定字符集（默认 UTF-8）编码为字节集。 */
    @JvmStatic
    @JvmOverloads
    fun 到字节集(文本: String, 字符集: Charset = Charsets.UTF_8): ByteArray {
        return 文本.toByteArray(字符集)
    }

    /** 将 32 位整数转换为 4 字节字节集（默认小端序，与桌面易语言一致）。 */
    @JvmStatic
    @JvmOverloads
    fun 到字节集(整数: Int, 小端序: Boolean = true): ByteArray {
        val order = if (小端序) ByteOrder.LITTLE_ENDIAN else ByteOrder.BIG_ENDIAN
        return ByteBuffer.allocate(4).order(order).putInt(整数).array()
    }

    /** 将 64 位长整数转换为 8 字节字节集（默认小端序）。 */
    @JvmStatic
    @JvmOverloads
    fun 到字节集(长整数: Long, 小端序: Boolean = true): ByteArray {
        val order = if (小端序) ByteOrder.LITTLE_ENDIAN else ByteOrder.BIG_ENDIAN
        return ByteBuffer.allocate(8).order(order).putLong(长整数).array()
    }

    /** 将字节集合转换为字节集数组。 */
    @JvmStatic
    fun 到字节集(字节列表: Collection<Byte>): ByteArray = 字节列表.toByteArray()

    /** 将字节集按指定字符集（默认 UTF-8）解码为文本。 */
    @JvmStatic
    @JvmOverloads
    fun 字节集到文本(字节集: ByteArray, 字符集: Charset = Charsets.UTF_8): String {
        if (字节集.isEmpty()) return ""
        return String(字节集, 字符集)
    }

    /** 返回字节集的字节长度。 */
    @JvmStatic
    fun 取字节集长度(字节集: ByteArray): Int = 字节集.size

    /** 返回字节集最左端的 `长度` 个字节；`长度 <= 0` 返回空字节集。 */
    @JvmStatic
    fun 取字节集左边(字节集: ByteArray, 长度: Int): ByteArray {
        if (长度 <= 0 || 字节集.isEmpty()) return ByteArray(0)
        return 字节集.copyOfRange(0, minOf(长度, 字节集.size))
    }

    /** 返回字节集最右端的 `长度` 个字节；`长度 <= 0` 返回空字节集。 */
    @JvmStatic
    fun 取字节集右边(字节集: ByteArray, 长度: Int): ByteArray {
        if (长度 <= 0 || 字节集.isEmpty()) return ByteArray(0)
        val count = minOf(长度, 字节集.size)
        return 字节集.copyOfRange(字节集.size - count, 字节集.size)
    }

    /**
     * 从 **1-based** `起始位置` 开始取出最多 `取出长度` 个字节。
     * 若 `起始位置 <= 0`、`取出长度 <= 0` 或超出末尾，均安全返回空字节集。
     */
    @JvmStatic
    fun 取字节集中间(字节集: ByteArray, 起始位置: Int, 取出长度: Int): ByteArray {
        if (起始位置 <= 0 || 取出长度 <= 0 || 字节集.isEmpty()) return ByteArray(0)
        val startIdx = 起始位置 - 1
        if (startIdx >= 字节集.size) return ByteArray(0)
        val endIdx = minOf(字节集.size.toLong(), startIdx.toLong() + 取出长度.toLong()).toInt()
        return 字节集.copyOfRange(startIdx, endIdx)
    }

    /**
     * 在 `被搜寻字节集` 中寻找 `欲寻找字节集` 首次出现的位置。
     *
     * @param 被搜寻字节集 源字节集。
     * @param 欲寻找字节集 目标字节集（为空视为未找到，返回 `0`）。
     * @param 起始位置 **1-based** 起始搜寻位置，默认为 `1`。
     * @return **1-based** 位置；未找到时返回 **`0`**。
     */
    @JvmStatic
    @JvmOverloads
    fun 寻找字节集(
        被搜寻字节集: ByteArray,
        欲寻找字节集: ByteArray,
        起始位置: Int = 1,
    ): Int {
        if (被搜寻字节集.isEmpty() || 欲寻找字节集.isEmpty()) return 0
        val startIdx = (起始位置 - 1).coerceAtLeast(0)
        val idx = indexOfBytes(被搜寻字节集, 欲寻找字节集, startIdx)
        return if (idx >= 0) idx + 1 else 0
    }

    /**
     * 替换字节集中的指定子字节集。
     *
     * @param 原字节集 源字节集。
     * @param 欲被替换字节集 待查找替换的子字节集（为空时返回原字节集副本）。
     * @param 用作替换字节集 替换后的字节集，默认为空字节集（即删除匹配段）。
     * @param 起始位置 **1-based** 起始替换位置，默认为 `1`。
     * @param 替换次数 `> 0` 时限制最大替换次数；`<= 0` 替换全部匹配段（默认 `-1`）。
     */
    @JvmStatic
    @JvmOverloads
    fun 子字节集替换(
        原字节集: ByteArray,
        欲被替换字节集: ByteArray,
        用作替换字节集: ByteArray = ByteArray(0),
        起始位置: Int = 1,
        替换次数: Int = -1,
    ): ByteArray {
        if (原字节集.isEmpty() || 欲被替换字节集.isEmpty()) return 原字节集.copyOf()
        val startIdx = (起始位置 - 1).coerceAtLeast(0)
        if (startIdx >= 原字节集.size) return 原字节集.copyOf()

        val out = ByteArrayOutputStream(原字节集.size)
        if (startIdx > 0) {
            out.write(原字节集, 0, startIdx)
        }
        var cursor = startIdx
        var replaced = 0
        while (cursor <= 原字节集.size) {
            if (替换次数 > 0 && replaced >= 替换次数) {
                break
            }
            val found = indexOfBytes(原字节集, 欲被替换字节集, cursor)
            if (found < 0) {
                break
            }
            if (found > cursor) {
                out.write(原字节集, cursor, found - cursor)
            }
            if (用作替换字节集.isNotEmpty()) {
                out.write(用作替换字节集)
            }
            cursor = found + 欲被替换字节集.size
            replaced++
        }
        if (cursor < 原字节集.size) {
            out.write(原字节集, cursor, 原字节集.size - cursor)
        }
        return out.toByteArray()
    }

    /** 按顺序拼接多个字节集为一个连续字节集。 */
    @JvmStatic
    fun 拼接字节集(vararg 字节集项: ByteArray): ByteArray {
        var total = 0
        for (chunk in 字节集项) {
            total += chunk.size
        }
        val result = ByteArray(total)
        var offset = 0
        for (chunk in 字节集项) {
            if (chunk.isNotEmpty()) {
                System.arraycopy(chunk, 0, result, offset, chunk.size)
                offset += chunk.size
            }
        }
        return result
    }

    /** 按顺序拼接字节集列表为一个连续字节集。 */
    @JvmStatic
    fun 拼接字节集(字节集列表: Iterable<ByteArray>): ByteArray {
        val chunks = 字节集列表.toList()
        return 拼接字节集(*chunks.toTypedArray())
    }

    /**
     * 将字节集编码为 Base64 文本（基于 `java.util.Base64`）。
     *
     * @param URL安全 为 `true` 时使用 URL 安全字符集（`-` 与 `_`）。
     * @param 无填充 为 `true` 时省略末尾 `=` 填充符。
     */
    @JvmStatic
    @JvmOverloads
    fun Base64编码(
        字节集: ByteArray,
        URL安全: Boolean = false,
        无填充: Boolean = false,
    ): String {
        var encoder = if (URL安全) Base64.getUrlEncoder() else Base64.getEncoder()
        if (无填充) {
            encoder = encoder.withoutPadding()
        }
        return encoder.encodeToString(字节集)
    }

    /** 将 UTF-8 文本直接编码为 Base64 文本。 */
    @JvmStatic
    @JvmOverloads
    fun Base64编码(
        文本: String,
        URL安全: Boolean = false,
        无填充: Boolean = false,
    ): String = Base64编码(到字节集(文本), URL安全, 无填充)

    /** 将 Base64 文本解码为字节集。 */
    @JvmStatic
    @JvmOverloads
    fun Base64解码(编码文本: String, URL安全: Boolean = false): ByteArray {
        val cleaned = 编码文本.trim()
        if (cleaned.isEmpty()) return ByteArray(0)
        val decoder = if (URL安全) Base64.getUrlDecoder() else Base64.getDecoder()
        return decoder.decode(cleaned)
    }

    /** 将字节集编码为十六进制文本（默认小写）。 */
    @JvmStatic
    @JvmOverloads
    fun Hex编码(字节集: ByteArray, 小写: Boolean = true): String {
        if (字节集.isEmpty()) return ""
        val alphabet = if (小写) HEX_LOWER else HEX_UPPER
        val chars = CharArray(字节集.size * 2)
        for (i in 字节集.indices) {
            val v = 字节集[i].toInt() and 0xFF
            chars[i * 2] = alphabet[v ushr 4]
            chars[i * 2 + 1] = alphabet[v and 0x0F]
        }
        return String(chars)
    }

    /**
     * 将十六进制文本解码为字节集（自动忽略空白字符及可选的 `0x`/`0X` 前缀）。
     * 若有效字符数为奇数或包含非法十六进制字符，抛出 `IllegalArgumentException`。
     */
    @JvmStatic
    fun Hex解码(十六进制文本: String): ByteArray {
        val compact = buildString(十六进制文本.length) {
            for (ch in 十六进制文本) {
                if (!ch.isWhitespace()) append(ch)
            }
        }
        val cleaned = if (compact.startsWith("0x", ignoreCase = true)) {
            compact.substring(2)
        } else {
            compact
        }
        if (cleaned.isEmpty()) return ByteArray(0)
        require(cleaned.length % 2 == 0) { "十六进制文本长度必须为偶数，实际长度: ${cleaned.length}" }
        val result = ByteArray(cleaned.length / 2)
        for (i in result.indices) {
            val hi = hexDigit(cleaned[i * 2])
            val lo = hexDigit(cleaned[i * 2 + 1])
            require(hi >= 0 && lo >= 0) {
                "包含非法十六进制字符: '${cleaned[i * 2]}${cleaned[i * 2 + 1]}'"
            }
            result[i] = ((hi shl 4) or lo).toByte()
        }
        return result
    }

    /** 计算字节集的 MD5 摘要（32 位小写十六进制文本）。 */
    @JvmStatic
    fun 取MD5(字节集: ByteArray): String = digestHex("MD5", 字节集)

    /** 计算 UTF-8 文本的 MD5 摘要（32 位小写十六进制文本）。 */
    @JvmStatic
    fun 取MD5(文本: String): String = 取MD5(到字节集(文本))

    /** 计算字节集的 SHA-256 摘要（64 位小写十六进制文本）。 */
    @JvmStatic
    fun 取SHA256(字节集: ByteArray): String = digestHex("SHA-256", 字节集)

    /** 计算 UTF-8 文本的 SHA-256 摘要（64 位小写十六进制文本）。 */
    @JvmStatic
    fun 取SHA256(文本: String): String = 取SHA256(到字节集(文本))

    private fun digestHex(algorithm: String, data: ByteArray): String {
        val digest = MessageDigest.getInstance(algorithm).digest(data)
        return Hex编码(digest, 小写 = true)
    }

    private fun indexOfBytes(haystack: ByteArray, needle: ByteArray, startIdx: Int): Int {
        val maxStart = haystack.size - needle.size
        if (startIdx > maxStart) return -1
        val first = needle[0]
        outer@ for (i in startIdx..maxStart) {
            if (haystack[i] != first) continue
            for (j in 1 until needle.size) {
                if (haystack[i + j] != needle[j]) continue@outer
            }
            return i
        }
        return -1
    }

    private fun hexDigit(ch: Char): Int = when (ch) {
        in '0'..'9' -> ch - '0'
        in 'a'..'f' -> ch - 'a' + 10
        in 'A'..'F' -> ch - 'A' + 10
        else -> -1
    }
}
