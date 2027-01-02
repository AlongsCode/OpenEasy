//! Unit and integration tests for OpenEasy MiniERT, split into focused submodules.

mod core_tests;
mod edk_tests;
mod ffi_safety_tests;

use core::ffi::c_char;
use core::ptr;
use std::ffi::{CStr, CString};
use std::sync::Mutex;

use crate::jni_bridge::*;

// Serialize tests that inspect global allocator or global runtime error state.
pub(super) static GLOBAL_STATE_LOCK: Mutex<()> = Mutex::new(());

pub(super) struct MockByteArray {
    pub bytes: Vec<u8>,
    pub released: bool,
}

pub(super) struct MockJString {
    pub cstr: CString,
    pub released: usize,
}

impl MockJString {
    pub fn new(s: &str) -> Self {
        Self {
            cstr: CString::new(s).unwrap(),
            released: 0,
        }
    }

    pub fn as_jstring(&mut self) -> JString {
        (self as *mut Self) as JString
    }
}

pub(super) fn make_mock_jni_vtable() -> JNINativeInterface {
    unsafe extern "system" fn mock_get_version(_env: *mut JNIEnv) -> JInt {
        JNI_VERSION_1_6
    }

    unsafe extern "system" fn mock_new_string_utf(
        _env: *mut JNIEnv,
        utf: *const c_char,
    ) -> JString {
        let s = CStr::from_ptr(utf).to_str().unwrap().to_owned();
        Box::into_raw(Box::new(s)) as JString
    }

    unsafe extern "system" fn mock_get_string_utf_length(
        _env: *mut JNIEnv,
        string: JString,
    ) -> JSize {
        let s = &*(string as *const MockJString);
        s.cstr.as_bytes().len() as JSize
    }

    unsafe extern "system" fn mock_get_string_utf_chars(
        _env: *mut JNIEnv,
        string: JString,
        is_copy: *mut JBoolean,
    ) -> *const c_char {
        if !is_copy.is_null() {
            *is_copy = JNI_FALSE;
        }
        let s = &*(string as *const MockJString);
        s.cstr.as_ptr()
    }

    unsafe extern "system" fn mock_release_string_utf_chars(
        _env: *mut JNIEnv,
        string: JString,
        utf: *const c_char,
    ) {
        let s = &mut *(string as *mut MockJString);
        assert_eq!(utf, s.cstr.as_ptr());
        s.released += 1;
    }

    unsafe extern "system" fn mock_get_array_length(
        _env: *mut JNIEnv,
        array: JArray,
    ) -> JSize {
        let arr = &*(array as *const MockByteArray);
        arr.bytes.len() as JSize
    }

    unsafe extern "system" fn mock_get_byte_array_elements(
        _env: *mut JNIEnv,
        array: JByteArray,
        is_copy: *mut JBoolean,
    ) -> *mut JByte {
        if !is_copy.is_null() {
            *is_copy = JNI_FALSE;
        }
        let arr = &mut *(array as *mut MockByteArray);
        arr.bytes.as_mut_ptr() as *mut JByte
    }

    unsafe extern "system" fn mock_release_byte_array_elements(
        _env: *mut JNIEnv,
        array: JByteArray,
        _elems: *mut JByte,
        mode: JInt,
    ) {
        assert_eq!(mode, JNI_ABORT);
        let arr = &mut *(array as *mut MockByteArray);
        arr.released = true;
    }

    JNINativeInterface {
        _pad0: [ptr::null(); 4],
        get_version: mock_get_version,
        _pad1: [ptr::null(); 162],
        new_string_utf: mock_new_string_utf,
        get_string_utf_length: mock_get_string_utf_length,
        get_string_utf_chars: mock_get_string_utf_chars,
        release_string_utf_chars: mock_release_string_utf_chars,
        get_array_length: mock_get_array_length,
        _pad3: [ptr::null(); 12],
        get_byte_array_elements: mock_get_byte_array_elements,
        _pad4: [ptr::null(); 7],
        release_byte_array_elements: mock_release_byte_array_elements,
        _pad5: [ptr::null(); 40],
    }
}
