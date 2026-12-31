package com.openeasy.mobile.core

import java.util.Locale
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.pow
import kotlin.math.sign
import kotlin.math.sqrt
import kotlin.math.truncate
import kotlin.random.Random

/**
 * 易镜移动核心库 — 数学、位运算与中文金额工具集。
 *
 * 融合易镜 ERT（`ert_math.rs` / `runtime::value`）与现代移动端核心库语义，
 * 完整支持高精度四舍五入、向下取整、安全范围随机数及人民币中文大写金额转换。
 */
object EMath {

    private val SIMP_DIGITS = arrayOf("零", "一", "二", "三", "四", "五", "六", "七", "八", "九")
    private val TRAD_DIGITS = arrayOf("零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖")
    private val SIMP_SMALL_UNITS = arrayOf("", "十", "百", "千")
    private val TRAD_SMALL_UNITS = arrayOf("", "拾", "佰", "仟")
    private val BIG_UNITS = arrayOf("", "万", "亿", "兆")

    /** 返回双精度小数的绝对值。 */
    @JvmStatic
    fun 取绝对值(数值: Double): Double = abs(数值)

    /** 返回单精度小数的绝对值。 */
    @JvmStatic
    fun 取绝对值(数值: Float): Float = abs(数值)

    /** 返回整数的绝对值。 */
    @JvmStatic
    fun 取绝对值(数值: Int): Int = abs(数值)

    /** 返回长整数的绝对值。 */
    @JvmStatic
    fun 取绝对值(数值: Long): Long = abs(数值)

    /**
     * 按易镜 ERT 规则对数值执行四舍五入（远离零对称进位）。
     *
     * @param 数值 欲被四舍五入的双精度小数。
     * @param 保留位数 大于 0 表示保留小数点右侧位数；等于 0 表示舍入到整数；
     *   小于 0 表示舍入到小数点左侧位置（如 `四舍五入(1056.65, -1) == 1060.0`）。
     */
    @JvmStatic
    @JvmOverloads
    fun 四舍五入(数值: Double, 保留位数: Int = 0): Double {
        if (数值 == 0.0 || !数值.isFinite()) {
            return if (数值 == 0.0) 0.0 else 数值
        }
        val neg = 数值 < 0.0
        val value = if (neg) -数值 else 数值
        val rounded = when {
            保留位数 < 0 -> {
                val scale = 10.0.pow(-保留位数)
                if (!scale.isFinite() || scale == 0.0) return 0.0
                val scaled = value / scale
                val shifted = scaled + 1e-12
                val ip = truncate(shifted)
                val frac = shifted - ip
                (if (frac >= 0.5) ip + 1.0 else ip) * scale
            }
            保留位数 == 0 -> {
                val shifted = value + 1e-12
                val ip = truncate(shifted)
                val frac = shifted - ip
                if (frac >= 0.5) ip + 1.0 else ip
            }
            else -> {
                val scale = 10.0.pow(保留位数)
                if (!scale.isFinite() || scale == 0.0) return 数值
                val scaled = value * scale
                val shifted = scaled + 1e-12
                val ip = truncate(shifted)
                val frac = shifted - ip
                (if (frac >= 0.5) ip + 1.0 else ip) / scale
            }
        }
        val result = if (neg) -rounded else rounded
        return if (result == 0.0) 0.0 else result
    }

    /** 返回 `底数` 的 `指数` 次方。 */
    @JvmStatic
    fun 求次方(底数: Double, 指数: Double): Double = 底数.pow(指数)

    /** 返回非负数值的算术平方根（负数返回 `Double.NaN`）。 */
    @JvmStatic
    fun 求平方根(数值: Double): Double = sqrt(数值)

    /**
     * 返回闭区间 `[最小值, 最大值]` 内的随机整数。
     * 若 `最小值 > 最大值`，会自动交换边界，不会抛出异常。
     */
    @JvmStatic
    @JvmOverloads
    fun 取随机数(最小值: Int = 0, 最大值: Int = Int.MAX_VALUE): Int {
        val lo = minOf(最小值, 最大值)
        val hi = maxOf(最小值, 最大值)
        if (lo == hi) return lo
        if (lo == Int.MIN_VALUE && hi == Int.MAX_VALUE) {
            return Random.nextInt()
        }
        return Random.nextLong(lo.toLong(), hi.toLong() + 1L).toInt()
    }

