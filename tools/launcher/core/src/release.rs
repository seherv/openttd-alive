//! `release.json`, which names a release's files. The release command writes it through this module too.

use std::fs::File;
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::sync::Arc;

use md5::Md5;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use crate::error::{At, Error, Result};

/// The version of this library, raised with each launcher or server program that older releases must not meet.
pub const CORE_VERSION: u32 = match option_env!("OPENTTD_ALIVE_CORE_VERSION") {
    Some(version) => parse_version(version),
    None => 1,
};

const fn parse_version(text: &str) -> u32 {
    match u32::from_str_radix(text, 10) {
        Ok(version) => version,
        Err(_) => panic!("OPENTTD_ALIVE_CORE_VERSION is not a number"),
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Os {
    Any,
    Linux,
    Windows,
    /// One that came after this program.
    #[serde(other)]
    Unknown,
}

impl Os {
    pub const HERE: Self = if cfg!(windows) { Self::Windows } else { Self::Linux };

    pub fn runs_here(self) -> bool {
        self == Self::Any || self == Self::HERE
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ProgramKind {
    Launcher,
    Server,
    /// One that came after this program.
    #[serde(other)]
    Unknown,
}

/// A launcher or server program, uploaded under `asset`.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Program {
    pub kind: ProgramKind,
    pub os: Os,
    pub asset: String,
    pub sha256: String,
    pub size: u64,
}

/// The part every launcher ever made reads, so its fields never change name or meaning.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct ReleaseHead {
    pub number: u32,
    /// The version of the launcher and server program that come with it.
    pub core: u32,
    pub programs: Vec<Program>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Release {
    #[serde(flatten)]
    pub head: ReleaseHead,
    pub revision: String,
    pub packs: Vec<Pack>,
    pub sets: Vec<GameSet>,
}

impl Release {
    /// None when it is not a release, or when a name in it leads out of the release's folder.
    pub fn read(json: &[u8]) -> Option<Self> {
        let release: Self = serde_json::from_slice(json).ok()?;
        let hashes_named = release.packs.iter().all(|pack| pack.sha256.bytes().all(|byte| byte.is_ascii_hexdigit()));
        let files_inside = release.packs.iter().flat_map(|pack| &pack.files).all(|file| is_inside(&file.path));
        (hashes_named && files_inside).then_some(release)
    }

    pub fn packs_here(&self) -> impl Iterator<Item = &Pack> {
        self.packs.iter().filter(|pack| pack.os.runs_here())
    }

    /// Whether a server's game is this one. The commit at the end decides, as it does for the game
    /// (`IsNetworkCompatibleVersion`), since a long branch name is cut short in a server's answer.
    pub fn is_game(&self, revision: &str) -> bool {
        commit(&self.revision) == commit(revision)
    }

    pub fn holds_set(&self, wanted: &SetId) -> bool {
        self.sets.iter().any(|set| set.id == *wanted)
    }
}

/// Whether a path stays in its folder on either system.
fn is_inside(path: &str) -> bool {
    !path.contains(['\\', ':']) && path.split('/').all(|part| !["", ".", ".."].contains(&part))
}

fn commit(revision: &str) -> &str {
    revision.rsplit('-').next().unwrap_or(revision)
}

/// Files that change together, uploaded as one archive named by its hash, so an unchanged pack is never sent again.
#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Pack {
    pub name: String,
    pub os: Os,
    pub sha256: String,
    pub size: u64,
    pub files: Vec<PackFile>,
}

impl Pack {
    pub fn asset(&self) -> String {
        format!("{}.pack", self.sha256)
    }

    pub fn unpacked_size(&self) -> u64 {
        self.files.iter().map(|file| file.size).sum()
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct PackFile {
    /// Relative to the release's folder, with forward slashes.
    pub path: String,
    pub sha256: String,
    pub size: u64,
}

/// How the game names a set: the hex id and the MD5 of its data, both in capitals as `openttd.cfg` has them.
#[derive(Clone, Debug, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct SetId {
    pub grfid: String,
    pub md5: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct GameSet {
    #[serde(flatten)]
    pub id: SetId,
    /// Relative to a `newgrf` folder.
    pub file: String,
    pub params: String,
}

pub fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|byte| format!("{byte:02x}")).collect()
}

/// A writer that hashes what passes through it.
pub struct HashingWriter<W> {
    inner: W,
    hash: Sha256,
}

impl<W: Write> HashingWriter<W> {
    pub fn new(inner: W) -> Self {
        Self { inner, hash: Sha256::new() }
    }

    pub fn finish(self) -> (W, String) {
        (self.inner, hex(&self.hash.finalize()))
    }
}

impl<W: Write> Write for HashingWriter<W> {
    fn write(&mut self, buffer: &[u8]) -> io::Result<usize> {
        let written = self.inner.write(buffer)?;
        self.hash.update(&buffer[..written]);
        Ok(written)
    }

    fn flush(&mut self) -> io::Result<()> {
        self.inner.flush()
    }
}

pub fn sha256_of(path: &Path) -> Result<String> {
    let mut hasher = HashingWriter::new(io::sink());
    io::copy(&mut File::open(path).at(path)?, &mut hasher).at(path)?;
    Ok(hasher.finish().1)
}

/// The hash the game knows a set by, which leaves out the sprites of a version 2 container (`GRFGetSizeOfDataSection`).
fn set_md5(path: &Path) -> Result<String> {
    const VERSION_2: [u8; 10] = [0, 0, b'G', b'R', b'F', 0x82, 0x0D, 0x0A, 0x1A, 0x0A];
    const HEADER: usize = 14;

    let mut data = Vec::new();
    File::open(path).at(path)?.read_to_end(&mut data).at(path)?;
    if data.len() >= HEADER && data.starts_with(&VERSION_2) {
        let sprites_offset = u32::from_le_bytes([data[10], data[11], data[12], data[13]]) as usize;
        data.truncate(HEADER + sprites_offset);
    }
    Ok(hex(&Md5::digest(&data)).to_uppercase())
}

/// What the release command knows that the files do not say.
pub struct ReleaseFacts {
    pub number: u32,
    pub revision: String,
    /// Of zstd, up to 19 for a release people download.
    pub level: i32,
}

/// Write the packs and `release.json` for a staged release, one pack for each folder in it.
///
/// Args:
///     stage: A folder per pack, whose content goes in the release's folder. A name that ends in `-linux` or `-windows`
///         is for that system alone.
///     programs: The launchers and server programs, as (kind, system, file).
///     out: Where everything to upload goes.
///     facts: The release's number and game revision. Its core version is this program's, built with the others.
pub fn write_release(
    stage: &Path,
    programs: &[(ProgramKind, Os, PathBuf)],
    out: &Path,
    facts: ReleaseFacts,
) -> Result<Release> {
    let mut packs = Vec::new();
    for folder in sorted_entries(stage)? {
        packs.push(write_pack(&folder, out, facts.level)?);
    }

    let mut uploads = Vec::new();
    for (kind, os, path) in programs {
        let asset = path.file_name().unwrap_or_default().to_string_lossy().into_owned();
        let size = path.metadata().at(path)?.len();
        std::fs::copy(path, out.join(&asset)).at(path)?;
        uploads.push(Program { kind: *kind, os: *os, asset, sha256: sha256_of(path)?, size });
    }

    let release = Release {
        head: ReleaseHead { number: facts.number, core: CORE_VERSION, programs: uploads },
        revision: facts.revision,
        packs,
        sets: read_sets(stage)?,
    };
    let json = serde_json::to_vec_pretty(&release).expect("a release has only strings and numbers");
    let path = out.join("release.json");
    std::fs::write(&path, json).at(&path)?;
    Ok(release)
}

fn sorted_entries(folder: &Path) -> Result<Vec<PathBuf>> {
    let mut entries = Vec::new();
    for entry in folder.read_dir().at(folder)? {
        entries.push(entry.at(folder)?.path());
    }
    entries.sort();
    Ok(entries)
}

fn write_pack(folder: &Path, out: &Path, level: i32) -> Result<Pack> {
    let name = folder.file_name().unwrap_or_default().to_string_lossy().into_owned();
    let os = match name.rsplit_once('-') {
        Some((_, "linux")) => Os::Linux,
        Some((_, "windows")) => Os::Windows,
        _ => Os::Any,
    };

    let unnamed = out.join(format!("{name}.unnamed"));
    let archive = HashingWriter::new(File::create(&unnamed).at(&unnamed)?);
    let mut tar = tar::Builder::new(zstd::Encoder::new(archive, level).at(&unnamed)?);
    // Without owners and times, so the same files always make the same archive.
    tar.mode(tar::HeaderMode::Deterministic);

    let mut files = Vec::new();
    let mut waiting = sorted_entries(folder)?;
    waiting.reverse();
    while let Some(path) = waiting.pop() {
        if path.is_dir() {
            let mut inner = sorted_entries(&path)?;
            inner.reverse();
            waiting.append(&mut inner);
            continue;
        }
        let relative = path.strip_prefix(folder).expect("found inside the folder");
        tar.append_path_with_name(&path, relative).at(&path)?;
        files.push(PackFile {
            path: relative.to_string_lossy().replace('\\', "/"),
            sha256: sha256_of(&path)?,
            size: path.metadata().at(&path)?.len(),
        });
    }
    let archive = tar.into_inner().and_then(zstd::Encoder::finish).at(&unnamed)?;
    let (_, sha256) = archive.finish();

    let pack = Pack { name, os, sha256, size: unnamed.metadata().at(&unnamed)?.len(), files };
    let named = out.join(pack.asset());
    std::fs::rename(&unnamed, &named).at(&named)?;
    Ok(pack)
}

/// The sets `defaults.cfg` lists as `<grfid>|<file> = <params>`, with the hash of the staged file.
fn read_sets(stage: &Path) -> Result<Vec<GameSet>> {
    let packs = sorted_entries(stage)?;
    let find = |relative: &str| {
        let found = packs.iter().map(|pack| pack.join(relative)).find(|path| path.exists());
        let missing = || Error::File { path: stage.join(relative), source: Arc::new(io::ErrorKind::NotFound.into()) };
        found.ok_or_else(missing)
    };
    let defaults = crate::ini::Ini::read(&find(crate::data::DEFAULTS)?)?;

    let mut sets = Vec::new();
    for (key, params) in defaults.entries("newgrf") {
        let Some((grfid, file)) = key.split_once('|') else { continue };
        let md5 = set_md5(&find(&format!("newgrf/{file}"))?)?;
        sets.push(GameSet {
            id: SetId { grfid: grfid.to_owned(), md5 },
            file: file.to_owned(),
            params: params.to_owned(),
        });
    }
    Ok(sets)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn read(path: &str, os: &str) -> Option<Release> {
        let file = format!(r#"{{"path": "{path}", "sha256": "ab", "size": 1}}"#);
        let pack = format!(r#"{{"name": "game", "os": "{os}", "sha256": "ab", "size": 1, "files": [{file}]}}"#);
        let json =
            format!(r#"{{"number": 1, "core": 1, "programs": [], "revision": "r", "packs": [{pack}], "sets": []}}"#);
        Release::read(json.as_bytes())
    }

    #[test]
    fn a_name_that_leads_out_of_the_folder_is_refused() {
        assert!(read("lang/english.lng", "any").is_some());
        for path in ["../x", "a/../../x", "/etc/x", "C:/x", "a\\\\x", ""] {
            assert!(read(path, "any").is_none(), "{path}");
        }
    }

    #[test]
    fn a_pack_for_a_system_of_the_future_is_left_out() {
        assert_eq!(read("x", "haiku").unwrap().packs_here().count(), 0);
    }
}
