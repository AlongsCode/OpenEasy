//! Static semantic checker, cross-platform validator, and pure-std `mobile_core.json` loader.

use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

use crate::ast::{
    is_known_widget, is_nav_builtin, is_nav_callback_builtin, Expr, Program, Stmt, TypeName, UiNode,
};
use crate::ebind::{BindingLookupError, ExternalBinding, ExternalBindings};
use crate::json::{parse_json, JsonValue};
use crate::span::{Diagnostic, Span, Target};

/// Metadata for a single OpenEasy Mobile runtime command from `mobile_core.json`.
#[derive(Debug, Clone)]
pub struct CommandSpec {
    pub command: String,
    /// Short qualified Android symbol, e.g. `EMath.四舍五入` or `E液态玻璃卡片`.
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

/// Default cross-platform native EDK libraries routed via MiniERT (no Kotlin/ArkTS wheel duplication).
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
    /// Load and parse a `mobile_core.json` specification file from disk, and optionally merge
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

    /// Auto-discover `mobile_core.json` relative to an input `.e.txt` file or the current directory.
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

    /// Built-in fallback core command table (mirrors `mobile_core.json`) when no spec file is found.
    pub fn builtin_fallback() -> Self {
        let mut cmds = Vec::new();
        let both = vec![Target::Android, Target::Harmony];
        let android_only = vec![Target::Android];
        let harmony_only = vec![Target::Harmony];

        let mut add = |cmd: &str, owner_a: Option<&str>, owner_h: Option<&str>, plats: &[Target]| {
            let method = cmd.rsplit('.').next().unwrap_or(cmd);
            cmds.push(CommandSpec {
                command: cmd.to_string(),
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
            if let Some(ref a) = cmd.android_symbol {
                by_android_qualified.insert(a.clone(), idx);
            }
            if let Some(ref h) = cmd.harmony_symbol {
                by_harmony_qualified.insert(h.clone(), idx);
            }
            // Bare method name (only register when unambiguous across core modules).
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
        // Only auto-qualify static utility modules (not instance-only classes like E列表/E字典/E本地配置).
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
            // Handle cross-alias MiniErtNative <-> MiniErtNapi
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
            let notes = obj
                .get("notes")
                .and_then(JsonValue::as_str)
                .map(str::to_string);

            commands.push(CommandSpec {
                command: command.to_string(),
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

/// Run static semantic & cross-platform checks on a parsed [`Program`] for a concrete [`Target`].
pub fn check_program(program: &Program, target: Target, spec: &CoreSpec) -> Vec<Diagnostic> {
    let empty_bindings = ExternalBindings::new();
    check_program_with_bindings(program, target, spec, &empty_bindings)
}

/// Run static semantic, cross-platform, and external AAR/HAR binding checks on a parsed [`Program`].
pub fn check_program_with_bindings(
    program: &Program,
    target: Target,
    spec: &CoreSpec,
    bindings: &ExternalBindings,
) -> Vec<Diagnostic> {
    let mut checker = Checker {
        program,
        target,
        spec,
        bindings,
        state_names: HashSet::new(),
        sub_names: HashSet::new(),
        page_names: HashSet::new(),
        diagnostics: Vec::new(),
    };
    checker.run();
    checker.diagnostics
}

struct Checker<'a> {
    program: &'a Program,
    target: Target,
    spec: &'a CoreSpec,
    bindings: &'a ExternalBindings,
    state_names: HashSet<String>,
    sub_names: HashSet<String>,
    page_names: HashSet<String>,
    diagnostics: Vec<Diagnostic>,
}

impl<'a> Checker<'a> {
    fn tag_diagnostics_from(&mut self, start_idx: usize, source_file: &Option<String>) {
        if let Some(ref file) = source_file {
            for diag in &mut self.diagnostics[start_idx..] {
                if diag.file.is_none() {
                    diag.file = Some(file.clone());
                }
            }
        }
    }

    fn run(&mut self) {
        // Pre-index all declared page names so `进入页面("...")` calls can be validated.
        for page in &self.program.pages {
            self.page_names.insert(page.name.clone());
        }

        // 0. Check platform support for `nativeEdkDelegated` libraries listed in `.引用支持库`.
        for lib in &self.program.imports {
            if let Some(platforms) = self.spec.native_edk_platforms(lib) {
                if !platforms.is_empty() && !platforms.contains(&self.target) {
                    let supported: Vec<&str> = platforms.iter().map(|t| t.display_name()).collect();
                    let guard_kw = platforms.first().map(|t| t.zh_keyword()).unwrap_or("安卓");
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "原生支持库 '{lib}' 仅支持 {} 平台，不能用于当前目标平台 {}",
                                supported.join("/"),
                                self.target.display_name()
                            ),
                            None,
                        )
                        .with_hint(format!(
                            "请将 '.引用支持库 {lib}' 放入 '#如果 平台 ＝ {guard_kw} ... #结束如果' 条件编译块中"
                        )),
                    );
                }
            }
        }

        // 1. Check duplicate @状态 names.
        for state in &self.program.states {
            let start_idx = self.diagnostics.len();
            if !self.state_names.insert(state.name.clone()) {
                self.diagnostics.push(Diagnostic::error(
                    format!("重复定义的状态变量 '{}'", state.name),
                    Some(state.span),
                ));
            }
            self.tag_diagnostics_from(start_idx, &state.source_file);
        }

        // 2. Check duplicate .子程序 names & conflict with @状态.
        for sub in &self.program.subroutines {
            let start_idx = self.diagnostics.len();
            if !self.sub_names.insert(sub.name.clone()) {
                self.diagnostics.push(Diagnostic::error(
                    format!("重复定义的子程序 '{}'", sub.name),
                    Some(sub.span),
                ));
            }
            if self.state_names.contains(&sub.name) {
                self.diagnostics.push(Diagnostic::error(
                    format!("子程序 '{}' 与已声明的 @状态 重名", sub.name),
                    Some(sub.span),
                ));
            }
            self.tag_diagnostics_from(start_idx, &sub.source_file);
        }

        // 3. Check @状态 initializers.
        let empty_locals = HashMap::new();
        for state in &self.program.states {
            let start_idx = self.diagnostics.len();
            self.check_expr(&state.init, &empty_locals);
            self.tag_diagnostics_from(start_idx, &state.source_file);
        }

        // 4. Check each .子程序 (params, local vars, statements, platform commands).
        for sub in &self.program.subroutines {
            let start_idx = self.diagnostics.len();
            let mut local_types: HashMap<String, TypeName> = HashMap::new();
            for param in &sub.params {
                if local_types.contains_key(&param.name) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("子程序 '{}' 中重复定义参数 '{}'", sub.name, param.name),
                        Some(param.span),
                    ));
                } else {
                    local_types.insert(param.name.clone(), param.ty.clone());
                }
            }
            self.check_stmts(&sub.name, &sub.body, &mut local_types, 0);
            self.tag_diagnostics_from(start_idx, &sub.source_file);
        }

        // 5. Check @页面 declarations and declarative UI trees.
        let mut seen_pages = HashSet::new();
        let empty_ui_locals = HashMap::new();
        for page in &self.program.pages {
            let start_idx = self.diagnostics.len();
            if !seen_pages.insert(page.name.clone()) {
                self.diagnostics.push(Diagnostic::error(
                    format!("重复定义的页面 '{}'", page.name),
                    Some(page.span),
                ));
            }
            for child in &page.children {
                self.check_ui_node(child, &empty_ui_locals);
            }
            self.tag_diagnostics_from(start_idx, &page.source_file);
        }
    }

