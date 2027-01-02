//! Pure-std `mobile_core.json` and `mobile_stdlib.json` runtime command specification loader.

use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

use crate::json::{parse_json, JsonValue};
use crate::span::Target;

/// Metadata for a single mobile runtime command loaded from `mobile_core.json`.
#[derive(Debug, Clone)]
pub struct CommandSpec {
    pub command: String,
    /// Optional legacy or synonym command aliases.
    pub aliases: Vec<String>,
    /// Short qualified Android symbol, e.g. `EMath.四舍五入` or `E毛玻璃卡片`.
    pub android_symbol: Option<String>,
    /// Short qualified HarmonyOS symbol, e.g. `EMath.四舍五入` or `MiniErtNapi.原生体态评分`.
    pub harmony_symbol: Option<String>,
    pub platforms: Vec<Target>,
    pub notes: Option<String>,
}

impl CommandSpec {
    pub fn supports(&self, target: Target) -> bool {
        self.platforms.contains(&target)
    }

    pub fn is_platform_exclusive(&self) -> bool {
        self.platforms.len() == 1
    }
}

/// Default cross-platform native EDK libraries routed via MiniERT.
const DEFAULT_NATIVE_EDK_DELEGATED: [&str; 8] = [
    "internet", "esql", "sqlite3", "eonnx", "eproto", "es3", "emq", "eobs",
];

/// Loaded runtime command specification used for both semantic checking and code generation.
#[derive(Debug, Clone)]
pub struct CoreSpec {
    pub commands: Vec<CommandSpec>,
    pub native_edk_delegated: HashMap<String, Vec<Target>>,
    by_command: HashMap<String, usize>,
    by_android_qualified: HashMap<String, usize>,
    by_harmony_qualified: HashMap<String, usize>,
    by_bare_method: HashMap<String, usize>,
}

impl CoreSpec {
    /// Load and parse a `mobile_core.json` specification file from disk, and merge
    /// a sibling `mobile_stdlib.json` next to it when present.
    pub fn load_from_file(path: &Path) -> Result<Self, String> {
        let raw = fs::read_to_string(path)
            .map_err(|e| format!("无法读取支持库规范文件 '{}': {e}", path.display()))?;
        let mut spec = Self::parse_json(&raw)
            .map_err(|e| format!("解析规范文件 '{}' 失败: {e}", path.display()))?;
        let sibling_stdlib = path.with_file_name("mobile_stdlib.json");
        if sibling_stdlib != path && sibling_stdlib.is_file() {
            let stdlib_raw = fs::read_to_string(&sibling_stdlib).map_err(|e| {
                format!(
                    "无法读取标准库规范文件 '{}': {e}",
                    sibling_stdlib.display()
                )
            })?;
            spec.merge_stdlib_json(&stdlib_raw).map_err(|e| {
                format!(
                    "解析标准库规范文件 '{}' 失败: {e}",
                    sibling_stdlib.display()
                )
            })?;
        }
        Ok(spec)
    }

    /// Auto-discover `mobile_core.json` relative to an input project/source path or current directory.
    pub fn discover(input_path: Option<&Path>) -> Option<PathBuf> {
        let mut roots: Vec<PathBuf> = Vec::new();
        if let Some(p) = input_path {
            if let Ok(canon) = p.canonicalize() {
                if let Some(parent) = canon.parent() {
                    roots.push(parent.to_path_buf());
                }
            } else if let Some(parent) = p.parent() {
                roots.push(parent.to_path_buf());
            }
        }
        if let Ok(cwd) = std::env::current_dir() {
            roots.push(cwd);
        }

        for root in roots {
            let mut cur = Some(root.as_path());
            for _ in 0..6 {
                let Some(dir) = cur else { break };
                for rel in ["spec/mobile_core.json", "mobile_rt/spec/mobile_core.json"] {
                    let candidate = dir.join(rel);
                    if candidate.is_file() {
                        return Some(candidate);
                    }
                }
                cur = dir.parent();
            }
        }
        None
    }

