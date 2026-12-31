package com.openeasy.mobile.stdlib

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.content.ContextCompat

/**
 * 易镜移动标准库 — 常见移动端运行时权限语义枚举。
 */
enum class E权限类型(
    val 中文名: String,
    val 说明: String,
) {
    相机("相机", "用于拍照、扫码及实时画面采集"),
    相册("相册", "用于读取本地相册图片与媒体资源"),
    定位("定位", "用于获取设备当前位置信息"),
    麦克风("麦克风", "用于语音录制与音频采集"),
    蓝牙("蓝牙", "用于扫描、连接附近蓝牙及低功耗 BLE 设备"),
    通知("通知", "用于向系统通知栏发送提醒消息"),
}

/**
 * 易镜移动标准库 — Android 运行时权限版本适配与授权状态工具。
 *
 * 自动屏蔽 Android 12（API 31）蓝牙权限拆分与 Android 13（API 33）媒体/通知权限差异。
 */
object E权限 {

    /** 按中文名称或常用英文别名解析 [E权限类型]；未匹配时返回 `null`。 */
    @JvmStatic
    fun 解析权限类型(权限名: String): E权限类型? {
        val normalized = 权限名.trim()
        if (normalized.isEmpty()) return null
        E权限类型.entries.firstOrNull { it.中文名 == normalized }?.let { return it }
        return when (normalized.lowercase()) {
            "camera" -> E权限类型.相机
            "gallery", "album", "photos", "photo", "media", "storage" -> E权限类型.相册
            "location", "gps" -> E权限类型.定位
            "microphone", "mic", "audio", "record_audio" -> E权限类型.麦克风
            "bluetooth", "ble" -> E权限类型.蓝牙
            "notification", "notifications", "notify" -> E权限类型.通知
            else -> null
        }
    }

    /**
     * 将 [E权限类型] 映射为指定 Android API 级别对应的系统权限常量列表。
     *
     * - `相册`：API 33+ 使用 `READ_MEDIA_IMAGES`，低版本回退 `READ_EXTERNAL_STORAGE`；
     * - `蓝牙`：API 31+ 使用 `BLUETOOTH_SCAN` + `BLUETOOTH_CONNECT`，低版本回退 `BLUETOOTH` + `BLUETOOTH_ADMIN` + `ACCESS_FINE_LOCATION`；
     * - `通知`：API 33+ 使用 `POST_NOTIFICATIONS`，低版本无需动态申请（返回空列表）。
     */
    @JvmStatic
    @JvmOverloads
    fun 取安卓权限名(
        权限: E权限类型,
        sdkInt: Int = Build.VERSION.SDK_INT,
    ): List<String> = when (权限) {
        E权限类型.相机 -> listOf(Manifest.permission.CAMERA)
        E权限类型.相册 -> if (sdkInt >= Build.VERSION_CODES.TIRAMISU) {
            listOf(Manifest.permission.READ_MEDIA_IMAGES)
        } else {
            listOf(Manifest.permission.READ_EXTERNAL_STORAGE)
        }
        E权限类型.定位 -> listOf(
            Manifest.permission.ACCESS_FINE_LOCATION,
            Manifest.permission.ACCESS_COARSE_LOCATION,
        )
        E权限类型.麦克风 -> listOf(Manifest.permission.RECORD_AUDIO)
        E权限类型.蓝牙 -> if (sdkInt >= Build.VERSION_CODES.S) {
            listOf(
                Manifest.permission.BLUETOOTH_SCAN,
                Manifest.permission.BLUETOOTH_CONNECT,
            )
        } else {
            listOf(
                Manifest.permission.BLUETOOTH,
                Manifest.permission.BLUETOOTH_ADMIN,
                Manifest.permission.ACCESS_FINE_LOCATION,
            )
        }
        E权限类型.通知 -> if (sdkInt >= Build.VERSION_CODES.TIRAMISU) {
            listOf(Manifest.permission.POST_NOTIFICATIONS)
        } else {
            emptyList()
        }
    }

    /**
     * 按中文名称（`"相机"` / `"相册"` / `"定位"` / `"麦克风"` / `"蓝牙"` / `"通知"`）
     * 或原始 `"android.permission.*"` 字符串解析系统权限列表。
     */
    @JvmStatic
    @JvmOverloads
    fun 取安卓权限名(
        权限名: String,
        sdkInt: Int = Build.VERSION.SDK_INT,
    ): List<String> {
        解析权限类型(权限名)?.let { return 取安卓权限名(it, sdkInt) }
        val trimmed = 权限名.trim()
        return if (trimmed.startsWith("android.permission.")) {
            listOf(trimmed)
        } else {
            emptyList()
        }
    }

    /** 判断指定 [E权限类型] 是否已获得授权。 */
    @JvmStatic
    fun 是否已授权(context: Context, 权限: E权限类型): Boolean {
        val permissions = 取安卓权限名(权限)
        if (permissions.isEmpty()) return true
        return if (权限 == E权限类型.定位) {
            permissions.any { perm ->
                ContextCompat.checkSelfPermission(context, perm) == PackageManager.PERMISSION_GRANTED
            }
        } else {
            permissions.all { perm ->
                ContextCompat.checkSelfPermission(context, perm) == PackageManager.PERMISSION_GRANTED
            }
        }
    }

    /** 判断指定中文权限名（或原生权限名）是否已获得授权；未知权限名安全返回 `false`。 */
    @JvmStatic
    fun 是否已授权(context: Context, 权限名: String): Boolean {
        解析权限类型(权限名)?.let { return 是否已授权(context, it) }
        val permissions = 取安卓权限名(权限名)
        if (permissions.isEmpty()) return false
        return permissions.all { perm ->
            ContextCompat.checkSelfPermission(context, perm) == PackageManager.PERMISSION_GRANTED
        }
    }

    /** 返回权限授权状态的可读中文摘要（`"已授权"` 或 `"待申请"`）。 */
    @JvmStatic
    fun 取权限状态摘要(context: Context, 权限名: String): String {
        return if (是否已授权(context, 权限名)) "已授权" else "待申请"
    }

    /** 返回权限授权状态的可读中文摘要（`"已授权"` 或 `"待申请"`）。 */
    @JvmStatic
    fun 取权限状态摘要(context: Context, 权限: E权限类型): String {
        return if (是否已授权(context, 权限)) "已授权" else "待申请"
    }
}
