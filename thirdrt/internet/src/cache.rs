//! 分片并发内存缓存（内存缓存）。

use std::sync::atomic::{AtomicUsize, Ordering};
use std::time::{Duration, Instant};

use dashmap::DashMap;

#[derive(Clone, Debug)]
pub enum CacheValue {
    Text(String),
    Bin(Vec<u8>),
    Json(String),
    Int(i64),
}

#[derive(Clone, Debug)]
struct CacheEntry {
    val: CacheValue,
    expires_at: Option<Instant>,
    touched_at: Instant,
}

impl CacheEntry {
    fn is_expired(&self, now: Instant) -> bool {
        self.expires_at.map(|t| now >= t).unwrap_or(false)
    }
}

pub struct MemoryCacheInner {
    map: DashMap<String, CacheEntry>,
    max_capacity: AtomicUsize,
}

impl MemoryCacheInner {
    pub fn new() -> Self {
        Self {
            map: DashMap::new(),
            max_capacity: AtomicUsize::new(100_000),
        }
    }

    pub fn set_max_capacity(&self, cap: usize) {
        self.max_capacity.store(cap.max(1), Ordering::Release);
        self.evict_if_needed();
    }

    fn evict_if_needed(&self) {
        let cap = self.max_capacity.load(Ordering::Acquire);
        if self.map.len() < cap {
            return;
        }
        let now = Instant::now();
        self.map.retain(|_, v| !v.is_expired(now));
        if self.map.len() < cap {
            return;
        }
        // Evict oldest ~10% (at least 1) entries by touched_at
        let to_remove = ((self.map.len() + 1).saturating_sub(cap)).max((cap / 10).max(1));
        let mut candidates: Vec<(String, Instant)> = self
            .map
            .iter()
            .map(|r| (r.key().clone(), r.value().touched_at))
            .collect();
        candidates.sort_by_key(|(_, ts)| *ts);
        for (k, _) in candidates.into_iter().take(to_remove) {
            self.map.remove(&k);
        }
    }

    fn make_expiry(ttl_secs: i64) -> Option<Instant> {
        if ttl_secs > 0 {
            Some(Instant::now() + Duration::from_secs(ttl_secs as u64))
        } else {
            None
        }
    }

    pub fn set_text(&self, key: &str, val: &str, ttl_secs: i64) {
        self.evict_if_needed();
        let now = Instant::now();
        self.map.insert(
            key.to_string(),
            CacheEntry {
                val: CacheValue::Text(val.to_string()),
                expires_at: Self::make_expiry(ttl_secs),
                touched_at: now,
            },
        );
    }

    pub fn get_text(&self, key: &str) -> Option<String> {
        let now = Instant::now();
        if let Some(mut entry) = self.map.get_mut(key) {
            if entry.is_expired(now) {
                drop(entry);
                self.map.remove(key);
                return None;
            }
            entry.touched_at = now;
            return Some(match &entry.val {
                CacheValue::Text(s) => s.clone(),
                CacheValue::Json(s) => s.clone(),
                CacheValue::Int(n) => n.to_string(),
                CacheValue::Bin(b) => String::from_utf8_lossy(b).into_owned(),
            });
        }
        None
    }

    pub fn set_bin(&self, key: &str, data: Vec<u8>, ttl_secs: i64) {
        self.evict_if_needed();
        let now = Instant::now();
        self.map.insert(
            key.to_string(),
            CacheEntry {
                val: CacheValue::Bin(data),
                expires_at: Self::make_expiry(ttl_secs),
                touched_at: now,
            },
        );
    }

    pub fn get_bin(&self, key: &str) -> Option<Vec<u8>> {
        let now = Instant::now();
        if let Some(mut entry) = self.map.get_mut(key) {
            if entry.is_expired(now) {
                drop(entry);
                self.map.remove(key);
                return None;
            }
            entry.touched_at = now;
            return Some(match &entry.val {
                CacheValue::Bin(b) => b.clone(),
                CacheValue::Text(s) => s.as_bytes().to_vec(),
                CacheValue::Json(s) => s.as_bytes().to_vec(),
                CacheValue::Int(n) => n.to_string().into_bytes(),
            });
        }
        None
    }

    pub fn set_json(&self, key: &str, json_text: &str, ttl_secs: i64) {
        self.evict_if_needed();
        let now = Instant::now();
        self.map.insert(
            key.to_string(),
            CacheEntry {
                val: CacheValue::Json(json_text.to_string()),
                expires_at: Self::make_expiry(ttl_secs),
                touched_at: now,
            },
        );
    }

    pub fn get_json(&self, key: &str) -> Option<String> {
        let now = Instant::now();
        if let Some(mut entry) = self.map.get_mut(key) {
            if entry.is_expired(now) {
                drop(entry);
                self.map.remove(key);
                return None;
            }
            entry.touched_at = now;
            return Some(match &entry.val {
                CacheValue::Json(s) => s.clone(),
                CacheValue::Text(s) => s.clone(),
                CacheValue::Int(n) => n.to_string(),
                CacheValue::Bin(b) => String::from_utf8_lossy(b).into_owned(),
            });
        }
        None
    }

    pub fn incr(&self, key: &str, delta: i64, ttl_secs: i64) -> i64 {
        let now = Instant::now();
        let mut entry = self.map.entry(key.to_string()).or_insert_with(|| CacheEntry {
            val: CacheValue::Int(0),
            expires_at: Self::make_expiry(ttl_secs),
            touched_at: now,
        });
        if entry.is_expired(now) {
            entry.val = CacheValue::Int(delta);
            entry.expires_at = Self::make_expiry(ttl_secs);
            entry.touched_at = now;
            return delta;
        }
        let cur = match &entry.val {
            CacheValue::Int(n) => *n,
            CacheValue::Text(s) | CacheValue::Json(s) => s.trim().parse::<i64>().unwrap_or(0),
            CacheValue::Bin(_) => 0,
        };
        let next = cur.saturating_add(delta);
        entry.val = CacheValue::Int(next);
        if ttl_secs > 0 {
            entry.expires_at = Self::make_expiry(ttl_secs);
        }
        entry.touched_at = now;
        next
    }

    pub fn exists(&self, key: &str) -> bool {
        let now = Instant::now();
        if let Some(entry) = self.map.get(key) {
            if entry.is_expired(now) {
                drop(entry);
                self.map.remove(key);
                return false;
            }
            return true;
        }
        false
    }

    /// Returns remaining TTL in seconds (`-1` = no expiry, `-2` = missing/expired).
    pub fn ttl(&self, key: &str) -> i64 {
        let now = Instant::now();
        if let Some(entry) = self.map.get(key) {
            match entry.expires_at {
                None => return -1,
                Some(exp) => {
                    if now >= exp {
                        drop(entry);
                        self.map.remove(key);
                        return -2;
                    }
                    return exp.saturating_duration_since(now).as_secs() as i64;
                }
            }
        }
        -2
    }

    pub fn delete(&self, key: &str) -> bool {
        self.map.remove(key).is_some()
    }

    pub fn clear(&self) {
        self.map.clear();
    }

    pub fn purge_expired(&self) -> usize {
        let now = Instant::now();
        let before = self.map.len();
        self.map.retain(|_, v| !v.is_expired(now));
        before.saturating_sub(self.map.len())
    }

    pub fn count(&self) -> usize {
        self.purge_expired();
        self.map.len()
    }
}
