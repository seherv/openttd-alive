"""Where releases live: the public repo on GitHub, or a folder on this PC in its place."""

import contextlib
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field
from pathlib import Path
from typing import Protocol

from snapshot import AUTHOR_EMAIL, GAME, ROOT, Snapshot, git

sys.path.insert(0, str(ROOT / "tools/launcher"))
from stage import revision_of

REPO = "seherv/openttd-alive"
WORKFLOW = "release-builds.yml"
WINDOWS_CHECK = "windows-check.yml"
PROGRAMS = ("openttd-alive-launcher", "openttd-alive-server", "release_pack")
BUILD_LIMIT = 3 * 3600


class Stopped(Exception):
    """Why no release goes out, in words for whoever asked for it."""


@dataclass(frozen=True)
class Build:
    """One of the builds a release is made of, under a name that changes when anything it is made of does."""

    part: str
    key: str
    core: int

    @property
    def name(self) -> str:
        return f"{self.part}-{self.key}"


class Hub(Protocol):
    systems: tuple[str, ...]
    """The systems whose games it builds."""
    for_other_pcs: bool
    """Whether its Linux builds are meant to run on other PCs."""

    def numbers(self) -> list[int]:
        """The releases that are out, newest first."""
        ...

    def next_number(self) -> int:
        """One more than any release ever had, also one deleted since, which a friend can still have."""
        ...

    def source(self, number: int, path: str) -> str | None:
        """The id git gave a file or folder in the commit of a release."""
        ...

    def read(self, number: int, path: str) -> bytes:
        """A file from the commit of a release."""
        ...

    def commit(self, number: int) -> str: ...

    def push(self, snapshot: Snapshot) -> None:
        """Make the snapshot all that the public repo shows."""
        ...

    def build(self, builds: list[Build], snapshot: Snapshot, to: Path) -> dict[str, Path]:
        """A folder for each part. Builds only what was not built before."""
        ...

    def files(self, number: int, to: Path) -> dict[str, Path]:
        """Everything uploaded with a release."""
        ...

    def draft(self, number: int, commit: str, files: list[Path], notes: str) -> int:
        """Upload a release that nobody else sees, and return the draft's own id."""
        ...

    def try_on_windows(self, draft: int, commit: str, whole: bool, to: Path) -> Path | None:
        """Install and play a draft on Windows.

        Args:
            draft: Its own id.
            commit: The one with the check that fits the draft's launcher and game.
            whole: Whether to run the launcher's cases and the test save too, not only a first install.
            to: A folder for what it wrote down.

        Returns:
            The folder with the test save's logs. None when it was not played.
        """
        ...

    def publish(self, draft: int, files: list[Path]) -> None:
        """Let everybody see a draft, if it still has these files."""
        ...


def check_ours(shown: str, parents: int, email: str, over: str | None) -> None:
    """Stop before a push wipes a commit that came to the public repo another way, as a change made on GitHub's site.

    Args:
        shown: The commit the public repo shows.
        parents: How many it has. A commit from this command has none.
        email: Of who committed it.
        over: The commit that was said to be replaced.
    """
    if shown == over or (parents == 0 and email == AUTHOR_EMAIL):
        return
    raise Stopped(
        f"the public repo has a commit that did not come from this command, {shown[:10]}, and the push would wipe it. "
        f"Bring its changes into this repo, then run the same command with --over {shown}"
    )


def next_after(tags: Iterable[str]) -> int:
    numbers = (re.fullmatch(r"(?:refs/tags/)?r(\d+)", tag) for tag in tags)
    return max((int(number.group(1)) for number in numbers if number), default=0) + 1


