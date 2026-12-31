package com.openeasy.mobile.core

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.doubleOrNull
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.longOrNull

/**
 * 易镜移动核心库 — 可变有序列表（**0-based 索引**，与 Kotlin `List` / 火山安卓集合及 Compose 列表一致）。
 */
class E列表<T>(初始成员: Collection<T> = emptyList()) : Iterable<T> {

    private val 内部列表: ArrayList<T> = ArrayList(初始成员)

    /** 在列表末尾追加一个成员，返回自身以支持链式调用。 */
    fun 加入成员(元素: T): E列表<T> {
        内部列表.add(元素)
        return this
    }

    /** 批量追加多个成员，返回自身。 */
    fun 加入全部(元素集合: Iterable<T>): E列表<T> {
        内部列表.addAll(元素集合)
        return this
    }

    /**
     * 在 **0-based** `索引` 处插入成员。
     * @return 索引处于 `0..取成员数()` 范围内并插入成功返回 `true`，越界返回 `false`。
     */
    fun 插入成员(索引: Int, 元素: T): Boolean {
        if (索引 !in 0..内部列表.size) return false
        内部列表.add(索引, 元素)
        return true
    }

    /**
     * 删除 **0-based** `索引` 处的成员并返回被删除的元素；索引越界时返回 `null`。
     */
    fun 删除成员(索引: Int): T? {
        if (索引 !in 内部列表.indices) return null
        return 内部列表.removeAt(索引)
    }

    /** 返回当前成员总数。 */
    fun 取成员数(): Int = 内部列表.size

    /** 返回 **0-based** `索引` 处的成员；越界时安全返回 `null`。 */
    fun 取成员(索引: Int): T? = 内部列表.getOrNull(索引)

    /** 清空全部成员。 */
    fun 清空() {
        内部列表.clear()
    }

    /** 判断列表是否包含指定元素。 */
    fun 是否包含(元素: T): Boolean = 内部列表.contains(元素)

    /** 就地去重（保持首次出现顺序），返回自身。 */
    fun 去重(): E列表<T> {
        val unique = LinkedHashSet(内部列表)
        内部列表.clear()
        内部列表.addAll(unique)
        return this
    }

    /** 使用自定义比较器就地排序，返回自身。 */
    fun 排序(比较器: Comparator<in T>): E列表<T> {
        内部列表.sortWith(比较器)
        return this
    }

    /** 导出不可变只读列表副本（快照）。 */
    fun 转只读列表(): List<T> = 内部列表.toList()

    override fun iterator(): Iterator<T> = 内部列表.iterator()

    override fun equals(other: Any?): Boolean {
        if (this === other) return true
        if (other !is E列表<*>) return false
        return 内部列表 == other.内部列表
    }

    override fun hashCode(): Int = 内部列表.hashCode()

    override fun toString(): String = 内部列表.toString()

    companion object {
        /** 从可变参数快速创建 `E列表`。 */
        fun <T> 从元素创建(vararg 元素: T): E列表<T> = E列表(元素.asList())
    }
}

/** 对元素实现 `Comparable` 的 `E列表` 进行自然顺序（或降序）就地排序。 */
fun <T : Comparable<T>> E列表<T>.排序(降序: Boolean = false): E列表<T> {
    val comparator = if (降序) reverseOrder<T>() else naturalOrder<T>()
    return 排序(comparator)
}

/**
 * 易镜移动核心库 — 保持插入顺序的可变键值字典（底层为 `LinkedHashMap`）。
 */
class E字典<K, V>(初始映射: Map<K, V> = emptyMap()) {

    private val 内部映射: LinkedHashMap<K, V> = LinkedHashMap(初始映射)

    /** 写入或覆盖键值对，返回自身以支持链式调用。 */
    fun 置键值(键: K, 值: V): E字典<K, V> {
        内部映射[键] = 值
        return this
    }

