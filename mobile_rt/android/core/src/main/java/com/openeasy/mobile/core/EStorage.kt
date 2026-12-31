package com.openeasy.mobile.core

import android.content.Context
import android.content.SharedPreferences
import java.io.File
import java.io.IOException
import java.nio.charset.Charset

/**
 * 易镜移动核心库 — 轻量本地键值配置封装（基于 Android `SharedPreferences`）。
 *
 * 写入默认使用异步落盘的 `apply()`，避免阻塞主线程。
 */
class E本地配置(private val prefs: SharedPreferences) {

    /** 使用应用私有模式打开指定名称的配置表（默认 `"openeasy_prefs"`）。 */
    @JvmOverloads
    constructor(context: Context, 配置名: String = "openeasy_prefs") : this(
        context.applicationContext.getSharedPreferences(配置名, Context.MODE_PRIVATE),
    )

    /** 写入文本配置项。 */
    fun 写文本(键: String, 值: String) {
        prefs.edit().putString(键, 值).apply()
    }

    /** 读取文本配置项；不存在时返回 `默认值`。 */
    @JvmOverloads
    fun 读文本(键: String, 默认值: String = ""): String {
        return prefs.getString(键, 默认值) ?: 默认值
    }

    /** 写入 32 位整数配置项。 */
    fun 写整数(键: String, 值: Int) {
        prefs.edit().putInt(键, 值).apply()
    }

    /** 读取 32 位整数配置项；不存在时返回 `默认值`。 */
    @JvmOverloads
    fun 读整数(键: String, 默认值: Int = 0): Int {
        return prefs.getInt(键, 默认值)
    }

    /** 写入 64 位长整数配置项。 */
    fun 写长整数(键: String, 值: Long) {
        prefs.edit().putLong(键, 值).apply()
    }

    /** 读取 64 位长整数配置项；不存在时返回 `默认值`。 */
    @JvmOverloads
    fun 读长整数(键: String, 默认值: Long = 0L): Long {
        return prefs.getLong(键, 默认值)
    }

    /** 写入单精度小数配置项。 */
    fun 写小数(键: String, 值: Float) {
        prefs.edit().putFloat(键, 值).apply()
    }

    /** 读取单精度小数配置项；不存在时返回 `默认值`。 */
    @JvmOverloads
    fun 读小数(键: String, 默认值: Float = 0f): Float {
        return prefs.getFloat(键, 默认值)
    }

    /** 写入逻辑型配置项。 */
    fun 写逻辑(键: String, 值: Boolean) {
        prefs.edit().putBoolean(键, 值).apply()
    }

    /** 读取逻辑型配置项；不存在时返回 `默认值`。 */
    @JvmOverloads
    fun 读逻辑(键: String, 默认值: Boolean = false): Boolean {
        return prefs.getBoolean(键, 默认值)
    }

    /** 判断配置项是否存在。 */
    fun 是否存在(键: String): Boolean = prefs.contains(键)

    /** 删除指定配置键。 */
    fun 删除键(键: String) {
        prefs.edit().remove(键).apply()
    }

    /** 清空本配置表中的全部键值。 */
    fun 清空() {
        prefs.edit().clear().apply()
    }
}

/**
 * 易镜移动核心库 — 沙盒文件与目录读写工具集。
 *
 * 除 `取沙盒目录` 与 `取缓存目录` 需要 Android `Context` 外，其余方法均基于标准 `java.io.File`，
 * 可直接在本地 JVM 单元测试与 Android 沙盒内运行。
 */
object E文件 {

    /**
     * 将文本写入指定文件路径（自动创建不存在的父目录）。
     *
     * @param 路径 目标文件路径。
     * @param 内容 欲写入的文本内容。
     * @param 字符集 编码字符集，默认 UTF-8。
     * @param 追加 为 `true` 时在文件末尾追加，默认 `false` 覆盖写入。
     * @return 写入成功返回 `true`，发生 IO 异常返回 `false`。
     */
    @JvmStatic
    @JvmOverloads
    fun 写文本文件(
        路径: String,
        内容: String,
        字符集: Charset = Charsets.UTF_8,
        追加: Boolean = false,
    ): Boolean {
        return try {
            val file = File(路径)
            file.parentFile?.mkdirs()
            if (追加) {
                file.appendText(内容, 字符集)
            } else {
                file.writeText(内容, 字符集)
            }
            true
        } catch (_: IOException) {
            false
        }
    }

    /**
     * 读取指定文本文件全部内容；文件不存在或读取失败时返回 `默认值`。
     */
    @JvmStatic
    @JvmOverloads
    fun 读文本文件(
        路径: String,
        字符集: Charset = Charsets.UTF_8,
        默认值: String = "",
    ): String {
        return try {
            val file = File(路径)
            if (!file.isFile) return 默认值
            file.readText(字符集)
        } catch (_: IOException) {
            默认值
        }
    }

    /**
     * 将字节集写入指定文件路径（自动创建不存在的父目录）。
     */
    @JvmStatic
    @JvmOverloads
    fun 写字节集文件(
        路径: String,
        数据: ByteArray,
        追加: Boolean = false,
    ): Boolean {
        return try {
            val file = File(路径)
            file.parentFile?.mkdirs()
            if (追加) {
                file.appendBytes(数据)
            } else {
                file.writeBytes(数据)
            }
            true
        } catch (_: IOException) {
            false
        }
    }

    /**
     * 读取指定文件的全部字节；文件不存在或读取失败时返回空字节集。
     */
    @JvmStatic
    fun 读字节集文件(路径: String): ByteArray {
        return try {
            val file = File(路径)
            if (!file.isFile) return ByteArray(0)
            file.readBytes()
        } catch (_: IOException) {
            ByteArray(0)
        }
    }

    /** 判断文件或目录是否存在。 */
    @JvmStatic
    fun 文件是否存在(路径: String): Boolean = File(路径).exists()

    /**
     * 删除指定文件或目录（若为目录则递归删除）。
     * @return 删除成功返回 `true`，文件不存在或删除失败返回 `false`。
     */
    @JvmStatic
    fun 删除文件(路径: String): Boolean {
        val file = File(路径)
        if (!file.exists()) return false
        return if (file.isDirectory) file.deleteRecursively() else file.delete()
    }

    /**
     * 列举指定目录下的直接子项，按名称升序排列。
     *
     * @param 目录路径 目标目录路径。
     * @param 仅文件 为 `true` 时过滤掉子目录，仅返回普通文件（默认 `false`）。
     * @param 返回绝对路径 为 `true` 时返回完整绝对路径，为 `false`（默认）返回文件名。
     */
    @JvmStatic
    @JvmOverloads
    fun 列举目录(
        目录路径: String,
        仅文件: Boolean = false,
        返回绝对路径: Boolean = false,
    ): List<String> {
        val dir = File(目录路径)
        if (!dir.isDirectory) return emptyList()
        val children = dir.listFiles() ?: return emptyList()
        return children
            .asSequence()
            .filter { !仅文件 || it.isFile }
            .sortedBy { it.name }
            .map { if (返回绝对路径) it.absolutePath else it.name }
            .toList()
    }

    /** 返回当前应用私有持久化文件目录（`Context.filesDir`）绝对路径。 */
    @JvmStatic
    fun 取沙盒目录(context: Context): String {
        return context.applicationContext.filesDir.absolutePath
    }

    /** 返回当前应用私有缓存目录（`Context.cacheDir`）绝对路径。 */
    @JvmStatic
    fun 取缓存目录(context: Context): String {
        return context.applicationContext.cacheDir.absolutePath
    }
}
