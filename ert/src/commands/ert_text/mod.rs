//! Implementation submodules backing `commands::ert_text`.

pub(crate) mod pinyin_ops;
pub(crate) mod search_replace;
pub(crate) mod slice_chr;
pub(crate) mod transform_comp;
pub(crate) mod unicode_ops;
#[cfg(test)]
mod tests;
