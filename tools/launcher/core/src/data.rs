//! The player's settings. A release's starting values and sets go in, and what the player changed stays.

use std::fs;
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use crate::disk::write_whole;
use crate::error::Result;
use crate::ini::{Ini, quoted};
use crate::install::Folder;
use crate::release::Release;

/// In the release's folder: its starting settings, as the game writes them, and its set list.
pub const DEFAULTS: &str = "defaults.cfg";
pub const NAME_BYTES: usize = 24;

/// What the launcher wrote last, to tell it from what the player changed.
#[derive(Default, Serialize, Deserialize)]
struct Note {
    sets: Vec<NotedSet>,
}

#[derive(Clone, Serialize, Deserialize)]
struct NotedSet {
    grfid: String,
    /// The options it came with last, to tell them from the player's.
    params: String,
    /// The options it had when a release without it took it out of the list.
    parked: Option<String>,
}

pub struct Data<'a> {
    folder: &'a Folder,
}

impl<'a> Data<'a> {
    pub fn new(folder: &'a Folder) -> Self {
        Self { folder }
    }

    /// Bring the settings up to a release. Only while no game is open, since the game writes the same files.
    pub fn prepare(&self, release: &Release) -> Result<()> {
        let defaults_path = self.folder.release(release.head.number).join(DEFAULTS);
        let defaults = Ini::read(&defaults_path)?;
        let applied_path = self.folder.root.join("applied.cfg");
        let applied = Ini::read_or_empty(&applied_path)?;
        let mut config = Ini::read_or_empty(&self.config())?;

        for section in defaults.sections().iter().filter(|section| *section != "newgrf") {
            for (key, value) in defaults.entries(section) {
                let current = config.get(section, &key);
                // The game brings an older file up to date by its version, and writes the new version itself.
                let untouched = section != "version" && current == applied.get(section, &key);
                if current.is_none() || untouched {
                    config.set(section, &key, &value);
                }
            }
        }
        let note = self.update_sets(&mut config, release);

        config.write(&self.config())?;
        defaults.write(&applied_path)?;
        write_whole(&self.note_path(), &serde_json::to_vec(&note).expect("a note has only strings"))
    }

    /// Add the sets this release brings and take out those an earlier one brought and it lacks,
    /// since the game reports them as missing.
    fn update_sets(&self, config: &mut Ini, release: &Release) -> Note {
        let text = fs::read(self.note_path()).unwrap_or_default();
        let mut note: Note = serde_json::from_slice(&text).unwrap_or_default();
        let mut entries = config.entries("newgrf");

        for noted in &mut note.sets {
            let Some(index) = entries.iter().position(|(key, _)| grfid(key) == noted.grfid) else { continue };
            if !release.sets.iter().any(|set| set.id.grfid == noted.grfid) {
                noted.parked = Some(entries.remove(index).1);
            }
        }

        let mut next = 0;
        for set in &release.sets {
            let key = format!("{}|{}|{}", set.id.grfid, set.id.md5, set.file);
            let listed = entries.iter().position(|(key, _)| grfid(key) == set.id.grfid);
            let noted = match note.sets.iter().position(|noted| noted.grfid == set.id.grfid) {
                Some(index) => &mut note.sets[index],
                None => {
                    let added = NotedSet {
                        grfid: set.id.grfid.clone(),
                        params: String::new(),
                        parked: Some(set.params.clone()),
                    };
                    note.sets.push(added);
                    note.sets.last_mut().expect("just added")
                }
            };
            if let Some(index) = listed {
                entries[index].0 = key;
                if entries[index].1 == noted.params {
                    entries[index].1.clone_from(&set.params);
                }
                next = index + 1;
            } else if let Some(params) = &noted.parked {
                entries.insert(next, (key, params.clone()));
                next += 1;
            }
            noted.parked = None;
            noted.params.clone_from(&set.params);
        }
        config.replace_section("newgrf", &entries);
        note
    }

    /// The name other players see, None before the first start.
    pub fn player_name(&self) -> Option<String> {
        let name = Ini::read_or_empty(&self.private()).ok()?.get("network", "client_name")?;
        read_player_name(&name)
    }

    pub fn set_player_name(&self, name: &str) -> Result<()> {
        self.set_private("client_name", &quoted(&read_player_name(name).unwrap_or_default()))
    }

    pub fn set_private(&self, key: &str, value: &str) -> Result<()> {
        let mut private = Ini::read_or_empty(&self.private())?;
        private.set("network", key, value);
        private.write(&self.private())
    }

    /// Values the launcher or server program owns, written before each start.
    pub fn set_owned(&self, values: &[(&str, &str, &str)]) -> Result<()> {
        let mut config = Ini::read_or_empty(&self.config())?;
        for (section, key, value) in values {
            config.set(section, key, value);
        }
        config.write(&self.config())
    }

    pub fn config(&self) -> PathBuf {
        self.folder.data().join("openttd.cfg")
    }

    fn private(&self) -> PathBuf {
        self.folder.data().join("private.cfg")
    }

    fn note_path(&self) -> PathBuf {
        self.folder.root.join("sets.json")
    }

    /// Saves of every kind, newest first. Crash saves lie outside these folders.
    pub fn saves(&self) -> Vec<PathBuf> {
        let dated = |path: PathBuf| Some((path.metadata().ok()?.modified().ok()?, path));
        let mut saves: Vec<_> = self.save_files().into_iter().filter(|path| is_save(path)).filter_map(dated).collect();
        saves.sort();
        saves.into_iter().rev().map(|(_, path)| path).collect()
    }

