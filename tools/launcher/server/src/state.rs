//! What the server has to know after it was stopped: how far a change to a new release got.

use std::path::Path;

use launcher_core::Result;
use launcher_core::disk::write_whole;
use serde::{Deserialize, Serialize};

#[derive(Debug, Default, Serialize, Deserialize)]
pub struct State {
    /// The release that ran the world well last.
    pub good: Option<u32>,
    /// Releases that did not, never taken again.
    pub skipped: Vec<u32>,
    /// While a newer release is on trial, the last save the good one wrote, by its name in `data/save`.
    pub fallback: Option<String>,
}

impl State {
    pub fn read(path: &Path) -> Self {
        let text = std::fs::read(path).unwrap_or_default();
        serde_json::from_slice(&text).unwrap_or_default()
    }

    pub fn write(&self, path: &Path) -> Result<()> {
        write_whole(path, &serde_json::to_vec(self).expect("only numbers and names"))
    }
}
