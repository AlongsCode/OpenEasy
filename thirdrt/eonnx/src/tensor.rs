//! ONNX 张量、输入集与输出集内核数据结构。

use std::sync::{Arc, Mutex};

use edk::abi::{local_type, DataType};
use serde_json::{json, Value};

pub const ONNX_SESSION_TYPE: DataType = local_type(0);
pub const ONNX_TENSOR_TYPE: DataType = local_type(1);
pub const ONNX_INPUTS_TYPE: DataType = local_type(2);
pub const ONNX_OUTPUTS_TYPE: DataType = local_type(3);

/// 内存态强类型张量存储（脱离 ONNX Runtime 生命周期，支持跨线程/异步安全传递与反复读取）。
#[derive(Debug, Clone)]
pub enum TensorData {
    Empty,
    F32(Vec<f32>),
    I64(Vec<i64>),
    I32(Vec<i32>),
    U8(Vec<u8>),
    Bool(Vec<bool>),
}

impl TensorData {
    pub fn dtype_name(&self) -> &'static str {
        match self {
            TensorData::Empty => "empty",
            TensorData::F32(_) => "float32",
            TensorData::I64(_) => "int64",
            TensorData::I32(_) => "int32",
            TensorData::U8(_) => "uint8",
            TensorData::Bool(_) => "bool",
        }
    }

    pub fn len(&self) -> usize {
        match self {
            TensorData::Empty => 0,
            TensorData::F32(v) => v.len(),
            TensorData::I64(v) => v.len(),
            TensorData::I32(v) => v.len(),
            TensorData::U8(v) => v.len(),
            TensorData::Bool(v) => v.len(),
        }
    }

    pub fn is_empty(&self) -> bool {
        matches!(self, TensorData::Empty)
    }

    pub fn get_f64(&self, idx: usize) -> f64 {
        match self {
            TensorData::Empty => 0.0,
            TensorData::F32(v) => v.get(idx).copied().unwrap_or(0.0) as f64,
            TensorData::I64(v) => v.get(idx).copied().unwrap_or(0) as f64,
            TensorData::I32(v) => v.get(idx).copied().unwrap_or(0) as f64,
            TensorData::U8(v) => v.get(idx).copied().unwrap_or(0) as f64,
            TensorData::Bool(v) => if v.get(idx).copied().unwrap_or(false) { 1.0 } else { 0.0 },
        }
    }

    pub fn get_i64(&self, idx: usize) -> i64 {
        match self {
            TensorData::Empty => 0,
            TensorData::F32(v) => v.get(idx).copied().unwrap_or(0.0) as i64,
            TensorData::I64(v) => v.get(idx).copied().unwrap_or(0),
            TensorData::I32(v) => v.get(idx).copied().unwrap_or(0) as i64,
            TensorData::U8(v) => v.get(idx).copied().unwrap_or(0) as i64,
            TensorData::Bool(v) => if v.get(idx).copied().unwrap_or(false) { 1 } else { 0 },
        }
    }

    pub fn as_f32_slice(&self) -> Option<&[f32]> {
        match self {
            TensorData::F32(v) => Some(v.as_slice()),
            _ => None,
        }
    }

    pub fn to_f32_vec(&self) -> Vec<f32> {
        match self {
            TensorData::Empty => Vec::new(),
            TensorData::F32(v) => v.clone(),
            TensorData::I64(v) => v.iter().map(|&x| x as f32).collect(),
            TensorData::I32(v) => v.iter().map(|&x| x as f32).collect(),
            TensorData::U8(v) => v.iter().map(|&x| x as f32).collect(),
            TensorData::Bool(v) => v.iter().map(|&x| if x { 1.0 } else { 0.0 }).collect(),
        }
    }

    pub fn argmax(&self) -> i64 {
        let n = self.len();
        if n == 0 {
            return -1;
        }
        let mut best_idx = 0usize;
        let mut best_val = self.get_f64(0);
        for i in 1..n {
            let v = self.get_f64(i);
            if v > best_val {
                best_val = v;
                best_idx = i;
            }
        }
        best_idx as i64
    }

    pub fn to_raw_le_bytes(&self) -> Vec<u8> {
        match self {
            TensorData::Empty => Vec::new(),
            TensorData::F32(v) => {
                let mut out = Vec::with_capacity(v.len() * 4);
                for &x in v {
                    out.extend_from_slice(&x.to_le_bytes());
                }
                out
            }
            TensorData::I64(v) => {
                let mut out = Vec::with_capacity(v.len() * 8);
                for &x in v {
                    out.extend_from_slice(&x.to_le_bytes());
                }
                out
            }
            TensorData::I32(v) => {
                let mut out = Vec::with_capacity(v.len() * 4);
                for &x in v {
                    out.extend_from_slice(&x.to_le_bytes());
                }
                out
            }
            TensorData::U8(v) => v.clone(),
            TensorData::Bool(v) => v.iter().map(|&b| if b { 1u8 } else { 0u8 }).collect(),
        }
    }
}