    fn check_stmts(
        &mut self,
        sub_name: &str,
        stmts: &[Stmt],
        local_types: &mut HashMap<String, TypeName>,
        loop_depth: usize,
    ) {
        for stmt in stmts {
            match stmt {
                Stmt::LocalVar {
                    name,
                    ty,
                    init,
                    span,
                } => {
                    if let Some(init_expr) = init {
                        self.check_expr(init_expr, local_types);
                    }
                    if local_types.contains_key(name) {
                        self.diagnostics.push(Diagnostic::error(
                            format!("子程序 '{sub_name}' 中重复定义局部变量 '{name}'"),
                            Some(*span),
                        ));
                    } else {
                        local_types.insert(name.clone(), ty.clone());
                    }
                }
                Stmt::Assign { value, .. } => {
                    self.check_expr(value, local_types);
                }
                Stmt::IfTrue { cond, body, .. } => {
                    self.check_expr(cond, local_types);
                    self.check_stmts(sub_name, body, local_types, loop_depth);
                }
                Stmt::IfElse {
                    cond,
                    then_body,
                    else_body,
                    ..
                } => {
                    self.check_expr(cond, local_types);
                    self.check_stmts(sub_name, then_body, local_types, loop_depth);
                    self.check_stmts(sub_name, else_body, local_types, loop_depth);
                }
                Stmt::CountLoop { count, body, .. } => {
                    self.check_expr(count, local_types);
                    self.check_stmts(sub_name, body, local_types, loop_depth + 1);
                }
                Stmt::While { cond, body, .. } => {
                    self.check_expr(cond, local_types);
                    self.check_stmts(sub_name, body, local_types, loop_depth + 1);
                }
                Stmt::Break(span) => {
                    if loop_depth == 0 {
                        self.diagnostics.push(
                            Diagnostic::error(
                                "'跳出循环' 只能出现在循环体内部（如 计次循环首 / 判断循环首）",
                                Some(*span),
                            )
                            .with_hint("请将 '跳出循环' 移至循环块内，或使用 '返回' 退出子程序"),
                        );
                    }
                }
                Stmt::Continue(span) => {
                    if loop_depth == 0 {
                        self.diagnostics.push(
                            Diagnostic::error(
                                "'到循环尾' 只能出现在循环体内部（如 计次循环首 / 判断循环首）",
                                Some(*span),
                            )
                            .with_hint("请将 '到循环尾' 移至循环块内"),
                        );
                    }
                }
                Stmt::Return { value, .. } => {
                    if let Some(expr) = value {
                        self.check_expr(expr, local_types);
                    }
                }
                Stmt::ExprStmt { expr, .. } => {
                    self.check_expr(expr, local_types);
                }
            }
        }
    }

