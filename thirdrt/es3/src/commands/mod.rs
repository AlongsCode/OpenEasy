//! 对象存储支持库命令表（槽位 0..=26，均为 `对象存储客户端` 成员方法）。

mod helpers;
mod query_cmds;
mod upload_cmds;

pub use query_cmds::*;
pub use upload_cmds::*;

// ============================================================================
// 命令导出表（严格对应 commands.tsv 槽位 0..=26）
// ============================================================================

pub const COMMANDS: [edk::CmdEntry; 27] = [
    ctor::CMD,                        // 0
    dtor::CMD,                        // 1
    copy::CMD,                        // 2
    configure::CMD,                   // 3
    create_bucket::CMD,               // 4
    async_create_bucket::CMD,         // 5
    put_bytes::CMD,                   // 6
    async_put_bytes::CMD,             // 7
    put_file::CMD,                    // 8
    async_put_file::CMD,              // 9
    multipart_upload_file::CMD,       // 10
    async_multipart_upload_file::CMD, // 11
    get_bytes::CMD,                   // 12
    async_get_bytes::CMD,             // 13
    get_file::CMD,                    // 14
    async_get_file::CMD,              // 15
    delete_object::CMD,               // 16
    async_delete_object::CMD,         // 17
    object_exists::CMD,               // 18
    async_object_exists::CMD,         // 19
    head_object::CMD,                 // 20
    async_head_object::CMD,           // 21
    list_objects::CMD,                // 22
    async_list_objects::CMD,          // 23
    presign_get_url::CMD,             // 24
    presign_put_url::CMD,             // 25
    get_last_error::CMD,              // 26
];
