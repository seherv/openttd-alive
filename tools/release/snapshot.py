"""The commit the public repo shows: this repo's committed files, with the game's in jgrpp/."""

import os
import subprocess
import tarfile
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / "jgrpp"
MESSAGE = "WIP"
AUTHOR = "seherv"
# GitHub's public stand-in for the owner's address.
AUTHOR_EMAIL = "627709+seherv@users.noreply.github.com"
# Read by the game's build before .ottdrev, and it names upstream's release.
UPSTREAM_REVISION = "jgrpp/.ottdrev-vc"


def git(*arguments: str, folder: Path, environment: dict[str, str] | None = None, text: str | None = None) -> str:
    command = ["git", "-C", str(folder), *arguments]
    answer = subprocess.run(command, env={**os.environ, **(environment or {})}, input=text, capture_output=True, text=True, timeout=900)
    if answer.returncode != 0:
        raise RuntimeError(f"git {arguments[0]} in {folder} failed: {answer.stderr.strip()}")
    return answer.stdout.strip()


@dataclass(frozen=True)
class Sources:
    """The two repos a snapshot is made of, each at the commit it had when first asked."""

    main: Path = ROOT
    game: Path = GAME

    @cached_property
    def main_commit(self) -> str:
        return git("rev-parse", "HEAD", folder=self.main)

    @cached_property
    def game_commit(self) -> str:
        return git("rev-parse", "HEAD", folder=self.game)

    @cached_property
    def revision(self) -> str:
        """What the game's own build calls this commit, by `cmake/scripts/FindVersion.cmake`."""
        utc = {"TZ": "UTC0"}
        date = git("show", "-s", "--date=format-local:%Y%m%d", "--format=%cd", self.game_commit, folder=self.game, environment=utc)
        branch = git("symbolic-ref", "--short", "HEAD", folder=self.game)
        return f"{date}-{branch}-g{self.game_commit[:10]}"

    @property
    def moved(self) -> bool:
        """Whether a commit was made in either since the first look at it."""
        commits = ((self.main, self.main_commit), (self.game, self.game_commit))
        return any(git("rev-parse", "HEAD", folder=repo) != commit for repo, commit in commits)


@dataclass(frozen=True)
class Snapshot:
    """A commit with no parent, in a small repo that borrows its files from the two sources."""

    store: Path
    commit: str
    revision: str
    game_commit: str

    def source(self, path: str) -> str:
        """The id git gives a file or folder, which changes when its content does."""
        return git("rev-parse", f"{self.commit}:{path}", folder=self.store)

    def export(self, paths: tuple[str, ...], to: Path) -> Path:
        """Write files and folders of the commit out, and return where."""
        to.mkdir()
        packed = to.with_suffix(".tar")
        git("archive", f"--output={packed}", self.commit, "--", *paths, folder=self.store)
        with tarfile.open(packed) as archive:
            archive.extractall(to, filter="data")
        return to


def take_snapshot(sources: Sources, store: Path) -> Snapshot:
    if not (store / "HEAD").exists():
        store.mkdir(parents=True, exist_ok=True)
        git("init", "--quiet", "--bare", folder=store)
    shares = [git("rev-parse", "--path-format=absolute", "--git-path", "objects", folder=repo) for repo in (sources.main, sources.game)]
    (store / "objects/info/alternates").write_text("".join(f"{share}\n" for share in shares))

    # An index of its own. Git asks for a folder to work in too, and writes nothing there.
    index = {"GIT_INDEX_FILE": str(store / "snapshot-index"), "GIT_DIR": str(store), "GIT_WORK_TREE": str(store)}
    git("read-tree", f"{sources.main_commit}^{{tree}}", folder=store, environment=index)
    git("read-tree", "--prefix=jgrpp/", f"{sources.game_commit}^{{tree}}", folder=store, environment=index)

    date = sources.revision.partition("-")[0]
    # The fields of a source archive: revision, date, whether changed, commit, and two for upstream's tags.
    named = f"{sources.revision}\t{date}\t0\t{sources.game_commit}\t0\t0\n"
    blob = git("hash-object", "-w", "--stdin", folder=store, text=named)
    git("update-index", "--add", "--cacheinfo", f"100644,{blob},jgrpp/.ottdrev", folder=store, environment=index)
    git("update-index", "--force-remove", UPSTREAM_REVISION, folder=store, environment=index)
    tree = git("write-tree", folder=store, environment=index)

    # The later of the two commits dates it, so the same files always make the same commit.
    commits = ((sources.main, sources.main_commit), (sources.game, sources.game_commit))
    dates = [int(git("show", "-s", "--format=%ct", commit, folder=repo)) for repo, commit in commits]
    when = f"{max(dates)} +0000"
    who = {
        "GIT_AUTHOR_NAME": AUTHOR,
        "GIT_AUTHOR_EMAIL": AUTHOR_EMAIL,
        "GIT_AUTHOR_DATE": when,
        "GIT_COMMITTER_NAME": AUTHOR,
        "GIT_COMMITTER_EMAIL": AUTHOR_EMAIL,
        "GIT_COMMITTER_DATE": when,
    }
    commit = git("commit-tree", tree, "-m", MESSAGE, folder=store, environment=who)
    return Snapshot(store, commit, sources.revision, sources.game_commit)
