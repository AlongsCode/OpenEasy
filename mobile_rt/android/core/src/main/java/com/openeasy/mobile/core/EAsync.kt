package com.openeasy.mobile.core

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.filterIsInstance
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * 易镜移动核心库 — 协程异步调度工具集。
 *
 * 替代旧式桌面阻塞线程/消息循环，以 Kotlin Coroutines 提供结构化并发、主线程切换与非阻塞延时。
 */
object EAsync {

    /** 进程级受监督默认异步作用域（优先推荐调用方传入生命周期绑定的 `CoroutineScope`）。 */
    val 默认作用域: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    /**
     * 在指定 `CoroutineScope` 上启动异步协程任务（默认在 `Dispatchers.Default` 执行）。
     */
    @JvmStatic
    @JvmOverloads
    fun 启动异步(
        作用域: CoroutineScope,
        调度器: CoroutineDispatcher = Dispatchers.Default,
        任务: suspend CoroutineScope.() -> Unit,
    ): Job = 作用域.launch(调度器, block = 任务)

    /**
     * 在内置 `默认作用域` 上启动异步协程任务（适用于无界面上下文的短时后台任务）。
     */
    @JvmStatic
    @JvmOverloads
    fun 启动异步(
        调度器: CoroutineDispatcher = Dispatchers.Default,
        任务: suspend CoroutineScope.() -> Unit,
    ): Job = 默认作用域.launch(调度器, block = 任务)

    /** 在 IO 调度器上启动异步任务（适合文件读写与网络请求）。 */
    @JvmStatic
    @JvmOverloads
    fun 启动IO异步(
        作用域: CoroutineScope = 默认作用域,
        任务: suspend CoroutineScope.() -> Unit,
    ): Job = 作用域.launch(Dispatchers.IO, block = 任务)

    /**
     * 切换至 Android 主线程执行 UI 更新并返回结果。
     * 若当前已在主线程，通过 `Dispatchers.Main.immediate` 直接内联执行，避免多余帧调度。
     */
    suspend fun <T> 切回主线程(任务: suspend CoroutineScope.() -> T): T {
        return withContext(Dispatchers.Main.immediate, 任务)
    }

    /** 非阻塞协程延时指定毫秒数；`毫秒 <= 0` 时立即返回。 */
    suspend fun 延时(毫秒: Long) {
        if (毫秒 > 0L) {
            delay(毫秒)
        }
    }
}

/**
 * 基于 `MutableSharedFlow` 的类型安全发布/订阅事件总线。
 *
 * 既可通过伴生对象直接使用全局事件总线（`E事件总线.发布(...)` / `E事件总线.订阅<MyEvent>()`），
 * 也可构造独立实例用于页面隔离或单元测试（`val bus = E事件总线()`）。
 */
class E事件总线(
    重放数量: Int = 0,
    额外缓冲容量: Int = 64,
    溢出策略: BufferOverflow = BufferOverflow.DROP_OLDEST,
) {
    private val _事件流 = MutableSharedFlow<Any>(
        replay = 重放数量,
        extraBufferCapacity = 额外缓冲容量,
        onBufferOverflow = 溢出策略,
    )

    /** 底层只读事件流，供高级 Flow 算子组合使用。 */
    val 原始流: SharedFlow<Any> = _事件流.asSharedFlow()

    /** 挂起发布事件至所有匹配类型的订阅者。 */
    suspend fun 发布(事件: Any) {
        _事件流.emit(事件)
    }

    /** 非挂起快速发布事件（依托缓冲队列投递），投递成功返回 `true`。 */
    fun 尝试发布(事件: Any): Boolean = _事件流.tryEmit(事件)

    /** 按具体事件类型 `T` 过滤并订阅冷流视图。 */
    inline fun <reified T : Any> 订阅(): Flow<T> = 原始流.filterIsInstance()

    /** 在指定协程作用域中持续订阅类型为 `T` 的事件并执行回调。 */
    inline fun <reified T : Any> 在作用域订阅(
        作用域: CoroutineScope,
        crossinline 处理: suspend (T) -> Unit,
    ): Job = 作用域.launch {
        订阅<T>().collect { event -> 处理(event) }
    }

    companion object {
        /** 应用级默认全局事件总线实例。 */
        val 全局: E事件总线 = E事件总线()

        /** 向全局事件总线挂起发布事件。 */
        suspend fun 发布(事件: Any) = 全局.发布(事件)

        /** 向全局事件总线非挂起快速发布事件。 */
        fun 尝试发布(事件: Any): Boolean = 全局.尝试发布(事件)

        /** 订阅全局事件总线中的指定类型事件流。 */
        inline fun <reified T : Any> 订阅(): Flow<T> = 全局.订阅()

        /** 在指定协程作用域内订阅全局事件总线中的指定类型事件。 */
        inline fun <reified T : Any> 在作用域订阅(
            作用域: CoroutineScope,
            crossinline 处理: suspend (T) -> Unit,
        ): Job = 全局.在作用域订阅(作用域, 处理)
    }
}