    /**
     * 返回小于或等于指定小数的最大整数（与易镜 ERT `取整` 一致，如 `-7.8 -> -8`）。
     * 对非有限值（NaN / Infinity）安全返回 `0`。
     */
    @JvmStatic
    fun 取整(数值: Double): Int {
        if (!数值.isFinite()) return 0
        return floor(processDouble(数值)).toInt()
    }

    /**
     * 向零截断取整（与易镜 ERT `绝对取整` 一致，如 `-7.8 -> -7`）。
     */
    @JvmStatic
    fun 绝对取整(数值: Double): Int {
        if (!数值.isFinite()) return 0
        return truncate(processDouble(数值)).toInt()
    }

    /** 将双精度小数限制在 `[最小值, 最大值]` 闭区间内。 */
    @JvmStatic
    fun 夹紧(数值: Double, 最小值: Double, 最大值: Double): Double {
        val lo = minOf(最小值, 最大值)
        val hi = maxOf(最小值, 最大值)
        return 数值.coerceIn(lo, hi)
    }

    /** 将单精度小数限制在 `[最小值, 最大值]` 闭区间内。 */
    @JvmStatic
    fun 夹紧(数值: Float, 最小值: Float, 最大值: Float): Float {
        val lo = minOf(最小值, 最大值)
        val hi = maxOf(最小值, 最大值)
        return 数值.coerceIn(lo, hi)
    }

    /** 将整数限制在 `[最小值, 最大值]` 闭区间内。 */
    @JvmStatic
    fun 夹紧(数值: Int, 最小值: Int, 最大值: Int): Int {
        val lo = minOf(最小值, 最大值)
        val hi = maxOf(最小值, 最大值)
        return 数值.coerceIn(lo, hi)
    }

    /** 将长整数限制在 `[最小值, 最大值]` 闭区间内。 */
    @JvmStatic
    fun 夹紧(数值: Long, 最小值: Long, 最大值: Long): Long {
        val lo = minOf(最小值, 最大值)
        val hi = maxOf(最小值, 最大值)
        return 数值.coerceIn(lo, hi)
    }

    /** 按位与（32 位整数）。 */
    @JvmStatic
    fun 位与(左值: Int, 右值: Int): Int = 左值 and 右值

    /** 按位与（64 位长整数）。 */
    @JvmStatic
    fun 位与(左值: Long, 右值: Long): Long = 左值 and 右值

    /** 按位或（32 位整数）。 */
    @JvmStatic
    fun 位或(左值: Int, 右值: Int): Int = 左值 or 右值

    /** 按位或（64 位长整数）。 */
    @JvmStatic
    fun 位或(左值: Long, 右值: Long): Long = 左值 or 右值

    /** 按位异或（32 位整数）。 */
    @JvmStatic
    fun 位异或(左值: Int, 右值: Int): Int = 左值 xor 右值

    /** 按位异或（64 位长整数）。 */
    @JvmStatic
    fun 位异或(左值: Long, 右值: Long): Long = 左值 xor 右值

    /** 按位取反（32 位整数）。 */
    @JvmStatic
    fun 位取反(数值: Int): Int = 数值.inv()

    /** 按位取反（64 位长整数）。 */
    @JvmStatic
    fun 位取反(数值: Long): Long = 数值.inv()

    /**
     * 将 32 位整数转换为无符号十六进制文本（如 `255 -> "FF"`，`-1 -> "FFFFFFFF"`）。
     *
     * @param 大写 为 `true` 返回大写十六进制（默认，匹配 ERT），为 `false` 返回小写。
     */
    @JvmStatic
    @JvmOverloads
    fun 取十六进制文本(数值: Int, 大写: Boolean = true): String {
        val hex = Integer.toHexString(数值)
        return if (大写) hex.uppercase(Locale.ROOT) else hex
    }

    /** 将 64 位长整数转换为无符号十六进制文本。 */
    @JvmStatic
    @JvmOverloads
    fun 取十六进制文本(数值: Long, 大写: Boolean = true): String {
        val hex = java.lang.Long.toHexString(数值)
        return if (大写) hex.uppercase(Locale.ROOT) else hex
    }

