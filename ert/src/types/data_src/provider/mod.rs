//! `DataProvider` trait, shared base metadata, and in-memory `NormalProvider`.

mod normal;
mod traits;

pub(crate) use normal::NormalProvider;
pub(crate) use traits::{DataProvider, ProviderBase};
