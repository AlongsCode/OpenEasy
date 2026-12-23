# btdownload 与 ERawSock 的原版行为

静态分析原版 E5.9 的 Windows x86 FNE / 静态库与 Linux i386 `.so` 得到的结论，供重写时对照。未运行原版下载或网络操作。

| 库 | Windows x86 | Linux i386 | 命令槽 | 类型 | GUID |
| --- | --- | --- | ---: | ---: | --- |
| btdownload | 2.0.0 | 1.7.0 | 28 | 8 | `32F502732D7A44809082F855618D6BD4` |
| ERawSock | 2.0 | 1.0 | 20 | 9 | `0166C2B421554aae940E6F74D9EEAE99` |

两端 48 个命令槽的名称、返回类型、参数个数，以及 55 条参数记录的名称、类型、标志和默认值都一致。版本和对象布局不同，元数据一致不代表行为完全相同。

## btdownload

两端都有 `CCreateDownload`、`CTorrent`、`CSliceManage`、`CStorage` 符号。

```c
// 0 构造和 27 拷贝构造
self->engine = new_download_engine();

// 2 增加新任务
task = copy_task_info(input);        // 三段文本、三个回调、两个连接设置及恢复数据
start_worker(self->engine, make_worker_args(self->engine, task));  // 有失败返回值
result->boolean = true;              // 原版不转发 start_worker 的返回值

// 21 取任务内容
release_host_buffer(*output);
status = export_resume(self->engine, &tmp, &size);
if (status != 0) {
    *output = clone_to_host_bytes(tmp, size);
    free(tmp);
}
result->integer = (status == -3) ? 1 : status;  // -3 表示数据尚不可用，外层改成 1
```

- 复制对象得到新实例：Windows 槽 0、27 都指向 `0x10008E70`；Linux `0x1F370`、`0x1F3EC` 都新建对象。对象大小 FNE 440 字节、静态库 456 字节、Linux 372 字节，不要依赖成员偏移，用 ID 表管理实例。
- 「增加新任务」返回真不代表线程已启动（Windows `0x1000A460`、Linux `0x23380`）。兼容测试要分别看同步返回、任务状态和回调。
- 暂停/继续：Windows 用 `SuspendThread` / `ResumeThread`，Linux 用互斥锁。新实现走引擎的任务控制接口，不要挂起线程。
- 调度：`DownloadTorrent` 依次解码、打开存储、初始化分片、启动服务线程；收到监听端口消息后创建 Tracker 线程；结束时向日志回调传事件 5 和结果码。
- 存储：一个 piece 拆成通常 16 KiB 的 block，末块按余量缩短；拼齐后核对 SHA-1，再映射到一个或多个文件区间写入。
- 限速命令（槽 18、19）把消息 39、40 投入队列，按字节每秒设上限；测速命令（槽 8、9）读出并清零累计量，读数取决于两次调用的间隔。
- 重新检查完整性（槽 22）新建独立的种子和存储对象按分片验算，不影响运行中的任务。用 libtorrent 时不能直接对运行中的任务调 `force_recheck()`，它会断开现有连接。
- 继续暂停中的任务时也可以传入新的恢复记录，只在启动时处理恢复数据会漏掉这条路径。

### 恢复记录格式

Windows `0x1000BAB0` 与 Linux `0x328CC` 生成相同格式。偏移从字节集有效载荷起算：

| 偏移 | 字节 | 内容 |
| ---: | ---: | --- |
| 0 | 12 | ASCII `EECLBTHANDER`（原版拼写） |
| 12 | 4 | 小端无符号条目数 N |
| 16 | 20 | 对重新编码的 info 字典计算的 SHA-1 |
| 36 | 4 × N | 已完成分片编号（0 起），小端 32 位，按数组顺序 |

info-hash 是对重新编码后的 `info` 字典算的；种子编码不规范时，它可能和引擎的 v1 info-hash 不同，需要单独验证。原版例程 `zhongzi.edt` 偏移 524、1036 处的两条记录（`[10, 11, 13, 17]`、`[4, 7]`）转位图再写回可逐字节还原；样本恰好有序，原样导出未排序记录需另存原顺序。

## ERawSock

接口是 C 风格，资源由库级全局状态持有。

| | Windows | Linux |
| --- | --- | --- |
| 宿主通知 | `0x100034E0` 保存通知函数，初始化时动态加载 `packet.dll` | `0x4104` 保存通知函数，加载/卸载函数为空 |
| 资源释放 | 普通套接字 `closesocket`，适配器对象另行释放 | 套接字和适配器用不同的全局描述符，分别 `close` |
| 离线字段转换 | 经宿主分配文本写回复合类型 | 同左 |

重写时一套 EDK 命令表负责 ABI，资源所有权和平台释放函数分别封装（参考 [EInterProcess](../thirdrt/EInterProcess/src/lib.rs)）；涉及全局状态时验证重复打开、关闭和并发访问。
