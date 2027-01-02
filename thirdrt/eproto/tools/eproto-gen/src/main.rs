//! `eproto-gen`：零外部依赖的 `.proto → .ez / .ec` 代码生成器 CLI。
//!
//! 用法：
//! `eproto-gen --input <a.proto> --out-dir <dir> [--format ez|ec] [--easycl <path>]`

mod ast;
mod codegen;
mod lexer;
mod parser;

use std::collections::HashSet;
use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Command, ExitCode};

use ast::ProtoFile;
use codegen::{generate_ez, GeneratedOutput};
use parser::parse_proto;

#[derive(Clone, Debug, PartialEq, Eq)]
enum OutputFormat {
    Ez,
    Ec,
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct CliArgs {
    input: PathBuf,
    out_dir: PathBuf,
    format: OutputFormat,
    easycl: Option<PathBuf>,
}

fn print_usage() {
    eprintln!(
        "eproto-gen v{}\n用法:\n  eproto-gen --input <file.proto> --out-dir <dir> [--format ez|ec] [--easycl <path>]",
        env!("CARGO_PKG_VERSION")
    );
}

fn parse_cli_args<I: IntoIterator<Item = String>>(iter: I) -> Result<Option<CliArgs>, String> {
    let args: Vec<String> = iter.into_iter().collect();
    let mut input: Option<PathBuf> = None;
    let mut out_dir: Option<PathBuf> = None;
    let mut format = OutputFormat::Ez;
    let mut easycl: Option<PathBuf> = None;

    let mut i = 1usize;
    while i < args.len() {
        match args[i].as_str() {
            "-h" | "--help" => {
                print_usage();
                return Ok(None);
            }
            "-V" | "--version" => {
                println!("eproto-gen {}", env!("CARGO_PKG_VERSION"));
                return Ok(None);
            }
            "--input" | "--in" | "-i" => {
                i += 1;
                let v = args
                    .get(i)
                    .ok_or_else(|| "参数 --input 缺少文件路径".to_string())?;
                input = Some(PathBuf::from(v));
            }
            "--out-dir" | "--out" | "-o" => {
                i += 1;
                let v = args
                    .get(i)
                    .ok_or_else(|| "参数 --out-dir 缺少输出目录".to_string())?;
                if !v.trim().is_empty() {
                    out_dir = Some(PathBuf::from(v));
                }
            }
            "--format" | "-f" => {
                i += 1;
                let v = args
                    .get(i)
                    .ok_or_else(|| "参数 --format 缺少取值 (ez|ec)".to_string())?;
                format = match v.to_ascii_lowercase().as_str() {
                    "ez" => OutputFormat::Ez,
                    "ec" => OutputFormat::Ec,
                    other => return Err(format!("不支持的 --format 取值: {other}（仅支持 ez 或 ec）")),
                };
            }
            "--easycl" => {
                i += 1;
                let v = args
                    .get(i)
                    .ok_or_else(|| "参数 --easycl 缺少编译器路径".to_string())?;
                easycl = Some(PathBuf::from(v));
            }
            other => {
                return Err(format!("未知命令行参数: {other}"));
            }
        }
        i += 1;
    }

    let input = input.ok_or_else(|| "缺少必填参数 --input <file.proto>".to_string())?;
    let out_dir = out_dir.unwrap_or_else(|| {
        input
            .parent()
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."))
    });
    Ok(Some(CliArgs {
        input,
        out_dir,
        format,
        easycl,
    }))
}

/// 加载 `.proto` 并在同目录下尝试递归合并存在的本地 `import` 类型与枚举定义。
fn load_proto_with_local_imports(
    path: &Path,
    visited: &mut HashSet<PathBuf>,
) -> Result<ProtoFile, String> {
    let canonical = fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf());
    visited.insert(canonical.clone());

    let src = fs::read_to_string(path)
        .map_err(|e| format!("无法读取 proto 文件 {}: {e}", path.display()))?;
    let mut main_file = parse_proto(&src)?;

    let base_dir = path.parent().unwrap_or_else(|| Path::new("."));
    let imports = main_file.imports.clone();
    let mut imported_msgs = Vec::new();
    let mut imported_enums = Vec::new();
    for imp in imports {
        let candidate = base_dir.join(&imp);
        if candidate.is_file() {
            let imp_canon = fs::canonicalize(&candidate).unwrap_or_else(|_| candidate.clone());
            if visited.contains(&imp_canon) {
                continue;
            }
            if let Ok(sub) = load_proto_with_local_imports(&candidate, visited) {
                imported_enums.extend(sub.enums);
                imported_msgs.extend(sub.messages);
            }
        }
    }
    if !imported_enums.is_empty() {
        imported_enums.extend(main_file.enums);
        main_file.enums = imported_enums;
    }
    if !imported_msgs.is_empty() {
        imported_msgs.extend(main_file.messages);
        main_file.messages = imported_msgs;
    }
    Ok(main_file)
}

