//! Disk handles used by both ordinary file commands and the EDB engine.

use std::fs::{File, OpenOptions};
use std::io;
use std::ops::{Deref, DerefMut};
use std::path::Path;
use std::time::{Duration, Instant};

// Keep readers and writers out while allowing a staged file to replace the old one.
pub(crate) const SHARE_EXCLUSIVE_REPLACE: i32 = i32::MIN;

pub(crate) struct DiskFile {
    file: File,
    #[cfg(unix)]
    writable: bool,
    // fcntl coalesces adjacent locks. Keep the original boundaries for UnlockFile semantics.
    #[cfg(unix)]
    ranges: Vec<std::ops::Range<u64>>,
}

impl Deref for DiskFile {
    type Target = File;
    fn deref(&self) -> &File {
        &self.file
    }
}

impl DerefMut for DiskFile {
    fn deref_mut(&mut self) -> &mut File {
        &mut self.file
    }
}

impl DiskFile {
    pub(crate) fn open(
        path: &Path,
        writable: bool,
        create: bool,
        truncate: bool,
        share: i32,
    ) -> io::Result<Self> {
        let mut options = OpenOptions::new();
        options.read(true).write(writable).create(create);
        #[cfg(windows)]
        {
            use std::os::windows::fs::OpenOptionsExt;
            const READ: u32 = 1;
            const WRITE: u32 = 2;
            const DELETE: u32 = 4;
            let allowed = match share {
                2 => WRITE,
                3 => READ,
                4 => 0,
                SHARE_EXCLUSIVE_REPLACE => DELETE,
                _ => READ | WRITE | DELETE,
            };
            options.share_mode(allowed).truncate(truncate);
        }
        let file = options.open(path)?;
        #[cfg(unix)]
        {
            use std::os::fd::AsRawFd;
            let share = if share == SHARE_EXCLUSIVE_REPLACE { 4 } else { share };
            if unsafe { oe_runtime_register_share(file.as_raw_fd(), writable.into(), share) } != 0 {
                return Err(io::Error::last_os_error());
            }
            // O_TRUNC at open would destroy data even when another opener denies sharing.
            if truncate {
                file.set_len(0)?;
            }
        }
        #[cfg(not(any(windows, unix)))]
        return Err(io::ErrorKind::Unsupported.into());

        Ok(Self {
            file,
            #[cfg(unix)]
            writable,
            #[cfg(unix)]
            ranges: Vec::new(),
        })
    }

    pub(crate) fn lock_range(&mut self, offset: u64, count: u64, timeout_ms: i32) -> bool {
        retry_lock(timeout_ms, io::ErrorKind::WouldBlock, || self.try_lock_range(offset, count)).is_ok()
    }

    pub(crate) fn try_lock_range(&mut self, offset: u64, count: u64) -> Result<(), io::ErrorKind> {
        if count == 0 {
            return Ok(());
        }
        #[cfg(unix)]
        let range = {
            let end = offset.checked_add(count).ok_or(io::ErrorKind::InvalidInput)?;
            if self.ranges.iter().any(|r| offset < r.end && r.start < end) {
                return Err(io::ErrorKind::InvalidInput);
            }
            offset..end
        };
        self.try_lock(offset, count)?;
        #[cfg(unix)]
        self.ranges.push(range);
        Ok(())
    }

    fn try_lock(&self, offset: u64, count: u64) -> Result<(), io::ErrorKind> {
        #[cfg(windows)]
        {
            use std::os::windows::io::AsRawHandle;
            if super::win_api::lock_file_ex(self.file.as_raw_handle(), offset, count) {
                return Ok(());
            }
            let error = io::Error::last_os_error();
            const ERROR_LOCK_VIOLATION: i32 = 33;
            return Err(if error.raw_os_error() == Some(ERROR_LOCK_VIOLATION) {
                io::ErrorKind::WouldBlock
            } else {
                error.kind()
            });
        }
        #[cfg(unix)]
        {
            use std::os::fd::AsRawFd;
            match unsafe { oe_runtime_lock_range(self.file.as_raw_fd(), offset, count, self.writable.into()) } {
                0 => Ok(()),
                1 => Err(io::ErrorKind::WouldBlock),
                _ => Err(io::ErrorKind::Other),
            }
        }
        #[cfg(not(any(windows, unix)))]
        Err(io::ErrorKind::Unsupported)
    }

    pub(crate) fn unlock_range(&mut self, offset: u64, count: u64) -> bool {
        if count == 0 {
            return true;
        }
        #[cfg(windows)]
        {
            use std::os::windows::io::AsRawHandle;
            super::win_api::unlock_file_ex(self.file.as_raw_handle(), offset, count)
        }
        #[cfg(unix)]
        {
            use std::os::fd::AsRawFd;
            let Some(index) = self.ranges.iter().position(|r| r.start == offset && r.end - r.start == count) else {
                return false;
            };
            if unsafe { oe_runtime_unlock_range(self.file.as_raw_fd(), offset, count) } != 0 {
                return false;
            }
            self.ranges.swap_remove(index);
            true
        }
        #[cfg(not(any(windows, unix)))]
        false
    }
}

/// The attempt returns before sleeping, so its caller can release a registry lock between tries.
pub(crate) fn retry_lock<E: PartialEq>(
    timeout_ms: i32,
    busy: E,
    mut attempt: impl FnMut() -> Result<(), E>,
) -> Result<(), E> {
    let start = Instant::now();
    loop {
        let result = attempt();
        if result.as_ref().err() != Some(&busy)
            || timeout_ms == 0
            || (timeout_ms > 0 && start.elapsed() >= Duration::from_millis(timeout_ms as u64))
        {
            return result;
        }
        std::thread::sleep(Duration::from_millis(1));
    }
}

#[cfg(unix)]
extern "C" {
    fn oe_runtime_register_share(fd: i32, writable: i32, share: i32) -> i32;
    fn oe_runtime_lock_range(fd: i32, offset: u64, count: u64, writable: i32) -> i32;
    fn oe_runtime_unlock_range(fd: i32, offset: u64, count: u64) -> i32;
}
