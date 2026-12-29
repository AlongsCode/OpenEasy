//! 静态反射（`ReflectStructDesc` / `ReflectStructArg`）与通用声明式属性钩子
//! （`AttrHookRegistration`）的安全读取助手。
//!
//! 供 `eproto`、`esql`、`redis`、`internet` gRPC 等第三方支持库直接解析用户自定义
//! 数据类型的成员布局、自定义 `.属性` 以及启动期免注册回调。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;

use edk_abi::{
    attr_hook_reg_flags, reflect_struct_arg_flag, AttrHookParamDesc, AttrHookRegistration,
    ErrorInfoData, MDataInf, PfnAttrHookInvoke, ReflectAttrKv, ReflectFieldDesc,
    ReflectStructArg, ReflectStructDesc, ATTR_HOOK_ABI_VERSION, DT_IS_VAR,
    REFLECT_ABI_VERSION, REFLECT_ABI_VERSION_V1, REFLECT_FIELD_DESC_V1_SIZE,
    REFLECT_STRUCT_DESC_V1_SIZE, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_PTR, SDT_UINT32, SDT_UINT64,
};

#[inline]
unsafe fn cstr_opt<'a>(p: *const c_char) -> &'a str {
    if p.is_null() {
        return "";
    }
    CStr::from_ptr(p).to_str().unwrap_or("")
}

#[inline]
pub fn strip_attr_quotes(raw: &str) -> &str {
    let s = raw.trim();
    if s.len() >= 2
        && ((s.starts_with('"') && s.ends_with('"'))
            || (s.starts_with('\'') && s.ends_with('\'')))
    {
        return &s[1..s.len() - 1];
    }
    if s.starts_with('“') && s.ends_with('”') && s.len() >= '“'.len_utf8() + '”'.len_utf8() {
        return &s['“'.len_utf8()..s.len() - '”'.len_utf8()];
    }
    s
}

#[inline]
fn normalize_attr_key(raw: &str) -> &str {
    let s = raw.trim();
    if let Some(rest) = s.strip_prefix('@') {
        rest.trim()
    } else if let Some(rest) = s.strip_prefix('＠') {
        rest.trim()
    } else {
        s
    }
}

/// 从 `MDataInf` 读取裸指针地址（兼容 `SDT_PTR` / `SDT_UINT64` / `SDT_UINT32` / `SDT_INT_PTR`）。
#[inline]
pub fn arg_raw_ptr_addr(arg: &MDataInf) -> usize {
    let slot = unsafe { ptr::read_unaligned(arg as *const MDataInf) };
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    unsafe {
        match base {
            SDT_PTR | SDT_INT_PTR => {
                if is_var && !slot.value.p_intptr.is_null() {
                    *slot.value.p_intptr as usize
                } else {
                    slot.value.intptr_val as usize
                }
            }
            SDT_UINT64 | SDT_INT64 => {
                if is_var && !slot.value.p_uint64.is_null() {
                    *slot.value.p_uint64 as usize
                } else {
                    slot.value.uint64_val as usize
                }
            }
            SDT_UINT32 | SDT_INT => {
                if is_var && !slot.value.p_uint.is_null() {
                    *slot.value.p_uint as usize
                } else {
                    slot.value.uint_val as usize
                }
            }
            _ => slot.value.compound_data as usize,
        }
    }
}

/// 在属性 KV 表中按属性名（忽略前导 `@` 及 ASCII 大小写）查找属性值（已去引号）。
pub fn find_attr_in_slice<'a>(attrs: &'a [ReflectAttrKv], key: &str) -> Option<&'a str> {
    let target = normalize_attr_key(key);
    for kv in attrs {
        let name = normalize_attr_key(unsafe { cstr_opt(kv.name_utf8) });
        if name.eq_ignore_ascii_case(target) {
            return Some(strip_attr_quotes(unsafe { cstr_opt(kv.value_utf8) }));
        }
    }
    None
}

