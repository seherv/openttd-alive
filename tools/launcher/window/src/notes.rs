//! What the right window says: a release's notes from GitHub, and the credits.

use std::time::{SystemTime, UNIX_EPOCH};

use launcher_core::feed::Published;

const MONTHS: [&str; 12] = [
    "January",
    "February",
    "March",
    "April",
    "May",
    "June",
    "July",
    "August",
    "September",
    "October",
    "November",
    "December",
];
const SECONDS_A_YEAR: f64 = 365.2425 * 86400.0;

/// A heading with something at its right end, and the lines below it.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Note {
    pub head: String,
    pub side: String,
    pub lines: Vec<String>,
}

impl Note {
    pub fn new(head: &str, side: &str, lines: &[&str]) -> Self {
        Self {
            head: head.to_owned(),
            side: side.to_owned(),
            lines: lines.iter().map(|&line| line.to_owned()).collect(),
        }
    }
}

impl From<&Published> for Note {
    fn from(release: &Published) -> Self {
        Self {
            head: format!("Release {}", release.number),
            side: day(&release.date, this_year()),
            lines: plain_lines(&release.notes),
        }
    }
}

/// The notes are markdown, where a list's line can go on in the next one.
fn plain_lines(notes: &str) -> Vec<String> {
    let mut lines: Vec<String> = Vec::new();
    let mut goes_on = false;
    for line in notes.lines().map(str::trim) {
        let item = line.strip_prefix("- ").or_else(|| line.strip_prefix("* "));
        let is_item = item.is_some() || is_numbered(line);
        let text = item.unwrap_or(line).trim_start_matches('#').trim().replace(['`', '*'], "");
        match lines.last_mut() {
            Some(last) if goes_on && !is_item && !text.is_empty() => {
                last.push(' ');
                last.push_str(&text);
            }
            _ if text.is_empty() => {}
            _ => lines.push(text),
        }
        goes_on = !line.is_empty() && !line.starts_with('#');
    }
    lines
}

/// `1. Text`, which keeps its number. A year that ends a sentence can start a line too, so only short numbers count.
fn is_numbered(line: &str) -> bool {
    let number = line.split_once(". ").map_or("", |(number, _)| number);
    (1..=2).contains(&number.len()) && number.bytes().all(|byte| byte.is_ascii_digit())
}

/// `2026-12-16` as `16 December`, with its year when that is another one.
fn day(date: &str, this_year: i32) -> String {
    let mut parts = date.split('-').map(str::parse::<i32>);
    let (Some(Ok(year)), Some(Ok(month)), Some(Ok(day))) = (parts.next(), parts.next(), parts.next()) else {
        return String::new();
    };
    let Some(name) = usize::try_from(month - 1).ok().and_then(|month| MONTHS.get(month)) else {
        return String::new();
    };
    if year == this_year { format!("{day} {name}") } else { format!("{day} {name} {year}") }
}

fn this_year() -> i32 {
    let seconds = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs_f64();
    1970 + (seconds / SECONDS_A_YEAR) as i32
}

pub fn credits() -> Vec<Note> {
    vec![
        Note::new("OpenTTD and JGR's Patch Pack", "GPL v2", &["The game this is built on."]),
        Note::new("OpenGFX", "GPL v2", &["The base pictures."]),
        Note::new("OpenSFX", "CC BY-SA 3.0", &["The sounds."]),
        Note::new("OpenMSX", "GPL v2", &["The music."]),
        Note::new("ITL Houses", "GPL v3", &["Town houses."]),
        Note::new("World Airliners Set", "GPL v3", &["The aircraft and their sounds."]),
        Note::new("FIRS, 2cc Trains and OpenGFX+ Trains", "GPL v2", &["Industries and trains."]),
        Note::new("Road Hog, Squid Ate FISH, SHARK and Unsinkable Sam", "GPL v2", &["Trams and ships."]),
        Note::new("Everybody by name", "", &["In CREDITS.md at github.com/seherv/openttd-alive."]),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn markdown_becomes_plain_lines() {
        let notes =
            "## New\r\n\r\n- The `bridge` window\r\n  is back.\r\n- **Fuel** costs less.\r\n\r\nOld worlds load.";
        assert_eq!(plain_lines(notes), ["New", "The bridge window is back.", "Fuel costs less.", "Old worlds load."]);
        assert_eq!(plain_lines("1. One\n   more.\n2. Two."), ["1. One more.", "2. Two."]);
        assert_eq!(plain_lines("New in\n2026. Old."), ["New in 2026. Old."]);
        assert!(plain_lines("\n\n").is_empty());
    }

    #[test]
    fn a_day_names_its_year_only_when_it_is_another() {
        assert_eq!(day("2026-12-16", 2026), "16 December");
        assert_eq!(day("2025-01-09", 2026), "9 January 2025");
        assert_eq!(day("", 2026), "");
        assert_eq!(day("2026-13-01", 2026), "");
    }

    #[test]
    fn the_credits_page_names_everyone_here() {
        let page = include_str!("../../../../CREDITS.md");
        for name in [
            "OpenGFX",
            "OpenSFX",
            "OpenMSX",
            "ITL Houses",
            "World Airliners Set",
            "FIRS",
            "2cc",
            "Road Hog",
            "Squid Ate FISH",
            "SHARK",
            "Unsinkable Sam",
        ] {
            assert!(page.contains(name), "{name}");
            assert!(credits().iter().any(|note| note.head.contains(name)), "{name}");
        }
    }
}
