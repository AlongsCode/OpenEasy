package com.openeasy.mobile.core

import java.util.Locale
import java.util.regex.PatternSyntaxException

/**
 * 易镜移动核心库 — 文本处理与正则工具集。
 *
 * 索引约定：
 * - 所有字符长度与位置均按 Unicode 字符（Kotlin `Char` / UTF-16 代码单元）计算，摆脱旧版多字节截断乱码问题。
 * - `取文本中间`、`寻找文本`、`倒找文本`、`子文本替换` 的起始位置均为 **1-based**（第 1 个字符位置为 `1`）。
 * - `寻找文本` 与 `倒找文本` 未找到目标时返回 **`0`**（找到时返回 `>= 1` 的 1-based 位置）。
 */
object EText {

    /** 返回文本的字符个数。 */
    @JvmStatic
    fun 取文本长度(文本: String): Int = 文本.length

    /** 返回文本最左端的 `长度` 个字符；`长度 <= 0` 时返回空文本。 */
    @JvmStatic
    fun 取文本左边(文本: String, 长度: Int): String {
        if (长度 <= 0 || 文本.isEmpty()) return ""
        return 文本.take(长度)
    }

    /** 返回文本最右端的 `长度` 个字符；`长度 <= 0` 时返回空文本。 */
    @JvmStatic
    fun 取文本右边(文本: String, 长度: Int): String {
        if (长度 <= 0 || 文本.isEmpty()) return ""
        return 文本.takeLast(长度)
    }

    /**
     * 从 **1-based** `起始位置` 开始取出最多 `取出长度` 个字符（与易语言 `取文本中间` 对齐）。
     * 若 `起始位置 <= 0`、`取出长度 <= 0` 或超出文本末尾，均安全返回空文本 `""`。
     */
    @JvmStatic
    fun 取文本中间(文本: String, 起始位置: Int, 取出长度: Int): String {
        if (起始位置 <= 0 || 取出长度 <= 0 || 文本.isEmpty()) return ""
        val startIdx = 起始位置 - 1
        if (startIdx >= 文本.length) return ""
        val endIdx = minOf(文本.length.toLong(), startIdx.toLong() + 取出长度.toLong()).toInt()
        return 文本.substring(startIdx, endIdx)
    }

    /**
     * 从前向后寻找子文本首次出现的位置。
     *
     * @param 被搜寻文本 源文本。
     * @param 欲寻找文本 待查找的子文本（空文本视为未找到，返回 `0`）。
     * @param 起始位置 **1-based** 起始搜寻位置，默认为 `1`。
     * @param 不区分大小写 为 `true` 时忽略英文大小写，默认为 `false`。
     * @return **1-based** 位置；未找到时返回 **`0`**。
     */
    @JvmStatic
    @JvmOverloads
    fun 寻找文本(
        被搜寻文本: String,
        欲寻找文本: String,
        起始位置: Int = 1,
        不区分大小写: Boolean = false,
    ): Int {
        if (被搜寻文本.isEmpty() || 欲寻找文本.isEmpty()) return 0
        val startIdx = (起始位置 - 1).coerceAtLeast(0)
        if (startIdx >= 被搜寻文本.length) return 0
        val idx = 被搜寻文本.indexOf(欲寻找文本, startIndex = startIdx, ignoreCase = 不区分大小写)
        return if (idx >= 0) idx + 1 else 0
    }

    /**
     * 从后向前寻找子文本最后一次出现的位置。
     *
     * @param 被搜寻文本 源文本。
     * @param 欲寻找文本 待查找的子文本（空文本视为未找到，返回 `0`）。
     * @param 起始位置 **1-based** 反向搜寻起始位置；`<= 0` 或大于文本长度时从末尾开始搜索（默认 `-1`）。
     * @param 不区分大小写 为 `true` 时忽略英文大小写，默认为 `false`。
     * @return **1-based** 位置；未找到时返回 **`0`**。
     */
    @JvmStatic
    @JvmOverloads
    fun 倒找文本(
        被搜寻文本: String,
        欲寻找文本: String,
        起始位置: Int = -1,
        不区分大小写: Boolean = false,
    ): Int {
        if (被搜寻文本.isEmpty() || 欲寻找文本.isEmpty()) return 0
        val startIdx = if (起始位置 <= 0 || 起始位置 > 被搜寻文本.length) {
            被搜寻文本.lastIndex
        } else {
            起始位置 - 1
        }
        val idx = 被搜寻文本.lastIndexOf(欲寻找文本, startIndex = startIdx, ignoreCase = 不区分大小写)
        return if (idx >= 0) idx + 1 else 0
    }