    /**
     * 将数值转换为中文人民币金额大写（或简体）文本，与易镜 ERT `数值到金额` 语义对齐。
     *
     * 示例：
     * - `数值到金额(0.0)` -> `"零元整"`
     * - `数值到金额(100.05)` -> `"壹佰元零伍分"`
     * - `数值到金额(12345.67)` -> `"壹万贰仟叁佰肆拾伍元陆角柒分"`
     * - `数值到金额(-12.3)` -> `"负壹拾贰元叁角整"`
     * - `数值到金额(15.0, 是否简体 = true)` -> `"十五元整"`
     *
     * @param 金额 人民币金额数值（精度四舍五入至“分”，超出万亿级范围或非有限数返回 `"溢出"`）。
     * @param 是否简体 为 `false`（默认）输出财务繁体大写（壹贰叁...），为 `true` 输出简体中文（一二三...）。
     */
    @JvmStatic
    @JvmOverloads
    fun 数值到金额(金额: Double, 是否简体: Boolean = false): String {
        val digits = if (是否简体) SIMP_DIGITS else TRAD_DIGITS
        val neg = 金额 < 0.0
        val value = if (neg) -金额 else 金额
        if (!value.isFinite()) {
            return "溢出"
        }

        val scaled = value * 100.0 + 1e-12
        var ip = truncate(scaled)
        if (scaled - ip >= 0.5) {
            ip += 1.0
        }
        if (ip > 9.999_999_999_999_99e14) {
            return "溢出"
        }

        val totalFen = ip.toLong()
        if (totalFen == 0L) {
            return "${digits[0]}元整"
        }

        val yuan = totalFen / 100L
        val jiao = ((totalFen / 10L) % 10L).toInt()
        val fen = (totalFen % 10L).toInt()

        val sb = StringBuilder()
        if (neg) {
            sb.append('负')
        }
        if (yuan > 0L) {
            sb.append(chineseIntToText(yuan, 是否简体))
            sb.append('元')
        }
        when {
            jiao == 0 && fen == 0 -> sb.append('整')
            jiao == 0 && fen > 0 -> {
                if (yuan > 0L) {
                    sb.append(digits[0])
                }
                sb.append(digits[fen])
                sb.append('分')
            }
            jiao > 0 && fen == 0 -> {
                sb.append(digits[jiao])
                sb.append("角整")
            }
            else -> {
                sb.append(digits[jiao])
                sb.append('角')
                sb.append(digits[fen])
                sb.append('分')
            }
        }
        return sb.toString()
    }

    private fun processDouble(db: Double): Double {
        val ip = truncate(db)
        val frac = abs(db - ip)
        return if (frac > 0.999_999_999_999) {
            ip + db.sign
        } else {
            db
        }
    }

    private fun chineseIntToText(n: Long, simplified: Boolean): String {
        val digits = if (simplified) SIMP_DIGITS else TRAD_DIGITS
        val smallUnits = if (simplified) SIMP_SMALL_UNITS else TRAD_SMALL_UNITS
        if (n == 0L) return digits[0]

        val groups = IntArray(4)
        var groupCount = 0
        var tmp = n
        while (tmp > 0L && groupCount < 4) {
            groups[groupCount] = (tmp % 10_000L).toInt()
            tmp /= 10_000L
            groupCount++
        }

        val sb = StringBuilder()
        var needZeroAcrossGroup = false
        for (g in groupCount - 1 downTo 0) {
            val gv = groups[g]
            if (gv == 0) {
                needZeroAcrossGroup = true
                continue
            }
            var zeroPending = (needZeroAcrossGroup || (g + 1 < groupCount && gv < 1000)) && sb.isNotEmpty()
            needZeroAcrossGroup = false

            val d0 = (gv / 1000) % 10
            val d1 = (gv / 100) % 10
            val d2 = (gv / 10) % 10
            val d3 = gv % 10
            val ds = intArrayOf(d0, d1, d2, d3)

            for (i in 0..3) {
                val v = ds[i]
                if (v == 0) {
                    if (sb.isNotEmpty()) {
                        zeroPending = true
                    }
                } else {
                    if (zeroPending) {
                        sb.append(digits[0])
                        zeroPending = false
                    }
                    val omitLeadingOne = simplified && g + 1 == groupCount && gv in 10..19 && i == 2 && v == 1
                    if (!omitLeadingOne) {
                        sb.append(digits[v])
                    }
                    sb.append(smallUnits[3 - i])
                }
            }
            sb.append(BIG_UNITS[g])
        }
        return sb.toString()
    }
}