fn write_generated_files(
    stem: &str,
    out_dir: &Path,
    gen: &GeneratedOutput,
) -> Result<Vec<PathBuf>, String> {
    fs::create_dir_all(out_dir)
        .map_err(|e| format!("无法创建输出目录 {}: {e}", out_dir.display()))?;
    let mut written = Vec::new();
    if let Some(ref content) = gen.type_ez {
        let p = out_dir.join(format!("{stem}.type.ez"));
        fs::write(&p, content).map_err(|e| format!("写入 {} 失败: {e}", p.display()))?;
        written.push(p);
    }
    if let Some(ref content) = gen.const_ez {
        let p = out_dir.join(format!("{stem}.const.ez"));
        fs::write(&p, content).map_err(|e| format!("写入 {} 失败: {e}", p.display()))?;
        written.push(p);
    }
    if let Some(ref content) = gen.service_ez {
        let p = out_dir.join(format!("{stem}_service.ez"));
        fs::write(&p, content).map_err(|e| format!("写入 {} 失败: {e}", p.display()))?;
        written.push(p);
    }
    Ok(written)
}

fn compile_to_ec(
    stem: &str,
    out_dir: &Path,
    ez_files: &[PathBuf],
    easycl: Option<&Path>,
) -> Result<PathBuf, String> {
    let compiler = easycl
        .map(Path::to_path_buf)
        .unwrap_or_else(|| PathBuf::from(if cfg!(windows) { "easycl.exe" } else { "easycl" }));
    let tmp_dir = out_dir.join(format!(".eproto_ec_{stem}"));
    let src_dir = tmp_dir.join("src");
    fs::create_dir_all(&src_dir)
        .map_err(|e| format!("创建临时模块工程目录失败: {e}"))?;

    for f in ez_files {
        if let Some(fname) = f.file_name() {
            fs::copy(f, src_dir.join(fname))
                .map_err(|e| format!("复制 {} 到临时工程失败: {e}", f.display()))?;
        }
    }

    let target_kind = if cfg!(windows) {
        "WinModule"
    } else {
        "LinuxModule"
    };
    let eproj_path = tmp_dir.join(format!("{stem}.eproj"));
    let eproj_json = format!(
        "{{\n  \"standard\": \"easy\",\n  \"name\": \"{stem}\",\n  \"version\": \"1.0.0.0\",\n  \"target\": \"{target_kind}\",\n  \"sourceDir\": \"src\",\n  \"libraries\": [\n    {{ \"stem\": \"ert\", \"minVersion\": \"1.0\" }},\n    {{ \"stem\": \"eproto\", \"minVersion\": \"1.0\" }}\n  ]\n}}\n"
    );
    fs::write(&eproj_path, eproj_json)
        .map_err(|e| format!("写入临时工程清单失败: {e}"))?;

    let ec_out = out_dir.join(format!("{stem}.ec"));
    let output = Command::new(&compiler)
        .arg(&eproj_path)
        .arg("-o")
        .arg(&ec_out)
        .output()
        .map_err(|e| format!("无法调用 easycl ({}): {e}", compiler.display()))?;

    let _ = fs::remove_dir_all(&tmp_dir);

    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        let stdout = String::from_utf8_lossy(&output.stdout);
        return Err(format!(
            "easycl 编译 .ec 失败 (exit={:?}): {}{}",
            output.status.code(),
            stderr.trim(),
            if stdout.trim().is_empty() {
                String::new()
            } else {
                format!("\n{}", stdout.trim())
            }
        ));
    }
    Ok(ec_out)
}