#[derive(Debug)]
pub struct OnnxTensorInner {
    state: Mutex<TensorState>,
}

#[derive(Debug, Clone)]
pub struct TensorState {
    pub shape: Vec<usize>,
    pub data: TensorData,
    pub meta: Option<Value>,
}

impl OnnxTensorInner {
    pub fn new_empty() -> Self {
        Self {
            state: Mutex::new(TensorState {
                shape: Vec::new(),
                data: TensorData::Empty,
                meta: None,
            }),
        }
    }

    pub fn from_parts(shape: Vec<usize>, data: TensorData, meta: Option<Value>) -> Self {
        Self {
            state: Mutex::new(TensorState { shape, data, meta }),
        }
    }

    pub fn snapshot(&self) -> TensorState {
        self.state.lock().unwrap_or_else(|e| e.into_inner()).clone()
    }

    pub fn is_valid(&self) -> bool {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        !g.data.is_empty()
    }

    pub fn dtype_name(&self) -> &'static str {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.dtype_name()
    }

    pub fn shape_json(&self) -> Value {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        Value::Array(g.shape.iter().map(|&d| json!(d as i64)).collect())
    }

    pub fn ndim(&self) -> i32 {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.shape.len() as i32
    }

    pub fn dim_at(&self, axis: i32) -> i64 {
        if axis < 0 {
            return 0;
        }
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.shape.get(axis as usize).copied().unwrap_or(0) as i64
    }

    pub fn numel(&self) -> i64 {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.len() as i64
    }

    pub fn get_f64(&self, idx: i64) -> f64 {
        if idx < 0 {
            return 0.0;
        }
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.get_f64(idx as usize)
    }

    pub fn get_i64(&self, idx: i64) -> i64 {
        if idx < 0 {
            return 0;
        }
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.get_i64(idx as usize)
    }

    pub fn slice_f64_json(&self, start: i64, count: i32) -> Value {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        let len = g.data.len();
        let st = (start.max(0) as usize).min(len);
        let cnt = if count <= 0 {
            (len - st).min(4096)
        } else {
            (count as usize).min(len - st)
        };
        let mut arr = Vec::with_capacity(cnt);
        for i in st..(st + cnt) {
            arr.push(json!(g.data.get_f64(i)));
        }
        Value::Array(arr)
    }

    pub fn argmax(&self) -> i64 {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.argmax()
    }

    pub fn raw_bytes(&self) -> Vec<u8> {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.data.to_raw_le_bytes()
    }

    pub fn meta_json(&self) -> Value {
        let g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.meta.clone().unwrap_or(Value::Null)
    }

    pub fn set_from_json(
        &self,
        shape_val: &Value,
        data_val: &Value,
        dtype: &str,
    ) -> Result<(), String> {
        let shape = parse_shape(shape_val)?;
        let expected = shape_numel(&shape)?;
        let mut flat = Vec::with_capacity(expected);
        flatten_json_numbers(data_val, &mut flat);
        if flat.len() != expected {
            return Err(format!(
                "张量数据长度({})与形状 {:?} 元素总数({})不匹配",
                flat.len(),
                shape,
                expected
            ));
        }
        let data = match dtype.trim().to_ascii_lowercase().as_str() {
            "" | "f32" | "float" | "float32" => {
                TensorData::F32(flat.into_iter().map(|v| v as f32).collect())
            }
            "i64" | "int64" => TensorData::I64(flat.into_iter().map(|v| v as i64).collect()),
            "i32" | "int32" => TensorData::I32(flat.into_iter().map(|v| v as i32).collect()),
            "u8" | "uint8" => {
                TensorData::U8(flat.into_iter().map(|v| v.clamp(0.0, 255.0) as u8).collect())
            }
            "bool" => TensorData::Bool(flat.into_iter().map(|v| v != 0.0).collect()),
            other => return Err(format!("不支持的张量数据类型: {other}")),
        };
        let mut g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.shape = shape;
        g.data = data;
        g.meta = None;
        Ok(())
    }

    pub fn set_from_raw_bytes(
        &self,
        shape_val: &Value,
        raw: &[u8],
        dtype: &str,
    ) -> Result<(), String> {
        let shape = parse_shape(shape_val)?;
        let expected = shape_numel(&shape)?;
        let data = match dtype.trim().to_ascii_lowercase().as_str() {
            "" | "f32" | "float" | "float32" => {
                if raw.len() != expected * 4 {
                    return Err(format!(
                        "float32 字节长度({})应为 {} ({}*4)",
                        raw.len(),
                        expected * 4,
                        expected
                    ));
                }
                let mut v = Vec::with_capacity(expected);
                for ch in raw.chunks_exact(4) {
                    v.push(f32::from_le_bytes([ch[0], ch[1], ch[2], ch[3]]));
                }
                TensorData::F32(v)
            }
            "i64" | "int64" => {
                if raw.len() != expected * 8 {
                    return Err(format!(
                        "int64 字节长度({})应为 {}",
                        raw.len(),
                        expected * 8
                    ));
                }
                let mut v = Vec::with_capacity(expected);
                for ch in raw.chunks_exact(8) {
                    v.push(i64::from_le_bytes([
                        ch[0], ch[1], ch[2], ch[3], ch[4], ch[5], ch[6], ch[7],
                    ]));
                }
                TensorData::I64(v)
            }
            "i32" | "int32" => {
                if raw.len() != expected * 4 {
                    return Err(format!(
                        "int32 字节长度({})应为 {}",
                        raw.len(),
                        expected * 4
                    ));
                }
                let mut v = Vec::with_capacity(expected);
                for ch in raw.chunks_exact(4) {
                    v.push(i32::from_le_bytes([ch[0], ch[1], ch[2], ch[3]]));
                }
                TensorData::I32(v)
            }
            "u8" | "uint8" => {
                if raw.len() != expected {
                    return Err(format!("uint8 字节长度({})应为 {}", raw.len(), expected));
                }
                TensorData::U8(raw.to_vec())
            }
            "bool" => {
                if raw.len() != expected {
                    return Err(format!("bool 字节长度({})应为 {}", raw.len(), expected));
                }
                TensorData::Bool(raw.iter().map(|&b| b != 0).collect())
            }
            other => return Err(format!("不支持的张量数据类型: {other}")),
        };
        let mut g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.shape = shape;
        g.data = data;
        g.meta = None;
        Ok(())
    }

    pub fn clear(&self) {
        let mut g = self.state.lock().unwrap_or_else(|e| e.into_inner());
        g.shape.clear();
        g.data = TensorData::Empty;
        g.meta = None;
    }
}

