package com.openeasy.mobile.core

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.filterIsInstance
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.onSubscription
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.file.Files
import java.time.ZoneOffset
import java.util.concurrent.atomic.AtomicBoolean

class MobileCoreRuntimeTest {

    private data class DemoTextEvent(val message: String)
    private data class DemoNumberEvent(val code: Int)

    @Test
    fun testEMathCoreAndRmbUppercase() {
        assertEquals(12.5, EMath.取绝对值(-12.5), 1e-9)
        assertEquals(42, EMath.取绝对值(-42))
        assertEquals(99L, EMath.取绝对值(-99L))
        assertEquals(3.5f, EMath.取绝对值(-3.5f), 1e-6f)

        assertEquals(1056.7, EMath.四舍五入(1056.65, 1), 1e-9)
        assertEquals(1057.0, EMath.四舍五入(1056.65, 0), 1e-9)
        assertEquals(1060.0, EMath.四舍五入(1056.65, -1), 1e-9)
        assertEquals(-3.14, EMath.四舍五入(-3.14159, 2), 1e-9)
        assertEquals(0.0, EMath.四舍五入(-0.0, 2), 1e-9)

        assertEquals(1024.0, EMath.求次方(2.0, 10.0), 1e-9)
        assertEquals(9.0, EMath.求平方根(81.0), 1e-9)

        repeat(50) {
            val r = EMath.取随机数(10, 20)
            assertTrue("随机数应在 [10, 20] 内: $r", r in 10..20)
        }
        assertEquals(7, EMath.取随机数(7, 7))
        val swapped = EMath.取随机数(30, 25)
        assertTrue(swapped in 25..30)

        assertEquals(-8, EMath.取整(-7.8))
        assertEquals(2, EMath.取整(2.9))
        assertEquals(3, EMath.取整(2.999_999_999_999_9))
        assertEquals(-7, EMath.绝对取整(-7.8))

        assertEquals(10, EMath.夹紧(15, 0, 10))
        assertEquals(0, EMath.夹紧(-5, 0, 10))
        assertEquals(5.5, EMath.夹紧(5.5, 10.0, 0.0), 1e-9)
        assertEquals(1.0f, EMath.夹紧(2.0f, 0.0f, 1.0f), 1e-6f)
        assertEquals(100L, EMath.夹紧(200L, 0L, 100L))

        assertEquals(0b0100, EMath.位与(0b1100, 0b0110))
        assertEquals(0b1110, EMath.位或(0b1100, 0b0110))
        assertEquals(0b1010, EMath.位异或(0b1100, 0b0110))
        assertEquals(-1, EMath.位取反(0))
        assertEquals(0x0FL, EMath.位与(0xFFL, 0x0FL))

        assertEquals("FF", EMath.取十六进制文本(255))
        assertEquals("ff", EMath.取十六进制文本(255, 大写 = false))
        assertEquals("FFFFFFFF", EMath.取十六进制文本(-1))
        assertEquals("100000000", EMath.取十六进制文本(0x1_0000_0000L))

        assertEquals("零元整", EMath.数值到金额(0.0))
        assertEquals("壹佰元零伍分", EMath.数值到金额(100.05))
        assertEquals("壹万贰仟叁佰肆拾伍元陆角柒分", EMath.数值到金额(12345.67))
        assertEquals("壹拾万零伍元整", EMath.数值到金额(100_005.0))
        assertEquals("壹亿零壹仟零伍元整", EMath.数值到金额(100_001_005.0))
        assertEquals("伍角整", EMath.数值到金额(0.5))
        assertEquals("伍分", EMath.数值到金额(0.05))
        assertEquals("负壹拾贰元叁角整", EMath.数值到金额(-12.3))
        assertEquals("十五元整", EMath.数值到金额(15.0, 是否简体 = true))
        assertEquals("溢出", EMath.数值到金额(Double.POSITIVE_INFINITY))
    }

