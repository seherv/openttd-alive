use std::io;
use std::path::{Path, PathBuf};
use std::sync::Arc;

pub type Result<T> = std::result::Result<T, Error>;

/// What can go wrong, split by what the player is told and what happens next.
#[derive(Clone, Debug, thiserror::Error)]
pub enum Error {
    #[error("GitHub is busy, try again in a while")]
    Busy,
    #[error("cannot reach GitHub ({0})")]
    OutOfReach(String),
    #[error("GitHub no longer has a file of this release")]
    Gone,
    #[error("{0} did not download whole")]
    Damaged(String),
    #[error("the disk is full, {needed} MB more needed in {folder}", needed = .needed.div_ceil(1_000_000), folder = .folder.display())]
    DiskFull { needed: u64, folder: PathBuf },
    #[error("a game is open")]
    GameOpen,
    #[error("no release is installed yet")]
    NothingInstalled,
    #[error("its newer version of this program does not run here")]
    UpdateFailed,
    #[error("this release needs a newer version of this program")]
    NeedsNewerProgram,
    #[error("the game does not start")]
    GameBroken,
    #[error("no player name yet")]
    NeedsName,
    #[error("the server runs {0}, which is not installed here and cannot be downloaded now")]
    ServerRunsOther(String),
    #[error("no server to join yet")]
    NoServer,
    #[error("stopped")]
    Stopped,
    #[error("{path}: {source}", path = .path.display())]
    File { path: PathBuf, source: Arc<io::Error> },
}

pub trait At<T> {
    /// Name the file an io error is about.
    fn at(self, path: &Path) -> Result<T>;
}

impl<T> At<T> for io::Result<T> {
    fn at(self, path: &Path) -> Result<T> {
        self.map_err(|source| match source.kind() {
            io::ErrorKind::StorageFull | io::ErrorKind::QuotaExceeded => {
                Error::DiskFull { needed: 0, folder: path.parent().unwrap_or(path).to_owned() }
            }
            _ => Error::File { path: path.to_owned(), source: source.into() },
        })
    }
}