/// 安全封装只读 `ReflectStructDesc` 引用（兼容 v1 与 v2 描述表）。
#[derive(Copy, Clone)]
pub struct StructDescRef<'a> {
    raw: &'a ReflectStructDesc,
    is_v2: bool,
    field_stride: usize,
}

impl<'a> StructDescRef<'a> {
    /// # Safety
    /// `ptr` 必须指向由 `easycl` 生成的有效静态 `ReflectStructDesc`。
    pub unsafe fn from_ptr(ptr: *const ReflectStructDesc) -> Option<Self> {
        if ptr.is_null() {
            return None;
        }
        let raw = &*ptr;
        let is_v2 = raw.abi_version >= REFLECT_ABI_VERSION
            && (raw.struct_size as usize) >= size_of::<ReflectStructDesc>();
        let is_v1 = raw.abi_version == REFLECT_ABI_VERSION_V1
            && (raw.struct_size as usize) >= REFLECT_STRUCT_DESC_V1_SIZE;
        if !is_v1 && !is_v2 {
            return None;
        }
        if raw.field_count > 0 && raw.fields.is_null() {
            return None;
        }
        let field_stride = if is_v2 && (raw.field_size as usize) >= REFLECT_FIELD_DESC_V1_SIZE {
            raw.field_size as usize
        } else {
            REFLECT_FIELD_DESC_V1_SIZE
        };
        Some(Self {
            raw,
            is_v2,
            field_stride,
        })
    }

    #[inline]
    pub fn as_raw(&self) -> *const ReflectStructDesc {
        self.raw as *const ReflectStructDesc
    }

    #[inline]
    pub fn name(&self) -> &'a str {
        unsafe { cstr_opt(self.raw.name_utf8) }
    }

    #[inline]
    pub fn type_id(&self) -> u32 {
        self.raw.type_id
    }

    #[inline]
    pub fn byte_size(&self) -> u32 {
        self.raw.byte_size
    }

    #[inline]
    pub fn field_count(&self) -> usize {
        self.raw.field_count as usize
    }

    #[inline]
    pub fn new_fn(&self) -> Option<edk_abi::PfnStructSlot> {
        self.raw.new_fn
    }

    #[inline]
    pub fn release_fn(&self) -> Option<edk_abi::PfnStructSlot> {
        self.raw.release_fn
    }

    #[inline]
    pub fn attrs(&self) -> &'a [ReflectAttrKv] {
        if !self.is_v2 || self.raw.attrs.is_null() || self.raw.attr_count == 0 {
            return &[];
        }
        unsafe { slice::from_raw_parts(self.raw.attrs, self.raw.attr_count as usize) }
    }

    #[inline]
    pub fn attr(&self, key: &str) -> Option<&'a str> {
        find_attr_in_slice(self.attrs(), key)
    }

    #[inline]
    pub fn field(&self, idx: usize) -> Option<FieldDescRef<'a>> {
        if idx >= self.raw.field_count as usize || self.raw.fields.is_null() {
            return None;
        }
        let base = unsafe { (self.raw.fields as *const u8).add(idx * self.field_stride) };
        let has_v2_attrs = self.is_v2 && self.field_stride >= size_of::<ReflectFieldDesc>();
        Some(FieldDescRef {
            raw: unsafe { &*(base as *const ReflectFieldDesc) },
            has_v2_attrs,
        })
    }

    #[inline]
    pub fn fields(&self) -> impl Iterator<Item = FieldDescRef<'a>> + 'a {
        let this = *self;
        (0..self.field_count()).filter_map(move |i| this.field(i))
    }
}

/// 安全封装只读 `ReflectFieldDesc` 引用。
#[derive(Copy, Clone)]
pub struct FieldDescRef<'a> {
    raw: &'a ReflectFieldDesc,
    has_v2_attrs: bool,
}

