package com.openeasy.mobile.core

import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.widget.Toast
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.hypot

/**
 * 易镜移动核心库 — Android 系统交互、设备信息与传感器工具集。
 */
object ESystem {

    /**
     * 获取当前屏幕宽高（单位：dp），返回 `Pair(宽Dp, 高Dp)`。
     */
    @JvmStatic
    fun 取屏幕宽高Dp(context: Context): Pair<Float, Float> {
        val dm = context.resources.displayMetrics
        val density = if (dm.density > 0f) dm.density else 1f
        return Pair(dm.widthPixels / density, dm.heightPixels / density)
    }

    /**
     * 触发一次性触觉震动反馈（需要应用声明 `android.permission.VIBRATE`，缺权限时静默忽略）。
     *
     * @param 时长毫秒 震动时长（毫秒），最小钳制为 `1ms`，默认 `30ms`。
     * @param 强度 震动振幅（`1..255` 或 `VibrationEffect.DEFAULT_AMPLITUDE`）。
     */
    @JvmStatic
    @JvmOverloads
    fun 震动反馈(
        context: Context,
        时长毫秒: Long = 30L,
        强度: Int = VibrationEffect.DEFAULT_AMPLITUDE,
    ) {
        val appCtx = context.applicationContext
        val vibrator: Vibrator? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val manager = appCtx.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
            manager?.defaultVibrator
        } else {
            @Suppress("DEPRECATION")
            appCtx.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
        }
        if (vibrator == null || !vibrator.hasVibrator()) return

        val safeDuration = 时长毫秒.coerceAtLeast(1L)
        val safeAmplitude = if (强度 == VibrationEffect.DEFAULT_AMPLITUDE) {
            VibrationEffect.DEFAULT_AMPLITUDE
        } else {
            强度.coerceIn(1, 255)
        }
        try {
            vibrator.vibrate(VibrationEffect.createOneShot(safeDuration, safeAmplitude))
        } catch (_: SecurityException) {
            // 缺少 VIBRATE 权限时优雅降级
        }
    }

    /** 将文本写入系统剪贴板；成功返回 `true`。 */
    @JvmStatic
    @JvmOverloads
    fun 复制剪贴板(context: Context, 文本: String, 标签: String = "OpenEasy"): Boolean {
        val cm = context.applicationContext.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
            ?: return false
        cm.setPrimaryClip(ClipData.newPlainText(标签, 文本))
        return true
    }

    /** 读取系统剪贴板首项纯文本内容；无内容时返回空文本 `""`。 */
    @JvmStatic
    fun 读剪贴板(context: Context): String {
        val cm = context.applicationContext.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
            ?: return ""
        val clip = cm.primaryClip ?: return ""
        if (clip.itemCount <= 0) return ""
        return clip.getItemAt(0).coerceToText(context)?.toString().orEmpty()
    }

    /** 调起系统分享面板分享纯文本；成功拉起返回 `true`。 */
    @JvmStatic
    @JvmOverloads
    fun 分享文本(context: Context, 文本: String, 标题: String = "分享"): Boolean {
        val sendIntent = Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"
            putExtra(Intent.EXTRA_TEXT, 文本)
        }
        val chooser = Intent.createChooser(sendIntent, 标题)
        if (context !is Activity) {
            chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }
        return try {
            context.startActivity(chooser)
            true
        } catch (_: Exception) {
            false
        }
    }

    /**
     * 弹出系统 Toast 轻提示（自动确保在主线程执行，可在任意后台协程安全调用）。
     */
    @JvmStatic
    @JvmOverloads
    fun 轻提示(context: Context, 消息: String, 长时显示: Boolean = false) {
        val appCtx = context.applicationContext
        val duration = if (长时显示) Toast.LENGTH_LONG else Toast.LENGTH_SHORT
        val showAction = { Toast.makeText(appCtx, 消息, duration).show() }
        if (Looper.myLooper() == Looper.getMainLooper()) {
            showAction()
        } else {
            Handler(Looper.getMainLooper()).post(showAction)
        }
    }

    /** 返回当前应用 `versionName`；获取失败时返回 `"unknown"`。 */
    @JvmStatic
    fun 取应用版本名(context: Context): String {
        val appCtx = context.applicationContext
        return try {
            val pm = appCtx.packageManager
            val info = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                pm.getPackageInfo(appCtx.packageName, PackageManager.PackageInfoFlags.of(0L))
            } else {
                @Suppress("DEPRECATION")
                pm.getPackageInfo(appCtx.packageName, 0)
            }
            info.versionName ?: "unknown"
        } catch (_: PackageManager.NameNotFoundException) {
            "unknown"
        }
    }

    /** 返回规范化设备品牌与型号文本（如 `"Xiaomi 14"`、`"Pixel 9"`）。 */
    @JvmStatic
    fun 取设备型号(): String {
        val manufacturer = Build.MANUFACTURER?.trim().orEmpty()
        val model = Build.MODEL?.trim().orEmpty()
        return when {
            manufacturer.isEmpty() -> model.ifEmpty { "Unknown" }
            model.isEmpty() -> manufacturer
            model.startsWith(manufacturer, ignoreCase = true) -> model
            else -> "$manufacturer $model"
        }
    }
}

