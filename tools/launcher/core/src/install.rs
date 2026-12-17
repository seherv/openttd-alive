//! Releases on disk. A folder `releases/<number>` with its manifest was whole when it got that name.

use std::fs::{self, File};
use std::path::{Path, PathBuf};

use crate::disk::{rename, sync, write_whole};
use crate::error::{At, Error, Result};
use crate::feed::{Feed, Listing};
use crate::lock::Lock;
use crate::release::{Pack, PackFile, Release, sha256_of};

const MANIFEST: &str = "release.json";
/// Left free after an install, for saves.
const SPARE_BYTES: u64 = 200_000_000;

/// Everything of one player or one server.
#[derive(Clone, Debug)]
pub struct Folder {
    pub root: PathBuf,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Progress {
    pub release: u32,
    pub done: u64,
    pub total: u64,
}

impl Folder {
    pub fn open(root: PathBuf) -> Result<Self> {
        // The game starts in a folder of its own, where a relative path means another place.
        let folder = Self { root: std::path::absolute(&root).at(&root)? };
        for path in [folder.releases(), folder.data(), folder.downloads(), folder.feed()] {
            fs::create_dir_all(&path).at(&path)?;
        }
        Ok(folder)
    }

    /// `%LOCALAPPDATA%` on Windows, `~/.local/share` on Linux.
    pub fn default_root(name: &str) -> PathBuf {
        let base = if cfg!(windows) {
            std::env::var_os("LOCALAPPDATA").map(PathBuf::from)
        } else {
            let home = || std::env::home_dir().map(|home| home.join(".local/share"));
            std::env::var_os("XDG_DATA_HOME").filter(|path| !path.is_empty()).map(PathBuf::from).or_else(home)
        };
        base.unwrap_or_else(|| PathBuf::from(".")).join(name)
    }

    pub fn releases(&self) -> PathBuf {
        self.root.join("releases")
    }

    pub fn release(&self, number: u32) -> PathBuf {
        self.releases().join(number.to_string())
    }

    /// The player's own: settings, saves, screenshots and what they downloaded in the game.
    pub fn data(&self) -> PathBuf {
        self.root.join("data")
    }

    pub fn feed(&self) -> PathBuf {
        self.root.join("feed")
    }

    fn downloads(&self) -> PathBuf {
        self.root.join("downloads")
    }

    /// Held by an open game.
    pub fn game_lock(&self) -> PathBuf {
        self.root.join("game.lock")
    }

    /// Whole releases, newest first.
    pub fn installed(&self) -> Vec<Release> {
        let mut releases: Vec<Release> =
            self.numbers().into_iter().filter_map(|number| self.read_manifest(number)).collect();
        releases.sort_by_key(|release| std::cmp::Reverse(release.head.number));
        releases
    }

    pub fn has(&self, number: u32) -> bool {
        self.read_manifest(number).is_some()
    }

    /// The release folders, also one whose manifest is gone.
    fn numbers(&self) -> Vec<u32> {
        let entries = self.releases().read_dir().into_iter().flatten().flatten();
        entries.filter_map(|entry| entry.file_name().to_str()?.parse().ok()).collect()
    }

    fn read_manifest(&self, number: u32) -> Option<Release> {
        Release::read(&fs::read(self.release(number).join(MANIFEST)).ok()?)
    }

    /// Put a release on disk. Packs an installed release already has are linked, the rest are downloaded.
    ///
    /// Args:
    ///     progress: Hears of each step, and returns false to stop.
    pub fn install(
        &self,
        feed: &Feed,
        listing: &Listing,
        release: &Release,
        progress: &mut dyn FnMut(Progress) -> bool,
    ) -> Result<()> {
        let number = release.head.number;
        let _installing = self.wait_to_install(number, progress)?;
        if self.has(number) {
            return Ok(());
        }
        // What goes wrong from here on is about this release.
        if !progress(Progress { release: number, ..Progress::default() }) {
            return Err(Error::Stopped);
        }
        self.sweep();
        let whole = self.release(number);
        if whole.exists() {
            let leaving = self.leaving(number);
            rename(&whole, &leaving).at(&leaving)?;
        }

        let packs = release.packs_here().collect();
        let part = self.gather(feed, listing, number, packs, SPARE_BYTES, progress)?;
        write_whole(
            &part.join(MANIFEST),
            &serde_json::to_vec(release).expect("a release has only strings and numbers"),
        )?;
        rename(&part, &whole).at(&whole)
    }

    /// Whether every file is there with its size. It takes no time, so every start asks it.
    pub fn looks_whole(&self, release: &Release) -> bool {
        let folder = self.release(release.head.number);
        let has_size = |file: &PackFile| folder.join(&file.path).metadata().is_ok_and(|found| found.len() == file.size);
        release.packs_here().flat_map(|pack| &pack.files).all(has_size)
    }

    /// Read every file of a release and replace those that are gone or changed. Says whether any was.
    pub fn repair(
        &self,
        feed: &Feed,
        listing: &Listing,
        release: &Release,
        progress: &mut dyn FnMut(Progress) -> bool,
    ) -> Result<bool> {
        let number = release.head.number;
        let folder = self.release(number);
        let broken: Vec<&Pack> = release.packs_here().filter(|pack| !holds_whole(&folder, pack)).collect();
        // Told without the lock, so a whole release never waits for another one's download.
        if broken.is_empty() {
            return Ok(false);
        }

        let _installing = self.wait_to_install(number, progress)?;
        self.sweep();
        let part = self.gather(feed, listing, number, broken.clone(), 0, progress)?;
        // One file at a time, so a stop in between leaves no more wrong than there was.
        for file in broken.iter().flat_map(|pack| &pack.files) {
            let path = folder.join(&file.path);
            make_folder_of(&path).and_then(|()| rename(&part.join(&file.path), &path)).at(&path)?;
        }
        self.sweep();
        Ok(true)
    }

