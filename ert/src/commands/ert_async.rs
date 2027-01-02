use crate::runtime::{async_rt, value};
use edk::abi::*;
use super::OS_WL;

edk::edk_raw_cmd! {
    const_name: FN_ASYNC_SPAWN, entry_name: fn_async_spawn, name: "异步", eg: "AsyncSpawn",
    explain: "并发启动一个异步子程序或耗时调用，立即返回异步任务句柄（长整数型），可后续用“等待”取回结果或用“等待全部”汇总多个并发任务。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_INT64, reserved: 0x003F,
    symbol: "krnln_AsyncSpawn",
    args: [edk::edk_arg!("异步表达式", SDT_ALL, ArgState::NONE, "欲并发执行的异步子程序调用或任务表达式。")],
    fn: fn_async_spawn_impl,
}

fn fn_async_spawn_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    // 正常情况下由 easycl 编译器直接降级为协程启动/线程池派发；
    // 若动态直调且传入的本身就是已创建的任务句柄（长整数型），直接原样返回。
    if let Some(a0) = args.first() {
        let slot = value::copy_slot(a0);
        let base = slot.dt_data_type & !DT_IS_VAR;
        if base == SDT_INT64 {
            let tid = unsafe {
                if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                }
            };
            value::write_int64(ret, tid);
            return;
        }
    }
    value::write_int64(ret, 0);
}

edk::edk_raw_cmd! {
    const_name: FN_ASYNC_AWAIT, entry_name: fn_async_await, name: "等待", eg: "Await",
    explain: "等待异步任务或异步子程序执行完成并返回其结果。在标记了“.属性 异步, 真”的子程序内非阻塞挂起协程并让出线程；在普通同步子程序内阻塞等待任务完成。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_ALL, reserved: 0x0040,
    symbol: "krnln_AsyncAwait",
    args: [edk::edk_arg!("异步任务", SDT_ALL, ArgState::NONE, "异步任务句柄（长整数型）或异步子程序调用表达式。")],
    fn: fn_async_await_impl,
}

fn fn_async_await_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        value::write_null(ret);
        return;
    };
    let slot = value::copy_slot(a0);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let tid = unsafe {
        match base {
            SDT_INT64 => {
                if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                }
            }
            SDT_INT => {
                if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.p_int.is_null() {
                    *slot.value.p_int as i64
                } else {
                    slot.value.int_val as i64
                }
            }
            _ => 0,
        }
    };
    if tid > 0 {
        async_rt::block_on(tid, ret);
    } else if !ret.is_null() {
        unsafe { *ret = slot };
    }
}

edk::edk_raw_cmd! {
    const_name: FN_ASYNC_SLEEP, entry_name: fn_async_sleep, name: "异步延时", eg: "AsyncSleep",
    explain: "非阻塞异步延时指定毫秒数（在 @异步 子程序中自动挂起协程且不占用工作线程，可在 .并发 块内与其他任务并发执行）。",
    category: 1, state: CommandState(CommandState::ASYNC.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnAsyncSleep",
    args: [edk::edk_arg!("延时毫秒数", SDT_INT, ArgState::NONE, "需要异步等待的毫秒数（<=0 时立即完成）。")],
    fn: fn_async_sleep_impl,
}

fn fn_async_sleep_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let ms = args.first().map(value::read_i32).unwrap_or(0);
    let tid = async_rt::sleep_ms(ms);
    value::write_int64(ret, tid);
}

edk::edk_raw_cmd! {
    const_name: FN_ASYNC_WAIT_ALL, entry_name: fn_async_wait_all, name: "等待全部", eg: "AsyncWaitAll",
    explain: "并发等待多个异步任务全部完成。在“.属性 异步, 真”的子程序内由编译器降级为非阻塞协程挂起，在普通同步子程序内阻塞等待全部任务完成后返回真。",
    category: 1,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_BOOL, reserved: 0x0041, symbol: "krnln_fnAsyncWaitAll",
    args: [edk::edk_arg!("异步任务", SDT_INT64, ArgState::NONE, "欲并发等待的异步任务句柄（可追加多个参数）。")],
    fn: fn_async_wait_all_impl,
}

