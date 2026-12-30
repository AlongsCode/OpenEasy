//! ONNX Runtime 动态加载环境与会话推理引擎（支持同步与 `@异步 + @可错误` 推理）。

use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, OnceLock};

use ort::environment::Environment;
use ort::ep;
use ort::session::builder::GraphOptimizationLevel;
use ort::session::{Session, SessionInputValue, SessionInputs};
use ort::value::{Tensor, TensorElementType, ValueType};
use serde_json::{json, Value};

use crate::runtime::{complete_arc_compound_task, complete_async_error, shared_runtime};
use crate::tensor::{
    OnnxOutputsInner, OnnxTensorInner, TensorData, TensorState, ONNX_OUTPUTS_TYPE,
};

struct GlobalOrtState {
    env: Environment,
    loaded_path: String,
    version: String,
}

static GLOBAL_ORT: OnceLock<GlobalOrtState> = OnceLock::new();
static GLOBAL_LAST_ERR: OnceLock<Mutex<String>> = OnceLock::new();

fn last_err_cell() -> &'static Mutex<String> {
    GLOBAL_LAST_ERR.get_or_init(|| Mutex::new(String::new()))
}

pub fn set_global_error(msg: impl Into<String>) {
    let mut g = last_err_cell().lock().unwrap_or_else(|e| e.into_inner());
    *g = msg.into();
}

pub fn get_global_error() -> String {
    last_err_cell()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

fn default_dylib_filename() -> &'static str {
    #[cfg(target_os = "windows")]
    {
        "onnxruntime.dll"
    }
    #[cfg(target_os = "macos")]
    {
        "libonnxruntime.dylib"
    }
    #[cfg(not(any(target_os = "windows", target_os = "macos")))]
    {
        "libonnxruntime.so"
    }
}

fn candidate_dylib_paths(explicit: &str) -> Vec<PathBuf> {
    let trimmed = explicit.trim();
    if !trimmed.is_empty() {
        return vec![PathBuf::from(trimmed)];
    }
    let mut candidates = Vec::new();
    let lib_name = default_dylib_filename();
    if let Ok(env_path) = std::env::var("ORT_DYLIB_PATH") {
        let p = env_path.trim();
        if !p.is_empty() {
            candidates.push(PathBuf::from(p));
        }
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            candidates.push(dir.join(lib_name));
            candidates.push(dir.join("runtime").join(lib_name));
            candidates.push(dir.join("models").join(lib_name));
            candidates.push(dir.join("lib").join(lib_name));
        }
    }
    if let Ok(cwd) = std::env::current_dir() {
        candidates.push(cwd.join(lib_name));
        candidates.push(cwd.join("runtime").join(lib_name));
        candidates.push(cwd.join("models").join(lib_name));
    }
    // 系统默认动态库搜索路径（含 Android APK jniLibs/<abi>/libonnxruntime.so）
    candidates.push(PathBuf::from(lib_name));
    candidates
}

fn probe_ort_version_from_api() -> String {
    // ort 2.0 在 load-dynamic 下初始化完成后，可通过 OrtGetApiBase().GetVersionString() 读取精确版本
    // 此处返回已加载路径/API 最小兼容版本字符串
    format!("1.{}+", ort::MINOR_VERSION)
}

/// 初始化全局 ONNX Runtime 动态库与环境。重复调用在已就绪时直接返回 `Ok(true)`。
pub fn init_runtime(explicit_path: &str) -> Result<bool, String> {
    if GLOBAL_ORT.get().is_some() {
        return Ok(true);
    }
    let candidates = candidate_dylib_paths(explicit_path);
    let mut last_err = String::new();
    for cand in &candidates {
        let should_try = if cand.components().count() <= 1 {
            true // 裸文件名走 OS 动态加载器搜索
        } else {
            cand.exists()
        };
        if !should_try && !explicit_path.trim().is_empty() {
            last_err = format!("指定的 ONNX Runtime 动态库不存在: {}", cand.display());
            continue;
        }
        if !should_try {
            continue;
        }
        match try_init_with_path(cand) {
            Ok(state) => {
                let _ = GLOBAL_ORT.set(state);
                set_global_error("");
                return Ok(true);
            }
            Err(e) => {
                last_err = e;
            }
        }
    }
    if last_err.is_empty() {
        last_err = format!(
            "未找到 ONNX Runtime 动态库（{}），请将其放到程序目录或传入完整路径，或设置 ORT_DYLIB_PATH 环境变量。",
            default_dylib_filename()
        );
    }
    set_global_error(&last_err);
    Err(last_err)
}