fn parse_shape(val: &Value) -> Result<Vec<usize>, String> {
    let arr = val
        .as_array()
        .ok_or_else(|| "形状参数必须为 JSON 整数数组，如 [1, 3, 256, 192]".to_string())?;
    if arr.is_empty() {
        return Err("形状数组不能为空".to_string());
    }
    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        let d = item
            .as_i64()
            .ok_or_else(|| "形状维度必须为正整数".to_string())?;
        if d <= 0 {
            return Err(format!("形状维度必须大于 0，当前值: {d}"));
        }
        out.push(d as usize);
    }
    Ok(out)
}

fn shape_numel(shape: &[usize]) -> Result<usize, String> {
    let mut total: usize = 1;
    for &d in shape {
        total = total
            .checked_mul(d)
            .ok_or_else(|| "张量形状元素总数溢出".to_string())?;
    }
    Ok(total)
}

fn flatten_json_numbers(val: &Value, out: &mut Vec<f64>) {
    match val {
        Value::Number(n) => {
            if let Some(f) = n.as_f64() {
                out.push(f);
            }
        }
        Value::Bool(b) => out.push(if *b { 1.0 } else { 0.0 }),
        Value::Array(arr) => {
            for item in arr {
                flatten_json_numbers(item, out);
            }
        }
        _ => {}
    }
}

