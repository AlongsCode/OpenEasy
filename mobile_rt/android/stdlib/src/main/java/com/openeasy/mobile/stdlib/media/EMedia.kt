package com.openeasy.mobile.stdlib

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.Locale
import kotlin.math.max
import kotlin.math.roundToInt

/**
 * 易镜移动标准库 — 图片基础元数据信息。
 */
data class E图片信息(
    val 宽度: Int,
    val 高度: Int,
    val 字节大小: Int,
    val 格式: String,
)

/**
 * 易镜移动标准库 — 轻量级图片采样、压缩、缩放与元信息读取工具。
 */
object E图片工具 {

    /**
     * 计算用于 `BitmapFactory.Options.inSampleSize` 的 2 次幂缩放采样率。
     *
     * 保证返回值为正的 2 的幂（1, 2, 4, 8, ...），使缩放后的最长边不超过 [最大边长]；
     * 若任一参数 `<= 0` 或原图最长边已不超过 [最大边长]，返回 `1`。
     */
    @JvmStatic
    fun 计算缩放采样率(原宽: Int, 原高: Int, 最大边长: Int): Int {
        if (原宽 <= 0 || 原高 <= 0 || 最大边长 <= 0) return 1
        val longestSide = max(原宽, 原高)
        var sampleSize = 1
        while (longestSide / sampleSize > 最大边长 && sampleSize <= Int.MAX_VALUE / 2) {
            sampleSize *= 2
        }
        return sampleSize
    }

    /** 将 [bitmap] 压缩编码为 JPEG 字节集（质量自动夹紧至 `1..100`）。 */
    @JvmStatic
    @JvmOverloads
    fun 压缩JPEG(bitmap: Bitmap, 质量: Int = 85): ByteArray {
        val clampedQuality = 质量.coerceIn(1, 100)
        return ByteArrayOutputStream().use { out ->
            bitmap.compress(Bitmap.CompressFormat.JPEG, clampedQuality, out)
            out.toByteArray()
        }
    }

    /**
     * 按最长边不超过 [最大边长] 等比缩放 [bitmap]。
     * 若原图最长边已不超过 [最大边长] 或 [最大边长] `<= 0`，直接返回原 [bitmap]。
     */
    @JvmStatic
    @JvmOverloads
    fun 缩放位图(bitmap: Bitmap, 最大边长: Int = 1280): Bitmap {
        if (最大边长 <= 0) return bitmap
        val width = bitmap.width
        val height = bitmap.height
        val longestSide = max(width, height)
        if (width <= 0 || height <= 0 || longestSide <= 最大边长) {
            return bitmap
        }
        val scale = 最大边长.toFloat() / longestSide.toFloat()
        val targetWidth = (width * scale).roundToInt().coerceAtLeast(1)
        val targetHeight = (height * scale).roundToInt().coerceAtLeast(1)
        return Bitmap.createScaledBitmap(bitmap, targetWidth, targetHeight, true)
    }

    /**
     * 仅解析文件头（`inJustDecodeBounds = true`）读取图片宽高、文件大小与格式，
     * 不将像素矩阵载入内存，彻底避免大图 OOM。文件不存在或非合法图片时返回 `null`。
     */
    @JvmStatic
    fun 读取文件信息(路径: String): E图片信息? {
        val file = File(路径)
        if (!file.isFile) return null
        return try {
            val options = BitmapFactory.Options().apply {
                inJustDecodeBounds = true
            }
            BitmapFactory.decodeFile(file.absolutePath, options)
            if (options.outWidth <= 0 || options.outHeight <= 0) {
                return null
            }
            val format = normalizeImageFormat(options.outMimeType, file.extension)
            val byteSize = file.length().coerceIn(0L, Int.MAX_VALUE.toLong()).toInt()
            E图片信息(
                宽度 = options.outWidth,
                高度 = options.outHeight,
                字节大小 = byteSize,
                格式 = format,
            )
        } catch (_: Throwable) {
            null
        }
    }

    private fun normalizeImageFormat(mimeType: String?, fileExtension: String): String {
        val fromMime = mimeType?.trim()?.lowercase(Locale.ROOT)
        return when (fromMime) {
            "image/jpeg", "image/jpg" -> "JPEG"
            "image/png" -> "PNG"
            "image/webp" -> "WEBP"
            "image/gif" -> "GIF"
            "image/bmp", "image/x-ms-bmp" -> "BMP"
            "image/heif" -> "HEIF"
            "image/heic" -> "HEIC"
            else -> {
                val sub = fromMime?.substringAfter('/', "")?.uppercase(Locale.ROOT).orEmpty()
                when {
                    sub.isNotEmpty() -> sub
                    fileExtension.isNotBlank() -> fileExtension.uppercase(Locale.ROOT)
                    else -> "UNKNOWN"
                }
            }
        }
    }
}
