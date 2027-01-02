//! Hardware disk identification helpers for `ert_sys_io`.

pub(crate) fn get_h_disk_code() -> i32 {
    #[cfg(windows)]
        {
            use core::ffi::c_void;
            use crate::runtime::value;

            #[repr(C)]
            struct StoragePropertyQuery {
                property_id: u32,
                query_type: u32,
                additional_parameters: [u8; 4],
            }

            #[link(name = "kernel32")]
            extern "system" {
                fn CreateFileW(
                    lpFileName: *const u16,
                    dwDesiredAccess: u32,
                    dwShareMode: u32,
                    lpSecurityAttributes: *mut c_void,
                    dwCreationDisposition: u32,
                    dwFlagsAndAttributes: u32,
                    hTemplateFile: *mut c_void,
                ) -> *mut c_void;
                fn DeviceIoControl(
                    hDevice: *mut c_void,
                    dwIoControlCode: u32,
                    lpInBuffer: *const c_void,
                    nInBufferSize: u32,
                    lpOutBuffer: *mut c_void,
                    nOutBufferSize: u32,
                    lpBytesReturned: *mut u32,
                    lpOverlapped: *mut c_void,
                ) -> i32;
                fn CloseHandle(hObject: *mut c_void) -> i32;
                fn GetVolumeInformationW(
                    lpRootPathName: *const u16,
                    lpVolumeNameBuffer: *mut u16,
                    nVolumeNameSize: u32,
                    lpVolumeSerialNumber: *mut u32,
                    lpMaximumComponentLength: *mut u32,
                    lpFileSystemFlags: *mut u32,
                    lpFileSystemNameBuffer: *mut u16,
                    nFileSystemNameSize: u32,
                ) -> i32;
            }

            const INVALID_HANDLE_VALUE: *mut c_void = (-1isize) as *mut c_void;
            const FILE_SHARE_READ: u32 = 1;
            const FILE_SHARE_WRITE: u32 = 2;
            const OPEN_EXISTING: u32 = 3;
            const IOCTL_STORAGE_QUERY_PROPERTY: u32 = 0x002D_1400;

            let path = value::utf8_to_wide_null(r"\\.\PhysicalDrive0");
            let h = unsafe {
                CreateFileW(
                    path.as_ptr(),
                    0,
                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                    core::ptr::null_mut(),
                    OPEN_EXISTING,
                    0,
                    core::ptr::null_mut(),
                )
            };
            if !h.is_null() && h != INVALID_HANDLE_VALUE {
                let query = StoragePropertyQuery {
                    property_id: 0,
                    query_type: 0,
                    additional_parameters: [0; 4],
                };
                let mut buf = [0u8; 1024];
                let mut returned: u32 = 0;
                let ok = unsafe {
                    DeviceIoControl(
                        h,
                        IOCTL_STORAGE_QUERY_PROPERTY,
                        (&query as *const StoragePropertyQuery) as *const c_void,
                        core::mem::size_of::<StoragePropertyQuery>() as u32,
                        buf.as_mut_ptr() as *mut c_void,
                        buf.len() as u32,
                        &mut returned,
                        core::ptr::null_mut(),
                    )
                };
                unsafe { CloseHandle(h) };
                if ok != 0 && returned >= 32 {
                    let len = (returned as usize).min(buf.len());
                    let mut hash: u32 = 0x811C_9DC5;
                    for &off_pos in &[16usize, 20, 24, 28] {
                        if off_pos + 4 <= len {
                            let off = u32::from_le_bytes([
                                buf[off_pos],
                                buf[off_pos + 1],
                                buf[off_pos + 2],
                                buf[off_pos + 3],
                            ]) as usize;
                            if off > 0 && off < len {
                                for &b in &buf[off..len] {
                                    if b == 0 {
                                        break;
                                    }
                                    hash ^= b as u32;
                                    hash = hash.wrapping_mul(0x0100_0193);
                                }
                            }
                        }
                    }
                    if hash == 0x811C_9DC5 {
                        for &b in &buf[..len] {
                            hash ^= b as u32;
                            hash = hash.wrapping_mul(0x0100_0193);
                        }
                    }
                    let code = hash as i32;
                    return if code == 0 { 1 } else { code };
                }
            }

            let root = value::utf8_to_wide_null("C:\\");
            let mut serial: u32 = 0;
            let ok = unsafe {
                GetVolumeInformationW(
                    root.as_ptr(),
                    core::ptr::null_mut(),
                    0,
                    &mut serial,
                    core::ptr::null_mut(),
                    core::ptr::null_mut(),
                    core::ptr::null_mut(),
                    0,
                )
            };
            if ok != 0 {
                return serial as i32;
            }
            0
        }
        #[cfg(target_os = "linux")]
        {
            crate::runtime::file_io::linux::disk_code(std::path::Path::new("/sys/block"))
        }
        #[cfg(not(any(windows, target_os = "linux")))]
        {
            0
        }
}