    /** 获取指定键对应的值；键不存在时返回 `null`。 */
    fun 取键值(键: K): V? = 内部映射[键]

    /** 获取指定键对应的值；键不存在或值为 `null` 时返回 `默认值`。 */
    fun 取键值(键: K, 默认值: V): V = 内部映射[键] ?: 默认值

    /** 删除指定键并返回其原值；键不存在时返回 `null`。 */
    fun 删除键(键: K): V? = 内部映射.remove(键)

    /** 判断字典中是否存在指定键。 */
    fun 是否存在(键: K): Boolean = 内部映射.containsKey(键)

    /** 返回键值对总数。 */
    fun 取成员数(): Int = 内部映射.size

    /** 返回全部键的有序只读列表。 */
    fun 取全部键(): List<K> = 内部映射.keys.toList()

    /** 返回全部值的有序只读列表。 */
    fun 取全部值(): List<V> = 内部映射.values.toList()

    /** 清空全部键值对。 */
    fun 清空() {
        内部映射.clear()
    }

    /** 导出不可变只读映射副本。 */
    fun 转只读映射(): Map<K, V> = 内部映射.toMap()

    override fun equals(other: Any?): Boolean {
        if (this === other) return true
        if (other !is E字典<*, *>) return false
        return 内部映射 == other.内部映射
    }

    override fun hashCode(): Int = 内部映射.hashCode()

    override fun toString(): String = 内部映射.toString()
}

/**
 * 易镜移动核心库 — 基于 `kotlinx.serialization.json` 的轻量可变 JSON 对象封装。
 *
 * 支持 `EJson.新建对象()` / `EJson.解析(text)` 构建，链式调用 `置键值`，安全读取强类型字段，
 * 并输出紧凑文本（`到文本()`）或缩进格式化文本（`到美化文本()`）。
 */
