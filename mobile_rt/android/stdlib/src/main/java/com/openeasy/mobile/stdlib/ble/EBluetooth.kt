package com.openeasy.mobile.stdlib

import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.pm.PackageManager

/**
 * 易镜移动标准库 — 蓝牙 / 低功耗 BLE 设备信息模型。
 */
data class E蓝牙设备(
    val 名称: String,
    val 地址: String,
    val 信号强度: Int,
    val 支持BLE: Boolean = true,
)

/**
 * 易镜移动标准库 — 蓝牙与 BLE 状态检测及信号质量工具。
 */
object E蓝牙 {

    /** 检测当前设备硬件是否支持低功耗蓝牙（BLE）。 */
    @JvmStatic
    fun 是否支持BLE(context: Context): Boolean {
        return runCatching {
            context.applicationContext.packageManager
                ?.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE) == true
        }.getOrDefault(false)
    }

    /** 检测当前设备蓝牙适配器是否处于已开启状态。 */
    @JvmStatic
    fun 是否已开启(context: Context): Boolean {
        return runCatching {
            val manager = context.applicationContext
                .getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager
            manager?.adapter?.isEnabled == true
        }.getOrDefault(false)
    }

    /**
     * 将蓝牙信号强度 RSSI（单位 dBm，越接近 0 信号越强）转换为可读中文等级。
     *
     * - `>= -60 dBm` -> `"极佳"`
     * - `-75..-61 dBm` -> `"良好"`
     * - `-88..-76 dBm` -> `"一般"`
     * - `< -88 dBm` -> `"较弱"`
     */
    @JvmStatic
    fun 取信号等级文本(rssi: Int): String = when {
        rssi >= -60 -> "极佳"
        rssi >= -75 -> "良好"
        rssi >= -88 -> "一般"
        else -> "较弱"
    }
}