    fn check_ui_node(&mut self, node: &UiNode, ui_locals: &HashMap<String, TypeName>) {
        if !is_known_widget(&node.widget) {
            self.diagnostics.push(
                Diagnostic::error(
                    format!("未知的声明式界面组件 '{}'", node.widget),
                    Some(node.span),
                )
                .with_hint(
                    "支持的组件: 弹性下拉刷新 / 滚动区域 / 纵向布局 / 横向布局 / 液态玻璃卡片 / 条件渲染 / 循环渲染 / 层叠布局 / 底部玻璃弹窗 / 呼吸光晕评分 / 临床三色条 / 香槟洞察卡 / 主操作按钮 / 胶囊标签 / 长按确认表盘 / 评分环 / 文本 / 间距 / 底部悬浮玻璃导航栏 / 确认弹窗 / 顶部轻提示 / 进度条 / 加载等待遮罩 / 输入框 / 开关 / 滑块",
                ),
            );
        }

        if node.widget == "循环渲染" && node.get_prop("列表").is_none() {
            self.diagnostics.push(
                Diagnostic::error(
                    "容器组件 '循环渲染' 缺少必填属性 '列表'",
                    Some(node.span),
                )
                .with_hint("示例: 循环渲染 (列表 ＝ 待办列表, 项名 ＝ “项”)"),
            );
        }

        for prop in &node.props {
            if is_callback_prop(&prop.name) {
                if let Expr::Ident(ref sub_name, span) = prop.value {
                    if !self.sub_names.contains(sub_name) && !is_nav_callback_builtin(sub_name) {
                        self.diagnostics.push(
                            Diagnostic::error(
                                format!(
                                    "组件 '{}' 的回调属性 '{}' 引用了未定义的子程序 '{}'",
                                    node.widget, prop.name, sub_name
                                ),
                                Some(span),
                            )
                            .with_hint(format!("请检查是否已定义 '.子程序 {sub_name}'")),
                        );
                    }
                } else {
                    self.check_expr(&prop.value, ui_locals);
                }
            } else {
                self.check_expr(&prop.value, ui_locals);
            }
        }

        if node.widget == "循环渲染" {
            let item_name = match node.get_prop("项名") {
                Some(Expr::StringLit(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                Some(Expr::Ident(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                _ => "项".to_string(),
            };
            let item_ty = match node.get_prop("列表") {
                Some(Expr::Ident(list_name, _)) => match self.program.find_state(list_name) {
                    Some(s) if s.ty == TypeName::IntList => TypeName::Int,
                    _ => TypeName::String,
                },
                Some(Expr::ListLit(items, _))
                    if matches!(items.first(), Some(Expr::IntLit(..))) =>
                {
                    TypeName::Int
                }
                _ => TypeName::String,
            };
            let mut child_locals = ui_locals.clone();
            child_locals.insert(item_name, item_ty);
            for child in &node.children {
                self.check_ui_node(child, &child_locals);
            }
        } else {
            for child in &node.children {
                self.check_ui_node(child, ui_locals);
            }
        }
    }

    fn check_expr(&mut self, expr: &Expr, local_types: &HashMap<String, TypeName>) {
        match expr {
            Expr::Unary { expr, .. } => self.check_expr(expr, local_types),
            Expr::Binary { left, right, .. } => {
                self.check_expr(left, local_types);
                self.check_expr(right, local_types);
            }
            Expr::ListLit(items, _) => {
                for item in items {
                    self.check_expr(item, local_types);
                }
            }
            Expr::FieldAccess { target, .. } => self.check_expr(target, local_types),
            Expr::Call { callee, args, span } => {
                for arg in args {
                    self.check_expr(arg, local_types);
                }
                self.check_call_target(callee, args, *span, local_types);
            }
            Expr::IntLit(..)
            | Expr::FloatLit(..)
            | Expr::StringLit(..)
            | Expr::BoolLit(..)
            | Expr::Ident(..) => {}
        }
    }

    fn check_call_target(
        &mut self,
        callee: &Expr,
        args: &[Expr],
        call_span: Span,
        local_types: &HashMap<String, TypeName>,
    ) {
        match callee {
            Expr::Ident(name, ident_span) => {
                if is_nav_builtin(name) {
                    self.check_nav_builtin_call(name, args, *ident_span, call_span);
                    return;
                }
                if self.sub_names.contains(name) || is_builtin_conversion(name) {
                    return;
                }
                if let Some(cmd_spec) = self.spec.lookup_call(None, name) {
                    self.validate_command_platform(cmd_spec, *ident_span);
                }
            }
            Expr::FieldAccess {
                target,
                field,
                span: field_span,
            } => {
                // 1. Check `<alias>.<Class>.<method>(...)` external AAR/HAR binding call.
                if let Expr::FieldAccess {
                    target: root,
                    field: class_name,
                    ..
                } = target.as_ref()
                {
                    if let Expr::Ident(alias, _) = root.as_ref() {
                        if !local_types.contains_key(alias) && !self.state_names.contains(alias) {
                            if let Some(binding) = self.bindings.get(alias) {
                                self.check_external_binding_call(
                                    binding,
                                    Some(class_name),
                                    field,
                                    *field_span,
                                );
                                return;
                            }
                        }
                    }
                }

                // 2. Check `<alias>.<method>(...)` external AAR/HAR binding call.
                if let Expr::Ident(owner, _) = target.as_ref() {
                    if !local_types.contains_key(owner) && !self.state_names.contains(owner) {
                        if let Some(binding) = self.bindings.get(owner) {
                            self.check_external_binding_call(binding, None, field, *field_span);
                            return;
                        }
                    }
                }

                self.check_expr(target, local_types);
                if let Expr::Ident(owner, _) = target.as_ref() {
                    if let Some(cmd_spec) = self.spec.lookup_call(Some(owner), field) {
                        self.validate_command_platform(cmd_spec, *field_span);
                        return;
                    }
                    // Check by declared custom type of a local variable (e.g. `传感器.监听流()`).
                    if let Some(TypeName::Custom(ty_name)) = local_types.get(owner) {
                        if let Some(cmd_spec) = self.spec.lookup_call(Some(ty_name), field) {
                            self.validate_command_platform(cmd_spec, *field_span);
                            return;
                        }
                    }
                }
                // Check unambiguous platform-exclusive method calls (avoid false positives when
                // the receiver is explicitly a different module/type).
                if let Some(cmd_spec) = self.spec.lookup_call(None, field) {
                    if cmd_spec.is_platform_exclusive() && !cmd_spec.supports(self.target) {
                        let owner_conflicts = if let Some((expected_owner, _)) =
                            cmd_spec.command.split_once('.')
                        {
                            if let Expr::Ident(owner, _) = target.as_ref() {
                                if is_known_class_or_module(owner) && owner != expected_owner {
                                    true
                                } else if let Some(TypeName::Custom(ty_name)) =
                                    local_types.get(owner)
                                {
                                    ty_name != expected_owner
                                } else {
                                    false
                                }
                            } else {
                                false
                            }
                        } else {
                            false
                        };
                        if !owner_conflicts {
                            self.validate_command_platform(cmd_spec, call_span);
                        }
                    }
                }
            }
            other => self.check_expr(other, local_types),
        }
    }

    fn check_nav_builtin_call(
        &mut self,
        name: &str,
        args: &[Expr],
        ident_span: Span,
        call_span: Span,
    ) {
        match name {
            "进入页面" => {
                if args.len() != 1 {
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("导航命令 '进入页面' 需要 1 个页面名称参数，实际传入 {} 个", args.len()),
                            Some(call_span),
                        )
                        .with_hint("示例: 进入页面 (“详情页”)"),
                    );
                    return;
                }
                if let Expr::StringLit(ref target_page, span) = args[0] {
                    if !self.page_names.contains(target_page) {
                        let hint = if self.program.pages.is_empty() {
                            format!("请先在 .ui.ez 或 @页面 中声明 '页面 {target_page}'")
                        } else {
                            let names: Vec<&str> = self
                                .program
                                .pages
                                .iter()
                                .map(|p| p.name.as_str())
                                .collect();
                            format!("已声明的页面: {}", names.join(", "))
                        };
                        self.diagnostics.push(
                            Diagnostic::error(
                                format!("导航调用 '进入页面' 指向未定义的页面 '{target_page}'"),
                                Some(span),
                            )
                            .with_hint(hint),
                        );
                    }
                }
            }
            "返回上页" | "返回首页" | "取当前页面" | "取页面层数" => {
                if !args.is_empty() {
                    self.diagnostics.push(Diagnostic::error(
                        format!("导航命令 '{name}' 不接受参数，实际传入 {} 个", args.len()),
                        Some(ident_span.merge(call_span)),
                    ));
                }
            }
            _ => {}
        }
    }

    fn check_external_binding_call(
        &mut self,
        binding: &ExternalBinding,
        class_name: Option<&str>,
        method_name: &str,
        span: Span,
    ) {
        // 1. Platform compatibility gate.
        if binding.platform != self.target {
            let (pkg_kind, guard_kw) = match binding.platform {
                Target::Android => ("安卓(.aar)", "安卓"),
                Target::Harmony => ("鸿蒙(.har)", "鸿蒙"),
            };
            self.diagnostics.push(
                Diagnostic::error(
                    format!(
                        "外部{pkg_kind}绑定 '{}'（{}）仅支持 {} 平台，不能用于当前目标平台 {}",
                        binding.alias,
                        binding.library_name,
                        binding.platform.display_name(),
                        self.target.display_name()
                    ),
                    Some(span),
                )
                .with_hint(format!(
                    "请将其放入 '#如果 平台 ＝ {guard_kw} ... #结束如果' 或 '.条件判断开始 ({guard_kw}) ... .条件判断结束' 条件编译块中"
                )),
            );
            return;
        }

        // 2. Verify class & method exist in the `.ebind.json` manifest.
        if let Err(err) = binding.resolve_method(class_name, method_name) {
            match err {
                BindingLookupError::ClassNotFound {
                    class_name,
                    available_classes,
                } => {
                    let hint = if available_classes.is_empty() {
                        "该绑定清单未导出任何类".to_string()
                    } else {
                        format!("可用类: {}", available_classes.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("外部绑定 '{}' 中不存在类 '{class_name}'", binding.alias),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::MethodNotFoundInClass {
                    class_name,
                    method_name,
                    available_methods,
                } => {
                    let hint = if available_methods.is_empty() {
                        format!("类 '{class_name}' 没有可调用的公开方法")
                    } else {
                        format!("可用方法: {}", available_methods.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "外部绑定 '{}.{}' 中不存在方法 '{method_name}'",
                                binding.alias, class_name
                            ),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::MethodNotFoundInBinding {
                    method_name,
                    available_hints,
                } => {
                    let hint = if available_hints.is_empty() {
                        "该绑定清单未导出任何公开方法".to_string()
                    } else {
                        format!("可用类/方法: {}", available_hints.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("外部绑定 '{}' 中不存在方法 '{method_name}'", binding.alias),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::AmbiguousMethod {
                    method_name,
                    candidate_classes,
                } => {
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "外部绑定 '{}' 中的方法 '{method_name}' 在多个类中重名，请显式指定类名",
                                binding.alias
                            ),
                            Some(span),
                        )
                        .with_hint(format!(
                            "可选调用形式: {}",
                            candidate_classes
                                .iter()
                                .map(|c| format!("{}.{c}.{method_name}(...)", binding.alias))
                                .collect::<Vec<_>>()
                                .join(" 或 ")
                        )),
                    );
                }
            }
        }
    }

    fn validate_command_platform(&mut self, cmd_spec: &CommandSpec, span: Span) {
        if cmd_spec.platforms.is_empty() || cmd_spec.supports(self.target) {
            return;
        }
        let supported_list: Vec<&str> = cmd_spec.platforms.iter().map(|t| t.display_name()).collect();
        let guard_kw = cmd_spec
            .platforms
            .first()
            .map(|t| t.zh_keyword())
            .unwrap_or("安卓");
        let mut hint = format!(
            "请将其放入 '#如果 平台 ＝ {guard_kw} ... #结束如果' 条件编译块中"
        );
        if let Some(ref notes) = cmd_spec.notes {
            hint.push_str(&format!("（说明: {notes}）"));
        }
        self.diagnostics.push(
            Diagnostic::error(
                format!(
                    "命令 '{}' 仅支持 {} 平台，不能用于当前目标平台 {}",
                    cmd_spec.command,
                    supported_list.join("/"),
                    self.target.display_name()
                ),
                Some(span),
            )
            .with_hint(hint),
        );
    }
}

fn is_known_class_or_module(name: &str) -> bool {
    matches!(
        name,
        "EMath"
            | "EText"
            | "EBytes"
            | "EDateTime"
            | "EAsync"
            | "ESystem"
            | "E文件"
            | "EJson"
            | "E列表"
            | "E字典"
            | "E事件总线"
            | "E本地配置"
            | "E水平仪传感器"
            | "E权限"
            | "E权限类型"
            | "E图片工具"
            | "E图片信息"
            | "E蓝牙"
            | "E蓝牙设备"
            | "MiniErtNative"
            | "MiniErtNapi"
    )
}

pub fn is_builtin_conversion(name: &str) -> bool {
    matches!(name, "到文本" | "到整数" | "到小数" | "到双精度" | "取反")
}

pub fn is_callback_prop(name: &str) -> bool {
    matches!(
        name,
        "点击"
            | "刷新回调"
            | "确认回调"
            | "取消回调"
            | "关闭回调"
            | "切换回调"
            | "变更回调"
            | "左点击"
            | "右点击"
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lexer::tokenize;
    use crate::parser::parse;
    use crate::preprocess::preprocess;

    #[test]
    fn loads_real_mobile_core_json_and_rejects_android_only_on_harmony() {
        let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
        let spec = CoreSpec::load_from_file(&spec_path).expect("load mobile_core.json");
        assert!(spec.commands.len() >= 60);

        let src = "\
.版本 2
.移动程序 测试应用, com.openeasy.test
@状态 摘要, 文本型, “”
.子程序 计算摘要
    摘要 ＝ 取MD5 (“hello”)
";
        let pp_h = preprocess(src, Target::Harmony).expect("pp harmony");
        let prog_h = parse(&tokenize(&pp_h).expect("lex")).expect("parse");
        let errs = check_program(&prog_h, Target::Harmony, &spec);
        assert_eq!(errs.len(), 1);
        assert!(errs[0].message.contains("取MD5"));
        assert!(errs[0].message.contains("Android"));

        let pp_a = preprocess(src, Target::Android).expect("pp android");
        let prog_a = parse(&tokenize(&pp_a).expect("lex")).expect("parse");
        let errs_a = check_program(&prog_a, Target::Android, &spec);
        assert!(errs_a.is_empty());
    }

    #[test]
    fn rejects_unknown_widget_and_duplicate_state() {
        let spec = CoreSpec::builtin_fallback();
        let src = "\
.版本 2
@状态 计数, 整数型, 0
@状态 计数, 整数型, 1
@页面 主页面
    神秘未知组件 (文字 ＝ “hi”)
@结束页面
";
        let prog = parse(&tokenize(src).expect("lex")).expect("parse");
        let errs = check_program(&prog, Target::Android, &spec);
        assert_eq!(errs.len(), 2);
        assert!(errs[0].message.contains("重复定义的状态变量"));
        assert!(errs[1].message.contains("未知的声明式界面组件"));
    }
}