fn try_init_with_path(path: &Path) -> Result<GlobalOrtState, String> {
    let builder = ort::init_from(path)
        .map_err(|e| format!("加载 ONNX Runtime ({}) 失败: {e}", path.display()))?;
    let env = builder
        .with_name("openeasy-eonnx")
        .build()
        .map_err(|e| format!("初始化 ONNX Runtime 环境失败: {e}"))?;

    // 尝试通过当前已加载的动态库读取真实版本字符串
    let version = read_dylib_version_string(path).unwrap_or_else(probe_ort_version_from_api);
    Ok(GlobalOrtState {
        env,
        loaded_path: path.display().to_string(),
        version,
    })
}

fn read_dylib_version_string(path: &Path) -> Option<String> {
    // 复用 ort::sys 协议，直接读取导出函数 OrtGetApiBase()->GetVersionString()
    #[cfg(not(target_family = "wasm"))]
    {
        use core::ffi::CStr;
        unsafe {
            let lib = libloading::Library::new(path).ok()?;
            let sym: libloading::Symbol<
                unsafe extern "C" fn() -> *const ort::sys::OrtApiBase,
            > = lib.get(b"OrtGetApiBase").ok()?;
            let base = sym();
            if base.is_null() {
                return None;
            }
            let ver_ptr = ((*base).GetVersionString)();
            if ver_ptr.is_null() {
                return None;
            }
            let s = CStr::from_ptr(ver_ptr).to_str().ok()?.to_string();
            // 不卸载系统已加载库（ort 全局持有引用计数）
            std::mem::forget(lib);
            Some(s)
        }
    }
    #[cfg(target_family = "wasm")]
    {
        let _ = path;
        None
    }
}

pub fn is_runtime_ready() -> bool {
    GLOBAL_ORT.get().is_some()
}

pub fn runtime_version() -> String {
    GLOBAL_ORT
        .get()
        .map(|s| s.version.clone())
        .unwrap_or_default()
}

pub fn runtime_loaded_path() -> String {
    GLOBAL_ORT
        .get()
        .map(|s| s.loaded_path.clone())
        .unwrap_or_default()
}

fn ensure_env() -> Result<&'static Environment, String> {
    if let Some(st) = GLOBAL_ORT.get() {
        return Ok(&st.env);
    }
    init_runtime("")?;
    GLOBAL_ORT
        .get()
        .map(|s| &s.env)
        .ok_or_else(|| "ONNX Runtime 未初始化".to_string())
}

