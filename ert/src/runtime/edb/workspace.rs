use super::*;

// 9. Global Workspace Singleton

pub struct Workspace {
    pub(super) dbs: Vec<Database>,
    pub(super) current: Option<usize>,
    pub(super) last_error: i32,
    pub(super) lock_timeout_ms: i32,
    pub(super) next_id: u64,
}

impl Default for Workspace {
    fn default() -> Self {
        Self {
            dbs: Vec::new(),
            current: None,
            last_error: 0,
            lock_timeout_ms: 0,
            next_id: 1,
        }
    }
}

impl Workspace {
    #[inline]
    pub fn last_error(&self) -> i32 {
        self.last_error
    }
    #[inline]
    pub fn set_error(&mut self, err: i32) {
        self.last_error = err;
    }
    #[inline]
    pub fn lock_timeout_ms(&self) -> i32 {
        self.lock_timeout_ms
    }
    #[inline]
    pub fn set_lock_timeout_ms(&mut self, ms: i32) {
        self.lock_timeout_ms = ms;
    }

    pub fn cur_db(&self) -> Option<&Database> {
        self.current.and_then(|i| self.dbs.get(i))
    }
    pub fn cur_db_mut(&mut self) -> Option<&mut Database> {
        self.current.and_then(|i| self.dbs.get_mut(i))
    }

    pub(super) fn db_by_id_mut(&mut self, id: u64) -> Option<&mut Database> {
        self.dbs.iter_mut().find(|d| d.id == id)
    }

    pub fn find_db_index(&self, name: &str) -> Option<usize> {
        if name.is_empty() {
            return None;
        }
        // 1. Alias match (most recently opened first)
        for i in (0..self.dbs.len()).rev() {
            let alias = self.dbs[i].table_alias();
            if !alias.is_empty() && ieq_name(alias, name) {
                return Some(i);
            }
        }
        // 2. Table name match
        for i in (0..self.dbs.len()).rev() {
            if ieq_name(self.dbs[i].table_name(), name) {
                return Some(i);
            }
        }
        // 3. Full path match
        let abs = resolve_abs_path(name, "EDB");
        for i in (0..self.dbs.len()).rev() {
            let fp = self.dbs[i].file_path();
            if ieq_name(fp, &abs) || ieq_name(fp, name) {
                return Some(i);
            }
        }
        None
    }

    pub fn find_db_mut(&mut self, name: &str) -> Option<&mut Database> {
        let idx = self.find_db_index(name)?;
        self.dbs.get_mut(idx)
    }

    pub fn is_opened(&self, path_u8: &str) -> bool {
        if path_u8.is_empty() {
            return false;
        }
        let abs = resolve_abs_path(path_u8, "EDB");
        self.dbs.iter().any(|db| ieq_name(db.file_path(), &abs))
    }

    pub fn is_file_encrypted(&self, path_or_alias: &str) -> bool {
        if let Some(idx) = self.find_db_index(path_or_alias) {
            return self.dbs[idx].is_encrypted();
        }
        let p = resolve_abs_path(path_or_alias, "EDB");
        let Some(mut f) = EdbFile::open(Path::new(&p), false, true, 1, "", 0) else {
            return false;
        };
        let mut magic = [0u8; 4];
        f.read_exact_ok(&mut magic) && u32::from_le_bytes(magic) == EDB_CRYPT_MAGIC
    }

    pub fn open_db(
        &mut self,
        path_u8: &str,
        alias: &str,
        read_only: bool,
        share_mode: i32,
        password: &str,
        index_paths: &[String],
        replace_current: bool,
    ) -> i32 {
        if replace_current {
            if let Some(cur) = self.current {
                self.close_index(cur);
            }
        }
        if path_u8.is_empty() {
            return -3;
        }
        if self.is_opened(path_u8) {
            return -38;
        }

        let id = self.next_id;
        self.next_id += 1;
        let mut db = Database::new(id);
        let st = db.open(path_u8, password, read_only, share_mode, alias, index_paths);
        if st != 0 {
            return st;
        }
        self.dbs.push(db);
        self.current = Some(self.dbs.len() - 1);
        0
    }

    pub fn select_db(&mut self, name: &str) -> i32 {
        match self.find_db_index(name) {
            Some(idx) => {
                self.current = Some(idx);
                0
            }
            None => -66,
        }
    }

