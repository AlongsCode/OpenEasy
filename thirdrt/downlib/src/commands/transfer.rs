macro_rules! transfer_methods {
    ($wait:ident, $copy:ident, $owner:literal, $source:literal, $copy_name:literal,
     $wait_symbol:literal, $copy_symbol:literal) => {
        pub mod $wait {
            use edk::abi::*;
            edk::edk_raw_cmd! {
                name: "等待完成",
                eg: "WaitForCompletion",
                explain: "等待当前传输结束，返回最终文件的字节数，含已续传部分。未启动、停止或失败时返回错误。可多次等待，不影响原回调。",
                owner_type: $owner,
                state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()
                    | CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw()),
                ret: SDT_INT64,
                symbol: $wait_symbol,
                fn: implement,
            }

            fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
                crate::runtime::wait_task(ret, args, $source)
            }
        }

        pub mod $copy {
            use edk::abi::*;
            edk::edk_raw_cmd! {
                name: $copy_name,
                eg: "CopyTask",
                owner_type: $owner,
                state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw()
                    | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
                symbol: $copy_symbol,
                fn: crate::runtime::copy_task,
            }
        }
    };
}

transfer_methods!(wait_download, copy_download, 0, "下载对象.等待完成", "下载对象复制函数",
    "downlib_WaitDownload", "downlib_CopyDownload");
transfer_methods!(wait_upload, copy_upload, 1, "FTP上传对象.等待完成", "FTP上传对象复制函数",
    "downlib_WaitUpload", "downlib_CopyUpload");

pub mod free_upload {
    use edk::abi::*;
    edk::edk_raw_cmd! {
        name: "FTP上传对象析构函数",
        eg: "FreeUpload",
        owner_type: 1,
        state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw()
            | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        symbol: "downlib_FreeUpload",
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        unsafe { crate::runtime::run(39, ret, args) }
    }
}