fn build_session_builder(
    env: &Environment,
    threads: i32,
    provider: &str,
) -> Result<ort::session::builder::SessionBuilder, String> {
    let mut sb = Session::builder(env)
        .map_err(|e| format!("创建 ONNX SessionBuilder 失败: {e}"))?
        .with_optimization_level(GraphOptimizationLevel::Level3)
        .map_err(|e| format!("设置图优化级别失败: {e}"))?;

    let n_threads = if threads > 0 {
        threads as usize
    } else {
        std::thread::available_parallelism()
            .map(|n| n.get().clamp(1, 4))
            .unwrap_or(2)
    };
    sb = sb
        .with_intra_threads(n_threads)
        .map_err(|e| format!("设置推理线程数失败: {e}"))?;

    let ep_norm = provider.trim().to_ascii_lowercase();
    let mut eps = Vec::new();
    match ep_norm.as_str() {
        "" | "cpu" => {
            eps.push(ep::CPU::default().build());
        }
        "dml" | "directml" => {
            eps.push(ep::DirectML::default().build());
            eps.push(ep::CPU::default().build());
        }
        "cuda" => {
            eps.push(ep::CUDA::default().build());
            eps.push(ep::CPU::default().build());
        }
        "nnapi" => {
            eps.push(ep::NNAPI::default().build());
            eps.push(ep::CPU::default().build());
        }
        "xnnpack" => {
            eps.push(ep::XNNPACK::default().build());
            eps.push(ep::CPU::default().build());
        }
        "auto" => {
            #[cfg(target_os = "windows")]
            eps.push(ep::DirectML::default().build());
            #[cfg(target_os = "android")]
            {
                eps.push(ep::XNNPACK::default().build());
                eps.push(ep::NNAPI::default().build());
            }
            eps.push(ep::CPU::default().build());
        }
        other => {
            return Err(format!(
                "未知执行提供器 '{other}'（支持 cpu / dml / cuda / nnapi / xnnpack / auto）"
            ));
        }
    }
    if !eps.is_empty() {
        sb = sb
            .with_execution_providers(eps)
            .map_err(|e| format!("配置执行提供器 ({provider}) 失败: {e}"))?;
    }
    Ok(sb)
}

#[derive(Default)]
pub struct OnnxSessionInner {
    session: Mutex<Option<Session>>,
    last_error: Mutex<String>,
}

impl OnnxSessionInner {
    pub fn new() -> Self {
        Self::default()
    }