    pub(super) fn close_index(&mut self, idx: usize) {
        if idx >= self.dbs.len() {
            return;
        }
        self.dbs[idx].close();
        self.dbs.remove(idx);
        match self.current {
            Some(c) if c == idx => self.current = None,
            Some(c) if idx < c => self.current = Some(c - 1),
            _ => {}
        }
    }

    pub fn close_db(&mut self, name: &str) {
        if name.is_empty() {
            if let Some(cur) = self.current {
                self.close_index(cur);
            }
        } else if let Some(idx) = self.find_db_index(name) {
            self.close_index(idx);
        }
    }

    pub fn close_all(&mut self) {
        for db in &mut self.dbs {
            db.close();
        }
        self.dbs.clear();
        self.current = None;
    }

    pub fn flush_all(&mut self) {
        for db in &mut self.dbs {
            db.flush();
        }
    }

    pub fn copy_password_from_name(&mut self, src_name: &str) -> i32 {
        let Some(cur_idx) = self.current else {
            return -67;
        };
        let Some(src_idx) = self.find_db_index(src_name) else {
            return -66;
        };
        if cur_idx == src_idx {
            return 0;
        }
        let Some(src_f) = self.dbs[src_idx].db_file.as_ref() else {
            return -27;
        };
        let write_hash = src_f.codec.write_hash;
        let write_key = src_f.codec.write_key;
        let enc = src_f.codec.read_active();
        self.dbs[cur_idx].copy_password_codec(&write_hash, &write_key, enc)
    }
}

pub(super) static WORKSPACE: OnceLock<Mutex<Workspace>> = OnceLock::new();

pub(super) fn workspace_mutex() -> &'static Mutex<Workspace> {
    WORKSPACE.get_or_init(|| {
        crate::runtime::core_app::register_teardown_hook(close_all);
        Mutex::new(Workspace::default())
    })
}

pub fn with_workspace<R>(f: impl FnOnce(&mut Workspace) -> R) -> R {
    let mut guard = workspace_mutex()
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    f(&mut guard)
}

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
#[derive(Debug, PartialEq)]
pub(super) enum DbLockError {
    Busy,
    Status(i32),
}

#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) enum LockTarget {
    Database,
    RecordCount,
    Record(i32), // Easy Language record numbers start at 1.
}

impl LockTarget {
    #[cfg_attr(feature = "win32-provider", allow(dead_code))]
    pub(super) fn range(&self, db: &Database) -> Result<(u64, u64), i32> {
        match *self {
            Self::Database => Ok((0x7fff_f000, 1)),
            Self::RecordCount => Ok((16, 8)),
            Self::Record(n) if n > 0 => Ok((db.field_file_offset(n - 1, None) as u64, 1)),
            Self::Record(_) => Err(-60),
        }
    }
}

/// Pin the original table by workspace ID. Closing it cancels a waiter, and
/// selecting another table during a wait never redirects the outstanding lock.
#[cfg_attr(feature = "win32-provider", allow(dead_code))]
pub(crate) fn lock_current(targets: impl IntoIterator<Item = LockTarget>) -> bool {
    let selected = with_workspace(|ws| {
        if let Some(db) = ws.cur_db() {
            Some((db.id, ws.lock_timeout_ms()))
        } else {
            ws.set_error(-67);
            None
        }
    });
    let Some((id, timeout)) = selected else { return false };
    for target in targets {
        let result = retry_lock(timeout, DbLockError::Busy, || with_workspace(|ws| {
            let db = ws.db_by_id_mut(id).ok_or(DbLockError::Status(-67))?;
            let (off, len) = target.range(db).map_err(DbLockError::Status)?;
            db.try_lock_offset(off, len)
        }));
        if let Err(err) = result {
            let status = match err {
                DbLockError::Busy => -13,
                DbLockError::Status(code) => code,
            };
            with_workspace(|ws| ws.set_error(status));
            return false;
        }
    }
    with_workspace(|ws| ws.set_error(0));
    true
}

/// Cleanup hook invoked during `NL_FREE_LIB_DATA` in `src/lib.rs`.
pub fn close_all() {
    with_workspace(|ws| ws.close_all());
}
