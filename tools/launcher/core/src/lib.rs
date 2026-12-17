//! Everything the launcher and the server program share. docs/design/launcher.md says who owns what.

pub mod data;
pub mod disk;
pub mod error;
pub mod feed;
pub mod ini;
pub mod install;
pub mod launch;
pub mod lock;
pub mod query;
pub mod release;
pub mod start;
pub mod update;

pub use error::{Error, Result};