    @Test
    fun testETextOperationsAndRegex() {
        assertEquals(5, EText.取文本长度("易镜核心库"))
        assertEquals("易镜", EText.取文本左边("易镜核心库", 2))
        assertEquals("核心库", EText.取文本右边("易镜核心库", 3))
        assertEquals("", EText.取文本左边("abc", 0))
        assertEquals("", EText.取文本右边("abc", -2))

        // 1-based indexing
        assertEquals("核心", EText.取文本中间("易镜核心库", 3, 2))
        assertEquals("库", EText.取文本中间("易镜核心库", 5, 10))
        assertEquals("", EText.取文本中间("易镜核心库", 0, 2))
        assertEquals("", EText.取文本中间("易镜核心库", 99, 2))

        assertEquals(1, EText.寻找文本("OpenEasy-Easy", "Open"))
        assertEquals(5, EText.寻找文本("OpenEasy-Easy", "Easy"))
        assertEquals(10, EText.寻找文本("OpenEasy-Easy", "Easy", 起始位置 = 6))
        assertEquals(5, EText.寻找文本("OpenEasy-Easy", "easy", 不区分大小写 = true))
        assertEquals(0, EText.寻找文本("OpenEasy-Easy", "NotFound"))
        assertEquals(0, EText.寻找文本("OpenEasy-Easy", ""))

        assertEquals(10, EText.倒找文本("OpenEasy-Easy", "Easy"))
        assertEquals(5, EText.倒找文本("OpenEasy-Easy", "Easy", 起始位置 = 8))
        assertEquals(10, EText.倒找文本("OpenEasy-Easy", "easy", 不区分大小写 = true))
        assertEquals(0, EText.倒找文本("OpenEasy-Easy", "Missing"))

        assertEquals(listOf("a", "b", "c"), EText.分割文本("a,b,c"))
        assertEquals(listOf("a", "b"), EText.分割文本("a|b|c|d", "|", 最大返回数 = 2))
        assertEquals(emptyList<String>(), EText.分割文本(""))
        assertEquals("a-b-c", EText.合并文本(listOf("a", "b", "c"), "-"))
        assertEquals("x/y", EText.合并文本(arrayOf("x", "y"), "/"))

        assertEquals("a-X-b-X", EText.子文本替换("a-o-b-o", "o", "X"))
        assertEquals("a-X-b-o", EText.子文本替换("a-o-b-o", "o", "X", 替换次数 = 1))
        assertEquals("a-o-b-X", EText.子文本替换("a-o-b-o", "o", "X", 起始位置 = 4))
        assertEquals("HI hi", EText.子文本替换("hello HI", "hello", "HI", 是否区分大小写 = false).let {
            EText.子文本替换(it, "HI", "hi", 起始位置 = 3, 是否区分大小写 = false)
        })

        assertEquals("易镜  ", EText.删首空(" \t\u3000易镜  "))
        assertEquals("  易镜", EText.删尾空("  易镜\u3000\n"))
        assertEquals("易 镜", EText.删首尾空(" \u3000易 镜\t "))
        assertEquals("易镜核心", EText.删全部空(" 易\t镜\u3000核\n心 "))

        assertEquals("OPENEASY", EText.到大写("OpenEasy"))
        assertEquals("openeasy", EText.到小写("OpenEasy"))
        assertEquals("哈喽哈喽哈喽", EText.取重复文本(3, "哈喽"))
        assertEquals("ab-ab-", EText.取重复文本("ab-", 2))
        assertEquals("", EText.取重复文本(0, "abc"))

        assertTrue(EText.是否包含("OpenEasy Android", "easy", 不区分大小写 = true))
        assertFalse(EText.是否包含("OpenEasy Android", "easy", 不区分大小写 = false))
        assertTrue(EText.是否前缀("OpenEasy", "open", 不区分大小写 = true))
        assertTrue(EText.是否后缀("OpenEasy.kt", ".kt"))

        assertTrue(EText.正则匹配("score=98.5分", """\d+\.\d+"""))
        assertFalse(EText.正则匹配("score=98.5分", """\d+\.\d+""", 全文匹配 = true))
        assertTrue(EText.正则匹配("98.5", """\d+\.\d+""", 全文匹配 = true))
        assertFalse(EText.正则匹配("abc", "[invalid("))

        assertEquals(listOf("12", "345", "6"), EText.正则提取全部("a12b345c6", """\d+"""))
        assertEquals(
            listOf("foo", "bar"),
            EText.正则提取全部("k1=foo; k2=bar;", """k\d+=(\w+)""", 分组索引 = 1),
        )
        assertEquals(emptyList<String>(), EText.正则提取全部("abc", "[invalid("))
    }