    /// Parse `mobile_core.json` content using the shared pure-std JSON parser.
    pub fn parse_json(json_text: &str) -> Result<Self, String> {
        let root = parse_json(json_text)?;
        let root_obj = root
            .as_object()
            .ok_or_else(|| "mobile_core.json 根节点必须是 JSON 对象".to_string())?;
        let modules = root_obj
            .get("modules")
            .and_then(JsonValue::as_array)
            .ok_or_else(|| "mobile_core.json 缺少 'modules' 数组".to_string())?;

        let commands = extract_commands_from_modules(modules);
        let mut spec = Self::from_commands(commands);
        if let Some(edk_val) = root_obj.get("nativeEdkDelegated") {
            merge_native_edk_delegated(&mut spec.native_edk_delegated, edk_val);
        }
        Ok(spec)
    }

    /// Merge commands and `nativeEdkDelegated` declarations from a sibling `mobile_stdlib.json`.
    pub fn merge_stdlib_json(&mut self, json_text: &str) -> Result<(), String> {
        let root = parse_json(json_text)?;
        let root_obj = root
            .as_object()
            .ok_or_else(|| "mobile_stdlib.json 根节点必须是 JSON 对象".to_string())?;
        if let Some(modules) = root_obj.get("modules").and_then(JsonValue::as_array) {
            let extra = extract_commands_from_modules(modules);
            if !extra.is_empty() {
                let mut combined = self.commands.clone();
                combined.extend(extra);
                let delegated = self.native_edk_delegated.clone();
                *self = Self::from_commands(combined);
                self.native_edk_delegated = delegated;
            }
        }
        if let Some(edk_val) = root_obj.get("nativeEdkDelegated") {
            merge_native_edk_delegated(&mut self.native_edk_delegated, edk_val);
        }
        Ok(())
    }

    /// Returns true if `lib` is a cross-platform native EDK library routed via MiniERT.
    pub fn is_native_edk_delegated(&self, lib: &str) -> bool {
        self.native_edk_platforms(lib).is_some()
    }

    /// Look up supported mobile targets for a `nativeEdkDelegated` library name (case-insensitive).
    pub fn native_edk_platforms(&self, lib: &str) -> Option<&[Target]> {
        let key = lib.trim().to_ascii_lowercase();
        self.native_edk_delegated.get(&key).map(Vec::as_slice)
    }

    /// Built-in default core command table used when no external `mobile_core.json` file is provided.
    pub fn builtin_fallback() -> Self {
        let mut cmds = Vec::new();
        let both = vec![Target::Android, Target::Harmony];
        let android_only = vec![Target::Android];
        let harmony_only = vec![Target::Harmony];

        let mut add = |cmd: &str, owner_a: Option<&str>, owner_h: Option<&str>, plats: &[Target]| {
            let method = cmd.rsplit('.').next().unwrap_or(cmd);
            cmds.push(CommandSpec {
                command: cmd.to_string(),
                aliases: Vec::new(),
                android_symbol: owner_a.map(|o| format!("{o}.{method}")),
                harmony_symbol: owner_h.map(|o| format!("{o}.{method}")),
                platforms: plats.to_vec(),
                notes: None,
            });
        };

        for c in [
            "取绝对值", "四舍五入", "求次方", "求平方根", "取随机数", "取整", "绝对取整",
            "夹紧", "位与", "位或", "位异或", "位取反", "取十六进制文本", "数值到金额",
        ] {
            add(c, Some("EMath"), Some("EMath"), &both);
        }
        for c in [
            "取文本长度", "取文本左边", "取文本右边", "取文本中间", "寻找文本", "倒找文本",
            "分割文本", "合并文本", "子文本替换", "删首空", "删尾空", "删首尾空", "删全部空",
            "到大写", "到小写", "取重复文本", "是否包含", "是否前缀", "是否后缀", "正则匹配",
            "正则提取全部",
        ] {
            add(c, Some("EText"), Some("EText"), &both);
        }
        for c in [
            "到字节集", "字节集到文本", "取字节集长度", "取字节集左边", "取字节集右边",
            "取字节集中间", "寻找字节集", "子字节集替换", "拼接字节集", "Base64编码",
            "Base64解码", "Hex编码", "Hex解码", "取SHA256",
        ] {
            add(c, Some("EBytes"), Some("EBytes"), &both);
        }
        add("取MD5", Some("EBytes"), None, &android_only);
        add("取SHA256字节集", None, Some("EBytes"), &harmony_only);

        for c in [
            "取现行时间戳", "取现行毫秒时间戳", "时间到文本", "文本到时间", "文本到时间或空",
            "增减天数", "增减小时", "取时间间隔秒", "取星期几", "是否同一天",
        ] {
            add(c, Some("EDateTime"), Some("EDateTime"), &both);
        }
        for c in ["启动异步", "延时", "启动IO异步", "切回主线程"] {
            add(c, Some("EAsync"), Some("EAsync"), &both);
        }
        for c in [
            "ESystem.取屏幕宽高Dp", "ESystem.震动反馈", "ESystem.复制剪贴板",
            "ESystem.读剪贴板", "ESystem.分享文本", "ESystem.轻提示",
            "ESystem.取应用版本名", "ESystem.取设备型号",
        ] {
            add(c, Some("ESystem"), Some("ESystem"), &both);
        }
        for c in [
            "取内核版本", "运行ABI自检", "取内存统计", "原生SHA256", "原生体态评分",
        ] {
            add(c, Some("MiniErtNative"), Some("MiniErtNapi"), &both);
        }
        add("绑定原生模块", None, Some("MiniErtNapi"), &harmony_only);
        add("E本地配置.打开", None, Some("E本地配置"), &harmony_only);
        add("E水平仪传感器.监听流", Some("E水平仪传感器"), None, &android_only);

        Self::from_commands(cmds)
    }

