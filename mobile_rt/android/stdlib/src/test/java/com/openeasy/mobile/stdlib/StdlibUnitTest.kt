package com.openeasy.mobile.stdlib

import android.Manifest
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import com.openeasy.mobile.ui.DarkCarbonPalette
import com.openeasy.mobile.ui.LightPorcelainPalette
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.file.Files

class StdlibUnitTest {

    @Test
    fun testEPermissionEnumAndAliases() {
        assertEquals(6, E权限类型.entries.size)
        for (type in E权限类型.entries) {
            assertTrue(type.中文名.isNotBlank())
            assertTrue(type.说明.isNotBlank())
            assertEquals(type, E权限.解析权限类型(type.中文名))
        }

        assertEquals(E权限类型.相机, E权限.解析权限类型(" camera "))
        assertEquals(E权限类型.相册, E权限.解析权限类型("GALLERY"))
        assertEquals(E权限类型.相册, E权限.解析权限类型("photos"))
        assertEquals(E权限类型.定位, E权限.解析权限类型("gps"))
        assertEquals(E权限类型.麦克风, E权限.解析权限类型("mic"))
        assertEquals(E权限类型.蓝牙, E权限.解析权限类型("BLE"))
        assertEquals(E权限类型.通知, E权限.解析权限类型("notifications"))
        assertNull(E权限.解析权限类型(""))
        assertNull(E权限.解析权限类型("   "))
        assertNull(E权限.解析权限类型("unknown_permission"))
    }

    @Test
    fun testEPermissionSdkVersionMatrix() {
        // Common permissions across all API levels
        assertEquals(listOf(Manifest.permission.CAMERA), E权限.取安卓权限名(E权限类型.相机, sdkInt = 26))
        assertEquals(listOf(Manifest.permission.CAMERA), E权限.取安卓权限名("相机", sdkInt = 35))
        assertEquals(listOf(Manifest.permission.RECORD_AUDIO), E权限.取安卓权限名("麦克风", sdkInt = 33))
        assertEquals(
            listOf(
                Manifest.permission.ACCESS_FINE_LOCATION,
                Manifest.permission.ACCESS_COARSE_LOCATION,
            ),
            E权限.取安卓权限名("定位", sdkInt = 31),
        )

        // API 29 / 30 (Android 10-11): legacy storage & bluetooth, no runtime notifications permission
        assertEquals(
            listOf(Manifest.permission.READ_EXTERNAL_STORAGE),
            E权限.取安卓权限名(E权限类型.相册, sdkInt = 29),
        )
        assertEquals(
            listOf(
                Manifest.permission.BLUETOOTH,
                Manifest.permission.BLUETOOTH_ADMIN,
                Manifest.permission.ACCESS_FINE_LOCATION,
            ),
            E权限.取安卓权限名(E权限类型.蓝牙, sdkInt = 30),
        )
        assertEquals(emptyList<String>(), E权限.取安卓权限名(E权限类型.通知, sdkInt = 30))

        // API 31 / 32 (Android 12): new BLUETOOTH_SCAN / BLUETOOTH_CONNECT, legacy storage & no POST_NOTIFICATIONS
        assertEquals(
            listOf(Manifest.permission.READ_EXTERNAL_STORAGE),
            E权限.取安卓权限名("相册", sdkInt = 31),
        )
        assertEquals(
            listOf(
                Manifest.permission.BLUETOOTH_SCAN,
                Manifest.permission.BLUETOOTH_CONNECT,
            ),
            E权限.取安卓权限名("蓝牙", sdkInt = 31),
        )
        assertEquals(emptyList<String>(), E权限.取安卓权限名("通知", sdkInt = 32))

        // API 33+ (Android 13+): READ_MEDIA_IMAGES & POST_NOTIFICATIONS & BLUETOOTH_SCAN/CONNECT
        assertEquals(
            listOf(Manifest.permission.READ_MEDIA_IMAGES),
            E权限.取安卓权限名("相册", sdkInt = 33),
        )
        assertEquals(
            listOf(Manifest.permission.POST_NOTIFICATIONS),
            E权限.取安卓权限名("通知", sdkInt = 33),
        )
        assertEquals(
            listOf(
                Manifest.permission.BLUETOOTH_SCAN,
                Manifest.permission.BLUETOOTH_CONNECT,
            ),
            E权限.取安卓权限名("蓝牙", sdkInt = 35),
        )

        // Raw Android permission passthrough & unknown string handling
        assertEquals(
            listOf("android.permission.VIBRATE"),
            E权限.取安卓权限名("android.permission.VIBRATE", sdkInt = 33),
        )
        assertEquals(emptyList<String>(), E权限.取安卓权限名("未知权限名", sdkInt = 33))
    }

