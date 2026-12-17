//! The game's config files, edited line by line so everything the launcher does not name stays as it is.

use std::path::Path;

use crate::disk::write_whole;
use crate::error::{At, Result};

#[derive(Clone, Debug, Default)]
pub struct Ini {
    lines: Vec<String>,
}

impl Ini {
    pub fn parse(text: &str) -> Self {
        Self { lines: text.lines().map(str::to_owned).collect() }
    }

    pub fn read(path: &Path) -> Result<Self> {
        let bytes = std::fs::read(path).at(path)?;
        Ok(Self::parse(&String::from_utf8_lossy(&bytes)))
    }

    /// An empty file when there is none yet, as before the first start.
    pub fn read_or_empty(path: &Path) -> Result<Self> {
        if path.exists() { Self::read(path) } else { Ok(Self::default()) }
    }

    pub fn write(&self, path: &Path) -> Result<()> {
        let mut text = self.lines.join("\n");
        text.push('\n');
        write_whole(path, text.as_bytes())
    }

    pub fn sections(&self) -> Vec<String> {
        self.lines.iter().filter_map(|line| header(line)).map(str::to_owned).collect()
    }

    pub fn entries(&self, section: &str) -> Vec<(String, String)> {
        let Some((start, end)) = self.span(section) else { return Vec::new() };
        let entry = |line: &String| entry(line).map(|(key, value)| (key.to_owned(), value.to_owned()));
        self.lines[start..end].iter().filter_map(entry).collect()
    }

    pub fn get(&self, section: &str, key: &str) -> Option<String> {
        self.entries(section).into_iter().find(|(name, _)| name == key).map(|(_, value)| value)
    }

    pub fn set(&mut self, section: &str, key: &str, value: &str) {
        let (start, end) = self.span_or_new(section);
        let line = format!("{key} = {value}");
        let old = self.lines[start..end].iter().position(|line| entry(line).is_some_and(|(name, _)| name == key));
        match old {
            Some(index) => self.lines[start + index] = line,
            None => self.lines.insert(self.last_entry(start, end), line),
        }
    }

    pub fn replace_section(&mut self, section: &str, entries: &[(String, String)]) {
        let (start, end) = self.span_or_new(section);
        let mut lines: Vec<String> = entries.iter().map(|(key, value)| format!("{key} = {value}")).collect();
        lines.push(String::new());
        self.lines.splice(start..end, lines);
    }

    /// The lines after a section's header, up to the next one.
    fn span(&self, section: &str) -> Option<(usize, usize)> {
        let start = self.lines.iter().position(|line| header(line) == Some(section))? + 1;
        let length = self.lines[start..].iter().position(|line| header(line).is_some());
        Some((start, length.map_or(self.lines.len(), |length| start + length)))
    }

    fn span_or_new(&mut self, section: &str) -> (usize, usize) {
        if let Some(span) = self.span(section) {
            return span;
        }
        if self.lines.last().is_some_and(|line| !line.is_empty()) {
            self.lines.push(String::new());
        }
        self.lines.push(format!("[{section}]"));
        (self.lines.len(), self.lines.len())
    }

    /// Where a new entry goes: above the blank lines that end a section.
    fn last_entry(&self, start: usize, end: usize) -> usize {
        let used = self.lines[start..end].iter().rposition(|line| !line.trim().is_empty());
        used.map_or(start, |index| start + index + 1)
    }
}

fn header(line: &str) -> Option<&str> {
    line.trim().strip_prefix('[')?.strip_suffix(']')
}

fn entry(line: &str) -> Option<(&str, &str)> {
    let line = line.trim();
    if line.is_empty() || line.starts_with([';', '#', '[']) {
        return None;
    }
    let (key, value) = line.split_once('=').unwrap_or((line, ""));
    Some((key.trim(), value.trim()))
}

/// The value in the quotes the game strips. It reads no escapes, so a quote inside cannot stay.
pub fn quoted(text: &str) -> String {
    format!("\"{}\"", text.replace(['"', '\n', '\r'], ""))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn edits_keep_everything_else() {
        let mut ini = Ini::parse("; note\n[a]\nx = 1\n\n[b]\ny = 2");
        ini.set("a", "z", "3");
        ini.set("b", "y", "4");
        ini.set("c", "new", "5");
        assert_eq!(ini.lines.join("\n"), "; note\n[a]\nx = 1\nz = 3\n\n[b]\ny = 4\n\n[c]\nnew = 5");
    }

    #[test]
    fn a_key_with_no_value_and_a_value_with_equals_signs() {
        let ini = Ini::parse("[a]\nlone\nx = b=c\n");
        assert_eq!(ini.get("a", "lone").as_deref(), Some(""));
        assert_eq!(ini.get("a", "x").as_deref(), Some("b=c"));
    }

    #[test]
    fn the_last_section_can_be_replaced() {
        let mut ini = Ini::parse("[a]\nx = 1\n[b]\ny = 2\n");
        ini.replace_section("b", &[("k".into(), "v".into())]);
        assert_eq!(ini.entries("b"), [("k".to_owned(), "v".to_owned())]);
        assert_eq!(ini.entries("a").len(), 1);
    }
}