    fn from_commands(commands: Vec<CommandSpec>) -> Self {
        let mut by_command = HashMap::new();
        let mut by_android_qualified = HashMap::new();
        let mut by_harmony_qualified = HashMap::new();
        let mut bare_counts: HashMap<String, usize> = HashMap::new();
        let mut bare_first: HashMap<String, usize> = HashMap::new();

        for (idx, cmd) in commands.iter().enumerate() {
            by_command.insert(cmd.command.clone(), idx);
            for alias in &cmd.aliases {
                by_command.entry(alias.clone()).or_insert(idx);
            }
            if let Some(ref a) = cmd.android_symbol {
                by_android_qualified.insert(a.clone(), idx);
            }
            if let Some(ref h) = cmd.harmony_symbol {
                by_harmony_qualified.insert(h.clone(), idx);
            }
            let bare = cmd.command.rsplit('.').next().unwrap_or(&cmd.command);
            *bare_counts.entry(bare.to_string()).or_insert(0) += 1;
            bare_first.entry(bare.to_string()).or_insert(idx);
        }

        let mut by_bare_method = HashMap::new();
        for (bare, count) in bare_counts {
            if count == 1 {
                if let Some(&idx) = bare_first.get(&bare) {
                    by_bare_method.insert(bare, idx);
                }
            }
        }

        let mut native_edk_delegated = HashMap::new();
        for lib in DEFAULT_NATIVE_EDK_DELEGATED {
            native_edk_delegated.insert(lib.to_string(), vec![Target::Android, Target::Harmony]);
        }

        Self {
            commands,
            native_edk_delegated,
            by_command,
            by_android_qualified,
            by_harmony_qualified,
            by_bare_method,
        }
    }

    /// Resolve an unqualified core command (e.g. `四舍五入`, `原生体态评分`, `轻提示`)
    /// to `(owner_class, method_name)` for the requested target platform.
    pub fn resolve_unqualified(&self, name: &str, target: Target) -> Option<(&str, &str)> {
        let idx = self
            .by_command
            .get(name)
            .or_else(|| self.by_bare_method.get(name))
            .copied()?;
        let spec = &self.commands[idx];
        let sym = match target {
            Target::Android => spec.android_symbol.as_deref()?,
            Target::Harmony => spec.harmony_symbol.as_deref()?,
        };
        let (owner, method) = sym.split_once('.')?;
        if matches!(
            owner,
            "EMath"
                | "EText"
                | "EBytes"
                | "EDateTime"
                | "EAsync"
                | "ESystem"
                | "E文件"
                | "MiniErtNative"
                | "MiniErtNapi"
        ) {
            Some((owner, method))
        } else {
            None
        }
    }

    /// Look up a command specification for platform-exclusivity checking.
    pub fn lookup_call(&self, owner: Option<&str>, method: &str) -> Option<&CommandSpec> {
        if let Some(own) = owner {
            let qualified = format!("{own}.{method}");
            if let Some(&idx) = self.by_command.get(&qualified) {
                return Some(&self.commands[idx]);
            }
            if let Some(&idx) = self.by_android_qualified.get(&qualified) {
                return Some(&self.commands[idx]);
            }
            if let Some(&idx) = self.by_harmony_qualified.get(&qualified) {
                return Some(&self.commands[idx]);
            }
            if own == "MiniErtNative" || own == "MiniErtNapi" {
                if let Some(&idx) = self.by_command.get(method) {
                    return Some(&self.commands[idx]);
                }
            }
            return None;
        }

        if let Some(&idx) = self.by_command.get(method) {
            return Some(&self.commands[idx]);
        }
        if let Some(&idx) = self.by_bare_method.get(method) {
            return Some(&self.commands[idx]);
        }
        None
    }
}