    /// Delete the other releases. An open game may run any of them, so the caller holds the game's lock.
    /// One that cannot go now goes the next time.
    pub fn keep_only(&self, keep: impl Fn(u32) -> bool, _game_lock: &Lock) {
        let Ok(Some(_installing)) = Lock::try_take(&self.install_lock()) else {
            return;
        };
        for number in self.numbers() {
            if !keep(number) {
                let _ = rename(&self.release(number), &self.leaving(number));
            }
        }
        self.sweep();
    }

    fn install_lock(&self) -> PathBuf {
        self.root.join("install.lock")
    }

    /// Another launcher on this folder can be installing.
    fn wait_to_install(&self, release: u32, progress: &mut dyn FnMut(Progress) -> bool) -> Result<Lock> {
        Lock::wait(&self.install_lock(), &mut || progress(Progress { release, ..Progress::default() }))
    }

    fn leaving(&self, number: u32) -> PathBuf {
        self.releases().join(format!("{number}.deleting"))
    }

    /// Remove what a stop left behind. What is not ours by name stays.
    fn sweep(&self) {
        let entries = |folder: PathBuf| folder.read_dir().into_iter().flatten().flatten().map(|entry| entry.path());
        let ends_in = |path: &Path, ending: &str| path.extension().is_some_and(|extension| extension == ending);
        for path in entries(self.releases()).filter(|path| ends_in(path, "part") || ends_in(path, "deleting")) {
            let _ = fs::remove_dir_all(path);
        }
        for path in entries(self.downloads()).filter(|path| ends_in(path, "pack")) {
            let _ = fs::remove_file(path);
        }
    }

    /// Lay out packs in a folder of their own, from the releases here and the rest from the feed.
    ///
    /// Args:
    ///     spare: Bytes the disk must still have free afterwards.
    fn gather(
        &self,
        feed: &Feed,
        listing: &Listing,
        number: u32,
        packs: Vec<&Pack>,
        spare: u64,
        progress: &mut dyn FnMut(Progress) -> bool,
    ) -> Result<PathBuf> {
        let part = self.releases().join(format!("{number}.part"));
        fs::create_dir(&part).at(&part)?;
        let installed = self.installed();
        let missing: Vec<&Pack> =
            packs.into_iter().filter(|pack| !self.link_from_installed(&installed, pack, &part)).collect();

        let total = missing.iter().map(|pack| pack.size).sum();
        let unpacked: u64 = missing.iter().map(|pack| pack.unpacked_size()).sum();
        self.check_room(unpacked + total + spare)?;
        let mut done = 0;
        for pack in missing {
            self.fetch(feed, listing, pack, &part, &mut |here| {
                progress(Progress { release: number, done: done + here, total })
            })?;
            done += pack.size;
        }
        Ok(part)
    }

    fn link_from_installed(&self, installed: &[Release], pack: &Pack, to: &Path) -> bool {
        installed.iter().any(|release| {
            let from = self.release(release.head.number);
            let same = release.packs_here().any(|other| other.sha256 == pack.sha256);
            same && holds_whole(&from, pack) && link_files(pack, &from, to).is_ok()
        })
    }

    fn check_room(&self, wanted: u64) -> Result<()> {
        let free = fs4::available_space(&self.root).at(&self.root)?;
        if free < wanted { Err(Error::DiskFull { needed: wanted - free, folder: self.root.clone() }) } else { Ok(()) }
    }

    fn fetch(
        &self,
        feed: &Feed,
        listing: &Listing,
        pack: &Pack,
        to: &Path,
        progress: &mut dyn FnMut(u64) -> bool,
    ) -> Result<()> {
        let archive = self.downloads().join(pack.asset());
        feed.download(listing, &pack.asset(), &pack.sha256, &archive, progress)?;
        let unzipped = zstd::Decoder::new(File::open(&archive).at(&archive)?).at(&archive)?;
        tar::Archive::new(unzipped).unpack(to).at(to)?;
        for file in &pack.files {
            let path = to.join(&file.path);
            sync(&path).at(&path)?;
        }
        // A virus scanner can hold it, and the next sweep takes it then.
        let _ = fs::remove_file(&archive);
        Ok(())
    }
}

fn holds_whole(folder: &Path, pack: &Pack) -> bool {
    pack.files.iter().all(|file| sha256_of(&folder.join(&file.path)).is_ok_and(|hash| hash == file.sha256))
}

fn make_folder_of(path: &Path) -> std::io::Result<()> {
    path.parent().map_or(Ok(()), fs::create_dir_all)
}

fn link_files(pack: &Pack, from: &Path, to: &Path) -> std::io::Result<()> {
    for file in &pack.files {
        let target = to.join(&file.path);
        make_folder_of(&target)?;
        let source = from.join(&file.path);
        // A link an earlier try left can be this very file, and a copy onto itself empties it.
        let _ = fs::remove_file(&target);
        if fs::hard_link(&source, &target).is_err() {
            fs::copy(&source, &target)?;
        }
    }
    Ok(())
}
