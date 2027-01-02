//! High-level MySQL support library runtime core.
//!
//! Mirrors the original `mysql_static.lib` (`mysql.obj`) semantics faithfully
//! while eliminating x64 pointer truncation, hardcoded struct sizes, buffer
//! overflows, and memory leaks.

mod datetime;
mod ddl;
mod handles;
mod operations;
mod raw_abi;
mod users;

pub use datetime::{
    date_from_ymd_hms, format_mysql_datetime, parse_mysql_date_field, ymd_hms_from_date,
};
pub use ddl::{
    build_change_table_sql, build_table_fields_sql, field_type_text, mysql_type_to_custom_type,
    FieldInfoAbi, FieldSpec, TableAlterAbi, TableAlterSpec,
};
pub use handles::get_debug_sql;
pub use operations::{
    affected_rows, begin, build_select_sql, build_write_bin_sql, close, commit, connect,
    create_db, create_index, delete, delete_db, drop_index, drop_table, fetch_field_len,
    field_index, field_name, free_result, get_client_info, get_error, get_server_info, insert,
    num_fields, num_rows, query, rollback, row_cauda, row_head, row_next, row_seek, row_tell,
    row_up, search_db, search_table, select, select_database, show_databases, show_table,
    shutdown, status, store_result, update, write_bin,
};
pub use raw_abi::{
    raw_change_table, raw_create_table, raw_fetch_field_type, raw_fetch_text, raw_field_is_null,
    raw_to_mysql_text,
};
pub use users::{change_user, create_user, delete_user, search_user, show_user};

#[cfg(test)]
mod tests {
    use super::handles::alloc_result_ptr;
    use super::*;
    use crate::proto::{ColumnDef, MysqlResult};

    #[test]
    fn ole_date_roundtrip_matches_original() {
        let cases = [
            (100, 1, 1, 0, 0, 0, -657434.0),
            (1899, 12, 29, 6, 0, 0, -1.25),
            (1899, 12, 30, 0, 0, 0, 0.0),
            (2000, 1, 1, 0, 0, 0, 36526.0),
            (
                2000,
                1,
                1,
                23,
                33,
                34,
                36526.0 + (23 * 3600 + 33 * 60 + 34) as f64 / 86400.0,
            ),
            (2024, 2, 29, 12, 0, 0, 45351.5),
            (
                2026,
                12,
                9,
                18,
                30,
                45,
                date_from_ymd_hms(2026, 12, 9, 18, 30, 45).unwrap(),
            ),
        ];
        for (y, m, d, hh, mm, ss, expected) in cases {
            let v = date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap();
            assert!(
                (v - expected).abs() < 1e-9,
                "date_from_ymd_hms mismatch: {v} vs {expected}"
            );
            let back = ymd_hms_from_date(v).unwrap();
            assert_eq!(back, (y, m, d, hh, mm, ss));
        }
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 10),
            "2026-12-9"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 11),
            "8:5:3"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 12),
            "2026-12-9 8:5:3"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 13),
            "2026"
        );
    }

    #[test]
    fn sql_builders_match_original() {
        assert_eq!(
            build_select_sql("users", "id,name", "id=1", "id DESC"),
            "select id,name from users where id=1 order by id DESC"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", None, Some(&[0xDE, 0xAD, 0x05])),
            "insert into t set blob_col = 0xdead05"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", Some("id=1"), None),
            "update t set blob_col=NULL where id=1"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", Some("id=1"), Some(&[])),
            "update t set blob_col='' where id=1"
        );
    }

    #[test]
    fn create_table_ddl_builder() {
        let specs = vec![
            FieldSpec {
                kind: 1,
                field_name: "id".into(),
                field_type: 3, // int
                allow_null: false,
                field_default: String::new(),
                increment: true,
                type_append: 2, // UNSIGNED
                content_append: String::new(),
                primary_key: String::new(),
                index: String::new(),
            },
            FieldSpec {
                kind: 1,
                field_name: "name".into(),
                field_type: 253, // varchar
                allow_null: true,
                field_default: "guest".into(),
                increment: false,
                type_append: 1, // max len
                content_append: "64".into(),
                primary_key: String::new(),
                index: String::new(),
            },
            FieldSpec {
                kind: 2,
                field_name: String::new(),
                field_type: 0,
                allow_null: false,
                field_default: String::new(),
                increment: false,
                type_append: 0,
                content_append: "idx_name".into(),
                primary_key: "id".into(),
                index: "name".into(),
            },
        ];
        let ddl = build_table_fields_sql(&specs).unwrap();
        assert_eq!(
            ddl,
            "id int UNSIGNED NOT NULL AUTO_INCREMENT, name varchar(64) DEFAULT 'guest', PRIMARY KEY (id), INDEX idx_name (name)"
        );
    }

    #[test]
    fn raw_pointer_handle_lifecycle_and_double_free_safety() {
        let rs = MysqlResult {
            fields: vec![ColumnDef {
                name: "id".into(),
                org_name: "id".into(),
                table: "t".into(),
                schema: "db".into(),
                charset: 45,
                column_length: 11,
                column_type: 3,
                flags: 0,
                decimals: 0,
            }],
            rows: vec![vec![Some(b"42".to_vec())]],
            cursor: 0,
        };
        let ptr_handle = alloc_result_ptr(rs);
        assert_ne!(ptr_handle.0, 0);
        assert_eq!(num_rows(ptr_handle), 1);
        assert_eq!(num_fields(ptr_handle), 1);
        assert_eq!(field_name(ptr_handle, 0).as_deref(), Some("id"));
        assert_eq!(fetch_field_len(ptr_handle, 0), 2);
        free_result(ptr_handle);
        // Double free and post-free queries are safe no-ops.
        free_result(ptr_handle);
        assert_eq!(num_rows(ptr_handle), 0);
        assert_eq!(fetch_field_len(ptr_handle, 0), -1);
    }
}