    fn set_err(&self, msg: impl Into<String>) {
        let s = msg.into();
        set_global_error(&s);
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        *g = s;
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    pub fn is_loaded(&self) -> bool {
        self.session
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .is_some()
    }

    pub fn close(&self) {
        let mut g = self.session.lock().unwrap_or_else(|e| e.into_inner());
        *g = None;
    }

    pub fn load_from_file(&self, path: &str, threads: i32, provider: &str) -> bool {
        let res = (|| -> Result<Session, String> {
            let env = ensure_env()?;
            let mut sb = build_session_builder(env, threads, provider)?;
            sb.commit_from_file(path)
                .map_err(|e| format!("加载 ONNX 模型文件 ({path}) 失败: {e}"))
        })();
        match res {
            Ok(sess) => {
                let mut g = self.session.lock().unwrap_or_else(|e| e.into_inner());
                *g = Some(sess);
                self.set_err("");
                true
            }
            Err(e) => {
                self.set_err(e);
                false
            }
        }
    }

    pub fn load_from_bytes(&self, bytes: &[u8], threads: i32, provider: &str) -> bool {
        if bytes.is_empty() {
            self.set_err("模型字节集为空");
            return false;
        }
        let res = (|| -> Result<Session, String> {
            let env = ensure_env()?;
            let mut sb = build_session_builder(env, threads, provider)?;
            sb.commit_from_memory(bytes)
                .map_err(|e| format!("从内存字节集加载 ONNX 模型失败: {e}"))
        })();
        match res {
            Ok(sess) => {
                let mut g = self.session.lock().unwrap_or_else(|e| e.into_inner());
                *g = Some(sess);
                self.set_err("");
                true
            }
            Err(e) => {
                self.set_err(e);
                false
            }
        }
    }

    pub fn inputs_info_json(&self) -> Value {
        let g = self.session.lock().unwrap_or_else(|e| e.into_inner());
        let Some(sess) = g.as_ref() else {
            return Value::Array(Vec::new());
        };
        Value::Array(
            sess.inputs()
                .iter()
                .map(|o| outlet_to_json(o.name(), o.dtype()))
                .collect(),
        )
    }

    pub fn outputs_info_json(&self) -> Value {
        let g = self.session.lock().unwrap_or_else(|e| e.into_inner());
        let Some(sess) = g.as_ref() else {
            return Value::Array(Vec::new());
        };
        Value::Array(
            sess.outputs()
                .iter()
                .map(|o| outlet_to_json(o.name(), o.dtype()))
                .collect(),
        )
    }

    pub fn run_with_snapshots(
        &self,
        inputs: Vec<(String, TensorState)>,
    ) -> Result<Vec<(String, Arc<OnnxTensorInner>)>, String> {
        let mut g = self.session.lock().unwrap_or_else(|e| e.into_inner());
        let sess = g
            .as_mut()
            .ok_or_else(|| "ONNX 会话尚未加载模型".to_string())?;

        // 解析输入名：留空则按模型输入列表顺序自动对齐
        let model_input_names: Vec<String> =
            sess.inputs().iter().map(|i| i.name().to_string()).collect();

        let mut ort_inputs: Vec<(String, SessionInputValue<'static>)> =
            Vec::with_capacity(inputs.len());
        for (idx, (name, st)) in inputs.into_iter().enumerate() {
            let resolved_name = if name.trim().is_empty() {
                model_input_names
                    .get(idx)
                    .cloned()
                    .ok_or_else(|| format!("第 {idx} 个匿名输入超出模型输入数量({})", model_input_names.len()))?
            } else {
                name
            };
            let val = tensor_state_to_ort_value(st)?;
            ort_inputs.push((resolved_name, val));
        }

        let session_outputs = sess
            .run(SessionInputs::from(ort_inputs))
            .map_err(|e| format!("ONNX 推理执行失败: {e}"))?;

        let mut results = Vec::with_capacity(session_outputs.len());
        for (name, val) in session_outputs.iter() {
            let tensor = ort_value_to_tensor(val)?;
            results.push((name.to_string(), Arc::new(tensor)));
        }
        Ok(results)
    }

    pub fn run_sync(&self, inputs: Vec<(String, TensorState)>) -> Arc<OnnxOutputsInner> {
        match self.run_with_snapshots(inputs) {
            Ok(entries) => {
                self.set_err("");
                Arc::new(OnnxOutputsInner::from_ok(entries))
            }
            Err(e) => {
                self.set_err(&e);
                Arc::new(OnnxOutputsInner::from_err(e))
            }
        }
    }

    pub fn run_async(
        self: &Arc<Self>,
        inputs: Vec<(String, TensorState)>,
    ) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        shared_runtime().spawn_blocking(move || {
            let res = me.run_with_snapshots(inputs);
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                match res {
                    Ok(entries) => {
                        me.set_err("");
                        let out_arc = Arc::new(OnnxOutputsInner::from_ok(entries));
                        unsafe {
                            complete_arc_compound_task(
                                avt2,
                                task_id,
                                ONNX_OUTPUTS_TYPE,
                                out_arc,
                            );
                        }
                    }
                    Err(msg) => {
                        me.set_err(&msg);
                        unsafe {
                            complete_async_error(
                                avt2,
                                task_id,
                                500,
                                &msg,
                                "ONNX会话.异步推理",
                            );
                        }
                    }
                }
            }
        });
        task_id
    }
}

fn outlet_to_json(name: &str, vt: &ValueType) -> Value {
    match vt {
        ValueType::Tensor { ty, shape, .. } => {
            let dims: Vec<i64> = shape.iter().copied().collect();
            json!({
                "name": name,
                "type": element_type_name(*ty),
                "shape": dims,
            })
        }
        other => json!({
            "name": name,
            "type": format!("{other:?}"),
            "shape": [],
        }),
    }
}

fn element_type_name(ty: TensorElementType) -> &'static str {
    match ty {
        TensorElementType::Float32 => "float32",
        TensorElementType::Float16 => "float16",
        TensorElementType::Float64 => "float64",
        TensorElementType::Int64 => "int64",
        TensorElementType::Int32 => "int32",
        TensorElementType::Int16 => "int16",
        TensorElementType::Int8 => "int8",
        TensorElementType::Uint8 => "uint8",
        TensorElementType::Uint16 => "uint16",
        TensorElementType::Uint32 => "uint32",
        TensorElementType::Uint64 => "uint64",
        TensorElementType::Bool => "bool",
        TensorElementType::String => "string",
        _ => "other",
    }
}

