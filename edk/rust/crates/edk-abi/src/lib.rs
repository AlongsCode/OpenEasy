//! 易语言支持库（EDK）`no_std` C ABI 定义。
//! 与 `edk/include/edk/abi.hpp` 在 32 位（i686）和 64 位（x86_64 / LP64）保持布局一致，由编译期 `size_of` / `offset_of!` 约束。

#![no_std]
#![allow(clippy::missing_safety_doc)]

pub mod gui;

#[cfg(test)]
extern crate std;

/// Helper macro defining an FFI-safe `#[repr(transparent)]` value wrapper.
macro_rules! define_abi_enum {
    ($(#[$meta:meta])* pub struct $name:ident($inner:ty); $($(#[$cmeta:meta])* $cname:ident = $val:expr;)*) => {
        $(#[$meta])*
        #[repr(transparent)]
        #[derive(Copy, Clone, Debug, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
        pub struct $name(pub $inner);

        impl $name {
            $($(#[$cmeta])* pub const $cname: Self = Self($val);)*

            #[inline]
            pub const fn raw(self) -> $inner {
                self.0
            }
        }
    };
}

/// Helper macro defining an FFI-safe `#[repr(transparent)]` bitmask wrapper.
macro_rules! define_abi_flags {
    ($(#[$meta:meta])* pub struct $name:ident($inner:ty); $($(#[$cmeta:meta])* $cname:ident = $val:expr;)*) => {
        $(#[$meta])*
        #[repr(transparent)]
        #[derive(Copy, Clone, Debug, Default, PartialEq, Eq, Hash)]
        pub struct $name(pub $inner);

        impl $name {
            $($(#[$cmeta])* pub const $cname: Self = Self($val);)*

            #[inline]
            pub const fn raw(self) -> $inner {
                self.0
            }

            #[inline]
            pub const fn bits(self) -> $inner {
                self.0
            }

            #[inline]
            pub const fn union(self, rhs: Self) -> Self {
                Self(self.0 | rhs.0)
            }

            #[inline]
            pub const fn intersection(self, rhs: Self) -> Self {
                Self(self.0 & rhs.0)
            }

            #[inline]
            pub const fn contains(self, flag: Self) -> bool {
                (self.0 & flag.0) == flag.0
            }

            #[inline]
            pub const fn intersects(self, flag: Self) -> bool {
                (self.0 & flag.0) != 0
            }
        }

        impl ::core::ops::BitOr for $name {
            type Output = Self;
            #[inline]
            fn bitor(self, rhs: Self) -> Self {
                Self(self.0 | rhs.0)
            }
        }

        impl ::core::ops::BitAnd for $name {
            type Output = Self;
            #[inline]
            fn bitand(self, rhs: Self) -> Self {
                Self(self.0 & rhs.0)
            }
        }
    };
}

mod primitives;
mod flags;
mod notify;
mod types;
mod reflect_attr;
mod services;
mod layout_tests;

pub use self::flags::*;
pub use self::notify::*;
pub use self::primitives::*;
pub use self::reflect_attr::*;
pub use self::services::*;
pub use self::types::*;