impl<'a> FieldDescRef<'a> {
    #[inline]
    pub fn name(&self) -> &'a str {
        unsafe { cstr_opt(self.raw.name_utf8) }
    }

    #[inline]
    pub fn json_name(&self) -> &'a str {
        let j = unsafe { cstr_opt(self.raw.json_name_utf8) };
        if j.is_empty() {
            self.name()
        } else {
            j
        }
    }

    #[inline]
    pub fn offset(&self) -> usize {
        self.raw.offset as usize
    }

    #[inline]
    pub fn elem_size(&self) -> usize {
        self.raw.elem_size as usize
    }

    #[inline]
    pub fn flags(&self) -> u32 {
        self.raw.flags
    }

    #[inline]
    pub fn type_kind(&self) -> u8 {
        self.raw.type_kind
    }

    #[inline]
    pub fn array_dims(&self) -> u8 {
        self.raw.array_dims
    }

    #[inline]
    pub fn is_array(&self) -> bool {
        (self.raw.flags & edk_abi::reflect_field_flag::IS_ARRAY) != 0 || self.raw.array_dims > 0
    }

    #[inline]
    pub fn sub_desc(&self) -> Option<StructDescRef<'a>> {
        unsafe { StructDescRef::from_ptr(self.raw.sub_desc) }
    }

    #[inline]
    pub fn attrs(&self) -> &'a [ReflectAttrKv] {
        if !self.has_v2_attrs || self.raw.attrs.is_null() || self.raw.attr_count == 0 {
            return &[];
        }
        unsafe { slice::from_raw_parts(self.raw.attrs, self.raw.attr_count as usize) }
    }

    #[inline]
    pub fn attr(&self, key: &str) -> Option<&'a str> {
        find_attr_in_slice(self.attrs(), key)
    }

    #[inline]
    pub fn attr_i32(&self, key: &str) -> Option<i32> {
        self.attr(key)?.trim().parse::<i32>().ok()
    }

    #[inline]
    pub fn attr_bool(&self, key: &str) -> Option<bool> {
        let v = self.attr(key)?.trim();
        if v.is_empty() || v == "真" || v == "1" || v.eq_ignore_ascii_case("true") {
            Some(true)
        } else if v == "假" || v == "0" || v.eq_ignore_ascii_case("false") {
            Some(false)
        } else {
            None
        }
    }
}

/// 封装由 `ArgState::RECEIVE_STRUCT_DESC` 传入的 `ReflectStructArg`。
#[derive(Copy, Clone)]
pub struct StructArgRef<'a> {
    raw: &'a ReflectStructArg,
    desc: StructDescRef<'a>,
}

impl<'a> StructArgRef<'a> {
    /// 从支持库命令参数 `args[i]` 解析 `ReflectStructArg`。
    ///
    /// # Safety
    /// 该参数必须声明了 `ArgState::RECEIVE_STRUCT_DESC`。
    pub unsafe fn from_arg(arg: &MDataInf) -> Option<Self> {
        let addr = arg_raw_ptr_addr(arg);
        if addr == 0 {
            return None;
        }
        Self::from_ptr(addr as *const ReflectStructArg)
    }

    /// # Safety
    /// `ptr` 必须指向调用帧上由 `easycl` 构造的 `ReflectStructArg`。
    pub unsafe fn from_ptr(ptr: *const ReflectStructArg) -> Option<Self> {
        if ptr.is_null() {
            return None;
        }
        let raw = &*ptr;
        if raw.abi_version < REFLECT_ABI_VERSION
            || (raw.struct_size as usize) < size_of::<ReflectStructArg>()
        {
            return None;
        }
        let desc = StructDescRef::from_ptr(raw.desc)?;
        Some(Self { raw, desc })
    }