    /**
     * 按指定分隔符分割文本为列表。
     *
     * @param 待分割文本 源文本；为空时返回空列表。
     * @param 分隔符 分隔文本，默认为 `","`；为空时返回单元素列表。
     * @param 最大返回数 `> 0` 时最多返回前 `最大返回数` 项；`<= 0` 返回全部项（默认 `0`）。
     */
    @JvmStatic
    @JvmOverloads
    fun 分割文本(
        待分割文本: String,
        分隔符: String = ",",
        最大返回数: Int = 0,
    ): List<String> {
        if (待分割文本.isEmpty()) return emptyList()
        if (分隔符.isEmpty()) return listOf(待分割文本)
        val parts = 待分割文本.split(分隔符)
        return if (最大返回数 > 0 && parts.size > 最大返回数) parts.take(最大返回数) else parts
    }

    /** 使用指定分隔符将多个文本片段拼接为一个文本。 */
    @JvmStatic
    @JvmOverloads
    fun 合并文本(文本列表: Iterable<String>, 分隔符: String = ""): String {
        return 文本列表.joinToString(separator = 分隔符)
    }

    /** 使用指定分隔符将文本数组拼接为一个文本。 */
    @JvmStatic
    @JvmOverloads
    fun 合并文本(文本数组: Array<String>, 分隔符: String = ""): String {
        return 文本数组.joinToString(separator = 分隔符)
    }

    /**
     * 替换文本中的指定子文本。
     *
     * @param 原文本 源文本。
     * @param 欲被替换子文本 被查找替换的子文本（为空时直接返回原文本）。
     * @param 用作替换子文本 替换后的内容，默认为空文本（即删除匹配项）。
     * @param 起始位置 **1-based** 起始替换位置，默认为 `1`。
     * @param 替换次数 `> 0` 时限制最大替换次数；`<= 0` 替换全部匹配项（默认 `-1`）。
     * @param 是否区分大小写 为 `true`（默认）区分大小写，为 `false` 忽略大小写。
     */
    @JvmStatic
    @JvmOverloads
    fun 子文本替换(
        原文本: String,
        欲被替换子文本: String,
        用作替换子文本: String = "",
        起始位置: Int = 1,
        替换次数: Int = -1,
        是否区分大小写: Boolean = true,
    ): String {
        if (原文本.isEmpty() || 欲被替换子文本.isEmpty()) return 原文本
        val startIdx = (起始位置 - 1).coerceAtLeast(0)
        if (startIdx >= 原文本.length) return 原文本

        val ignoreCase = !是否区分大小写
        val sb = StringBuilder(原文本.length)
        if (startIdx > 0) {
            sb.append(原文本, 0, startIdx)
        }
        var cursor = startIdx
        var replaced = 0
        while (cursor <= 原文本.length) {
            if (替换次数 > 0 && replaced >= 替换次数) {
                break
            }
            val found = 原文本.indexOf(欲被替换子文本, startIndex = cursor, ignoreCase = ignoreCase)
            if (found < 0) {
                break
            }
            sb.append(原文本, cursor, found)
            sb.append(用作替换子文本)
            cursor = found + 欲被替换子文本.length
            replaced++
        }
        if (cursor < 原文本.length) {
            sb.append(原文本, cursor, 原文本.length)
        }
        return sb.toString()
    }

    /** 删除文本开头的所有空白字符（含半角空格、全角空格、制表符、换行符）。 */
    @JvmStatic
    fun 删首空(文本: String): String = 文本.trimStart { it.isWhitespace() || it == '\u3000' }

    /** 删除文本末尾的所有空白字符（含半角空格、全角空格、制表符、换行符）。 */
    @JvmStatic
    fun 删尾空(文本: String): String = 文本.trimEnd { it.isWhitespace() || it == '\u3000' }

    /** 删除文本首尾两端的空白字符（含半角空格、全角空格、制表符、换行符）。 */
    @JvmStatic
    fun 删首尾空(文本: String): String = 文本.trim { it.isWhitespace() || it == '\u3000' }