/// 输入张量集合（保持插入顺序，支持具名或按位置绑定）。
#[derive(Debug, Default)]
pub struct OnnxInputsInner {
    entries: Mutex<Vec<(String, Arc<OnnxTensorInner>)>>,
}

impl OnnxInputsInner {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn set(&self, name: String, tensor: Arc<OnnxTensorInner>) {
        let mut g = self.entries.lock().unwrap_or_else(|e| e.into_inner());
        if !name.is_empty() {
            if let Some(existing) = g.iter_mut().find(|(k, _)| k == &name) {
                existing.1 = tensor;
                return;
            }
        }
        g.push((name, tensor));
    }

    pub fn count(&self) -> i32 {
        let g = self.entries.lock().unwrap_or_else(|e| e.into_inner());
        g.len() as i32
    }

    pub fn clear(&self) {
        let mut g = self.entries.lock().unwrap_or_else(|e| e.into_inner());
        g.clear();
    }

    pub fn snapshot(&self) -> Vec<(String, TensorState)> {
        let g = self.entries.lock().unwrap_or_else(|e| e.into_inner());
        g.iter().map(|(k, t)| (k.clone(), t.snapshot())).collect()
    }
}

/// 不可变推理输出集合。
#[derive(Debug, Default)]
pub struct OnnxOutputsInner {
    pub ok: bool,
    pub error: String,
    pub entries: Vec<(String, Arc<OnnxTensorInner>)>,
}

impl OnnxOutputsInner {
    pub fn new_empty() -> Self {
        Self::default()
    }

    pub fn from_err(msg: String) -> Self {
        Self {
            ok: false,
            error: msg,
            entries: Vec::new(),
        }
    }

    pub fn from_ok(entries: Vec<(String, Arc<OnnxTensorInner>)>) -> Self {
        Self {
            ok: true,
            error: String::new(),
            entries,
        }
    }

    pub fn names_json(&self) -> Value {
        Value::Array(self.entries.iter().map(|(k, _)| json!(k)).collect())
    }

    pub fn get_by_name(&self, name: &str) -> Arc<OnnxTensorInner> {
        self.entries
            .iter()
            .find(|(k, _)| k == name)
            .map(|(_, t)| Arc::clone(t))
            .unwrap_or_else(|| Arc::new(OnnxTensorInner::new_empty()))
    }

    pub fn get_by_index(&self, idx: i32) -> Arc<OnnxTensorInner> {
        if idx < 0 {
            return Arc::new(OnnxTensorInner::new_empty());
        }
        self.entries
            .get(idx as usize)
            .map(|(_, t)| Arc::clone(t))
            .unwrap_or_else(|| Arc::new(OnnxTensorInner::new_empty()))
    }
}