class EJson private constructor(
    private val 字段: LinkedHashMap<String, JsonElement>,
) {

    /** 读取文本字段；缺失或为 `null` 时返回 `默认值`。 */
    fun 取文本(键: String, 默认值: String = ""): String {
        val elem = 字段[键] ?: return 默认值
        if (elem is JsonNull) return 默认值
        return if (elem is JsonPrimitive) elem.content else elem.toString()
    }

    /** 读取 32 位整数字段；缺失或无法转换时返回 `默认值`。 */
    fun 取整数(键: String, 默认值: Int = 0): Int {
        val elem = 字段[键] as? JsonPrimitive ?: return 默认值
        if (elem is JsonNull) return 默认值
        return elem.intOrNull ?: elem.doubleOrNull?.toInt() ?: 默认值
    }

    /** 读取 64 位长整数字段；缺失或无法转换时返回 `默认值`。 */
    fun 取长整数(键: String, 默认值: Long = 0L): Long {
        val elem = 字段[键] as? JsonPrimitive ?: return 默认值
        if (elem is JsonNull) return 默认值
        return elem.longOrNull ?: elem.doubleOrNull?.toLong() ?: 默认值
    }

    /** 读取双精度小数字段；缺失或无法转换时返回 `默认值`。 */
    fun 取小数(键: String, 默认值: Double = 0.0): Double {
        val elem = 字段[键] as? JsonPrimitive ?: return 默认值
        if (elem is JsonNull) return 默认值
        return elem.doubleOrNull ?: 默认值
    }

    /** 读取逻辑型（布尔）字段；支持布尔值与非零整数转换，缺失时返回 `默认值`。 */
    fun 取逻辑(键: String, 默认值: Boolean = false): Boolean {
        val elem = 字段[键] as? JsonPrimitive ?: return 默认值
        if (elem is JsonNull) return 默认值
        return elem.booleanOrNull ?: elem.intOrNull?.let { it != 0 } ?: 默认值
    }

    /** 读取嵌套子 JSON 对象；不存在或非对象类型时返回 `null`。 */
    fun 取对象(键: String): EJson? {
        val elem = 字段[键] as? JsonObject ?: return null
        return 从JsonObject(elem)
    }

    /** 读取原始 `JsonElement`。 */
    fun 取元素(键: String): JsonElement? = 字段[键]

    /** 判断指定键是否存在。 */
    fun 是否存在(键: String): Boolean = 字段.containsKey(键)

    /** 删除指定键；若原本存在返回 `true`。 */
    fun 删除键(键: String): Boolean = 字段.remove(键) != null

    /** 返回全部顶层键名。 */
    fun 取全部键(): List<String> = 字段.keys.toList()

    /** 写入文本值（`null` 写为 JSON `null`）。 */
    fun 置键值(键: String, 值: String?): EJson {
        字段[键] = if (值 == null) JsonNull else JsonPrimitive(值)
        return this
    }

    /** 写入 32 位整数值。 */
    fun 置键值(键: String, 值: Int): EJson {
        字段[键] = JsonPrimitive(值)
        return this
    }

    /** 写入 64 位长整数值。 */
    fun 置键值(键: String, 值: Long): EJson {
        字段[键] = JsonPrimitive(值)
        return this
    }

    /** 写入单精度小数值（非有限数自动降级为 `0.0` 以保证合法 JSON）。 */
    fun 置键值(键: String, 值: Float): EJson {
        字段[键] = JsonPrimitive(if (值.isFinite()) 值 else 0f)
        return this
    }

    /** 写入双精度小数值（非有限数自动降级为 `0.0` 以保证合法 JSON）。 */
    fun 置键值(键: String, 值: Double): EJson {
        字段[键] = JsonPrimitive(if (值.isFinite()) 值 else 0.0)
        return this
    }

    /** 写入逻辑值。 */
    fun 置键值(键: String, 值: Boolean): EJson {
        字段[键] = JsonPrimitive(值)
        return this
    }

    /** 写入嵌套 `EJson` 对象。 */
    fun 置键值(键: String, 值: EJson): EJson {
        字段[键] = 值.到JsonObject()
        return this
    }

    /** 写入任意 `JsonElement`。 */
    fun 置键值(键: String, 值: JsonElement): EJson {
        字段[键] = 值
        return this
    }

    /** 转换为不可变 `JsonObject`。 */
    fun 到JsonObject(): JsonObject = JsonObject(字段.toMap())

    /** 序列化为紧凑单行 JSON 文本。 */
    fun 到文本(): String = compactJson.encodeToString(JsonObject.serializer(), 到JsonObject())

    /** 序列化为带缩进的美化多行 JSON 文本。 */
    fun 到美化文本(): String = prettyJson.encodeToString(JsonObject.serializer(), 到JsonObject())

    override fun equals(other: Any?): Boolean {
        if (this === other) return true
        if (other !is EJson) return false
        return 字段 == other.字段
    }

    override fun hashCode(): Int = 字段.hashCode()

    override fun toString(): String = 到文本()

    companion object {
        private val compactJson = Json {
            ignoreUnknownKeys = true
            isLenient = true
        }

        private val prettyJson = Json {
            prettyPrint = true
            ignoreUnknownKeys = true
            isLenient = true
        }

        /** 新建一个空的 `EJson` 对象。 */
        @JvmStatic
        fun 新建对象(): EJson = EJson(LinkedHashMap())

        /**
         * 解析 JSON 对象文本为 `EJson`。
         * 若文本非法或根节点不是 JSON 对象，抛出异常。
         */
        @JvmStatic
        fun 解析(json文本: String): EJson {
            val element = compactJson.parseToJsonElement(json文本)
            require(element is JsonObject) { "JSON 根节点必须是对象类型" }
            return EJson(LinkedHashMap(element))
        }

        /** 从已有的 `JsonObject` 构造可变 `EJson` 包装。 */
        @JvmStatic
        fun 从JsonObject(obj: JsonObject): EJson = EJson(LinkedHashMap(obj))
    }
}
