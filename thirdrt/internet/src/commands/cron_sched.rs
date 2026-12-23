//! `定时任务` 类方法（槽位 165..=176）。


fn ensure_cron(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::cron_sched::CronSchedulerInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::cron_sched::CronSchedulerInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::cron_sched::CronSchedulerInner,
    init: crate::cron_sched::CronSchedulerInner::new(),
    ctor: ("_定时任务构造", "CronCtor", "构造 定时任务 对象。", "internet_fnCronCtor"),
    dtor: ("_定时任务析构", "CronDtor", "析构 定时任务 对象。", "internet_fnCronDtor"),
    copy: ("_定时任务拷贝", "CronCopy", "拷贝 定时任务 对象引用。", "internet_fnCronCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 定时任务")]),
}

pub mod add_cron_job {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::cron_sched::PfnCronCallback;
    use crate::runtime::{read_ptr_usize, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "添加Cron任务",
        eg: "AddCronJob",
        explain: "添加 Cron 表达式计划任务（同时支持标准 5 段与秒级 6/7 段表达式，如 \"*/5 * * * * *\"）。回调签名：(任务名: 文本型)。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronAddCronJob",
        args: [
            edk::edk_arg!("任务名", SDT_TEXT, ArgState::NONE, "唯一任务标识名称"),
            edk::edk_arg!("Cron表达式", SDT_TEXT, ArgState::NONE, "5段(分时日月周)或6段(秒分时日月周) Cron 表达式"),
            edk::edk_arg!("回调子程序", SDT_SUB_PTR, ArgState::NONE, "触发时执行的子程序指针（接收 任务名 文本参数）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let addr = read_ptr_usize(args, 3);
        if addr == 0 {
            write_bool(ret, false);
            return;
        }
        let cb: PfnCronCallback = unsafe { core::mem::transmute(addr) };
        let ok = args
            .first()
            .map(|s| ensure_cron(s).add_cron_job(&read_text(args, 1), &read_text(args, 2), cb))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod add_interval_job {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::cron_sched::PfnCronCallback;
    use crate::runtime::{read_bool, read_i64, read_ptr_usize, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "添加间隔任务",
        eg: "AddIntervalJob",
        explain: "添加固定毫秒周期任务（最低 10ms），支持可选启动时立即执行一次。回调签名：(任务名: 文本型)。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronAddIntervalJob",
        args: [
            edk::edk_arg!("任务名", SDT_TEXT, ArgState::NONE, "唯一任务标识名称"),
            edk::edk_arg!("间隔毫秒", SDT_INT64, ArgState::NONE, "触发周期毫秒数"),
            edk::edk_arg!("回调子程序", SDT_SUB_PTR, ArgState::NONE, "回调子程序指针"),
            edk::edk_arg!("立即执行", SDT_BOOL, ArgState::OPTIONAL, "是否在启动时立刻执行首轮，默认假"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let addr = read_ptr_usize(args, 3);
        if addr == 0 {
            write_bool(ret, false);
            return;
        }
        let cb: PfnCronCallback = unsafe { core::mem::transmute(addr) };
        let ms = read_i64(args, 2, 1000).max(10) as u64;
        let immediate = read_bool(args, 4, false);
        let ok = args
            .first()
            .map(|s| ensure_cron(s).add_interval_job(&read_text(args, 1), ms, cb, immediate))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod start {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "启动",
        eg: "Start",
        explain: "启动定时任务调度器（后台 Tokio 协程零阻塞调度）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronStart",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_cron(s).start()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "停止",
        eg: "Stop",
        explain: "停止全部定时任务调度。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronStop",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_cron(s).stop()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod remove_job {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "移除任务",
        eg: "RemoveJob",
        explain: "按任务名移除已注册的计划任务。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronRemoveJob",
        args: [edk::edk_arg!("任务名", SDT_TEXT, ArgState::NONE, "待移除的任务名称")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_cron(s).remove_job(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod clear {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "清空",
        eg: "Clear",
        explain: "停止调度并清空所有已注册的任务。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronClear",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_cron(s).clear();
        write_bool(ret, true);
    }
}

pub mod is_running {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否运行",
        eg: "IsRunning",
        explain: "返回定时任务调度器是否正在运行。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnCronIsRunning",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args.first().map(|s| ensure_cron(s).is_running()).unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod job_count {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取任务数量",
        eg: "JobCount",
        explain: "返回当前已注册的定时任务数量。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnCronJobCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_cron(s).job_count() as i32)
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_cron;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回最近一次添加任务失败时的错误原因（如 Cron 表达式语法错误）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnCronGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let e = args.first().map(|s| ensure_cron(s).last_error()).unwrap_or_default();
        write_text(ret, &e);
    }
}