    @Test
    fun testEBytesEncodingAndDigests() {
        val raw = EBytes.到字节集("你好OpenEasy")
        assertEquals("你好OpenEasy", EBytes.字节集到文本(raw))
        assertEquals(raw.size, EBytes.取字节集长度(raw))

        val seq = byteArrayOf(1, 2, 3, 4, 5, 2, 3, 6)
        assertArrayEquals(byteArrayOf(1, 2, 3), EBytes.取字节集左边(seq, 3))
        assertArrayEquals(byteArrayOf(3, 6), EBytes.取字节集右边(seq, 2))
        assertArrayEquals(byteArrayOf(3, 4, 5), EBytes.取字节集中间(seq, 3, 3))
        assertArrayEquals(ByteArray(0), EBytes.取字节集中间(seq, 0, 2))

        assertEquals(2, EBytes.寻找字节集(seq, byteArrayOf(2, 3)))
        assertEquals(6, EBytes.寻找字节集(seq, byteArrayOf(2, 3), 起始位置 = 3))
        assertEquals(0, EBytes.寻找字节集(seq, byteArrayOf(9, 9)))

        val replaced = EBytes.子字节集替换(seq, byteArrayOf(2, 3), byteArrayOf(9))
        assertArrayEquals(byteArrayOf(1, 9, 4, 5, 9, 6), replaced)
        val replacedOnce = EBytes.子字节集替换(seq, byteArrayOf(2, 3), byteArrayOf(9), 替换次数 = 1)
        assertArrayEquals(byteArrayOf(1, 9, 4, 5, 2, 3, 6), replacedOnce)

        val joined = EBytes.拼接字节集(byteArrayOf(1, 2), ByteArray(0), byteArrayOf(3, 4))
        assertArrayEquals(byteArrayOf(1, 2, 3, 4), joined)

        val b64 = EBytes.Base64编码("OpenEasy 移动核心库")
        assertEquals("OpenEasy 移动核心库", EBytes.字节集到文本(EBytes.Base64解码(b64)))
        val b64Url = EBytes.Base64编码(byteArrayOf(-1, -2, -3, 10), URL安全 = true, 无填充 = true)
        assertFalse(b64Url.contains('='))
        assertArrayEquals(byteArrayOf(-1, -2, -3, 10), EBytes.Base64解码(b64Url, URL安全 = true))

        val hex = EBytes.Hex编码(byteArrayOf(0x00, 0xAB.toByte(), 0xFF.toByte()))
        assertEquals("00abff", hex)
        assertEquals("00ABFF", EBytes.Hex编码(byteArrayOf(0x00, 0xAB.toByte(), 0xFF.toByte()), 小写 = false))
        assertArrayEquals(byteArrayOf(0x00, 0xAB.toByte(), 0xFF.toByte()), EBytes.Hex解码("0x00 ab FF"))

        assertEquals("d41d8cd98f00b204e9800998ecf8427e", EBytes.取MD5(""))
        assertEquals("900150983cd24fb0d6963f7d28e17f72", EBytes.取MD5("abc"))
        assertEquals(
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
            EBytes.取SHA256(""),
        )
        assertEquals(
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            EBytes.取SHA256("abc"),
        )
    }

    @Test
    fun testEDateTime() {
        val nowSec = EDateTime.取现行时间戳()
        val nowMs = EDateTime.取现行毫秒时间戳()
        assertTrue(kotlin.math.abs(nowMs / 1000L - nowSec) <= 2L)

        val utc = ZoneOffset.UTC
        val ts = EDateTime.文本到时间("2026-05-01 14:30:05", 时区 = utc)
        assertEquals("2026-05-01 14:30:05", EDateTime.时间到文本(ts, 时区 = utc))
        assertEquals("2026/05/01", EDateTime.时间到文本(ts, 格式 = "yyyy/MM/dd", 时区 = utc))

        val zhTs = EDateTime.文本到时间("2026年5月1日14时30分5秒", 时区 = utc)
        assertEquals(ts, zhTs)
        assertNull(EDateTime.文本到时间或空("not-a-date"))

        val plus2Days = EDateTime.增减天数(ts, 2, 时区 = utc)
        assertEquals("2026-05-03 14:30:05", EDateTime.时间到文本(plus2Days, 时区 = utc))
        assertEquals(2 * 86_400L, EDateTime.取时间间隔秒(plus2Days, ts))

        val plus3Hours = EDateTime.增减小时(ts, 3)
        assertEquals(3 * 3_600L, EDateTime.取时间间隔秒(plus3Hours, ts))
        assertTrue(EDateTime.是否同一天(ts, plus3Hours, 时区 = utc))
        assertFalse(EDateTime.是否同一天(ts, plus2Days, 时区 = utc))

        // 2026-05-01 is Friday (5), 2026-05-03 is Sunday (7), 2026-05-04 is Monday (1)
        assertEquals(5, EDateTime.取星期几(ts, 时区 = utc))
        assertEquals(7, EDateTime.取星期几(plus2Days, 时区 = utc))
        assertEquals(1, EDateTime.取星期几(EDateTime.增减天数(ts, 3, 时区 = utc), 时区 = utc))
    }