def sha256_of(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def changed_files(uploaded: dict, files: list[Path]) -> list[str]:
    """The names whose content on GitHub is not that of these files, by GitHub's own hash, and those on one side only."""
    there = {asset["name"]: asset["digest"] for asset in uploaded["assets"]}
    here = {path.name: f"sha256:{sha256_of(path)}" for path in files}
    return sorted(name for name in there.keys() | here.keys() if there.get(name) != here.get(name))


def gh(*arguments: str, timeout: float = 120) -> str:
    try:
        answer = subprocess.run(["gh", *arguments], capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        raise Stopped(f"GitHub did not answer `gh {' '.join(arguments[:3])}` in {timeout:.0f} seconds") from None
    if answer.returncode != 0:
        raise Stopped(f"GitHub did not take `gh {' '.join(arguments[:3])}`: {answer.stderr.strip()}")
    return answer.stdout.strip()


@dataclass
class GitHub:
    repo: str = REPO
    systems: tuple[str, ...] = ("linux", "windows")
    for_other_pcs: bool = True
    over: str | None = None

    def await_workflow(self, workflow: str) -> None:
        """GitHub takes a moment to read a workflow that a push brought."""
        for _ in range(12):
            answer = subprocess.run(["gh", "api", f"repos/{self.repo}/actions/workflows/{workflow}"], capture_output=True, timeout=60)
            if answer.returncode == 0:
                return
            time.sleep(5)
        raise Stopped(f"GitHub does not know {workflow}")

    def listed(self) -> list[dict]:
        pages = json.loads(gh("api", "--paginate", "--slurp", f"repos/{self.repo}/releases"))
        return [release for page in pages for release in page]

    def numbers(self) -> list[int]:
        tags = (re.fullmatch(r"r(\d+)", release["tag_name"]) for release in self.listed() if not release["draft"])
        return sorted((int(tag.group(1)) for tag in tags if tag), reverse=True)

    def next_number(self) -> int:
        return next_after(gh("api", "--paginate", f"repos/{self.repo}/git/matching-refs/tags/r", "--jq", ".[].ref").splitlines())

    def source(self, number: int, path: str) -> str | None:
        folder, _, name = path.rpartition("/")
        try:
            listing = json.loads(gh("api", f"repos/{self.repo}/contents/{folder}?ref=r{number}"))
        except Stopped as problem:
            if "HTTP 404" in str(problem):
                return None
            raise
        return next((entry["sha"] for entry in listing if entry["name"] == name), None)

    def read(self, number: int, path: str) -> bytes:
        command = ["gh", "api", f"repos/{self.repo}/contents/{path}?ref=r{number}", "-H", "Accept: application/vnd.github.raw"]
        answer = subprocess.run(command, capture_output=True, timeout=300)
        if answer.returncode != 0:
            raise Stopped(f"GitHub did not give {path} of release {number}: {answer.stderr.decode().strip()}")
        return answer.stdout

    def commit(self, number: int) -> str:
        return gh("api", f"repos/{self.repo}/commits/r{number}", "--jq", ".sha")

    def push(self, snapshot: Snapshot) -> None:
        shown = gh("api", f"repos/{self.repo}/git/ref/heads/main", "--jq", ".object.sha")
        if shown == snapshot.commit:
            return
        commit = json.loads(gh("api", f"repos/{self.repo}/git/commits/{shown}"))
        check_ours(shown, len(commit["parents"]), commit["committer"]["email"], self.over)
        # HTTPS with the gh login, since the SSH agent refuses to sign from a shell with no prompt.
        login = ("-c", "credential.helper=", "-c", "credential.helper=!gh auth git-credential")
        remotes = git("remote", folder=snapshot.store).split()
        if "public" not in remotes:
            git("remote", "add", "public", f"https://github.com/{self.repo}.git", folder=snapshot.store)
        # What GitHub has is not sent again. Only its list of files is fetched for that.
        git(*login, "fetch", "--quiet", "--depth=1", "--filter=blob:none", "public", "main", folder=snapshot.store)
        replaces = f"--force-with-lease=main:{shown}"
        try:
            git(*login, "push", "--quiet", replaces, "public", f"{snapshot.commit}:refs/heads/main", folder=snapshot.store)
        except RuntimeError as problem:
            raise Stopped(f"the public repo did not take the code: {problem}") from problem

    def run_of(self, name: str) -> int | None:
        """The run that made a build, while GitHub keeps it."""
        found = json.loads(gh("api", f"repos/{self.repo}/actions/artifacts?name={name}&per_page=100"))["artifacts"]
        runs = [artifact["workflow_run"] for artifact in found if not artifact["expired"]]
        # A pull request from anyone's copy of the repo can upload a build under any name.
        ours = (run for run in runs if run["head_repository_id"] == run["repository_id"] and run["head_branch"] == "main")
        return next((run["id"] for run in ours), None)

    def runs(self, workflow: str, title: str) -> list[dict]:
        """The runs of a workflow by the title it gives them."""
        fields = "databaseId,status,displayTitle"
        # A pull request from anyone's copy of the repo can run a workflow under any title.
        ours = ("--event", "workflow_dispatch", "--branch", "main")
        listed = json.loads(gh("run", "list", "-R", self.repo, "--workflow", workflow, *ours, "--json", fields))
        return [run for run in listed if run["displayTitle"] == title]

    def start_run(self, workflow: str, title: str, wanted: Mapping[str, object]) -> int:
        self.await_workflow(workflow)
        before = {run["databaseId"] for run in self.runs(workflow, title)}
        fields = [argument for name, value in wanted.items() for argument in ("-f", f"{name}={value}")]
        gh("workflow", "run", workflow, "-R", self.repo, "--ref", "main", *fields)
        for _ in range(30):
            time.sleep(4)
            new = [run["databaseId"] for run in self.runs(workflow, title) if run["databaseId"] not in before]
            if new:
                return new[0]
        raise Stopped(f"GitHub did not start {workflow}")

    def wait_for(self, run: int) -> None:
        until = time.monotonic() + BUILD_LIMIT
        while time.monotonic() < until:
            # One answer that does not come is no failed build.
            with contextlib.suppress(Stopped):
                if gh("run", "view", str(run), "-R", self.repo, "--json", "status", "--jq", ".status") == "completed":
                    return
            time.sleep(60)
        raise Stopped(f"GitHub's run takes over {BUILD_LIMIT // 3600} hours, run the command again to go on waiting")

    def build(self, builds: list[Build], snapshot: Snapshot, to: Path) -> dict[str, Path]:
        missing = [build for build in builds if self.run_of(build.name) is None]
        if missing:
            title = f"Release builds of {snapshot.commit}"
            # One that an earlier try started goes on without it.
            going = [run["databaseId"] for run in self.runs(WORKFLOW, title) if run["status"] != "completed"]
            wanted = {build.part: build.key for build in missing} | {"core": missing[0].core, "commit": snapshot.commit}
            run = going[0] if going else self.start_run(WORKFLOW, title, wanted)
            parts = ", ".join(build.part for build in missing)
            print(f"GitHub builds {parts}: https://github.com/{self.repo}/actions/runs/{run}", flush=True)
            self.wait_for(run)
            failed = [build.part for build in missing if self.run_of(build.name) is None]
            if failed:
                log = f"gh run view {run} -R {self.repo} --log-failed"
                raise Stopped(f"GitHub could not build {', '.join(failed)}, its log: {log}")

        folders = {}
        for build in builds:
            folders[build.part] = folder = to / build.part
            gh("run", "download", str(self.run_of(build.name)), "-R", self.repo, "-n", build.name, "-D", str(folder), timeout=1800)
            for name in ("openttd", *PROGRAMS):
                # GitHub keeps no file's permissions.
                if (folder / name).exists():
                    (folder / name).chmod(0o755)
        return folders

    def files(self, number: int, to: Path) -> dict[str, Path]:
        gh("release", "download", f"r{number}", "-R", self.repo, "-D", str(to), timeout=1800)
        return {path.name: path for path in to.iterdir()}

    def uploaded(self, tag: str) -> dict:
        """The draft just made, which GitHub can take a moment to list."""
        for _ in range(10):
            for release in self.listed():
                if release["draft"] and release["tag_name"] == tag:
                    return release
            time.sleep(3)
        raise Stopped(f"GitHub does not list the draft of {tag}, run the command again")

    def draft(self, number: int, commit: str, files: list[Path], notes: str) -> int:
        tag = f"r{number}"
        for old in self.listed():
            if old["draft"] and old["tag_name"] == tag:
                gh("api", "-X", "DELETE", f"repos/{self.repo}/releases/{old['id']}")
        command = ["release", "create", tag, "-R", self.repo, "--draft", "--target", commit, "--title", f"Release {number}"]
        gh(*command, "--notes", notes, *map(str, files), timeout=3600)

        uploaded = self.uploaded(tag)
        if wrong := changed_files(uploaded, files):
            raise Stopped(f"the upload is not whole, {', '.join(wrong)}. The draft stays hidden, run the command again")
        return uploaded["id"]

    def try_on_windows(self, draft: int, commit: str, whole: bool, to: Path) -> Path | None:
        wanted = {"draft": draft, "commit": commit, "whole": str(whole).lower()}
        run = self.start_run(WINDOWS_CHECK, f"Windows check of draft {draft}", wanted)
        print(f"GitHub tries it on Windows: https://github.com/{self.repo}/actions/runs/{run}", flush=True)
        self.wait_for(run)
        if gh("run", "view", str(run), "-R", self.repo, "--json", "conclusion", "--jq", ".conclusion") != "success":
            raise Stopped(
                f"the release does not pass its check on Windows, and the draft stays hidden. What failed: gh run view {run} "
                f"-R {self.repo} --log-failed, logs and pictures: gh run download {run} -R {self.repo}"
            )
        if not whole:
            return None
        gh("run", "download", str(run), "-R", self.repo, "-n", "windows-check", "-D", str(to), timeout=600)
        return to / "save-run"

    def publish(self, draft: int, files: list[Path]) -> None:
        # By its id, since another session's draft can have the same tag.
        uploaded = json.loads(gh("api", f"repos/{self.repo}/releases/{draft}"))
        if wrong := changed_files(uploaded, files):
            raise Stopped(f"someone changed files of the draft since its upload, {', '.join(wrong)}. The draft stays hidden")
        gh("api", "-X", "PATCH", f"repos/{self.repo}/releases/{draft}", "-F", "draft=false", "-f", "make_latest=true")


@dataclass
class Folder:
    """GitHub's stand-in for a try. Its builds are this PC's own, so there is no Windows game."""

    root: Path
    game: Path = GAME / "build"
    systems: tuple[str, ...] = ("linux",)
    for_other_pcs: bool = False
    over: str | None = None
    built: list[str] = field(default_factory=list)
    """The names of the builds made in this run, for the tests."""

    def release(self, number: int) -> Path:
        return self.root / "releases" / str(number)

    def numbers(self) -> list[int]:
        return sorted((int(path.parent.name) for path in self.root.glob("releases/*/public")), reverse=True)

    def next_number(self) -> int:
        store = self.root / "public.git"
        return next_after(git("for-each-ref", "--format=%(refname)", "refs/tags", folder=store).splitlines() if store.exists() else [])

    def commit(self, number: int) -> str:
        return (self.release(number) / "commit").read_text()

    def source(self, number: int, path: str) -> str | None:
        try:
            return git("rev-parse", f"{self.commit(number)}:{path}", folder=self.root / "public.git")
        except RuntimeError:
            return None

    def read(self, number: int, path: str) -> bytes:
        command = ["git", "-C", self.root / "public.git", "cat-file", "blob", f"{self.commit(number)}:{path}"]
        return subprocess.run(command, capture_output=True, check=True, timeout=60).stdout

    def push(self, snapshot: Snapshot) -> None:
        shown = git("for-each-ref", "--format=%(objectname) %(committeremail:trim)", "refs/heads/main", folder=snapshot.store)
        if shown:
            commit, email = shown.split()
            parents = git("show", "-s", "--format=%P", commit, folder=snapshot.store).split()
            check_ours(commit, len(parents), email, self.over)
        git("update-ref", "refs/heads/main", snapshot.commit, folder=snapshot.store)

    def build(self, builds: list[Build], snapshot: Snapshot, to: Path) -> dict[str, Path]:
        folders = {}
        for build in builds:
            kept = self.root / "builds" / build.name
            if not kept.exists():
                making = kept.with_name(f"{build.name}.part")
                shutil.rmtree(making, ignore_errors=True)
                making.mkdir(parents=True)
                self.make(build, snapshot, making)
                making.rename(kept)
                self.built.append(build.name)
            folders[build.part] = kept
        return folders

    def make(self, build: Build, snapshot: Snapshot, folder: Path) -> None:
        if build.part == "game_linux":
            revision = revision_of(self.game / "openttd")
            if revision != snapshot.revision:
                raise Stopped(f"the game here is {revision}, and the last commit is {snapshot.revision}: run tools/build.sh")
            for name in ("lang", "baseset", "ai", "game", "scripts"):
                shutil.copytree(self.game / name, folder / name, symlinks=True)
            shutil.copy2(self.game / "openttd", folder / "openttd")
            return
        target = self.root / "target"
        command = ["cargo", "build", "--release", "--locked", "--quiet", "--target-dir", target]
        own = {"OPENTTD_ALIVE_CORE_VERSION": str(build.core)}
        if subprocess.run(command, cwd=ROOT / "tools/launcher", env={**os.environ, **own}, timeout=1800).returncode:
            raise Stopped("the launcher and the server program do not build")
        for name in PROGRAMS:
            shutil.copy2(target / "release" / name, folder / name)

    def files(self, number: int, to: Path) -> dict[str, Path]:
        return {path.name: path for path in (self.release(number) / "files").iterdir()}

    def draft(self, number: int, commit: str, files: list[Path], notes: str) -> int:
        release = self.release(number)
        shutil.rmtree(release, ignore_errors=True)
        (release / "files").mkdir(parents=True)
        for path in files:
            shutil.copy2(path, release / "files" / path.name)
        (release / "notes.md").write_text(notes)
        (release / "commit").write_text(commit)
        return number

    def try_on_windows(self, draft: int, commit: str, whole: bool, to: Path) -> Path | None:
        return None

    def publish(self, draft: int, files: list[Path]) -> None:
        git("update-ref", f"refs/tags/r{draft}", self.commit(draft), folder=self.root / "public.git")
        (self.release(draft) / "public").touch()