    #[inline]
    pub fn desc(&self) -> StructDescRef<'a> {
        self.desc
    }

    #[inline]
    pub fn type_id(&self) -> u32 {
        self.raw.type_id
    }

    #[inline]
    pub fn is_by_ref(&self) -> bool {
        (self.raw.flags & reflect_struct_arg_flag::BY_REF) != 0
    }

    #[inline]
    pub fn is_array(&self) -> bool {
        (self.raw.flags & reflect_struct_arg_flag::IS_ARRAY) != 0
    }

    /// 非 `BY_REF` 时直接返回结构体/数组指针；`BY_REF` 时解引用变量槽位返回当前数据指针。
    #[inline]
    pub fn data_ptr(&self) -> *mut c_void {
        if self.raw.data.is_null() {
            return ptr::null_mut();
        }
        if self.is_by_ref() {
            unsafe { *(self.raw.data as *const *mut c_void) }
        } else {
            self.raw.data
        }
    }

    /// 当 `is_by_ref()` 为真时返回可写回的变量槽位 `void**`（供 `new_fn` / `release_fn` / 重建数组使用）。
    #[inline]
    pub fn slot_ptr(&self) -> Option<*mut *mut c_void> {
        if self.is_by_ref() && !self.raw.data.is_null() {
            Some(self.raw.data as *mut *mut c_void)
        } else {
            None
        }
    }
}

/// 封装传给 `hook_cmd_slot` 的通用声明式属性挂钩注册载荷。
#[derive(Copy, Clone)]
pub struct AttrHookRegRef<'a> {
    raw: &'a AttrHookRegistration,
}

impl<'a> AttrHookRegRef<'a> {
    /// 从 `hook_cmd_slot` 命令的首个参数解析 `AttrHookRegistration`。
    ///
    /// # Safety
    /// `arg` 必须来自编译器 `@easy_register_attr_hooks` 传入的 `AttrHookRegistration*`。
    pub unsafe fn from_arg(arg: &MDataInf) -> Option<Self> {
        let addr = arg_raw_ptr_addr(arg);
        if addr == 0 {
            return None;
        }
        Self::from_ptr(addr as *const AttrHookRegistration)
    }

    /// # Safety
    /// `ptr` 必须指向静态生命周期的 `AttrHookRegistration`。
    pub unsafe fn from_ptr(ptr: *const AttrHookRegistration) -> Option<Self> {
        if ptr.is_null() {
            return None;
        }
        let raw = &*ptr;
        if raw.abi_version < ATTR_HOOK_ABI_VERSION
            || (raw.struct_size as usize) < size_of::<AttrHookRegistration>()
        {
            return None;
        }
        Some(Self { raw })
    }

