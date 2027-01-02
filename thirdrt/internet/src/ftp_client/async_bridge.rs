//! `FtpClientInner` 的 `AsyncVTable` 异步任务桥接入口。

use std::sync::Arc;

use crate::runtime::{
    complete_async_error, complete_async_ok_json, complete_async_ok_void, tokio_rt,
};

use super::FtpClientInner;

impl FtpClientInner {
    pub fn connect_async(
        self: &Arc<Self>,
        host: String,
        user: String,
        pass: String,
        port: i32,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.连接", move |me| async move {
            me.connect_impl(host, user, pass, port).await
        })
    }

    pub fn download_file_async(
        self: &Arc<Self>,
        remote: String,
        local: String,
        ascii: bool,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.下载文件", move |me| async move {
            me.download_file_impl(remote, local, ascii).await
        })
    }

    pub fn upload_file_async(
        self: &Arc<Self>,
        local: String,
        remote: String,
        ascii: bool,
    ) -> i64 {
        self.spawn_void_task("FTP客户端.上传文件", move |me| async move {
            me.upload_file_impl(local, remote, ascii).await
        })
    }

    pub fn download_bytes_async(self: &Arc<Self>, remote: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.download_bytes_impl(remote, false).await {
                Ok(bytes) => unsafe { (avt.complete_bin)(tid, bytes.as_ptr(), bytes.len()) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.下载字节集") };
                }
            }
        });
        tid
    }

    pub fn upload_bytes_async(self: &Arc<Self>, data: Vec<u8>, remote: String) -> i64 {
        self.spawn_void_task("FTP客户端.上传字节集", move |me| async move {
            me.upload_bytes_impl(data, remote, false).await
        })
    }

    pub fn delete_file_async(self: &Arc<Self>, remote: String) -> i64 {
        self.spawn_void_task("FTP客户端.删除文件", move |me| async move {
            let r = remote.trim().to_string();
            if r.is_empty() {
                return Err((400, "远端文件路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("DELE {r}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn rename_async(self: &Arc<Self>, old_path: String, new_name: String) -> i64 {
        self.spawn_void_task("FTP客户端.重命名", move |me| async move {
            me.rename_impl(old_path, new_name).await
        })
    }

    pub fn create_dir_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.创建目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("MKD {d}"), &[257, 250]).await?;
            Ok(())
        })
    }

    pub fn remove_dir_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.删除目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("RMD {d}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn set_cwd_async(self: &Arc<Self>, dir: String) -> i64 {
        self.spawn_void_task("FTP客户端.置现行目录", move |me| async move {
            let d = dir.trim().to_string();
            if d.is_empty() {
                return Err((400, "目录路径不能为空".to_string()));
            }
            me.simple_cmd_impl(format!("CWD {d}"), &[250]).await?;
            Ok(())
        })
    }

    pub fn get_cwd_async(self: &Arc<Self>) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.pwd_impl().await {
                Ok(dir) => unsafe { (avt.complete_text_utf8)(tid, dir.as_ptr(), dir.len()) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.取现行目录") };
                }
            }
        });
        tid
    }

    pub fn list_json_async(self: &Arc<Self>, pattern: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.list_json_impl(pattern).await {
                Ok(val) => unsafe { complete_async_ok_json(avt, tid, &val) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.列目录JSON") };
                }
            }
        });
        tid
    }

    pub fn get_size_async(self: &Arc<Self>, remote: String) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.size_impl(remote).await {
                Ok(sz) => unsafe { (avt.complete_i64)(tid, sz) },
                Err((code, msg)) => {
                    me.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, "FTP客户端.取文件大小") };
                }
            }
        });
        tid
    }

    fn spawn_void_task<F, Fut>(self: &Arc<Self>, src: &'static str, work: F) -> i64
    where
        F: FnOnce(Arc<Self>) -> Fut + Send + 'static,
        Fut: std::future::Future<Output = Result<(), (i32, String)>> + Send + 'static,
    {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        let me_err = Arc::clone(self);
        tokio_rt().spawn(async move {
            match work(me).await {
                Ok(()) => unsafe { complete_async_ok_void(avt, tid) },
                Err((code, msg)) => {
                    me_err.set_last_error(&msg);
                    unsafe { complete_async_error(avt, tid, code, &msg, src) };
                }
            }
        });
        tid
    }
}