fn run() -> Result<(), String> {
    let Some(cli) = parse_cli_args(env::args())? else {
        return Ok(());
    };
    let stem = cli
        .input
        .file_stem()
        .and_then(|s| s.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or("proto");

    let mut visited = HashSet::new();
    let proto = load_proto_with_local_imports(&cli.input, &mut visited)?;
    let generated = generate_ez(&proto);
    let written = write_generated_files(stem, &cli.out_dir, &generated)?;

    for p in &written {
        println!("generated: {}", p.display());
    }

    if cli.format == OutputFormat::Ec {
        let ec = compile_to_ec(stem, &cli.out_dir, &written, cli.easycl.as_deref())?;
        println!("compiled: {}", ec.display());
    }
    Ok(())
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("eproto-gen 错误: {e}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const COMPLEX_PROTO: &str = r#"
// 顶部单行注释
syntax = "proto3";
package shop.order.v1;

import "google/protobuf/timestamp.proto";
option go_package = "example.com/shop/order/v1;orderv1";

/* 多行块注释
   包含各种符号 { } [ ] ; = "hello"
*/
enum OrderStatus {
    option allow_alias = true;
    ORDER_STATUS_UNSPECIFIED = 0;
    ORDER_STATUS_PENDING = 1;
    ORDER_STATUS_PAID = 2 [deprecated = true];
    ORDER_STATUS_SUCCESS = 2;
}

message Order {
    // 嵌套枚举与嵌套消息
    enum Priority {
        LOW = 0;
        HIGH = 1;
    }

    message LineItem {
        string sku = 1;
        uint32 qty = 2;
        double unit_price = 3;
        sint32 discount = 4;
    }

    sint64 order_id = 1;
    string customer_name = 2;
    OrderStatus status = 3;
    Priority priority = 4;
    fixed32 crc32 = 5;
    sfixed64 created_ns = 6;
    float tax_rate = 7;
    bool is_vip = 8;
    bytes raw_payload = 9;
    repeated int32 scores = 10 [packed = true];
    repeated LineItem items = 11;
    map<string, int64> metadata = 12;

    oneof payment_method {
        string alipay_account = 20;
        uint64 bank_card_no = 21;
    }

    reserved 100, 101 to 105;
    reserved "legacy_field";
}

message GetOrderRequest {
    sint64 order_id = 1;
}

message GetOrderResponse {
    Order order = 1;
    int32 error_code = 2;
}

service OrderService {
    // 一元 RPC
    rpc GetOrder (GetOrderRequest) returns (GetOrderResponse);
    // 服务端流式 RPC（含选项体）
    rpc WatchOrders (GetOrderRequest) returns (stream GetOrderResponse) {
        option deprecated = false;
    }
}
"#;

    #[test]
    fn parse_and_generate_complex_proto3() {
        let proto = parse_proto(COMPLEX_PROTO).expect("complex proto should parse cleanly");
        assert_eq!(proto.syntax, "proto3");
        assert_eq!(proto.package, "shop.order.v1");
        assert_eq!(proto.imports, vec!["google/protobuf/timestamp.proto"]);
        assert_eq!(proto.enums.len(), 1);
        assert_eq!(proto.messages.len(), 3);
        assert_eq!(proto.services.len(), 1);
        assert_eq!(proto.services[0].rpcs.len(), 2);
        assert!(proto.services[0].rpcs[1].resp_stream);

        let gen = generate_ez(&proto);
        let type_ez = gen.type_ez.expect("should emit .type.ez");
        let const_ez = gen.const_ez.expect("should emit .const.ez");
        let svc_ez = gen.service_ez.expect("should emit _service.ez");

        // 检查 .type.ez 关键生成规范
        assert!(type_ez.starts_with(".版本 2\n"));
        assert!(type_ez.contains(".数据类型 Order_LineItem, 公开, Protobuf 消息: shop.order.v1.Order.LineItem"));
        assert!(type_ez.contains(".数据类型 Order, 公开, Protobuf 消息: shop.order.v1.Order"));
        assert!(type_ez.contains("    .属性 PB包名, shop.order.v1"));
        assert!(type_ez.contains("    .成员 order_id, 长整数型, , , sint64 order_id = 1"));
        assert!(type_ez.contains("        .属性 字段号, 1"));
        assert!(type_ez.contains("        .属性 PB类型, sint64"));
        assert!(type_ez.contains("    .成员 crc32, 无符号整数型, , , fixed32 crc32 = 5"));
        assert!(type_ez.contains("        .属性 PB类型, fixed32"));
        assert!(type_ez.contains("    .成员 created_ns, 长整数型, , , sfixed64 created_ns = 6"));
        assert!(type_ez.contains("        .属性 PB类型, sfixed64"));
        assert!(type_ez.contains("    .成员 tax_rate, 小数型, , , float tax_rate = 7"));
        assert!(type_ez.contains("    .成员 is_vip, 逻辑型, , , bool is_vip = 8"));
        assert!(type_ez.contains("    .成员 raw_payload, 字节集, , , bytes raw_payload = 9"));
        assert!(type_ez.contains("    .成员 scores, 整数型, , \"0\", repeated int32 scores = 10"));
        assert!(type_ez.contains("    .成员 items, Order_LineItem, , \"0\", repeated LineItem items = 11"));
        // map<string, int64> 自动生成辅助 Entry 结构 + 数组成员
        assert!(type_ez.contains(".数据类型 Order_MetadataEntry, 公开"));
        assert!(type_ez.contains("    .成员 metadata, Order_MetadataEntry, , \"0\", map<string, int64> metadata = 12"));
        // 嵌套枚举映射为整数型
        assert!(type_ez.contains("    .成员 priority, 整数型, , , Priority priority = 4; enum Order_Priority"));
        // oneof 成员
        assert!(type_ez.contains("    .成员 bank_card_no, 无符号长整数型, , , uint64 bank_card_no = 21; oneof payment_method"));

        // 检查 .const.ez
        assert!(const_ez.contains(".常量 OrderStatus_ORDER_STATUS_PAID, 2, 公开"));
        assert!(const_ez.contains(".常量 Order_Priority_HIGH, 1, 公开"));

        // 检查 _service.ez
        assert!(svc_ez.contains(".程序集 OrderService, , 公开"));
        assert!(svc_ez.contains("    .属性 gRPC服务, shop.order.v1.OrderService"));
        assert!(svc_ez.contains(".子程序 GetOrder, GetOrderResponse, 公开"));
        assert!(svc_ez.contains("    .属性 gRPC方法, GetOrder"));
        assert!(svc_ez.contains("    .属性 异步, 真"));
        assert!(svc_ez.contains(".参数 请求, GetOrderRequest"));
        assert!(svc_ez.contains(".子程序 WatchOrders, GetOrderResponse, 公开"));
    }

    #[test]
    fn parse_proto2_with_required_optional_and_local_import() {
        let dir = env::temp_dir().join(format!("eproto_gen_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();

        let common_proto = dir.join("common.proto");
        fs::write(
            &common_proto,
            r#"
            syntax = "proto2";
            package demo;
            message Meta {
                required int32 version = 1;
                optional string trace_id = 2;
            }
            "#,
        )
        .unwrap();

        let main_proto = dir.join("api.proto");
        fs::write(
            &main_proto,
            r#"
            syntax = "proto2";
            package demo;
            import "common.proto";
            import "missing_external.proto";
            message Envelope {
                required Meta meta = 1;
                optional bytes body = 2;
            }
            "#,
        )
        .unwrap();

        let mut visited = HashSet::new();
        let merged = load_proto_with_local_imports(&main_proto, &mut visited).unwrap();
        let gen = generate_ez(&merged);
        let out_dir = dir.join("out");
        let files = write_generated_files("api", &out_dir, &gen).unwrap();
        assert_eq!(files.len(), 1);
        let text = fs::read_to_string(&files[0]).unwrap();
        assert!(text.contains(".数据类型 Meta, 公开"));
        assert!(text.contains(".数据类型 Envelope, 公开"));
        assert!(text.contains(".成员 meta, Meta, , , Meta meta = 1"));

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn cli_arg_parsing_works() {
        let parsed = parse_cli_args([
            "eproto-gen".into(),
            "--input".into(),
            "a.proto".into(),
            "--out-dir".into(),
            "out".into(),
            "--format".into(),
            "ec".into(),
            "--easycl".into(),
            "bin/easycl.exe".into(),
        ])
        .unwrap()
        .unwrap();
        assert_eq!(parsed.input, PathBuf::from("a.proto"));
        assert_eq!(parsed.out_dir, PathBuf::from("out"));
        assert_eq!(parsed.format, OutputFormat::Ec);
        assert_eq!(parsed.easycl, Some(PathBuf::from("bin/easycl.exe")));

        assert!(parse_cli_args(["eproto-gen".into()]).is_err());
        assert!(parse_cli_args([
            "eproto-gen".into(),
            "--input".into(),
            "a.proto".into(),
            "--format".into(),
            "invalid".into(),
        ])
        .is_err());
    }

    #[test]
    fn lexer_and_parser_edge_cases() {
        // 相邻字符串合并、十六进制与负枚举值、无 package、多行注释
        let proto = parse_proto(
            r#"
            syntax = "pro" "to3";
            enum Code {
                OK = 0;
                HEX = 0x10;
                NEG = -1;
            }
            message Empty {}
            "#,
        )
        .expect("should parse edge cases");
        assert_eq!(proto.syntax, "proto3");
        assert_eq!(proto.enums[0].values[1].number, 16);
        assert_eq!(proto.enums[0].values[2].number, -1);

        // 未闭合注释与未闭合字符串必须报错
        assert!(parse_proto("/* unclosed comment").is_err());
        assert!(parse_proto("syntax = \"unclosed;").is_err());
    }
}
