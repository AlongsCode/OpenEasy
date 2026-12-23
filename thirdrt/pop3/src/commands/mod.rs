//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_attachment_info_fn_get_att_data;
pub mod class_attachment_info_fn_get_att_encode;
pub mod class_attachment_info_fn_get_att_filename;
pub mod class_attachment_info_fn_get_att_is_relate;
pub mod class_attachment_info_fn_get_att_name;
pub mod class_attachment_info_fn_get_att_size;
pub mod class_attachment_info_fn_get_att_type;
pub mod class_mail_info_fn_annex;
pub mod class_mail_info_fn_annex_number;
pub mod class_mail_info_fn_content;
pub mod class_mail_info_fn_get_date_time;
pub mod class_mail_info_fn_get_size;
pub mod class_mail_info_fn_get_subject;
pub mod class_mail_info_fn_mail_construct;
pub mod class_mail_info_fn_mail_copy_construct;
pub mod class_mail_info_fn_mail_destroy;
pub mod class_mail_info_fn_mail_get_addresser;
pub mod class_mail_info_fn_mail_get_html_content;
pub mod class_mail_info_fn_mail_get_reply_address;
pub mod class_mail_info_fn_mail_get_sender_name;
pub mod class_mail_info_fn_mail_ori_message;
pub mod fn_connect_server;
pub mod fn_delete_mail;
pub mod fn_dis_connect_server;
pub mod fn_get_error_msg;
pub mod fn_get_mail_info;
pub mod fn_get_mail_no;
pub mod fn_get_mail_top;
pub mod fn_get_one_mail_size;
pub mod fn_receive_mail;
pub mod fn_reset_mail;
pub mod fn_set_call_back;
pub mod fn_set_proxy_server;

pub const COMMANDS: [edk::CmdEntry; 33] = [
    class_mail_info_fn_mail_construct::CMD,
    class_mail_info_fn_mail_copy_construct::CMD,
    class_mail_info_fn_mail_destroy::CMD,
    class_mail_info_fn_mail_get_addresser::CMD,
    class_mail_info_fn_get_subject::CMD,
    class_mail_info_fn_get_date_time::CMD,
    class_mail_info_fn_get_size::CMD,
    class_mail_info_fn_content::CMD,
    class_mail_info_fn_annex_number::CMD,
    class_mail_info_fn_annex::CMD,
    fn_connect_server::CMD,
    fn_dis_connect_server::CMD,
    fn_get_mail_info::CMD,
    fn_get_one_mail_size::CMD,
    fn_receive_mail::CMD,
    fn_get_error_msg::CMD,
    class_attachment_info_fn_get_att_size::CMD,
    class_attachment_info_fn_get_att_type::CMD,
    class_attachment_info_fn_get_att_filename::CMD,
    class_attachment_info_fn_get_att_encode::CMD,
    class_attachment_info_fn_get_att_data::CMD,
    class_mail_info_fn_mail_get_sender_name::CMD,
    class_mail_info_fn_mail_get_reply_address::CMD,
    class_mail_info_fn_mail_ori_message::CMD,
    fn_delete_mail::CMD,
    fn_reset_mail::CMD,
    class_mail_info_fn_mail_get_html_content::CMD,
    class_attachment_info_fn_get_att_is_relate::CMD,
    class_attachment_info_fn_get_att_name::CMD,
    fn_get_mail_no::CMD,
    fn_get_mail_top::CMD,
    fn_set_call_back::CMD,
    fn_set_proxy_server::CMD,
];
