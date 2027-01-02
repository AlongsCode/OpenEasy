package com.openeasy.mobile.core

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonPrimitive
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * 覆盖 [MiniErtNative] 动态 EDK 支持库 `.so` JNI 桥接在主机 JVM 单元测试环境下的
 * 安全降级语义，以及 UTF-8 中文/特殊控制字符参数的 JSON 数组序列化完整性。
 */
class MiniErtEdkBridgeTest {

    @Test
    fun testEdkLoadUnloadAndCountFallbackSafety() {
        // Host JVM unit tests have no Android .so loaded; must never throw UnsatisfiedLinkError.
        assertFalse(MiniErtNative.isNativeLoaded)
        assertEquals(0, MiniErtNative.已加载EDK库数())

        val loadRaw = MiniErtNative.加载EDK支持库("/data/local/tmp/libopeneasy_edk_sample_fne.so")
        val loadJson = EJson.解析(loadRaw)

        assertFalse(loadJson.取逻辑("ok", true))
        assertEquals(0L, loadJson.取长整数("handle", -1L))
        assertEquals("", loadJson.取文本("name", "non-empty"))
        assertEquals("", loadJson.取文本("version", "non-empty"))
        assertTrue(loadJson.取元素("commands") is JsonArray)
        assertEquals(0, (loadJson.取元素("commands") as JsonArray).size)
        assertTrue(loadJson.取文本("error").isNotBlank())
        assertTrue(loadJson.取逻辑("fallback", false))
        assertEquals("JVM-Fallback", loadJson.取文本("engine"))

        // Unload with invalid, zero, or positive handles must safely return false in JVM fallback.
        assertFalse(MiniErtNative.卸载EDK支持库(0L))
        assertFalse(MiniErtNative.卸载EDK支持库(-42L))
        assertFalse(MiniErtNative.卸载EDK支持库(1024L))
        assertEquals(0, MiniErtNative.已加载EDK库数())
    }

    @Test
    fun testEdkInvokeFallbackAndDefaultEmptyArgs() {
        val defaultArgsRaw = MiniErtNative.调用EDK文本命令(1L, "edk_cmd_reverse_utf8")
        val defaultArgsJson = EJson.解析(defaultArgsRaw)

        assertFalse(defaultArgsJson.取逻辑("ok", true))
        assertEquals("edk_cmd_reverse_utf8", defaultArgsJson.取文本("command"))
        assertEquals("", defaultArgsJson.取文本("text", "unexpected"))
        assertEquals(0L, defaultArgsJson.取长整数("active_blocks_delta", -1L))
        assertEquals(0L, defaultArgsJson.取长整数("active_bytes_delta", -1L))
        assertEquals("[]", defaultArgsJson.取文本("args_json"))
        assertTrue(defaultArgsJson.取文本("error").isNotBlank())
        assertTrue(defaultArgsJson.取逻辑("fallback", false))
        assertEquals("JVM-Fallback", defaultArgsJson.取文本("engine"))
    }

    @Test
    fun testEdkArgsJsonSerializationWithChineseUtf8AndSpecialCharacters() {
        val trickyArgs = listOf(
            "易镜移动运行时",
            "含\"双引号\"与'单引号'",
            "反斜杠\\路径\\C:\\test",
            "多行文本\n第二行\r\n制表\t缩进",
            "控制字符\u0000\u0008\u000C与Unicode表情🚀🎯",
            "JSON注入测试\"],\"injected\":true,[\"",
            "",
        )

        val serialized = MiniErtNative.serializeEdkArgsJson(trickyArgs)
        // Must parse back as a valid JSON array with exact 1:1 string fidelity
        val decoded = Json.parseToJsonElement(serialized).jsonArray.map { it.jsonPrimitive.content }
        assertEquals(trickyArgs, decoded)

        // Verify Chinese UTF-8 characters remain intact and raw special chars are properly escaped
        assertTrue(serialized.contains("易镜移动运行时"))
        assertTrue(serialized.contains("\\\"双引号\\\""))
        assertTrue(serialized.contains("\\\\路径\\\\"))
        assertTrue(serialized.contains("\\n第二行\\r\\n制表\\t缩进"))
        assertTrue(serialized.contains("\\u0000"))

        // Also verify end-to-end through 调用EDK文本命令 fallback path
        val invokeRaw = MiniErtNative.调用EDK文本命令(
            句柄 = 7L,
            命令名 = "edk_cmd_join_grow_text",
            参数列表 = trickyArgs,
        )
        val invokeJson = EJson.解析(invokeRaw)
        assertFalse(invokeJson.取逻辑("ok", true))
        assertEquals("edk_cmd_join_grow_text", invokeJson.取文本("command"))
        val roundTrippedArgs = Json.parseToJsonElement(invokeJson.取文本("args_json"))
            .jsonArray
            .map { it.jsonPrimitive.content }
        assertEquals(trickyArgs, roundTrippedArgs)
    }

    @Test
    fun testEdkArgsJsonSerializationEmptyList() {
        assertEquals("[]", MiniErtNative.serializeEdkArgsJson(emptyList()))
    }
}