fn tensor_state_to_ort_value(st: TensorState) -> Result<SessionInputValue<'static>, String> {
    let shape_i64: Vec<i64> = st.shape.iter().map(|&d| d as i64).collect();
    match st.data {
        TensorData::Empty => Err("输入张量为空或尚未初始化".to_string()),
        TensorData::F32(v) => {
            let t = Tensor::from_array((shape_i64, v.into_boxed_slice()))
                .map_err(|e| format!("构造 float32 输入张量失败: {e}"))?;
            Ok(t.into())
        }
        TensorData::I64(v) => {
            let t = Tensor::from_array((shape_i64, v.into_boxed_slice()))
                .map_err(|e| format!("构造 int64 输入张量失败: {e}"))?;
            Ok(t.into())
        }
        TensorData::I32(v) => {
            let t = Tensor::from_array((shape_i64, v.into_boxed_slice()))
                .map_err(|e| format!("构造 int32 输入张量失败: {e}"))?;
            Ok(t.into())
        }
        TensorData::U8(v) => {
            let t = Tensor::from_array((shape_i64, v.into_boxed_slice()))
                .map_err(|e| format!("构造 uint8 输入张量失败: {e}"))?;
            Ok(t.into())
        }
        TensorData::Bool(v) => {
            let t = Tensor::from_array((shape_i64, v.into_boxed_slice()))
                .map_err(|e| format!("构造 bool 输入张量失败: {e}"))?;
            Ok(t.into())
        }
    }
}

fn ort_value_to_tensor(val: ort::value::ValueRef<'_>) -> Result<OnnxTensorInner, String> {
    let ValueType::Tensor { ty, .. } = val.dtype() else {
        return Err(format!("输出值不是张量类型: {:?}", val.dtype()));
    };
    match *ty {
        TensorElementType::Float32 => {
            let (shape, data) = val
                .try_extract_tensor::<f32>()
                .map_err(|e| format!("提取 float32 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::F32(data.to_vec()),
                None,
            ))
        }
        TensorElementType::Float16 => {
            let (shape, data) = val
                .try_extract_tensor::<half::f16>()
                .map_err(|e| format!("提取 float16 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            let f32s: Vec<f32> = data.iter().map(|x| x.to_f32()).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::F32(f32s),
                None,
            ))
        }
        TensorElementType::Float64 => {
            let (shape, data) = val
                .try_extract_tensor::<f64>()
                .map_err(|e| format!("提取 float64 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            let f32s: Vec<f32> = data.iter().map(|&x| x as f32).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::F32(f32s),
                None,
            ))
        }
        TensorElementType::Int64 => {
            let (shape, data) = val
                .try_extract_tensor::<i64>()
                .map_err(|e| format!("提取 int64 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::I64(data.to_vec()),
                None,
            ))
        }
        TensorElementType::Int32 => {
            let (shape, data) = val
                .try_extract_tensor::<i32>()
                .map_err(|e| format!("提取 int32 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::I32(data.to_vec()),
                None,
            ))
        }
        TensorElementType::Uint8 => {
            let (shape, data) = val
                .try_extract_tensor::<u8>()
                .map_err(|e| format!("提取 uint8 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::U8(data.to_vec()),
                None,
            ))
        }
        TensorElementType::Bool => {
            let (shape, data) = val
                .try_extract_tensor::<bool>()
                .map_err(|e| format!("提取 bool 输出张量失败: {e}"))?;
            let dims = shape.iter().map(|&d| d.max(0) as usize).collect();
            Ok(OnnxTensorInner::from_parts(
                dims,
                TensorData::Bool(data.to_vec()),
                None,
            ))
        }
        other => Err(format!("暂不支持提取该张量输出类型: {other:?}")),
    }
}
