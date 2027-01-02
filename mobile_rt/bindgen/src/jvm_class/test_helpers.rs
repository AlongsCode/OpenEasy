//! Builder for constructing synthetic valid JVM `.class` bytecode buffers in unit tests.

use super::CLASS_MAGIC;

/// Builder for constructing synthetic valid JVM `.class` bytecode buffers in unit tests.
pub struct SyntheticClassBuilder {
    pool: Vec<Vec<u8>>,
    pool_slots: u16,
    access_flags: u16,
    this_class: u16,
    super_class: u16,
    interfaces: Vec<u16>,
    methods: Vec<(u16, u16, u16, Vec<(u16, Vec<u8>)>)>,
}

impl SyntheticClassBuilder {
    pub fn new(access_flags: u16) -> Self {
        Self {
            pool: Vec::new(),
            pool_slots: 1,
            access_flags,
            this_class: 0,
            super_class: 0,
            interfaces: Vec::new(),
            methods: Vec::new(),
        }
    }

    pub fn add_utf8(&mut self, s: &str) -> u16 {
        self.add_utf8_raw(s.as_bytes())
    }

    pub fn add_utf8_raw(&mut self, bytes: &[u8]) -> u16 {
        let idx = self.pool_slots;
        let mut entry = Vec::with_capacity(3 + bytes.len());
        entry.push(1u8);
        entry.extend_from_slice(&(bytes.len() as u16).to_be_bytes());
        entry.extend_from_slice(bytes);
        self.pool.push(entry);
        self.pool_slots += 1;
        idx
    }

    pub fn add_class(&mut self, internal_name: &str) -> u16 {
        let name_idx = self.add_utf8(internal_name);
        let idx = self.pool_slots;
        let mut entry = vec![7u8];
        entry.extend_from_slice(&name_idx.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 1;
        idx
    }

    pub fn add_long(&mut self, v: i64) -> u16 {
        let idx = self.pool_slots;
        let mut entry = vec![5u8];
        entry.extend_from_slice(&v.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 2; // 2-slot entry
        idx
    }

    pub fn add_double(&mut self, v: f64) -> u16 {
        let idx = self.pool_slots;
        let mut entry = vec![6u8];
        entry.extend_from_slice(&v.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 2; // 2-slot entry
        idx
    }

    pub fn add_integer(&mut self, v: i32) -> u16 {
        let idx = self.pool_slots;
        let mut entry = vec![3u8];
        entry.extend_from_slice(&v.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 1;
        idx
    }

    pub fn add_name_and_type(&mut self, name: &str, desc: &str) -> u16 {
        let n = self.add_utf8(name);
        let d = self.add_utf8(desc);
        let idx = self.pool_slots;
        let mut entry = vec![12u8];
        entry.extend_from_slice(&n.to_be_bytes());
        entry.extend_from_slice(&d.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 1;
        idx
    }

    pub fn add_invoke_dynamic(&mut self, bsm: u16, nat: u16) -> u16 {
        let idx = self.pool_slots;
        let mut entry = vec![18u8];
        entry.extend_from_slice(&bsm.to_be_bytes());
        entry.extend_from_slice(&nat.to_be_bytes());
        self.pool.push(entry);
        self.pool_slots += 1;
        idx
    }

    pub fn set_this_class(&mut self, internal_name: &str) {
        self.this_class = self.add_class(internal_name);
    }

    pub fn set_super_class(&mut self, internal_name: &str) {
        self.super_class = self.add_class(internal_name);
    }

    pub fn add_interface(&mut self, internal_name: &str) {
        let idx = self.add_class(internal_name);
        self.interfaces.push(idx);
    }

    pub fn add_method(
        &mut self,
        flags: u16,
        name: &str,
        descriptor: &str,
        param_names: &[&str],
    ) {
        let n_idx = self.add_utf8(name);
        let d_idx = self.add_utf8(descriptor);
        let mut attrs = Vec::new();
        if !param_names.is_empty() {
            let attr_name_idx = self.add_utf8("MethodParameters");
            let mut payload = vec![param_names.len() as u8];
            for p in param_names {
                let p_idx = self.add_utf8(p);
                payload.extend_from_slice(&p_idx.to_be_bytes());
                payload.extend_from_slice(&0u16.to_be_bytes());
            }
            attrs.push((attr_name_idx, payload));
        }
        self.methods.push((flags, n_idx, d_idx, attrs));
    }

    pub fn build(self) -> Vec<u8> {
        let mut out = Vec::new();
        out.extend_from_slice(&CLASS_MAGIC.to_be_bytes());
        out.extend_from_slice(&0u16.to_be_bytes()); // minor
        out.extend_from_slice(&61u16.to_be_bytes()); // major (Java 17)
        out.extend_from_slice(&self.pool_slots.to_be_bytes());
        for entry in &self.pool {
            out.extend_from_slice(entry);
        }
        out.extend_from_slice(&self.access_flags.to_be_bytes());
        out.extend_from_slice(&self.this_class.to_be_bytes());
        out.extend_from_slice(&self.super_class.to_be_bytes());
        out.extend_from_slice(&(self.interfaces.len() as u16).to_be_bytes());
        for iface in &self.interfaces {
            out.extend_from_slice(&iface.to_be_bytes());
        }
        out.extend_from_slice(&0u16.to_be_bytes()); // fields_count = 0
        out.extend_from_slice(&(self.methods.len() as u16).to_be_bytes());
        for (flags, n_idx, d_idx, attrs) in &self.methods {
            out.extend_from_slice(&flags.to_be_bytes());
            out.extend_from_slice(&n_idx.to_be_bytes());
            out.extend_from_slice(&d_idx.to_be_bytes());
            out.extend_from_slice(&(attrs.len() as u16).to_be_bytes());
            for (attr_name_idx, payload) in attrs {
                out.extend_from_slice(&attr_name_idx.to_be_bytes());
                out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
                out.extend_from_slice(payload);
            }
        }
        out.extend_from_slice(&0u16.to_be_bytes()); // class attributes_count = 0
        out
    }
}