    #[inline]
    pub fn as_raw(&self) -> &'a AttrHookRegistration {
        self.raw
    }

    #[inline]
    pub fn attr_name(&self) -> &'a str {
        unsafe { cstr_opt(self.raw.attr_name_utf8) }
    }

    #[inline]
    pub fn attr_value(&self) -> &'a str {
        strip_attr_quotes(unsafe { cstr_opt(self.raw.attr_value_utf8) })
    }

    #[inline]
    pub fn owner_name(&self) -> &'a str {
        unsafe { cstr_opt(self.raw.owner_name_utf8) }
    }

    #[inline]
    pub fn target_name(&self) -> &'a str {
        unsafe { cstr_opt(self.raw.target_name_utf8) }
    }

    #[inline]
    pub fn target_kind(&self) -> u32 {
        self.raw.target_kind
    }

    #[inline]
    pub fn target_id(&self) -> u32 {
        self.raw.target_id
    }

    #[inline]
    pub fn is_async(&self) -> bool {
        (self.raw.reg_flags & attr_hook_reg_flags::IS_ASYNC) != 0
    }

    #[inline]
    pub fn is_fallible(&self) -> bool {
        (self.raw.reg_flags & attr_hook_reg_flags::IS_FALLIBLE) != 0
    }

    #[inline]
    pub fn has_return(&self) -> bool {
        (self.raw.reg_flags & attr_hook_reg_flags::HAS_RETURN) != 0
    }

    #[inline]
    pub fn return_type(&self) -> u32 {
        self.raw.return_type
    }

    #[inline]
    pub fn owner_attrs(&self) -> &'a [ReflectAttrKv] {
        if self.raw.owner_attrs.is_null() || self.raw.owner_attr_count == 0 {
            return &[];
        }
        unsafe { slice::from_raw_parts(self.raw.owner_attrs, self.raw.owner_attr_count as usize) }
    }

    #[inline]
    pub fn owner_attr(&self, key: &str) -> Option<&'a str> {
        find_attr_in_slice(self.owner_attrs(), key)
    }

    #[inline]
    pub fn target_attrs(&self) -> &'a [ReflectAttrKv] {
        if self.raw.target_attrs.is_null() || self.raw.target_attr_count == 0 {
            return &[];
        }
        unsafe { slice::from_raw_parts(self.raw.target_attrs, self.raw.target_attr_count as usize) }
    }

    #[inline]
    pub fn target_attr(&self, key: &str) -> Option<&'a str> {
        find_attr_in_slice(self.target_attrs(), key)
    }

    #[inline]
    pub fn params(&self) -> &'a [AttrHookParamDesc] {
        if self.raw.params.is_null() || self.raw.param_count == 0 {
            return &[];
        }
        unsafe { slice::from_raw_parts(self.raw.params, self.raw.param_count as usize) }
    }

    #[inline]
    pub fn target_struct(&self) -> Option<StructDescRef<'a>> {
        unsafe { StructDescRef::from_ptr(self.raw.target_struct) }
    }

    #[inline]
    pub fn invoke_thunk(&self) -> Option<PfnAttrHookInvoke> {
        self.raw.invoke_thunk
    }

    /// 调用通用 Thunk，返回 `(status, ret_mdata, err_info)`。
    ///
    /// # Safety
    /// 调用方必须按 `params()` 的类型与所有权约定准备 `args`。
    pub unsafe fn invoke(&self, args: &[MDataInf]) -> (i32, MDataInf, ErrorInfoData) {
        let mut ret = MDataInf::zeroed();
        let mut err = ErrorInfoData::zeroed();
        let Some(thunk) = self.raw.invoke_thunk else {
            return (-1, ret, err);
        };
        let status = thunk(
            args.len() as i32,
            args.as_ptr(),
            &mut ret as *mut MDataInf,
            &mut err as *mut ErrorInfoData as *mut c_void,
        );
        (status, ret, err)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use edk_abi::{
        attr_hook_target_kind, reflect_field_flag, reflect_type, AttrHookParamDesc,
        AttrHookRegistration, MDataInf, ReflectAttrKv, ReflectFieldDesc, ReflectStructArg,
        ReflectStructDesc, SDT_INT, SDT_UINT64,
    };

    unsafe extern "C" fn mock_hook_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let v = (*args).value.int_val;
        if !out_ret.is_null() {
            let mut r = MDataInf::zeroed();
            r.dt_data_type = SDT_INT;
            r.value.int_val = v * 2;
            *out_ret = r;
        }
        0
    }

    #[test]
    fn reflect_v2_desc_attrs_and_struct_arg_roundtrip() {
        let field_attrs = [
            ReflectAttrKv {
                name_utf8: c"字段号".as_ptr(),
                value_utf8: c"3".as_ptr(),
            },
            ReflectAttrKv {
                name_utf8: c"主键".as_ptr(),
                value_utf8: c"真".as_ptr(),
            },
        ];
        let struct_attrs = [ReflectAttrKv {
            name_utf8: c"数据表".as_ptr(),
            value_utf8: c"\"users\"".as_ptr(),
        }];
        let fields = [ReflectFieldDesc {
            name_utf8: c"用户ID".as_ptr(),
            json_name_utf8: c"user_id".as_ptr(),
            sub_desc: ptr::null(),
            offset: 0,
            elem_size: 8,
            flags: reflect_field_flag::REQUIRED,
            type_kind: reflect_type::INT64,
            array_dims: 0,
            reserved: 0,
            attrs: field_attrs.as_ptr(),
            attr_count: field_attrs.len() as u32,
            reserved2: 0,
        }];
        let desc = ReflectStructDesc {
            name_utf8: c"用户".as_ptr(),
            fields: fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0001,
            byte_size: 8,
            field_count: 1,
            flags: 0,
            attrs: struct_attrs.as_ptr(),
            attr_count: struct_attrs.len() as u32,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };
        let mut payload: i64 = 42;
        let mut slot: *mut c_void = (&mut payload as *mut i64) as *mut c_void;
        let sarg = ReflectStructArg {
            desc: &desc,
            data: (&mut slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0001,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let mut md = MDataInf::zeroed();
        md.dt_data_type = SDT_UINT64;
        md.value.uint64_val = (&sarg as *const ReflectStructArg) as usize as u64;

        let parsed = unsafe { StructArgRef::from_arg(&md) }.expect("valid StructArgRef");
        assert!(parsed.is_by_ref());
        assert!(!parsed.is_array());
        assert_eq!(parsed.desc().name(), "用户");
        assert_eq!(parsed.desc().attr("数据表"), Some("users"));
        assert_eq!(parsed.desc().attr("@数据表"), Some("users"));
        let f0 = parsed.desc().field(0).expect("field 0");
        assert_eq!(f0.name(), "用户ID");
        assert_eq!(f0.json_name(), "user_id");
        assert_eq!(f0.attr_i32("字段号"), Some(3));
        assert_eq!(f0.attr_bool("主键"), Some(true));
        assert_eq!(unsafe { *(parsed.data_ptr() as *const i64) }, 42);
    }

    #[test]
    fn attr_hook_registration_parse_and_invoke() {
        let owner_attrs = [ReflectAttrKv {
            name_utf8: c"gRPC服务".as_ptr(),
            value_utf8: c"\"user.UserService\"".as_ptr(),
        }];
        let params = [AttrHookParamDesc {
            name_utf8: c"x".as_ptr(),
            struct_desc: ptr::null(),
            attrs: ptr::null(),
            type_id: SDT_INT,
            attr_count: 0,
        }];
        let reg = AttrHookRegistration {
            attr_name_utf8: c"gRPC方法".as_ptr(),
            attr_value_utf8: c"\"Double\"".as_ptr(),
            owner_name_utf8: c"用户服务".as_ptr(),
            target_name_utf8: c"翻倍".as_ptr(),
            owner_attrs: owner_attrs.as_ptr(),
            target_attrs: ptr::null(),
            params: params.as_ptr(),
            target_struct: ptr::null(),
            invoke_thunk: Some(mock_hook_thunk),
            reserved_ptr: ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::HANDLER,
            reg_flags: attr_hook_reg_flags::HAS_RETURN,
            target_id: 0x0400_0001,
            owner_attr_count: owner_attrs.len() as u32,
            target_attr_count: 0,
            param_count: params.len() as u32,
            return_type: SDT_INT,
            reserved_u32: 0,
        };
        let mut md = MDataInf::zeroed();
        md.dt_data_type = SDT_UINT64;
        md.value.uint64_val = (&reg as *const AttrHookRegistration) as usize as u64;

        let parsed = unsafe { AttrHookRegRef::from_arg(&md) }.expect("valid AttrHookRegRef");
        assert_eq!(parsed.attr_name(), "gRPC方法");
        assert_eq!(parsed.attr_value(), "Double");
        assert_eq!(parsed.owner_attr("gRPC服务"), Some("user.UserService"));
        assert_eq!(parsed.params().len(), 1);

        let mut arg0 = MDataInf::zeroed();
        arg0.dt_data_type = SDT_INT;
        arg0.value.int_val = 21;
        let (st, ret, _err) = unsafe { parsed.invoke(&[arg0]) };
        assert_eq!(st, 0);
        let ret_ty = ret.dt_data_type;
        let ret_val = unsafe { ret.value.int_val };
        assert_eq!(ret_ty, SDT_INT);
        assert_eq!(ret_val, 42);
    }
}