    @Test
    fun testEImageSampleSizeAndMetadataGuards() {
        // Fits within max side -> 1
        assertEquals(1, E图片工具.计算缩放采样率(800, 600, 1000))
        assertEquals(1, E图片工具.计算缩放采样率(1000, 1000, 1000))

        // Power-of-two downsampling ensuring longest side / sampleSize <= maxSide
        assertEquals(2, E图片工具.计算缩放采样率(1920, 1080, 1280))
        assertEquals(2, E图片工具.计算缩放采样率(2000, 1500, 1000))
        assertEquals(4, E图片工具.计算缩放采样率(4000, 3000, 1000))
        assertEquals(4, E图片工具.计算缩放采样率(1080, 4320, 1080))
        assertEquals(8, E图片工具.计算缩放采样率(8000, 6000, 1000))

        // Guard invalid non-positive inputs
        assertEquals(1, E图片工具.计算缩放采样率(0, 1000, 500))
        assertEquals(1, E图片工具.计算缩放采样率(1000, -1, 500))
        assertEquals(1, E图片工具.计算缩放采样率(4000, 3000, 0))
        assertEquals(1, E图片工具.计算缩放采样率(4000, 3000, -128))

        // Missing file & non-image directory return null safely without throwing
        assertNull(E图片工具.读取文件信息("non_existent_openeasy_image_file_12345.jpg"))
        val tempDir: File = Files.createTempDirectory("openeasy_stdlib_media_").toFile()
        try {
            assertNull(E图片工具.读取文件信息(tempDir.absolutePath))
        } finally {
            tempDir.deleteRecursively()
        }

        val info = E图片信息(宽度 = 1920, 高度 = 1080, 字节大小 = 245_760, 格式 = "JPEG")
        assertEquals(1920, info.宽度)
        assertEquals(1080, info.高度)
        assertEquals(245_760, info.字节大小)
        assertEquals("JPEG", info.格式)
    }

    @Test
    fun testEBluetoothSignalLevelAndDeviceModel() {
        assertEquals("极佳", E蓝牙.取信号等级文本(0))
        assertEquals("极佳", E蓝牙.取信号等级文本(-42))
        assertEquals("极佳", E蓝牙.取信号等级文本(-60))
        assertEquals("良好", E蓝牙.取信号等级文本(-61))
        assertEquals("良好", E蓝牙.取信号等级文本(-75))
        assertEquals("一般", E蓝牙.取信号等级文本(-76))
        assertEquals("一般", E蓝牙.取信号等级文本(-88))
        assertEquals("较弱", E蓝牙.取信号等级文本(-89))
        assertEquals("较弱", E蓝牙.取信号等级文本(-110))

        val bleDevice = E蓝牙设备(
            名称 = "PostureSensor-A1",
            地址 = "AA:BB:CC:DD:EE:FF",
            信号强度 = -58,
        )
        val classicDevice = bleDevice.copy(支持BLE = false, 信号强度 = -82)
        assertTrue(bleDevice.支持BLE)
        assertFalse(classicDevice.支持BLE)
        assertNotEquals(bleDevice, classicDevice)
        assertEquals("极佳", E蓝牙.取信号等级文本(bleDevice.信号强度))
        assertEquals("一般", E蓝牙.取信号等级文本(classicDevice.信号强度))
    }

    @Test
    fun testEDialogsThemeTokenAndSignatureContracts() {
        // Verify both Pulsr Light & Dark palettes supply distinct semantic accents used by EDialogs
        for (palette in listOf(LightPorcelainPalette, DarkCarbonPalette)) {
            assertNotEquals(palette.Emerald, palette.Cyan)
            assertNotEquals(palette.Amber, palette.Rose)
            assertNotEquals(palette.BgSurface, palette.ActionPrimaryBg)
            assertNotEquals(palette.ActionPrimaryBg, palette.ActionPrimaryFg)
            assertNotEquals(palette.TextPrimary, palette.BgSurface)
        }
        assertFalse(LightPorcelainPalette.isDark)
        assertTrue(DarkCarbonPalette.isDark)
        assertNotEquals(LightPorcelainPalette.BgSurface, DarkCarbonPalette.BgSurface)

        // Ensure the compile-time contract helper referencing all 5 Pulsr dialogs is retained
        val contractRef: @Composable () -> Unit = { verifyEDialogsComposableSignatures() }
        assertTrue(contractRef.hashCode() != 0)
    }

    @Composable
    private fun verifyEDialogsComposableSignatures() {
        E确认弹窗(
            显示 = false,
            标题 = "确认删除",
            正文 = "是否清理缓存？",
            确认回调 = {},
            取消回调 = {},
        )
        E确认弹窗(
            显示 = false,
            标题 = "重置配置",
            正文 = "恢复默认设置",
            确认文字 = "继续",
            取消文字 = "返回",
            确认回调 = {},
            取消回调 = {},
        )
        E底部玻璃弹窗(
            显示 = false,
            标题 = "选择外设",
            关闭回调 = {},
        ) {
            Text(text = "设备列表")
        }
        E顶部轻提示(显示 = false, 内容 = "同步完成", 类型 = "success")
        E顶部轻提示(显示 = false, 内容 = "信号偏弱", 类型 = "warn", 关闭回调 = {})
        E顶部轻提示(显示 = false, 内容 = "权限未开启", 类型 = "error")
        E顶部轻提示(显示 = false, 内容 = "普通提示")
        E进度条(进度 = 0.68f, 标签 = "固件升级", 右侧文字 = "68%")
        E进度条(进度 = 1.0f)
        E加载等待遮罩(显示 = false)
        E加载等待遮罩(显示 = false, 提示文字 = "正在连接蓝牙设备...")
    }
}