    @Test
    fun testECollectionsAndEJson() {
        val list = E列表<Int>()
        list.加入成员(3).加入成员(1).加入成员(2).加入成员(1)
        assertTrue(list.插入成员(0, 5))
        assertFalse(list.插入成员(99, 0))
        assertEquals(5, list.取成员数())
        assertEquals(5, list.取成员(0))
        assertNull(list.取成员(99))
        assertTrue(list.是否包含(3))

        list.去重()
        assertEquals(listOf(5, 3, 1, 2), list.转只读列表())
        list.排序()
        assertEquals(listOf(1, 2, 3, 5), list.转只读列表())
        list.排序(降序 = true)
        assertEquals(listOf(5, 3, 2, 1), list.转只读列表())
        assertEquals(3, list.删除成员(1))
        assertEquals(listOf(5, 2, 1), list.转只读列表())
        list.清空()
        assertEquals(0, list.取成员数())

        val map = E字典<String, Int>()
        map.置键值("a", 1).置键值("b", 2)
        assertTrue(map.是否存在("a"))
        assertEquals(2, map.取成员数())
        assertEquals(1, map.取键值("a"))
        assertEquals(99, map.取键值("missing", 99))
        assertEquals(listOf("a", "b"), map.取全部键())
        assertEquals(1, map.删除键("a"))
        assertFalse(map.是否存在("a"))
        map.清空()
        assertEquals(0, map.取成员数())

        val json = EJson.新建对象()
            .置键值("name", "易镜移动核心库")
            .置键值("version", 2)
            .置键值("score", 98.5)
            .置键值("enabled", true)
            .置键值("meta", EJson.新建对象().置键值("arch", "arm64"))

        val compact = json.到文本()
        val pretty = json.到美化文本()
        assertTrue(pretty.contains('\n'))

        val parsed = EJson.解析(compact)
        assertEquals("易镜移动核心库", parsed.取文本("name"))
        assertEquals(2, parsed.取整数("version"))
        assertEquals(98.5, parsed.取小数("score"), 1e-9)
        assertTrue(parsed.取逻辑("enabled"))
        assertEquals("arm64", parsed.取对象("meta")?.取文本("arch"))
        assertEquals("fallback", parsed.取文本("absent", "fallback"))
        assertEquals(-1, parsed.取整数("absent", -1))
    }

    @Test
    fun testEAsyncAndTypedEventBus() = runBlocking {
        val executed = AtomicBoolean(false)
        val job = EAsync.启动异步(this, Dispatchers.Default) {
            EAsync.延时(15L)
            executed.set(true)
        }
        job.join()
        assertTrue(executed.get())

        val bus = E事件总线()
        val subscribed = CompletableDeferred<Unit>()
        val received = CompletableDeferred<DemoTextEvent>()

        val collectorJob = launch(Dispatchers.Default) {
            val event = bus.原始流
                .onSubscription { subscribed.complete(Unit) }
                .filterIsInstance<DemoTextEvent>()
                .first()
            received.complete(event)
        }

        withTimeout(3_000L) {
            subscribed.await()
            assertTrue(bus.尝试发布(DemoNumberEvent(404)))
            bus.发布(DemoTextEvent("hello-bus"))
            val got = received.await()
            assertEquals("hello-bus", got.message)
        }
        collectorJob.cancel()

        val replayBus = E事件总线(重放数量 = 1)
        assertTrue(replayBus.尝试发布(DemoTextEvent("replayed")))
        val replayed = withTimeout(1_000L) { replayBus.订阅<DemoTextEvent>().first() }
        assertEquals("replayed", replayed.message)
    }

