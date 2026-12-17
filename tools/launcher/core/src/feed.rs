//! The releases on GitHub.

use std::collections::HashMap;
use std::fs::File;
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::Duration;

use serde::{Deserialize, Serialize};
use ureq::Agent;
use ureq::http::Response;

use crate::disk::write_whole;
use crate::error::{At, Error, Result};
use crate::release::{CORE_VERSION, HashingWriter, Release, ReleaseHead};

const PAGE: usize = 100;
const TRIES: u32 = 3;

pub struct Feed {
    /// The repo on GitHub's API, such as `https://api.github.com/repos/owner/name`.
    url: String,
    agent: Agent,
    /// Answers kept for a start with no network.
    folder: PathBuf,
    /// Held while an answer is written, since the window's two jobs write the same files.
    keeping: Mutex<()>,
}

/// What the feed held when it was last reached.
#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct Listing {
    /// Newest first.
    pub releases: Vec<Published>,
    assets: HashMap<String, Asset>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Published {
    pub number: u32,
    pub notes: String,
    /// The day it came out, as `2026-12-16`.
    pub date: String,
    json: Asset,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct Asset {
    id: u64,
    /// GitHub does not count this one against its hourly limit, unlike the API's own address.
    browser_download_url: String,
}

#[derive(Deserialize)]
struct GitHubRelease {
    tag_name: String,
    #[serde(default)]
    body: Option<String>,
    #[serde(default)]
    published_at: Option<String>,
    #[serde(default)]
    draft: bool,
    assets: Vec<GitHubAsset>,
}

#[derive(Deserialize)]
struct GitHubAsset {
    name: String,
    #[serde(flatten)]
    asset: Asset,
}

impl Listing {
    pub fn latest(&self) -> Option<&Published> {
        self.releases.first()
    }
}

impl Feed {
    /// The feed this program was built for, or the one a check names with the same variable.
    pub fn ours(folder: PathBuf) -> Self {
        let built_for = option_env!("OPENTTD_ALIVE_FEED").unwrap_or_default();
        Self::new(std::env::var("OPENTTD_ALIVE_FEED").unwrap_or_else(|_| built_for.to_owned()), folder)
    }

    pub fn new(url: String, folder: PathBuf) -> Self {
        let config = Agent::config_builder()
            .user_agent("openttd-alive-launcher")
            .http_status_as_error(false)
            .timeout_connect(Some(Duration::from_secs(10)))
            .timeout_recv_response(Some(Duration::from_secs(30)))
            .timeout_per_read(Some(Duration::from_secs(30)))
            .build();
        Self { url, agent: config.into(), folder, keeping: Mutex::new(()) }
    }

    /// Ask GitHub what is out. A release whose files are not all up is a draft, which GitHub shows to nobody else.
    pub fn list(&self) -> Result<Listing> {
        let mut all = self.page(1)?;
        let mut number = 1;
        while all.len() == number * PAGE {
            number += 1;
            all.append(&mut self.page(number)?);
        }

        let mut listing = Listing::default();
        for release in all.into_iter().filter(|release| !release.draft) {
            for GitHubAsset { name, asset } in &release.assets {
                if name.ends_with(".pack") {
                    listing.assets.insert(name.clone(), asset.clone());
                }
            }
            let find =
                |wanted: &str| release.assets.iter().find(|file| file.name == wanted).map(|file| file.asset.clone());
            let number = release.tag_name.strip_prefix('r').and_then(|number| number.parse().ok());
            let (Some(number), Some(json)) = (number, find("release.json")) else { continue };
            for file in &release.assets {
                listing.assets.insert(format!("{number}/{}", file.name), file.asset.clone());
            }
            let date = release.published_at.unwrap_or_default().chars().take(10).collect();
            listing.releases.push(Published { number, notes: release.body.unwrap_or_default(), date, json });
        }
        listing.releases.sort_by_key(|release| std::cmp::Reverse(release.number));

        let json = serde_json::to_vec(&listing).expect("a listing has only strings and numbers");
        self.keep("listing.json", &json);
        Ok(listing)
    }

    /// The answer `list` got last, for a start with no network.
    pub fn last_listing(&self) -> Listing {
        let text = std::fs::read(self.folder.join("listing.json")).unwrap_or_default();
        serde_json::from_slice(&text).unwrap_or_default()
    }

    /// Keep an answer for a start with no network. The disk may be full, and then this start goes on without.
    fn keep(&self, name: &str, json: &[u8]) {
        let _keeping = self.keeping.lock();
        let _ = write_whole(&self.folder.join(name), json);
    }

    /// The part of `release.json` that an older launcher can still read.
    pub fn head(&self, published: &Published) -> Result<ReleaseHead> {
        self.release_json(published, |json| serde_json::from_slice(json).ok())
    }

    /// Everything in it, unless the release needs a newer program than this one.
    pub fn release(&self, published: &Published) -> Result<Release> {
        if self.head(published)?.core > CORE_VERSION {
            return Err(Error::NeedsNewerProgram);
        }
        self.release_json(published, Release::read)
    }

    /// Download an asset into a file and check its hash. A cut off or damaged one is fetched again.
    ///
    /// Args:
    ///     name: The asset's name, with `<release number>/` before it when it is not a pack.
    ///     sha256: What its bytes must hash to.
    ///     progress: Hears how much of the file is here, and returns false to stop.
    pub fn download(
        &self,
        listing: &Listing,
        name: &str,
        sha256: &str,
        to: &Path,
        progress: &mut dyn FnMut(u64) -> bool,
    ) -> Result<()> {
        let asset = listing.assets.get(name).ok_or_else(|| Error::Damaged(name.to_owned()))?;
        with_more_tries(|| self.download_once(asset, sha256, to, progress))
    }

    fn download_once(
        &self,
        asset: &Asset,
        sha256: &str,
        to: &Path,
        progress: &mut dyn FnMut(u64) -> bool,
    ) -> Result<()> {
        let mut body = self.get(&asset.browser_download_url)?.into_body().into_reader();
        let mut file = HashingWriter::new(File::create(to).at(to)?);
        let mut buffer = vec![0; 1 << 16];
        let mut here = 0;
        loop {
            let length = match body.read(&mut buffer) {
                Ok(0) => break,
                Ok(length) => length,
                Err(error) => return Err(Error::OutOfReach(error.to_string())),
            };
            file.write_all(&buffer[..length]).at(to)?;
            here += length as u64;
            if !progress(here) {
                return Err(Error::Stopped);
            }
        }
        let (_, got) = file.finish();
        if got == sha256 {
            Ok(())
        } else {
            Err(Error::Damaged(to.file_name().unwrap_or_default().to_string_lossy().into_owned()))
        }
    }

    /// Read a release's `release.json`, from the copy kept here when there is one.
    fn release_json<T>(&self, published: &Published, read: impl Fn(&[u8]) -> Option<T>) -> Result<T> {
        let name = format!("{}.json", published.json.id);
        let kept = std::fs::read(self.folder.join(&name)).ok();
        if let Some(value) = kept.and_then(|json| read(&json)) {
            return Ok(value);
        }
        with_more_tries(|| {
            let json = self.text(&published.json)?;
            let value = read(json.as_bytes()).ok_or_else(|| Error::Damaged(format!("release {}", published.number)))?;
            self.keep(&name, json.as_bytes());
            Ok(value)
        })
    }

    fn page(&self, number: usize) -> Result<Vec<GitHubRelease>> {
        let url = format!("{}/releases?per_page={PAGE}&page={number}", self.url);
        // Gone is about one file of a release, and here the whole feed is missing.
        let missing = |error| {
            if matches!(error, Error::Gone) { Error::OutOfReach("no releases there".to_owned()) } else { error }
        };
        let mut answer = self.get(&url).map_err(missing)?;
        let text = answer.body_mut().read_to_string().map_err(|error| Error::OutOfReach(error.to_string()))?;
        serde_json::from_str(&text).map_err(|_| Error::OutOfReach("an answer that is not GitHub's".to_owned()))
    }

    fn text(&self, asset: &Asset) -> Result<String> {
        self.get(&asset.browser_download_url)?
            .body_mut()
            .read_to_string()
            .map_err(|error| Error::OutOfReach(error.to_string()))
    }

    fn get(&self, url: &str) -> Result<Response<ureq::Body>> {
        let answer = self.agent.get(url).call().map_err(|error| match error {
            ureq::Error::Io(source) if source.kind() == io::ErrorKind::StorageFull => {
                Error::DiskFull { needed: 0, folder: self.folder.clone() }
            }
            other => Error::OutOfReach(other.to_string()),
        })?;
        match answer.status().as_u16() {
            200..=299 => Ok(answer),
            404 => Err(Error::Gone),
            403 | 429 => Err(Error::Busy),
            status => Err(Error::OutOfReach(format!("GitHub answered {status}"))),
        }
    }
}

fn with_more_tries<T>(mut once: impl FnMut() -> Result<T>) -> Result<T> {
    for _ in 1..TRIES {
        match once() {
            Err(Error::OutOfReach(_) | Error::Damaged(_)) => std::thread::sleep(Duration::from_secs(1)),
            done => return done,
        }
    }
    once()
}