    /// Everything where the game saves, with what is no save or was renamed to be none.
    pub fn save_files(&self) -> Vec<PathBuf> {
        let folders = [self.save_folder(), self.save_folder().join("autosave")];
        folders
            .iter()
            .filter_map(|folder| folder.read_dir().ok())
            .flatten()
            .flatten()
            .map(|entry| entry.path())
            .collect()
    }

    pub fn save_folder(&self) -> PathBuf {
        self.folder.data().join("save")
    }
}

/// A name as the game takes it, None when nothing of it is left. Quote marks go, since the settings file has its own.
pub fn read_player_name(text: &str) -> Option<String> {
    let text = text.replace('"', "");
    let mut name = text.trim().to_owned();
    while name.len() > NAME_BYTES {
        name.pop();
    }
    (!name.is_empty()).then_some(name)
}

pub fn is_save(path: &Path) -> bool {
    has_save_name(path) && path.is_file()
}

pub fn has_save_name(path: &Path) -> bool {
    path.extension().is_some_and(|extension| extension.eq_ignore_ascii_case("sav"))
}

/// The id in a `[newgrf]` line, which the game writes as `<grfid>|<md5>|<file>`.
fn grfid(key: &str) -> &str {
    key.split('|').next().unwrap_or(key)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::release::{GameSet, ReleaseHead, SetId};

    fn release(number: u32, sets: &[(&str, &str)]) -> Release {
        let set = |&(grfid, params): &(&str, &str)| GameSet {
            id: SetId { grfid: grfid.into(), md5: format!("{number}") },
            file: format!("{grfid}.grf"),
            params: params.into(),
        };
        let head = ReleaseHead { number, core: 1, programs: Vec::new() };
        Release { head, revision: String::new(), packs: Vec::new(), sets: sets.iter().map(set).collect() }
    }

    struct Player {
        folder: Folder,
    }

    impl Player {
        fn new(test: &str) -> Self {
            let root = std::env::temp_dir().join(format!("openttd-alive-{test}-{}", std::process::id()));
            Self { folder: Folder::open(root).unwrap() }
        }

        fn start(&self, release: &Release, defaults: &str) -> Ini {
            let folder = self.folder.release(release.head.number);
            fs::create_dir_all(&folder).unwrap();
            fs::write(folder.join(DEFAULTS), defaults).unwrap();
            Data::new(&self.folder).prepare(release).unwrap();
            self.config()
        }

        fn config(&self) -> Ini {
            Ini::read(&Data::new(&self.folder).config()).unwrap()
        }

        fn change(&self, edit: impl FnOnce(&mut Ini)) {
            let mut config = self.config();
            edit(&mut config);
            config.write(&Data::new(&self.folder).config()).unwrap();
        }

        fn sets(&self) -> Vec<(String, String)> {
            let short = |(key, params): (String, String)| (grfid(&key).to_owned(), params);
            self.config().entries("newgrf").into_iter().map(short).collect()
        }
    }

    impl Drop for Player {
        fn drop(&mut self) {
            fs::remove_dir_all(&self.folder.root).unwrap();
        }
    }

    fn pairs(sets: &[(&str, &str)]) -> Vec<(String, String)> {
        sets.iter().map(|(grfid, params)| ((*grfid).to_owned(), (*params).to_owned())).collect()
    }

    #[test]
    fn a_name_of_quote_marks_is_none() {
        assert_eq!(read_player_name(" \"Ana\" ").as_deref(), Some("Ana"));
        assert_eq!(read_player_name("\" \""), None);
        assert_eq!(read_player_name(&"ñ".repeat(13)).map(|name| name.len()), Some(NAME_BYTES));
    }

    #[test]
    fn a_new_default_reaches_only_what_the_player_left_alone() {
        let player = Player::new("defaults");
        player.start(&release(1, &[]), "[a]\nleft = 1\nchanged = 1\n");
        player.change(|config| config.set("a", "changed", "7"));
        let config = player.start(&release(2, &[]), "[a]\nleft = 2\nchanged = 2\nnew = 2\n");
        assert_eq!(config.entries("a"), pairs(&[("left", "2"), ("changed", "7"), ("new", "2")]));
    }

    #[test]
    fn the_version_of_an_older_file_is_the_games_to_raise() {
        let player = Player::new("version");
        player.start(&release(1, &[]), "[version]\nini_version = 5\n");
        let config = player.start(&release(2, &[]), "[version]\nini_version = 6\n");
        assert_eq!(config.get("version", "ini_version").as_deref(), Some("5"));
    }

    #[test]
    fn the_players_sets_stay_as_they_put_them() {
        let player = Player::new("sets");
        player.start(&release(1, &[("AA", "0"), ("BB", "0"), ("CC", "0")]), "");
        let own = [("CC|1|CC.grf", "5"), ("XX|9|x.grf", ""), ("AA|1|AA.grf", "0")];
        player.change(|config| config.replace_section("newgrf", &pairs(&own)));
        player.start(&release(2, &[("AA", "3"), ("BB", "0"), ("CC", "0"), ("DD", "0")]), "");
        assert_eq!(player.sets(), pairs(&[("CC", "5"), ("DD", "0"), ("XX", ""), ("AA", "3")]));
    }

    #[test]
    fn an_older_release_takes_a_set_out_and_a_newer_one_puts_it_back() {
        let player = Player::new("older");
        let new = release(2, &[("AA", "0"), ("BB", "0")]);
        player.start(&new, "");
        player.change(|config| config.replace_section("newgrf", &pairs(&[("AA|2|AA.grf", "0"), ("BB|2|BB.grf", "8")])));
        player.start(&release(1, &[("AA", "0")]), "");
        assert_eq!(player.sets(), pairs(&[("AA", "0")]));
        player.start(&new, "");
        player.start(&new, "");
        assert_eq!(player.sets(), pairs(&[("AA", "0"), ("BB", "8")]));
    }
}
