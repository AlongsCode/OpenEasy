package com.openeasy.mobile.core

import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.OffsetDateTime
import java.time.ZoneId
import java.time.ZonedDateTime
import java.time.format.DateTimeFormatter
import java.time.format.DateTimeParseException

/**
 * 易镜移动核心库 — 日期与时间工具集。
 *
 * 时间戳约定：
 * - `取现行时间戳()` 返回 Unix **秒级**时间戳（`Long`）。
 * - `取现行毫秒时间戳()` 及本类其余时间计算方法统一采用 Unix **毫秒级**时间戳（`Long`），
 *   与 Android / JVM `System.currentTimeMillis()` 一致。
 * - `取星期几()` 采用 ISO-8601 现代中文习惯：**1 = 星期一，2 = 星期二，…，7 = 星期日**。
 */
object EDateTime {

    private const val MILLIS_PER_HOUR = 3_600_000L

    private val DATE_TIME_FORMATTERS: List<DateTimeFormatter> = listOf(
        DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm:ss"),
        DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm:ss.SSS"),
        DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm:ss"),
        DateTimeFormatter.ofPattern("yyyy-MM-dd'T'HH:mm:ss.SSS"),
        DateTimeFormatter.ofPattern("yyyy/MM/dd HH:mm:ss"),
        DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm"),
        DateTimeFormatter.ofPattern("yyyy/MM/dd HH:mm"),
        DateTimeFormatter.ofPattern("yyyy年M月d日H时m分s秒"),
        DateTimeFormatter.ofPattern("yyyy年M月d日 HH:mm:ss"),
        DateTimeFormatter.ofPattern("yyyy年M月d日 H:m:s"),
        DateTimeFormatter.ofPattern("yyyyMMddHHmmss"),
    )

    private val DATE_ONLY_FORMATTERS: List<DateTimeFormatter> = listOf(
        DateTimeFormatter.ofPattern("yyyy-MM-dd"),
        DateTimeFormatter.ofPattern("yyyy/MM/dd"),
        DateTimeFormatter.ofPattern("yyyy年M月d日"),
        DateTimeFormatter.ofPattern("yyyyMMdd"),
    )

    /** 返回当前系统 Unix **秒级**时间戳。 */
    @JvmStatic
    fun 取现行时间戳(): Long = Instant.now().epochSecond

    /** 返回当前系统 Unix **毫秒级**时间戳。 */
    @JvmStatic
    fun 取现行毫秒时间戳(): Long = System.currentTimeMillis()

    /**
     * 将毫秒时间戳按指定格式转换为可读时间文本。
     *
     * @param 毫秒时间戳 Unix 毫秒时间戳。
     * @param 格式 `DateTimeFormatter` 模式，默认为 `"yyyy-MM-dd HH:mm:ss"`。
     * @param 时区 目标时区，默认为系统当前时区。
     */
    @JvmStatic
    @JvmOverloads
    fun 时间到文本(
        毫秒时间戳: Long,
        格式: String = "yyyy-MM-dd HH:mm:ss",
        时区: ZoneId = ZoneId.systemDefault(),
    ): String {
        val formatter = DateTimeFormatter.ofPattern(格式).withZone(时区)
        return formatter.format(Instant.ofEpochMilli(毫秒时间戳))
    }

    /**
     * 将日期时间文本解析为 Unix 毫秒时间戳。
     *
     * 当 `格式` 为 `null` 时自动兼容 ISO-8601、斜杠/横杠格式及中文格式（如 `2026年5月1日12时30分0秒`）。
     * 解析失败时抛出 `IllegalArgumentException`。
     */
    @JvmStatic
    @JvmOverloads
    fun 文本到时间(
        时间文本: String,
        格式: String? = null,
        时区: ZoneId = ZoneId.systemDefault(),
    ): Long {
        return 文本到时间或空(时间文本, 格式, 时区)
            ?: throw IllegalArgumentException("无法解析时间文本: \"$时间文本\"" + if (格式 != null) " (格式: $格式)" else "")
    }