fn fn_async_wait_all_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let mut ids = Vec::with_capacity(args.len());
    for a in args {
        let tid = value::read_i64(a);
        if tid > 0 {
            ids.push(tid);
        }
    }
    let joined = async_rt::join_all(&ids);
    let mut out = MDataInf::zeroed();
    let ok = async_rt::block_on(joined, &mut out);
    async_rt::release_task(joined);
    value::write_bool(ret, ok);
}

mod fn_async_op_m {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::slice;
    use crate::runtime::{async_rt, value};
    //
    // 统一通过单条隐藏命令支持动态 .fne 与静态 _static.lib，免改动态引导层。
    // args[0] = op (SDT_INT):
    //   1 = create_task() -> SDT_INT64
    //   2 = complete_task(task_id: i64, val: MDataInf) -> SDT_BOOL
    //   3 = try_poll_coro(awaited_id: i64, resume_fn: ptr, coro_hdl: ptr, out_mdata_ptr: ptr) -> SDT_INT (1=Ready, 0=Pending)
    //   4 = take_result(awaited_id: i64, out_mdata_ptr: ptr) -> SDT_BOOL
    //   5 = block_on(task_id: i64, out_mdata_ptr: ptr) -> SDT_BOOL
    //   6 = spawn_coro(resume_fn: ptr, coro_hdl: ptr) -> SDT_BOOL
    //   7 = spawn_blocking(run_fn: ptr, env_ptr: ptr) -> SDT_INT64
    //   8 = release_task(task_id: i64) -> SDT_BOOL
    //   9 = join_all(task_ids_ptr: ptr, count: i32) -> SDT_INT64
    //  10 = complete_error(task_id: i64, code: i32, msg: SDT_TEXT, source: SDT_TEXT) -> 1
    //  11 = take_error(task_id: i64, out_err_ptr: ptr) -> i64 (1=errored, 0=ok)
    //  12 = join_all_timeout(task_ids_ptr: ptr, count: i32, timeout_ms: i32) -> SDT_INT64
    //  13 = spawn_blocking_fallible(run_fn: ptr, env_ptr: ptr) -> SDT_INT64
    //  14 = report_unhandled_error(err_ptr: ptr) -> 0
    edk::edk_raw_cmd! {
        name: "_异步运行",
        eg: "AsyncRuntimeOp",
        explain: "内部命令：供 easycl 编译器生成的异步协程状态机调用。",
        category: 1,
        state: CommandState(CommandState::HIDDEN.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
        ret: SDT_INT64,
        symbol: "krnln_fnAsyncOp",
        args: [
            edk::edk_arg!("操作码", SDT_INT, ArgState::NONE, "内部操作码 1..14"),
        ],
        fn: implement,
    }

    #[inline]
    fn arg_text_bytes(args: &[MDataInf], idx: usize) -> Vec<u8> {
        let Some(a) = args.get(idx) else {
            return Vec::new();
        };
        let slot = value::copy_slot(a);
        let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
        let base = slot.dt_data_type & !DT_IS_VAR;
        if base != SDT_TEXT {
            return Vec::new();
        }
        let p: *const c_char = unsafe {
            if is_var {
                if slot.value.pp_text.is_null() {
                    core::ptr::null()
                } else {
                    *slot.value.pp_text as *const c_char
                }
            } else {
                slot.value.text_ptr as *const c_char
            }
        };
        if p.is_null() {
            Vec::new()
        } else {
            unsafe { CStr::from_ptr(p).to_bytes().to_vec() }
        }
    }

    #[inline]
    fn arg_ptr_usize(args: &[MDataInf], idx: usize) -> usize {
        let Some(a) = args.get(idx) else {
            return 0;
        };
        let slot = value::copy_slot(a);
        let base = slot.dt_data_type & !DT_IS_VAR;
        unsafe {
            match base {
                SDT_UINT64 | SDT_INT64 => slot.value.uint64_val as usize,
                SDT_UINT32 | SDT_INT => slot.value.uint_val as usize,
                SDT_PTR | SDT_INT_PTR | SDT_SUB_PTR => slot.value.uintptr_val,
                _ => slot.value.uintptr_val,
            }
        }
    }

    #[inline]
    fn arg_i64(args: &[MDataInf], idx: usize) -> i64 {
        args.get(idx).map(value::read_i64).unwrap_or(0)
    }

    #[inline]
    fn arg_i32(args: &[MDataInf], idx: usize) -> i32 {
        args.get(idx).map(value::read_i32).unwrap_or(0)
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let op = arg_i32(args, 0);
        match op {
            1 => {
                let tid = async_rt::create_task();
                value::write_int64(ret, tid);
            }
            2 => {
                let tid = arg_i64(args, 1);
                let val_ptr = args
                    .get(2)
                    .map(|a| a as *const MDataInf)
                    .unwrap_or(core::ptr::null());
                async_rt::complete_mdata(tid, val_ptr);
                value::write_int64(ret, 1);
            }
            3 => {
                let awaited_id = arg_i64(args, 1);
                let resume_addr = arg_ptr_usize(args, 2);
                let coro_hdl = arg_ptr_usize(args, 3) as *mut c_void;
                let out_ptr = arg_ptr_usize(args, 4) as *mut MDataInf;
                if resume_addr == 0 {
                    let ok = async_rt::block_on(awaited_id, out_ptr);
                    value::write_int64(ret, if ok { 1 } else { 0 });
                } else {
                    let resume_fn: PfnCoroResume = unsafe { core::mem::transmute(resume_addr) };
                    let ready = async_rt::try_poll_coro(awaited_id, resume_fn, coro_hdl, out_ptr);
                    value::write_int64(ret, if ready { 1 } else { 0 });
                }
            }
            4 => {
                let awaited_id = arg_i64(args, 1);
                let out_ptr = arg_ptr_usize(args, 2) as *mut MDataInf;
                let ok = async_rt::take_result(awaited_id, out_ptr);
                value::write_int64(ret, if ok { 1 } else { 0 });
            }
            5 => {
                let tid = arg_i64(args, 1);
                let out_ptr = arg_ptr_usize(args, 2) as *mut MDataInf;
                let ok = async_rt::block_on(tid, out_ptr);
                value::write_int64(ret, if ok { 1 } else { 0 });
            }
            6 => {
                let resume_addr = arg_ptr_usize(args, 1);
                let coro_hdl = arg_ptr_usize(args, 2) as *mut c_void;
                if resume_addr != 0 {
                    let resume_fn: PfnCoroResume = unsafe { core::mem::transmute(resume_addr) };
                    async_rt::spawn_coro(resume_fn, coro_hdl);
                }
                value::write_int64(ret, 1);
            }
            7 => {
                let run_addr = arg_ptr_usize(args, 1);
                let env_ptr = arg_ptr_usize(args, 2) as *mut c_void;
                if run_addr != 0 {
                    let run_fn: PfnBlockingThunk = unsafe { core::mem::transmute(run_addr) };
                    let tid = async_rt::spawn_blocking(run_fn, env_ptr);
                    value::write_int64(ret, tid);
                } else {
                    value::write_int64(ret, 0);
                }
            }
            8 => {
                let tid = arg_i64(args, 1);
                async_rt::release_task(tid);
                value::write_int64(ret, 1);
            }
            9 => {
                let ids_ptr = arg_ptr_usize(args, 1) as *const i64;
                let count = arg_i32(args, 2);
                let ids = if ids_ptr.is_null() || count <= 0 {
                    &[][..]
                } else {
                    unsafe { slice::from_raw_parts(ids_ptr, count as usize) }
                };
                let tid = async_rt::join_all(ids);
                value::write_int64(ret, tid);
            }
            10 => {
                let tid = arg_i64(args, 1);
                let code = arg_i32(args, 2);
                let msg = arg_text_bytes(args, 3);
                let src = arg_text_bytes(args, 4);
                let trace = if args.len() >= 6 {
                    arg_text_bytes(args, 5)
                } else {
                    src.clone()
                };
                async_rt::complete_error_with_trace(tid, code, msg, src, trace);
                value::write_int64(ret, 1);
            }
            11 => {
                let tid = arg_i64(args, 1);
                let out_err = arg_ptr_usize(args, 2) as *mut ErrorInfoData;
                let has_err = async_rt::take_error(tid, out_err);
                value::write_int64(ret, if has_err { 1 } else { 0 });
            }
            12 => {
                let ids_ptr = arg_ptr_usize(args, 1) as *const i64;
                let count = arg_i32(args, 2);
                let timeout_ms = arg_i32(args, 3);
                let ids = if ids_ptr.is_null() || count <= 0 {
                    &[][..]
                } else {
                    unsafe { slice::from_raw_parts(ids_ptr, count as usize) }
                };
                let tid = async_rt::join_all_timeout(ids, timeout_ms);
                value::write_int64(ret, tid);
            }
            13 => {
                let run_addr = arg_ptr_usize(args, 1);
                let env_ptr = arg_ptr_usize(args, 2) as *mut c_void;
                if run_addr != 0 {
                    let run_fn: PfnBlockingFallibleThunk = unsafe { core::mem::transmute(run_addr) };
                    let tid = async_rt::spawn_blocking_fallible(run_fn, env_ptr);
                    value::write_int64(ret, tid);
                } else {
                    value::write_int64(ret, 0);
                }
            }
            14 => {
                let err_ptr = arg_ptr_usize(args, 1) as *const ErrorInfoData;
                async_rt::report_unhandled_error(err_ptr);
                value::write_int64(ret, 0);
            }
            15 => {
                let err_ptr = arg_ptr_usize(args, 1) as *mut ErrorInfoData;
                let frame = arg_text_bytes(args, 2);
                async_rt::prepend_error_frame(err_ptr, &frame);
                value::write_int64(ret, 1);
            }
            _ => {
                value::write_int64(ret, 0);
            }
        }
    }
}
pub use fn_async_op_m::CMD as FN_ASYNC_OP;

mod fn_json_object_m {
    use super::*;
    use crate::runtime::json::{as_handle_const, object_set_inplace, JsonNode, NodePtr};
    use crate::runtime::value;
    use crate::types::json::{arg_text_owned, node_from_mdata, write_json_result, ANY_OPT_STATE};
    edk::edk_raw_cmd! {
        name: "_JSON对象",
        eg: "JsonObject",
        explain: "内部命令：由 `{ \"键\": 值, ... }` JSON 对象字面量降级生成，按顺序成对写入键名（文本型）与基础类型或 JSON 键值。",
        category: 1,
        state: CommandState(
            CommandState::HIDDEN.raw()
                | CommandState::ALLOW_APPEND_NEW_ARG.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
                | CommandState::OS_UNIX.raw()
        ),
        ret: JSON_DATA_TYPE,
        symbol: "krnln_fnJsonObject",
        args: [
            edk::edk_arg!("键值项", SDT_ALL, ANY_OPT_STATE, "成对传入键名（文本型）与键值（基础数据类型或 JSON）；省略可构造空对象 `{}`"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        unsafe {
            let mut obj = Box::new(JsonNode::new_null());
            obj.kind = JsonKind::OBJECT;
            let obj_ptr = Box::into_raw(obj);
            let holder = NodePtr::from_owned(obj_ptr);
            let mut i = 0usize;
            while i + 1 < args.len() {
                let key = arg_text_owned(&args[i]);
                let val = if value::arg_type(&args[i + 1]) == SDT_NULL {
                    NodePtr::new_null()
                } else {
                    node_from_mdata(&args[i + 1])
                };
                object_set_inplace(obj_ptr, &key, val);
                i += 2;
            }
            write_json_result(ret, as_handle_const(holder.get()));
        }
    }

    #[cfg(test)]
    mod tests_fn_json_object {
        use super::*;
        use crate::runtime::json::abi_impl;
        use crate::types::json::extract_handle;

        unsafe extern "system" fn test_notify(
            msg: NotifySys,
            p1: NotifyParam,
            _p2: NotifyParam,
        ) -> NotifyRet {
            if msg == NotifySys::NRS_MALLOC {
                let sz = p1.max(1);
                let layout = std::alloc::Layout::from_size_align(sz + 16, 8).unwrap();
                let raw = std::alloc::alloc_zeroed(layout);
                *(raw as *mut usize) = sz;
                return (raw.add(16)) as NotifyRet;
            }
            if msg == NotifySys::NRS_MFREE && p1 != 0 {
                let raw = (p1 as *mut u8).sub(16);
                let sz = *(raw as *const usize);
                let layout = std::alloc::Layout::from_size_align(sz + 16, 8).unwrap();
                std::alloc::dealloc(raw, layout);
                return 1;
            }
            0
        }

        #[test]
        fn json_object_literal_builds_nested_object() {
            let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
            let prev = edk::host::get_notify_sys();
            edk::host::set_notify_sys(Some(test_notify));

            // 0 args -> "{}"
            let mut ret0 = MDataInf::zeroed();
            implement(&mut ret0, &[]);
            let s0 = unsafe { crate::runtime::json::format_compound_json(ret0.value.compound_data) };
            assert_eq!(s0, "{}");

            // Pair args -> {"id":42,"ok":true,"name":"易","empty":null}
            let k_id = std::ffi::CString::new("id").unwrap();
            let k_ok = std::ffi::CString::new("ok").unwrap();
            let k_name = std::ffi::CString::new("name").unwrap();
            let v_name = std::ffi::CString::new("易").unwrap();
            let k_empty = std::ffi::CString::new("empty").unwrap();
            let args = [
                MDataInf { value: MDataValue { text_ptr: k_id.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue { int_val: 42 }, dt_data_type: SDT_INT },
                MDataInf { value: MDataValue { text_ptr: k_ok.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue { bool_val: 1 }, dt_data_type: SDT_BOOL },
                MDataInf { value: MDataValue { text_ptr: k_name.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue { text_ptr: v_name.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue { text_ptr: k_empty.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue::zeroed(), dt_data_type: SDT_NULL },
            ];
            let mut ret = MDataInf::zeroed();
            implement(&mut ret, &args);
            let s = unsafe { crate::runtime::json::format_compound_json(ret.value.compound_data) };
            assert_eq!(s, "{\"id\":42,\"ok\":true,\"name\":\"易\",\"empty\":null}");

            // Release returned JSON boxes cleanly
            unsafe {
                for r in [&ret0, &ret] {
                    let h = extract_handle(r);
                    if !h.is_null() {
                        abi_impl::release(h as *mut JsonHandle);
                    }
                    if !r.value.compound_data.is_null() {
                        edk::host::free(r.value.compound_data);
                    }
                }
            }
            edk::host::set_notify_sys(prev);
        }
    }
}
pub use fn_json_object_m::CMD as FN_JSON_OBJECT;

mod fn_json_array_m {
    use super::*;
    use crate::runtime::json::{as_handle_const, JsonNode, NodePtr};
    use crate::runtime::value;
    use crate::types::json::{node_from_mdata, write_json_result, ANY_OPT_STATE};
    edk::edk_raw_cmd! {
        name: "_JSON数组",
        eg: "JsonArray",
        explain: "内部命令：由 `[元素1, 元素2, ...]` JSON 数组字面量降级生成，顺序压入基础类型或 JSON 元素。",
        category: 1,
        state: CommandState(
            CommandState::HIDDEN.raw()
                | CommandState::ALLOW_APPEND_NEW_ARG.raw()
                | CommandState::OS_WIN.raw()
                | CommandState::OS_LINUX.raw()
                | CommandState::OS_UNIX.raw()
        ),
        ret: JSON_DATA_TYPE,
        symbol: "krnln_fnJsonArray",
        args: [
            edk::edk_arg!("元素", SDT_ALL, ANY_OPT_STATE, "数组元素（基础数据类型或 JSON）；省略可构造空数组 `[]`"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        unsafe {
            let mut arr = Box::new(JsonNode::new_null());
            arr.kind = JsonKind::ARRAY;
            arr.arr_val.reserve(args.len());
            for a in args {
                let item = if value::arg_type(a) == SDT_NULL {
                    NodePtr::new_null()
                } else {
                    node_from_mdata(a)
                };
                arr.arr_val.push(item);
            }
            let holder = NodePtr::from_owned(Box::into_raw(arr));
            write_json_result(ret, as_handle_const(holder.get()));
        }
    }

    #[cfg(test)]
    mod tests_fn_json_array {
        use super::*;
        use crate::runtime::json::abi_impl;
        use crate::types::json::extract_handle;

        unsafe extern "system" fn test_notify(
            msg: NotifySys,
            p1: NotifyParam,
            _p2: NotifyParam,
        ) -> NotifyRet {
            if msg == NotifySys::NRS_MALLOC {
                let sz = p1.max(1);
                let layout = std::alloc::Layout::from_size_align(sz + 16, 8).unwrap();
                let raw = std::alloc::alloc_zeroed(layout);
                *(raw as *mut usize) = sz;
                return (raw.add(16)) as NotifyRet;
            }
            if msg == NotifySys::NRS_MFREE && p1 != 0 {
                let raw = (p1 as *mut u8).sub(16);
                let sz = *(raw as *const usize);
                let layout = std::alloc::Layout::from_size_align(sz + 16, 8).unwrap();
                std::alloc::dealloc(raw, layout);
                return 1;
            }
            0
        }

        #[test]
        fn json_array_literal_builds_empty_and_mixed_arrays() {
            let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
            let prev = edk::host::get_notify_sys();
            edk::host::set_notify_sys(Some(test_notify));

            // 0 args -> "[]"
            let mut ret0 = MDataInf::zeroed();
            implement(&mut ret0, &[]);
            let s0 = unsafe { crate::runtime::json::format_compound_json(ret0.value.compound_data) };
            assert_eq!(s0, "[]");

            // Mixed elements -> [1,"hi",true,null]
            let hi = std::ffi::CString::new("hi").unwrap();
            let args = [
                MDataInf { value: MDataValue { int_val: 1 }, dt_data_type: SDT_INT },
                MDataInf { value: MDataValue { text_ptr: hi.as_ptr() as *mut _ }, dt_data_type: SDT_TEXT },
                MDataInf { value: MDataValue { bool_val: 1 }, dt_data_type: SDT_BOOL },
                MDataInf { value: MDataValue::zeroed(), dt_data_type: SDT_NULL },
            ];
            let mut ret = MDataInf::zeroed();
            implement(&mut ret, &args);
            let s = unsafe { crate::runtime::json::format_compound_json(ret.value.compound_data) };
            assert_eq!(s, "[1,\"hi\",true,null]");

            unsafe {
                for r in [&ret0, &ret] {
                    let h = extract_handle(r);
                    if !h.is_null() {
                        abi_impl::release(h as *mut JsonHandle);
                    }
                    if !r.value.compound_data.is_null() {
                        edk::host::free(r.value.compound_data);
                    }
                }
            }
            edk::host::set_notify_sys(prev);
        }
    }
}
pub use fn_json_array_m::CMD as FN_JSON_ARRAY;

edk::edk_raw_cmd! {
    const_name: FN_RETURN_ERROR, entry_name: fn_return_error, name: "返回错误", eg: "ReturnError",
    explain: "在 @可错误 子程序或 .尝试 块中立即中断当前流程并返回指定错误信息与错误代码（未指定代码时默认为 -1）。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_NULL, reserved: 0x0042,
    symbol: "krnln_ReturnError",
    args: [
        edk::edk_arg!("错误信息", SDT_TEXT, ArgState::NONE, "描述失败原因的文本信息。"),
        edk::edk_arg!("错误代码", SDT_INT, ArgState::OPTIONAL, "可选的非零错误码（如 400、404、500；省略或为 0 时自动使用 -1）。"),
    ],
    fn: fn_return_error_impl,
}

fn fn_return_error_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {
    // 正常情况下由 easycl 编译器直接降级为写入错误槽并跳转/返回。
}

edk::edk_raw_cmd! {
    const_name: FN_TRY_BEGIN, entry_name: fn_try_begin, name: "尝试", eg: "TryBegin",
    explain: "结构化错误处理块：开启“尝试 ... 出错 ([错误]) ... 尝试结束”错误边界块；块内调用标记了“.属性 可错误, 真”的子程序若通过“返回错误”失败，会自动跳转到对应的“出错”分支处理。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_NULL, reserved: 0x0043,
    symbol: "krnln_TryBegin",
    args: [],
    fn: fn_try_begin_impl,
}

fn fn_try_begin_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {}

edk::edk_raw_cmd! {
    const_name: FN_TRY_CATCH, entry_name: fn_try_catch, name: "出错", eg: "TryCatch",
    explain: "错误捕获分支：位于“尝试 ... 尝试结束”块内，当尝试分支中发生可传播错误时转入本分支执行；可选参数用于接收捕获到的“错误信息”变量。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_NULL, reserved: 0x0044,
    symbol: "krnln_TryCatch",
    args: [edk::edk_arg!("错误", ERROR_INFO_DATA_TYPE, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR.raw()), "可选接收捕获错误信息的变量（类型为“错误信息”）。")],
    fn: fn_try_catch_impl,
}

fn fn_try_catch_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {}

edk::edk_raw_cmd! {
    const_name: FN_TRY_END, entry_name: fn_try_end, name: "_尝试结束", eg: "TryEnd",
    explain: "内部流程控制标记：结束 .尝试 ... .出错 ... .尝试结束 块。",
    category: 1, state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_NULL, reserved: 0x0045, symbol: "krnln_TryEnd",
    args: [],
    fn: fn_try_end_impl,
}

fn fn_try_end_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {}

edk::edk_raw_cmd! {
    const_name: FN_CONCURRENT_BEGIN, entry_name: fn_concurrent_begin, name: "并发", eg: "ConcurrentBegin",
    explain: "结构化并发流程控制块：开启“并发 ([超时毫秒]) ... 并发结束”并发域，块内彼此独立的子程序调用或异步调用将自动并发执行，并在块尾自动汇合所有结果；可选参数指定汇合超时时间（毫秒，<= 0 表示不限超时）。",
    category: 1, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_NULL, reserved: 0x0046,
    symbol: "krnln_ConcurrentBegin",
    args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::OPTIONAL, "可选并发汇合超时毫秒数（<= 0 表示不限超时）。")],
    fn: fn_concurrent_begin_impl,
}

fn fn_concurrent_begin_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {}

edk::edk_raw_cmd! {
    const_name: FN_CONCURRENT_END, entry_name: fn_concurrent_end, name: "_并发结束", eg: "ConcurrentEnd",
    explain: "内部流程控制标记：结束 .并发 ... .并发结束 块并汇合所有并发任务结果。",
    category: 1, state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_NULL, reserved: 0x0047, symbol: "krnln_ConcurrentEnd",
    args: [],
    fn: fn_concurrent_end_impl,
}

fn fn_concurrent_end_impl(_ret: *mut MDataInf, _args: &[MDataInf]) {}