    /** 删除文本中出现的所有空白字符（含半角空格、全角空格、制表符、换行符）。 */
    @JvmStatic
    fun 删全部空(文本: String): String = buildString(文本.length) {
        for (ch in 文本) {
            if (!ch.isWhitespace() && ch != '\u3000') {
                append(ch)
            }
        }
    }

    /** 将文本中的英文字母转为大写（区域无关）。 */
    @JvmStatic
    fun 到大写(文本: String): String = 文本.uppercase(Locale.ROOT)

    /** 将文本中的英文字母转为小写（区域无关）。 */
    @JvmStatic
    fun 到小写(文本: String): String = 文本.lowercase(Locale.ROOT)

    /**
     * 将 `待重复文本` 重复 `重复次数` 次（参数顺序与易语言 / ERT `取重复文本(次数, 文本)` 对齐）。
     */
    @JvmStatic
    fun 取重复文本(重复次数: Int, 待重复文本: String): String {
        if (重复次数 <= 0 || 待重复文本.isEmpty()) return ""
        return 待重复文本.repeat(重复次数)
    }

    /** `取重复文本` 的便捷重载（文本在前、次数在后）。 */
    @JvmStatic
    fun 取重复文本(待重复文本: String, 重复次数: Int): String = 取重复文本(重复次数, 待重复文本)

    /** 判断文本是否包含指定子文本。 */
    @JvmStatic
    @JvmOverloads
    fun 是否包含(文本: String, 子文本: String, 不区分大小写: Boolean = false): Boolean {
        return 文本.contains(子文本, ignoreCase = 不区分大小写)
    }

    /** 判断文本是否以指定前缀开头。 */
    @JvmStatic
    @JvmOverloads
    fun 是否前缀(文本: String, 前缀: String, 不区分大小写: Boolean = false): Boolean {
        return 文本.startsWith(前缀, ignoreCase = 不区分大小写)
    }

    /** 判断文本是否以指定后缀结尾。 */
    @JvmStatic
    @JvmOverloads
    fun 是否后缀(文本: String, 后缀: String, 不区分大小写: Boolean = false): Boolean {
        return 文本.endsWith(后缀, ignoreCase = 不区分大小写)
    }

    /**
     * 使用正则表达式检测文本是否匹配。
     *
     * @param 文本 待检测文本。
     * @param 正则表达式 正则表达式模式；语法非法时安全返回 `false`。
     * @param 忽略大小写 为 `true` 时启用 `RegexOption.IGNORE_CASE`。
     * @param 全文匹配 为 `false`（默认）时检测是否包含任意匹配子串；为 `true` 时要求整串完全匹配。
     */
    @JvmStatic
    @JvmOverloads
    fun 正则匹配(
        文本: String,
        正则表达式: String,
        忽略大小写: Boolean = false,
        全文匹配: Boolean = false,
    ): Boolean {
        return try {
            val options = if (忽略大小写) setOf(RegexOption.IGNORE_CASE) else emptySet()
            val regex = Regex(正则表达式, options)
            if (全文匹配) regex.matches(文本) else regex.containsMatchIn(文本)
        } catch (_: PatternSyntaxException) {
            false
        }
    }

    /**
     * 使用正则表达式提取文本中所有匹配片段。
     *
     * @param 文本 待搜寻文本。
     * @param 正则表达式 正则表达式模式；语法非法时安全返回空列表。
     * @param 忽略大小写 为 `true` 时启用 `RegexOption.IGNORE_CASE`。
     * @param 分组索引 提取的捕获组编号，默认 `0` 表示整个匹配片段。
     */
    @JvmStatic
    @JvmOverloads
    fun 正则提取全部(
        文本: String,
        正则表达式: String,
        忽略大小写: Boolean = false,
        分组索引: Int = 0,
    ): List<String> {
        if (分组索引 < 0) return emptyList()
        return try {
            val options = if (忽略大小写) setOf(RegexOption.IGNORE_CASE) else emptySet()
            val regex = Regex(正则表达式, options)
            regex.findAll(文本)
                .mapNotNull { match -> match.groupValues.getOrNull(分组索引) }
                .toList()
        } catch (_: PatternSyntaxException) {
            emptyList()
        }
    }
}