    /**
     * 将日期时间文本安全解析为 Unix 毫秒时间戳；格式不合法时返回 `null`。
     */
    @JvmStatic
    @JvmOverloads
    fun 文本到时间或空(
        时间文本: String,
        格式: String? = null,
        时区: ZoneId = ZoneId.systemDefault(),
    ): Long? {
        val trimmed = 时间文本.trim()
        if (trimmed.isEmpty()) return null

        if (格式 != null) {
            val formatter = try {
                DateTimeFormatter.ofPattern(格式)
            } catch (_: IllegalArgumentException) {
                return null
            }
            return parseWithFormatter(trimmed, formatter, 时区)
        }

        try {
            return Instant.parse(trimmed).toEpochMilli()
        } catch (_: DateTimeParseException) {
            // continue fallback
        }
        try {
            return OffsetDateTime.parse(trimmed).toInstant().toEpochMilli()
        } catch (_: DateTimeParseException) {
            // continue fallback
        }
        for (formatter in DATE_TIME_FORMATTERS) {
            try {
                val ldt = LocalDateTime.parse(trimmed, formatter)
                return ldt.atZone(时区).toInstant().toEpochMilli()
            } catch (_: DateTimeParseException) {
                // try next
            }
        }
        for (formatter in DATE_ONLY_FORMATTERS) {
            try {
                val ld = LocalDate.parse(trimmed, formatter)
                return ld.atStartOfDay(时区).toInstant().toEpochMilli()
            } catch (_: DateTimeParseException) {
                // try next
            }
        }
        return null
    }

    /**
     * 在指定毫秒时间戳上增减自然日天数（支持负数表示减去，夏令时安全）。
     */
    @JvmStatic
    @JvmOverloads
    fun 增减天数(
        毫秒时间戳: Long,
        天数: Long,
        时区: ZoneId = ZoneId.systemDefault(),
    ): Long {
        return Instant.ofEpochMilli(毫秒时间戳)
            .atZone(时区)
            .plusDays(天数)
            .toInstant()
            .toEpochMilli()
    }

    /** `增减天数` 的 `Int` 参数便捷重载。 */
    @JvmStatic
    @JvmOverloads
    fun 增减天数(
        毫秒时间戳: Long,
        天数: Int,
        时区: ZoneId = ZoneId.systemDefault(),
    ): Long = 增减天数(毫秒时间戳, 天数.toLong(), 时区)

    /** 在指定毫秒时间戳上增减小时数（支持负数表示减去）。 */
    @JvmStatic
    fun 增减小时(毫秒时间戳: Long, 小时数: Long): Long {
        return 毫秒时间戳 + 小时数 * MILLIS_PER_HOUR
    }

    /** `增减小时` 的 `Int` 参数便捷重载。 */
    @JvmStatic
    fun 增减小时(毫秒时间戳: Long, 小时数: Int): Long = 增减小时(毫秒时间戳, 小时数.toLong())

    /**
     * 计算 `时间1毫秒 - 时间2毫秒` 之间相差的整秒数（向零截断）。
     * `时间1` 晚于 `时间2` 返回正数，早于返回负数。
     */
    @JvmStatic
    fun 取时间间隔秒(时间1毫秒: Long, 时间2毫秒: Long): Long {
        return (时间1毫秒 - 时间2毫秒) / 1000L
    }

    /**
     * 返回指定毫秒时间戳对应的星期序号（ISO-8601 标准）：
     * `1` = 星期一，`2` = 星期二，`3` = 星期三，`4` = 星期四，`5` = 星期五，`6` = 星期六，`7` = 星期日。
     */
    @JvmStatic
    @JvmOverloads
    fun 取星期几(毫秒时间戳: Long, 时区: ZoneId = ZoneId.systemDefault()): Int {
        return Instant.ofEpochMilli(毫秒时间戳).atZone(时区).dayOfWeek.value
    }

    /** 判断两个毫秒时间戳在指定时区下是否属于同一自然日。 */
    @JvmStatic
    @JvmOverloads
    fun 是否同一天(
        时间1毫秒: Long,
        时间2毫秒: Long,
        时区: ZoneId = ZoneId.systemDefault(),
    ): Boolean {
        val d1 = Instant.ofEpochMilli(时间1毫秒).atZone(时区).toLocalDate()
        val d2 = Instant.ofEpochMilli(时间2毫秒).atZone(时区).toLocalDate()
        return d1 == d2
    }

    private fun parseWithFormatter(
        text: String,
        formatter: DateTimeFormatter,
        zone: ZoneId,
    ): Long? {
        try {
            return ZonedDateTime.parse(text, formatter).toInstant().toEpochMilli()
        } catch (_: DateTimeParseException) {
            // fallback to LocalDateTime
        }
        try {
            return LocalDateTime.parse(text, formatter).atZone(zone).toInstant().toEpochMilli()
        } catch (_: DateTimeParseException) {
            // fallback to LocalDate
        }
        return try {
            LocalDate.parse(text, formatter).atStartOfDay(zone).toInstant().toEpochMilli()
        } catch (_: DateTimeParseException) {
            null
        }
    }
}
