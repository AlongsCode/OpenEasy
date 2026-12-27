use std::collections::BTreeMap;
use std::fmt::Write;
use std::fs;
use std::path::Path;

// ERT 仅保留跨平台命令及现阶段编译器内建槽位，Win32 专属命令归 thirdrt/win32。
fn ert_command(slot: usize, owner: &str) -> bool {
    match owner {
        "51" | "52" | "53" => true,
        "-" => matches!(
            slot,
            0..=137 | 139..=176 | 194 | 197..=199 | 201..=203 | 205..=206
            | 335..=411 | 415 | 417..=421 | 433..=435 | 445..=446 | 559..=568
            | 570 | 572 | 577..=581 | 620 | 625 | 629..=633 | 638..=642 | 648
            | 656 | 658..=693 | 738 | 743..=757 | 769..=771 | 802..=810
        ),
        _ => false,
    }
}

/// 根据 commands.tsv 生成有序 COMMANDS 表、各类型成员槽位及 provider 符号重命名文件。
pub fn generate(manifest_dir: &Path, out: &Path) {
    println!("cargo:rerun-if-changed=commands.tsv");
    let manifest = fs::read_to_string(manifest_dir.join("commands.tsv")).expect("read commands.tsv");
    let ert = std::env::var_os("CARGO_FEATURE_ERT").is_some();
    let win32 = std::env::var_os("CARGO_FEATURE_WIN32_PROVIDER").is_some();
    let provider = if ert { Some("ert") } else if win32 { Some("win32") } else { None };
    if provider.is_some() {
        fs::create_dir_all(out.join("commands")).expect("create command source directory");
    }

    let mut entries = Vec::new();
    let mut members = BTreeMap::<i32, Vec<usize>>::new();
    let mut file_syms = BTreeMap::<String, Vec<(usize, String)>>::new();

    for (slot, row) in manifest.lines().skip(1).enumerate() {
        let fields: Vec<_> = row.split('\t').collect();
        assert_eq!(fields.len(), 6, "commands.tsv: six columns required at slot {slot}");
        assert_eq!(fields[0].parse::<usize>(), Ok(slot), "missing or reordered command {slot}");
        let common = ert_command(slot, fields[5]);
        if (ert && !common) || (win32 && common) {
            entries.push("crate::reserved::RESERVED_COMMAND".to_owned());
            continue;
        }
        let (rel_path, const_ident) = fields[4]
            .split_once("::")
            .expect("commands.tsv: expected path::CONST");
        let module = Path::new(rel_path).file_stem().unwrap().to_str().unwrap();
        file_syms
            .entry(rel_path.to_owned())
            .or_default()
            .push((slot, fields[3].to_owned()));
        entries.push(format!("{module}::{const_ident}"));

        if fields[5] != "-" {
            let type_ids: Vec<i32> = fields[5].split(',').map(|s| s.parse().unwrap()).collect();
            for id in &type_ids {
                let slots = members.entry(*id).or_default();
                assert_ne!(slots.last(), Some(&slot), "duplicate membership at slot {slot}");
                slots.push(slot);
            }
        }
    }

    let mut modules = String::new();
    for (rel_path, syms) in &file_syms {
        let path = Path::new(rel_path);
        let module = path.file_stem().unwrap().to_str().unwrap();
        let mut source = manifest_dir.join(path);
        if let Some(stem) = provider {
            println!("cargo:rerun-if-changed={}", source.display());
            let mut body = fs::read_to_string(&source).expect("read command group");
            for (slot, sym) in syms {
                let old = format!("{sym:?}");
                let new = old.replacen("krnln_", &format!("{stem}_"), 1);
                assert_eq!(body.matches(&old).count(), 1, "command symbol mismatch at slot {slot}");
                body = body.replace(&old, &new);
            }
            source = out.join("commands").join(path.file_name().unwrap());
            fs::write(&source, body).expect("write provider command group");
        }
        writeln!(modules, "#[path = {source:?}] pub mod {module};").unwrap();
    }

    writeln!(
        modules,
        "pub const COMMANDS: [edk::CmdEntry; {}] = [{}];",
        entries.len(),
        entries.join(",\n")
    )
    .unwrap();
    modules.push_str("pub(crate) const fn member_slots(id: i32) -> &'static [i32] { match id {\n");
    for (id, slots) in members {
        writeln!(modules, "{id} => &{slots:?},").unwrap();
    }
    modules.push_str("_ => &[], } }\n");
    fs::write(out.join("commands.rs"), modules).expect("write command registry");
}
