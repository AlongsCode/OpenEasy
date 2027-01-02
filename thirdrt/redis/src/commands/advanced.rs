//! Redis distributed locks, Pub/Sub, struct reflection, generic JSON/pipeline, and hook registration (slots 41..=54).

use edk::abi::*;
use edk::reflect::StructArgRef;

use crate::pubsub::register_hook_from_arg;
use crate::runtime::{read_i64, read_text, write_bool, write_i32, write_i64, write_text};

use super::{ensure_client, read_opt_positive_i64, OS_WL, OS_WL_ASYNC_FALLIBLE};

// ============================================================================
// 41..=43: 分布式锁
// ============================================================================

pub mod acquire_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "获取锁",
        eg: "AcquireLock",
        explain: "基于 SET key token NX PX ms 原子获取分布式锁，成功返回真。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnAcquireLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "持有者唯一随机令牌（防止误释放）"),
            edk::edk_arg!("过期毫秒", SDT_INT64, ArgState::NONE, "锁租约时长（毫秒）"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).acquire_lock(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_i64(args, 3, 5_000),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod renew_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "续期锁",
        eg: "RenewLock",
        explain: "通过 Lua 脚本原子校验令牌并延长分布式锁过期毫秒数，令牌不匹配返回假。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnRenewLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "加锁时的唯一令牌"),
            edk::edk_arg!("过期毫秒", SDT_INT64, ArgState::NONE, "新的剩余过期毫秒数"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| {
                ensure_client(s).renew_lock(
                    &read_text(args, 1),
                    &read_text(args, 2),
                    read_i64(args, 3, 5_000),
                )
            })
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod release_lock {
    use super::*;
    edk::edk_raw_cmd! {
        name: "释放锁",
        eg: "ReleaseLock",
        explain: "通过 Lua 脚本原子校验令牌一致后删除锁键，防止误删他人持有的锁。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnReleaseLock",
        args: [
            edk::edk_arg!("锁键", SDT_TEXT, ArgState::NONE, "分布式锁键名"),
            edk::edk_arg!("令牌", SDT_TEXT, ArgState::NONE, "加锁时的唯一令牌"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).release_lock(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

// ============================================================================
// 44..=48: Pub/Sub 与 `@订阅频道` 自动订阅
// ============================================================================

pub mod publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "发布",
        eg: "Publish",
        explain: "向指定频道发布消息并返回接收到该消息的订阅者数量（PUBLISH）。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT64,
        symbol: "redis_fnPublish",
        args: [
            edk::edk_arg!("频道", SDT_TEXT, ArgState::NONE, "目标频道名"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "消息正文文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).publish(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or(0);
        write_i64(ret, n);
    }
}

pub mod async_publish {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步发布",
        eg: "AsyncPublish",
        explain: "非阻塞协程向频道发布消息并返回接收者数量（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_INT64,
        symbol: "redis_fnAsyncPublish",
        args: [
            edk::edk_arg!("频道", SDT_TEXT, ArgState::NONE, "目标频道名"),
            edk::edk_arg!("消息", SDT_TEXT, ArgState::NONE, "消息正文文本"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).publish_async(read_text(args, 1), read_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod start_auto_subscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "启动自动订阅",
        eg: "StartAutoSubscribe",
        explain: "根据启动期收集的全部 @订阅频道 声明建立独立异步订阅连接（含 */? 自动走 PSUBSCRIBE），收到消息自动回调目标子程序。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnStartAutoSubscribe",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_client(s).start_auto_subscribe())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop_auto_subscribe {
    use super::*;
    edk::edk_raw_cmd! {
        name: "停止自动订阅",
        eg: "StopAutoSubscribe",
        explain: "停止当前客户端的自动订阅连接与后台派发任务。",
        category: -1,
        state: OS_WL,
        ret: SDT_NULL,
        symbol: "redis_fnStopAutoSubscribe",
        args: [],
        fn: implement,
    }
    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_client(s).stop_auto_subscribe();
        }
    }
}

pub mod get_auto_sub_count {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取自动订阅数",
        eg: "GetAutoSubCount",
        explain: "返回当前客户端正在运行的自动订阅路由数量。",
        category: -1,
        state: OS_WL,
        ret: SDT_INT,
        symbol: "redis_fnGetAutoSubCount",
        args: [],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_client(s).auto_sub_count())
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

// ============================================================================
// 49..=50: 零样板结构体直存（ArgState::RECEIVE_STRUCT_DESC）
// ============================================================================

pub mod set_struct {
    use super::*;
    edk::edk_raw_cmd! {
        name: "置结构",
        eg: "SetStruct",
        explain: "将自定义数据类型结构体直接序列化为紧凑 JSON 存入 Redis（若结构体标注 @Redis前缀 且键未含该前缀则自动拼接）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnSetStruct",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名或后缀 ID"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_STRUCT_DESC.raw()),
                "任意自定义数据类型结构体（或其数组）"
            ),
            edk::edk_arg!("过期秒", SDT_INT64, ArgState::OPTIONAL, "过期时间（秒），省略表示永不过期"),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() < 3 {
            write_bool(ret, false);
            return;
        }
        let client = ensure_client(&args[0]);
        let key = read_text(args, 1);
        let Some(sarg) = (unsafe { StructArgRef::from_arg(&args[2]) }) else {
            write_bool(ret, false);
            return;
        };
        let ok = unsafe { client.set_struct(&key, sarg, read_opt_positive_i64(args, 3)) };
        write_bool(ret, ok);
    }
}

pub mod get_struct {
    use super::*;
    edk::edk_raw_cmd! {
        name: "取到结构",
        eg: "GetStruct",
        explain: "从 Redis 读取 JSON 并直接反序列化写回自定义数据类型结构体（支持 @Redis前缀 自动拼接）。",
        category: -1,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "redis_fnGetStruct",
        args: [
            edk::edk_arg!("键", SDT_TEXT, ArgState::NONE, "Redis 键名或后缀 ID"),
            edk::edk_arg!(
                "结构体",
                SDT_ALL,
                ArgState(
                    ArgState::RECEIVE_VAR.raw()
                        | ArgState::RECEIVE_ALL_TYPE.raw()
                        | ArgState::RECEIVE_STRUCT_DESC.raw()
                ),
                "接收反序列化结果的自定义数据类型变量（参考传参）"
            ),
        ],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        if args.len() < 3 {
            write_bool(ret, false);
            return;
        }
        let client = ensure_client(&args[0]);
        let key = read_text(args, 1);
        let Some(sarg) = (unsafe { StructArgRef::from_arg(&args[2]) }) else {
            write_bool(ret, false);
            return;
        };
        let ok = unsafe { client.get_struct(&key, sarg) };
        write_bool(ret, ok);
    }
}

// ============================================================================
// 51..=53: 通用命令 JSON 与管道执行
// ============================================================================

pub mod exec_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "执行JSON",
        eg: "ExecJson",
        explain: "执行任意 Redis 命令（以 JSON 数组传参，如 [\"SET\",\"k\",\"v\"]），并以标准 JSON 文本返回结果。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnExecJson",
        args: [edk::edk_arg!("命令JSON数组", SDT_TEXT, ArgState::NONE, "形如 [\"SET\",\"k\",\"v\"] 的命令参数 JSON 数组")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_client(s).exec_json(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod async_exec_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "异步执行JSON",
        eg: "AsyncExecJson",
        explain: "非阻塞协程执行任意 Redis JSON 命令数组并返回结果 JSON 文本（@异步 + @可错误）。",
        category: -1,
        state: OS_WL_ASYNC_FALLIBLE,
        ret: SDT_TEXT,
        symbol: "redis_fnAsyncExecJson",
        args: [edk::edk_arg!("命令JSON数组", SDT_TEXT, ArgState::NONE, "形如 [\"GET\",\"k\"] 的命令参数 JSON 数组")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_client(s).exec_json_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod pipeline_json {
    use super::*;
    edk::edk_raw_cmd! {
        name: "管道执行JSON",
        eg: "PipelineJson",
        explain: "单次网络往返（Pipeline）批量发送多条 Redis 命令，返回每条命令结果的 JSON 数组。",
        category: -1,
        state: OS_WL,
        ret: SDT_TEXT,
        symbol: "redis_fnPipelineJson",
        args: [edk::edk_arg!("命令列表JSON", SDT_TEXT, ArgState::NONE, "二维命令 JSON 数组，如 [[\"SET\",\"a\",\"1\"],[\"GET\",\"a\"]]")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_client(s).pipeline_json(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

// ============================================================================
// 54: 隐藏启动期属性钩子注册命令 `_Redis钩子注册`
// ============================================================================

pub mod hook_register {
    use super::*;
    edk::edk_raw_cmd! {
        name: "_Redis钩子注册",
        eg: "RedisHookRegister",
        explain: "内部命令：供 easycl 启动期 @easy_register_attr_hooks 注册 @订阅频道 处理子程序。",
        category: 1,
        state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()),
        ret: SDT_INT,
        symbol: "redis_fnHookRegister",
        args: [edk::edk_arg!("注册描述指针", SDT_PTR, ArgState::NONE, "AttrHookRegistration* 指针")],
        fn: implement,
    }
    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let cnt = args.first().map(register_hook_from_arg).unwrap_or(0);
        write_i32(ret, cnt);
    }
}

