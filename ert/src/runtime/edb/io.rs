use super::*;

// 2. EDB disk stream and NUL-terminated on-disk password digest

pub fn easy_password_md5(data: &[u8]) -> [u8; 33] {
    let mut field = [0; 33];
    field[..32].copy_from_slice(&crypt::easy_password_md5(data));
    field
}

pub(super) struct EdbFile {
    pub(super) file: DiskFile,
    pub(super) can_read: bool,
    pub(super) can_write: bool,
    pub(super) codec: BlockRc4Codec,
}

impl EdbFile {
    // Match the original create + shareExclusive contract. Acquire all files
    // in an EDB/EDT pair before truncating either, including through aliases.
    pub(super) fn reserve_output(path: &Path, failure: i32) -> Result<Self, i32> {
        let file = DiskFile::open(path, true, true, false, 4).map_err(|err| {
            #[cfg(windows)]
            let busy = err.raw_os_error() == Some(32); // ERROR_SHARING_VIOLATION
            #[cfg(not(windows))]
            let busy = err.kind() == ErrorKind::WouldBlock;
            if busy { -12 } else { failure }
        })?;
        Ok(Self::from_disk(file, true, "", 0))
    }

    pub(super) fn open(
        path: &Path,
        create_truncate: bool,
        read_only: bool,
        share_mode: i32,
        password: &str,
        plain_offset: i32,
    ) -> Option<Self> {
        let can_write = !read_only || create_truncate;
        let file =
            DiskFile::open(path, can_write, create_truncate, create_truncate, share_mode).ok()?;
        Some(Self::from_disk(file, can_write, password, plain_offset))
    }

    fn from_disk(file: DiskFile, can_write: bool, password: &str, plain_offset: i32) -> Self {
        let mut codec = BlockRc4Codec::default();
        codec.set_password(password, plain_offset);
        Self {
            file,
            can_read: true,
            can_write,
            codec,
        }
    }

    pub(super) fn flush(&mut self) {
        let _ = self.file.flush();
    }

    pub(super) fn tell(&mut self) -> i64 {
        self.file
            .stream_position()
            .map(|v| v as i64)
            .unwrap_or(-1)
    }

    pub(super) fn seek_set(&mut self, offset: i64) -> bool {
        if offset < 0 {
            return false;
        }
        self.file.seek(SeekFrom::Start(offset as u64)).is_ok()
    }

    pub(super) fn length(&mut self) -> i64 {
        self.file
            .metadata()
            .map(|m| m.len() as i64)
            .unwrap_or(-1)
    }

    pub(super) fn read_buf(&mut self, dst: &mut [u8]) -> usize {
        if dst.is_empty() || !self.can_read {
            return 0;
        }
        let pos = if self.codec.read_active() {
            self.tell()
        } else {
            0
        };
        let mut total = 0usize;
        while total < dst.len() {
            match self.file.read(&mut dst[total..]) {
                Ok(0) => break,
                Ok(n) => total += n,
                Err(_) => break,
            }
        }
        if total > 0 && self.codec.read_active() {
            self.codec.transform(pos, &mut dst[..total], true);
        }
        total
    }

    pub(super) fn read_exact_ok(&mut self, dst: &mut [u8]) -> bool {
        self.read_buf(dst) == dst.len()
    }

    pub(super) fn write_all_ok(&mut self, src: &[u8]) -> bool {
        if src.is_empty() {
            return true;
        }
        if !self.can_write {
            return false;
        }
        if !self.codec.write_active() {
            return self.file.write_all(src).is_ok();
        }
        let pos = self.tell();
        if pos < 0 {
            return false;
        }
        let mut enc = src.to_vec();
        self.codec.transform(pos, &mut enc, false);
        self.file.write_all(&enc).is_ok()
    }

    pub(super) fn write_zeros(&mut self, mut n: usize) -> bool {
        if n == 0 {
            return true;
        }
        let z = [0u8; 512];
        while n > 0 {
            let chunk = n.min(z.len());
            if !self.write_all_ok(&z[..chunk]) {
                return false;
            }
            n -= chunk;
        }
        true
    }

    pub(super) fn truncate(&mut self, new_len: i64) -> bool {
        if !self.can_write {
            return false;
        }
        let _ = self.file.flush();
        self.file.set_len(new_len.max(0) as u64).is_ok()
    }

    pub(super) fn change_password_raw(&mut self, new_hash: &[u8; 32], new_key: &Rc4Key) -> bool {
        if self.codec.write_hash == *new_hash && self.codec.write_key == *new_key {
            return true;
        }
        if !self.can_read || !self.can_write {
            return false;
        }
        self.codec.write_hash = *new_hash;
        self.codec.write_key = *new_key;

        let orig_pos = self.tell();
        let total_len = self.length();
        let mut ok = true;
        if total_len > self.codec.encryption_offset {
            if !self.seek_set(self.codec.encryption_offset) {
                ok = false;
            } else {
                let mut buf = vec![0u8; 10_240];
                loop {
                    let pos = self.tell();
                    let got = self.read_buf(&mut buf);
                    if got == 0 {
                        break;
                    }
                    if !self.seek_set(pos) || !self.write_all_ok(&buf[..got]) {
                        ok = false;
                        break;
                    }
                    if got < buf.len() {
                        break;
                    }
                }
            }
        }
        if ok {
            let _ = self.seek_set(orig_pos.max(0));
            self.codec.read_hash = self.codec.write_hash;
            self.codec.read_key = self.codec.write_key;
            true
        } else {
            self.codec.write_hash = self.codec.read_hash;
            self.codec.write_key = self.codec.read_key;
            let _ = self.seek_set(orig_pos.max(0));
            false
        }
    }

    pub(super) fn change_password(&mut self, new_pwd: &str) -> bool {
        let mut hash = [0u8; 32];
        let mut key = Rc4Key::default();
        if !new_pwd.is_empty() {
            let bytes = new_pwd.as_bytes();
            key = crypt::rc4_prepare_key(bytes);
            hash = crypt::easy_password_md5(bytes);
        }
        self.change_password_raw(&hash, &key)
    }
}