fn extract_commands_from_modules(modules: &[JsonValue]) -> Vec<CommandSpec> {
    let mut commands = Vec::new();
    for module in modules {
        let Some(mod_obj) = module.as_object() else {
            continue;
        };
        let Some(cmd_list) = mod_obj.get("commands").and_then(JsonValue::as_array) else {
            continue;
        };
        for entry in cmd_list {
            let Some(obj) = entry.as_object() else {
                continue;
            };
            let Some(command) = obj.get("command").and_then(JsonValue::as_str) else {
                continue;
            };
            let android_symbol = obj
                .get("android")
                .and_then(JsonValue::as_str)
                .map(strip_android_package_prefix);
            let harmony_symbol = obj
                .get("harmony")
                .and_then(JsonValue::as_str)
                .map(strip_harmony_package_prefix);

            let platforms = parse_target_array(obj.get("platforms"));
            let aliases = obj
                .get("aliases")
                .and_then(JsonValue::as_array)
                .map(|arr| {
                    arr.iter()
                        .filter_map(JsonValue::as_str)
                        .map(str::trim)
                        .filter(|s| !s.is_empty())
                        .map(str::to_string)
                        .collect()
                })
                .unwrap_or_default();
            let notes = obj
                .get("notes")
                .and_then(JsonValue::as_str)
                .map(str::to_string);

            commands.push(CommandSpec {
                command: command.to_string(),
                aliases,
                android_symbol,
                harmony_symbol,
                platforms,
                notes,
            });
        }
    }
    commands
}

fn parse_target_array(val: Option<&JsonValue>) -> Vec<Target> {
    let mut platforms = Vec::new();
    if let Some(arr) = val.and_then(JsonValue::as_array) {
        for p in arr {
            if let Some(s) = p.as_str().and_then(Target::parse_loose) {
                if !platforms.contains(&s) {
                    platforms.push(s);
                }
            }
        }
    }
    platforms
}

fn merge_native_edk_delegated(target_map: &mut HashMap<String, Vec<Target>>, val: &JsonValue) {
    let both = || vec![Target::Android, Target::Harmony];
    if let Some(arr) = val.as_array() {
        for item in arr {
            if let Some(name) = item.as_str().map(str::trim).filter(|s| !s.is_empty()) {
                target_map.insert(name.to_ascii_lowercase(), both());
            } else if let Some(obj) = item.as_object() {
                let name = obj
                    .get("id")
                    .or_else(|| obj.get("name"))
                    .or_else(|| obj.get("stem"))
                    .or_else(|| obj.get("library"))
                    .and_then(JsonValue::as_str)
                    .map(str::trim)
                    .filter(|s| !s.is_empty());
                if let Some(name) = name {
                    let plats = parse_target_array(obj.get("platforms"));
                    target_map.insert(
                        name.to_ascii_lowercase(),
                        if plats.is_empty() { both() } else { plats },
                    );
                }
            }
        }
    } else if let Some(obj) = val.as_object() {
        if let Some(nested) = obj.get("libraries").or_else(|| obj.get("modules")) {
            merge_native_edk_delegated(target_map, nested);
            return;
        }
        for (k, v) in obj {
            let plats = v
                .as_object()
                .map(|o| parse_target_array(o.get("platforms")))
                .unwrap_or_else(|| parse_target_array(Some(v)));
            target_map.insert(
                k.trim().to_ascii_lowercase(),
                if plats.is_empty() { both() } else { plats },
            );
        }
    }
}

fn strip_android_package_prefix(raw: &str) -> String {
    raw.strip_prefix("com.openeasy.mobile.core.")
        .or_else(|| raw.strip_prefix("com.openeasy.mobile.stdlib."))
        .or_else(|| raw.strip_prefix("com.openeasy.mobile.ui."))
        .unwrap_or(raw)
        .to_string()
}

fn strip_harmony_package_prefix(raw: &str) -> String {
    raw.split_once('#')
        .map(|(_, sym)| sym)
        .unwrap_or(raw)
        .to_string()
}