/**
 * 水平仪单次采样读数。
 *
 * @property 横滚角 左右倾斜角（Roll，单位：度，范围 `[-90, 90]`，`0` 表示水平）。
 * @property 俯仰角 前后倾斜角（Pitch，单位：度，范围 `[-90, 90]`，平放为 `0`，竖屏直立约为 `90`）。
 * @property ax 滤波后的 X 轴加速度（m/s²）。
 * @property ay 滤波后的 Y 轴加速度（m/s²）。
 * @property az 滤波后的 Z 轴加速度（m/s²）。
 * @property 时间戳纳秒 来自 `SensorEvent.timestamp` 的单调纳秒时间戳。
 */
data class E水平仪读数(
    val 横滚角: Float,
    val 俯仰角: Float,
    val ax: Float = 0f,
    val ay: Float = 0f,
    val az: Float = 0f,
    val 时间戳纳秒: Long = 0L,
)

/**
 * 基于 Android 加速度传感器（`Sensor.TYPE_ACCELEROMETER`）的水平仪封装。
 *
 * 内置一阶低通滤波消除手部微抖，同时支持传统回调（`开始监听`/`停止监听`）
 * 与 Kotlin 协程冷流（`监听流()`，自动随协程取消释放传感器监听）。
 */
class E水平仪传感器(
    context: Context,
    低通滤波系数: Float = 0.18f,
) {
    private val sensorManager: SensorManager? =
        context.applicationContext.getSystemService(Context.SENSOR_SERVICE) as? SensorManager
    private val accelerometer: Sensor? =
        sensorManager?.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
    private val alpha: Float = 低通滤波系数.coerceIn(0.01f, 1.0f)

    private var activeListener: SensorEventListener? = null

    /** 当前设备是否具备可用的加速度传感器。 */
    val 是否可用: Boolean
        get() = accelerometer != null

    /**
     * 以回调方式开始监听水平仪倾角变化。
     * 若此前已有监听，会自动注销旧监听再重新注册。
     *
     * @return 成功注册返回 `true`，无加速度传感器时返回 `false`。
     */
    @Synchronized
    @JvmOverloads
    fun 开始监听(
        采样延迟: Int = SensorManager.SENSOR_DELAY_UI,
        回调: (E水平仪读数) -> Unit,
    ): Boolean {
        val manager = sensorManager ?: return false
        val sensor = accelerometer ?: return false
        停止监听()

        val listener = createListener(alpha, 回调)
        val registered = manager.registerListener(listener, sensor, 采样延迟)
        if (registered) {
            activeListener = listener
        }
        return registered
    }

    /** 停止通过 `开始监听` 注册的传感器回调。 */
    @Synchronized
    fun 停止监听() {
        val listener = activeListener ?: return
        sensorManager?.unregisterListener(listener)
        activeListener = null
    }

    /**
     * 以 Kotlin `Flow<E水平仪读数>` 方式订阅水平仪数据，协程取消时自动注销传感器监听。
     */
    @JvmOverloads
    fun 监听流(采样延迟: Int = SensorManager.SENSOR_DELAY_UI): Flow<E水平仪读数> = callbackFlow {
        val manager = sensorManager
        val sensor = accelerometer
        if (manager == null || sensor == null) {
            close()
            return@callbackFlow
        }
        val listener = createListener(alpha) { reading ->
            trySend(reading)
        }
        val registered = manager.registerListener(listener, sensor, 采样延迟)
        if (!registered) {
            close()
            return@callbackFlow
        }
        awaitClose {
            manager.unregisterListener(listener)
        }
    }

    private fun createListener(
        filterAlpha: Float,
        onReading: (E水平仪读数) -> Unit,
    ): SensorEventListener {
        return object : SensorEventListener {
            private var initialized = false
            private var fx = 0f
            private var fy = 0f
            private var fz = 0f

            override fun onSensorChanged(event: SensorEvent) {
                if (event.values.size < 3) return
                val rawX = event.values[0]
                val rawY = event.values[1]
                val rawZ = event.values[2]
                if (!initialized) {
                    fx = rawX
                    fy = rawY
                    fz = rawZ
                    initialized = true
                } else {
                    fx += filterAlpha * (rawX - fx)
                    fy += filterAlpha * (rawY - fy)
                    fz += filterAlpha * (rawZ - fz)
                }
                val (roll, pitch) = 计算倾角(fx, fy, fz)
                onReading(
                    E水平仪读数(
                        横滚角 = roll,
                        俯仰角 = pitch,
                        ax = fx,
                        ay = fy,
                        az = fz,
                        时间戳纳秒 = event.timestamp,
                    ),
                )
            }

            override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {
                // 无需特殊处理
            }
        }
    }

    companion object {
        private const val RAD_TO_DEG = 180.0 / PI

        /**
         * 纯数学倾角计算函数（无 Android 依赖，便于本地 JVM 单元测试）。
         *
         * @return `Pair(横滚角Roll度, 俯仰角Pitch度)`，在平放与竖直握持姿态下均无万向锁奇点。
         */
        @JvmStatic
        fun 计算倾角(ax: Float, ay: Float, az: Float): Pair<Float, Float> {
            val roll = (atan2(ax.toDouble(), hypot(ay.toDouble(), az.toDouble())) * RAD_TO_DEG).toFloat()
            val pitch = (atan2(ay.toDouble(), hypot(ax.toDouble(), az.toDouble())) * RAD_TO_DEG).toFloat()
            return Pair(roll, pitch)
        }
    }
}