    @Test
    fun testEFileOperations() {
        val tempDir: File = Files.createTempDirectory("openeasy_core_test_").toFile()
        try {
            val nestedTxt = File(tempDir, "sub/hello.txt").absolutePath
            assertTrue(E文件.写文本文件(nestedTxt, "第一行\n"))
            assertTrue(E文件.文件是否存在(nestedTxt))
            assertTrue(E文件.写文本文件(nestedTxt, "第二行", 追加 = true))
            assertEquals("第一行\n第二行", E文件.读文本文件(nestedTxt))

            val binPath = File(tempDir, "data.bin").absolutePath
            val payload = byteArrayOf(0x01, 0x02, 0x7F, -1)
            assertTrue(E文件.写字节集文件(binPath, payload))
            assertArrayEquals(payload, E文件.读字节集文件(binPath))

            val allEntries = E文件.列举目录(tempDir.absolutePath)
            assertEquals(listOf("data.bin", "sub"), allEntries)
            val filesOnly = E文件.列举目录(tempDir.absolutePath, 仅文件 = true)
            assertEquals(listOf("data.bin"), filesOnly)
            val absFiles = E文件.列举目录(tempDir.absolutePath, 仅文件 = true, 返回绝对路径 = true)
            assertEquals(listOf(binPath), absFiles)

            assertTrue(E文件.删除文件(binPath))
            assertFalse(E文件.文件是否存在(binPath))
            assertEquals("default", E文件.读文本文件(binPath, 默认值 = "default"))
            assertArrayEquals(ByteArray(0), E文件.读字节集文件(binPath))
        } finally {
            tempDir.deleteRecursively()
        }
    }

    @Test
    fun testLevelSensorAngleMath() {
        val (flatRoll, flatPitch) = E水平仪传感器.计算倾角(0f, 0f, 9.81f)
        assertEquals(0f, flatRoll, 1e-3f)
        assertEquals(0f, flatPitch, 1e-3f)

        val (uprightRoll, uprightPitch) = E水平仪传感器.计算倾角(0f, 9.81f, 0f)
        assertEquals(0f, uprightRoll, 1e-3f)
        assertEquals(90f, uprightPitch, 1e-3f)

        val (sideRoll, sidePitch) = E水平仪传感器.计算倾角(9.81f, 0f, 0f)
        assertEquals(90f, sideRoll, 1e-3f)
        assertEquals(0f, sidePitch, 1e-3f)
    }

    @Test
    fun testMiniErtNativeSafeFallback() {
        val version = MiniErtNative.取内核版本()
        assertTrue(version.isNotBlank())
        if (!MiniErtNative.isNativeLoaded) {
            assertTrue(version.contains("Fallback"))
        }

        val selfCheck = EJson.解析(MiniErtNative.运行ABI自检())
        assertTrue(selfCheck.取逻辑("passed"))
        if (!MiniErtNative.isNativeLoaded) {
            assertTrue(selfCheck.取逻辑("fallback"))
        }

        val allocStats = EJson.解析(MiniErtNative.取内存统计())
        assertTrue(allocStats.是否存在("active_bytes"))
        if (!MiniErtNative.isNativeLoaded) {
            assertTrue(allocStats.取逻辑("fallback"))
        }

        assertEquals(
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            MiniErtNative.原生SHA256("abc"),
        )

        val idealJson = EJson.解析(MiniErtNative.原生体态评分(0.5f, 0.5f, 52.0f, 30.0f, 8.0f))
        assertEquals(100.0, idealJson.取小数("overall"), 1e-6)
        assertEquals("A", idealJson.取文本("grade"))
        if (!MiniErtNative.isNativeLoaded) {
            assertTrue(idealJson.取逻辑("fallback"))
            assertEquals("JVM-Fallback", idealJson.取文本("engine"))
        }

        val poorJson = EJson.解析(MiniErtNative.原生体态评分(8.0, 6.0, 38.0, 52.0, 22.0))
        assertTrue(poorJson.取小数("overall") < 70.0)
        assertFalse(poorJson.取文本("grade") == "A")
    }
}
