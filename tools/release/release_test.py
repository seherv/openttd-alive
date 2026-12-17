"""Every case of docs/design/launcher-releases.md through the whole command, with a folder in place of GitHub.

  python3 tools/release/release_test.py

The builds and the packs are small stand-ins. `release.py --try` runs the real ones.
"""

import contextlib
import io
import json
import re
import shutil
import sys
import tempfile
import traceback
import zipfile
import zlib
from collections.abc import Callable, Iterable, Mapping
from dataclasses import dataclass, field
from pathlib import Path

import release
import yaml
from hub import WINDOWS_CHECK, WORKFLOW, Build, Folder, GitHub, Stopped
from public_check import Finding, host_of, search, server_address
from release import BREAKS_WORLDS, PROGRAM_SOURCES, PROGRAMS, TEST_WORLD, WORKFLOW_FILE, Maker, Wish
from release_check import TEST_AI, Failed, Packed, Trial, WorldDoesNotLoad
from snapshot import Snapshot, Sources, git, take_snapshot

ART = tuple(path for path in release.INPUTS if "art/" in path)
PACKER = """#!/usr/bin/env python3
import hashlib, json, pathlib, shutil, sys
stage, out, number, revision, level, *programs = sys.argv[1:]
packs = []
for path in sorted(pathlib.Path(stage).iterdir()):
    sha256 = hashlib.sha256(path.read_bytes()).hexdigest()
    shutil.copy(path, pathlib.Path(out) / f"{{sha256}}.pack")
    packs.append({{"name": path.name, "sha256": sha256}})
told = []
for kind, system, path in (program.split(":", 2) for program in programs):
    shutil.copy(path, out)
    told.append({{"kind": kind, "os": system, "asset": pathlib.Path(path).name}})
facts = {{"number": int(number), "core": {core}, "revision": revision, "programs": told, "packs": packs}}
(pathlib.Path(out) / "release.json").write_text(json.dumps(facts))
"""


class Wrong(Exception):
    """What a case expected and did not get."""


def expect(passed: bool, what: str) -> None:
    if not passed:
        raise Wrong(what)


@dataclass
class SmallHub(Folder):
    """The stand-in with builds made of their own key."""

    broken: set[str] = field(default_factory=set)
    cuts_upload: bool = False
    meanwhile: Callable[[], None] = lambda: None
    """What another session does while it builds."""
    works_on_windows: bool = True
    tried_on_windows: list[tuple[str, bool]] = field(default_factory=list)
    """The commit of the check in each try there, and whether it was a whole one."""

    def make(self, build: Build, snapshot: Snapshot, folder: Path) -> None:
        self.meanwhile()
        if build.part in self.broken:
            raise Stopped(f"could not build {build.part}")
        (folder / "openttd").write_text(snapshot.source("jgrpp/src"))
        for name in ("openttd-alive-launcher", "openttd-alive-server"):
            (folder / name).write_text(f"{name} of core {build.core}")
        (folder / "release_pack").write_text(PACKER.format(core=build.core))
        (folder / "release_pack").chmod(0o755)

    def draft(self, number: int, commit: str, files: list[Path], notes: str) -> int:
        draft = super().draft(number, commit, files[:1] if self.cuts_upload else files, notes)
        if self.cuts_upload:
            raise Stopped("the upload is not whole")
        return draft

    def try_on_windows(self, draft: int, commit: str, whole: bool, to: Path) -> Path | None:
        expect(not (self.release(draft) / "public").exists(), "the draft hidden while Windows tries it")
        self.tried_on_windows.append((commit, whole))
        if not self.works_on_windows:
            raise Stopped("does not pass its check on Windows")
        return to if whole else None


@dataclass
class Case:
    """Two small repos, a hub, and a check that can be told what to find."""

    folder: Path
    sets: str = "trains"
    worlds_load: bool = True
    passes: bool = True
    plays_alike: bool = True
    not_ready: str = ""
    tried: list[Trial] = field(default_factory=list)
    world: bytes = b""
    """The world the last check moved over."""
    compared: bytes = b""
    """The world last played on both systems."""

    def __post_init__(self) -> None:
        self.hub = SmallHub(self.folder / "hub")
        self.main, self.game = self.folder / "main", self.folder / "game"
        for path in (*PROGRAM_SOURCES, *(f"{ai}/info.nut" for ai in TEST_AI), TEST_WORLD, "README.md"):
            self.change(self.main, path, f"first {path}", commit=False)
        for path in (".ottdrev-vc", "src/openttd.cpp"):
            self.change(self.game, path, f"first {path}", commit=False)
        for repo in (self.main, self.game):
            git("init", "--quiet", "--initial-branch=main", folder=repo)
            self.commit(repo)

    def commit(self, repo: Path) -> None:
        git("add", "--all", folder=repo)
        git("-c", "user.name=test", "-c", "user.email=test@example.invalid", "commit", "--quiet", "-m", "change", folder=repo)

    def change(self, repo: Path, path: str, text: str, commit: bool = True) -> None:
        is_folder = path in PROGRAM_SOURCES and not Path(path).suffix
        file = repo / path / "file" if is_folder else repo / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text)
        if commit:
            self.commit(repo)

    def prepare(self, stage: Path, sources: Sources, systems: tuple[str, ...]) -> None:
        if self.not_ready:
            raise Stopped(self.not_ready)
        stage.mkdir()
        (stage / "sets").write_text(self.sets)

    def stage(self, stage: Path, builds: dict[str, Path], revision: str) -> None:
        shutil.copy(builds["game_linux"] / "openttd", stage / "game-linux")

    def check(self, trial: Trial) -> None:
        self.tried.append(trial)
        self.world = trial.move.save.read_bytes() if trial.move else b""
        if not self.passes:
            raise Stopped("the release does not pass its check")
        if trial.move and not trial.move.breaks_worlds and not self.worlds_load:
            raise WorldDoesNotLoad("no save loads")

    def compare(self, new: Packed, source: Path, windows: Path, work: Path) -> None:
        expect(windows.is_dir() and work.is_dir(), "the logs from Windows and a folder to play in")
        self.compared = (source / TEST_WORLD).read_bytes()
        if not self.plays_alike:
            raise Failed("both systems' games to play alike")

    def make(self, notes: str = "more trains", again: int | None = None, breaks_worlds: bool = False, draft: bool = False) -> int:
        self.hub.built.clear()
        with tempfile.TemporaryDirectory(dir=self.folder) as work:
            maker = Maker(
                self.hub, Sources(self.main, self.game), self.hub.root / "public.git", Path(work),
                self.prepare, self.stage, self.check, self.compare,
            )  # fmt: skip
            with contextlib.redirect_stdout(io.StringIO()):
                return maker.make(Wish(notes, again, breaks_worlds, draft))

    def stops(self, why: str, **wish: object) -> None:
        """The release does not go out, and the public sees what it saw before."""
        before = self.hub.numbers()
        try:
            self.make(**wish)  # ty: ignore[invalid-argument-type]
        except Stopped as reason:
            expect(why in str(reason), f"{why!r} as the reason, not {reason}")
        else:
            raise Wrong(f"to stop with {why!r}")
        expect(self.hub.numbers() == before, "no new release out")

    def built(self) -> set[str]:
        return {name.rpartition("-")[0] for name in self.hub.built}

    def facts(self, number: int) -> dict:
        return json.loads((self.hub.release(number) / "files/release.json").read_text())

    def pack(self, number: int, name: str) -> str:
        sha256 = next(pack["sha256"] for pack in self.facts(number)["packs"] if pack["name"] == name)
        return (self.hub.release(number) / f"files/{sha256}.pack").read_text()

    def notes(self, number: int) -> str:
        return (self.hub.release(number) / "notes.md").read_text()


CASES: dict[str, Callable[[Case], None]] = {}


def case(name: str) -> Callable[[Callable[[Case], None]], Callable[[Case], None]]:
    def add(run: Callable[[Case], None]) -> Callable[[Case], None]:
        CASES[name] = run
        return run

    return add


@case("R1 the game changed: builds it, keeps the programs, and publishes from that commit")
def game_changed(test: Case) -> None:
    expect(test.make() == 1, "release 1 first")
    expect(test.built() == {"game_linux", "programs_linux"}, f"both built, not {test.built()}")
    expect(test.tried[-1].move is None, "no last release to move from")
    test.change(test.game, "src/openttd.cpp", "second")
    expect(test.make() == 2, "release 2 next")
    expect(test.built() == {"game_linux"}, f"only the game built, not {test.built()}")
    expect(test.facts(2)["core"] == 1, "the programs of release 1")
    move = test.tried[-1].move
    expect(move is not None and move.last.number == 1, "a move from release 1 checked")
    expect(test.world == f"first {TEST_WORLD}".encode(), "the world release 1 had")
    sources = take_snapshot(Sources(test.main, test.game), test.hub.root / "public.git")
    expect(test.hub.commit(2) == sources.commit, "the tag on the commit it was built from")
    expect(test.facts(2)["revision"] == sources.revision, "the revision of that commit")


@case("R2 a build or a check fails: nothing goes out, and the next try keeps the builds that worked")
def failures(test: Case) -> None:
    test.hub.broken = {"programs_linux"}
    test.stops("could not build programs_linux")
    test.hub.broken = set()
    test.passes = False
    test.stops("does not pass its check")
    expect(test.built() == {"programs_linux"}, f"only what failed built again, not {test.built()}")
    expect(not (test.hub.root / "releases").exists(), "nothing uploaded")
    test.passes = True
    expect(test.make() == 1, "the number not used up")
    expect(not test.built(), f"nothing built a second time, not {test.built()}")


@case("R2b it fails on Windows, or the game plays another way there: only the draft is there, and the next try replaces it")
def fails_on_windows(test: Case) -> None:
    test.hub.works_on_windows = False
    test.stops("does not pass its check on Windows")
    test.hub.works_on_windows = True
    test.plays_alike = False
    test.stops("both systems' games to play alike")
    test.plays_alike = True
    test.change(test.main, TEST_WORLD, "second", commit=True)
    expect(test.make() == 1, "the number not used up")
    expect(test.compared == b"second", f"the world that fits this game compared, not {test.compared!r}")
    test.make()
    test.make("back to the old one", again=1)
    *_, last, again = test.hub.tried_on_windows
    expect(last == (test.hub.commit(2), True), f"release 2 tried with its own check, not {last}")
    expect(again == (test.hub.commit(2), False), f"a first install of the old game with the launcher's own check, not {again}")


@case("R3 only a set changed: new number, no build")
def set_changed(test: Case) -> None:
    test.make()
    test.sets = "newer trains"
    test.change(test.main, "README.md", "second")
    expect(test.make() == 2, "release 2")
    expect(not test.built(), f"nothing built, not {test.built()}")
    expect(test.pack(2, "sets") == "newer trains" and test.pack(1, "sets") == "trains", "the new set in release 2 alone")
    expect(test.pack(1, "game-linux") == test.pack(2, "game-linux"), "the same game")


@case("R3b another session changes a set and commits while GitHub builds: none of it goes out")
def changed_meanwhile(test: Case) -> None:
    def meanwhile() -> None:
        test.sets = "half drawn trains"
        test.change(test.main, "README.md", f"newer than {len(test.hub.built)} builds")

    test.hub.meanwhile = meanwhile
    before = take_snapshot(Sources(test.main, test.game), test.folder / "before.git")
    test.make()
    expect(test.pack(1, "sets") == "trains", f"the set as it was checked, not {test.pack(1, 'sets')}")
    expect(test.hub.commit(1) == before.commit, "the tag on the commit it was checked with")


@case("R4 an older release goes out again under a new number, with the newest programs")
def again(test: Case) -> None:
    test.make()
    test.change(test.game, "src/openttd.cpp", "bad")
    test.change(test.main, "tools/launcher/core", "second")
    test.make()
    expect(test.make("back to the old one", again=1) == 3, "release 3")
    expect(not test.built(), "nothing built")
    expect(test.pack(3, "game-linux") == test.pack(1, "game-linux") != test.pack(2, "game-linux"), "release 1's game")
    expect(test.hub.commit(3) == test.hub.commit(1), "the tag on release 1's commit")
    expect(test.facts(3)["core"] == 2, "the core of release 2, since programs never go back")
    expect((test.hub.release(3) / "files/openttd-alive-launcher").read_text().endswith("core 2"), "release 2's launcher")
    test.change(test.game, "src/openttd.cpp", "fixed")
    expect(test.make() == 4 and test.facts(4)["core"] == 2, "the programs still known as release 2's")
    for number in (4, 9):
        test.stops("only a release from before the last one", again=number)


@case("R5 an older release cannot open the worlds of the bad one: stops")
def cannot_go_back(test: Case) -> None:
    test.make()
    test.make()
    test.worlds_load = False
    test.stops("Only a fixed release can follow", again=1)


@case("R6 old worlds do not open: stops, unless that is meant, and then the notes say it")
def breaks_worlds(test: Case) -> None:
    test.make()
    test.worlds_load = False
    test.stops("--breaks-worlds")
    expect(test.make(breaks_worlds=True) == 2, "release 2")
    expect(test.notes(2) == f"{BREAKS_WORLDS}\n\nmore trains", "the notes to say it")
    move = test.tried[-1].move
    expect(move is not None and move.breaks_worlds, "the move still checked, as one that breaks worlds")


@case("R7 the launcher or the build changed: builds both programs with a higher core version")
def programs_changed(test: Case) -> None:
    test.make()
    for number, path in enumerate((*PROGRAM_SOURCES[:-1],), start=2):
        test.change(test.main, path, "second")
        test.make()
        expect(test.built() == {"programs_linux"}, f"only the programs built for {path}, not {test.built()}")
        expect(test.facts(number)["core"] == number, f"core {number} after {path} changed")
    test.change(test.main, WORKFLOW_FILE, "second")
    test.make()
    expect(test.built() == {"programs_linux", "game_linux"}, "everything built again in a new way")


@case("R8 a key or an address in a file: names it and sends nothing")
def secret_in_a_file(test: Case) -> None:
    test.make()
    shown = git("rev-parse", "main", folder=test.hub.root / "public.git")
    test.change(test.main, "docs/notes.md", "one\nthe key is gh" + "p_" + "a1B2" * 9)
    test.stops("docs/notes.md:2  GitHub token")
    expect(git("rev-parse", "main", folder=test.hub.root / "public.git") == shown, "the public repo as it was")
    expect(not test.built(), "nothing built")


@case("R8c a key in the notes: sends nothing")
def secret_in_the_notes(test: Case) -> None:
    test.stops("the notes:2  GitHub token", notes="more trains\njoin with gh" + "p_" + "a1B2" * 9)
    expect(not test.hub.root.exists(), "nothing done")


@case("R8d the server's address is known from the launcher here, with a port or without")
def knows_the_address(test: Case) -> None:
    for told, host in {
        "play.friends.example": "play.friends.example",
        "play.friends.example:3979": "play.friends.example",
        "[2001:db8::1]:3979": "2001:db8::1",
        "2001:db8::1": "2001:db8::1",
    }.items():
        expect(host_of(told) == host, f"{host} from {told}, not {host_of(told)}")
    kept = test.folder / "server.txt"
    expect(server_address(kept) is None, "no address without the launcher")
    kept.write_text("play.friends.example\n")
    expect(server_address(kept) == "play.friends.example", "the address the launcher kept")
    kept.write_text("127.0.0.1:3979")
    expect(server_address(kept) is None, "this PC's own server is no secret")


@case("R11 the public repo has a commit from elsewhere: stops, until --over names it")
def commit_from_elsewhere(test: Case) -> None:
    test.make()
    store = test.hub.root / "public.git"
    tree, ours = (git("rev-parse", name, folder=store) for name in ("main^{tree}", "main"))
    who = {f"GIT_{role}_{what}": "web@example.invalid" for role in ("AUTHOR", "COMMITTER") for what in ("NAME", "EMAIL")}
    edited = git("commit-tree", tree, "-p", ours, "-m", "Write the README", folder=store, environment=who)
    git("update-ref", "refs/heads/main", edited, folder=store)
    test.change(test.main, "README.md", "second")
    test.stops(f"--over {edited}")
    expect(git("rev-parse", "main", folder=store) == edited, "the commit still there")
    test.hub.over = edited
    expect(test.make() == 2, "release 2")


@case("R12 a deleted release keeps its number, since a friend may still have it")
def deleted_release(test: Case) -> None:
    test.make()
    test.make()
    shutil.rmtree(test.hub.release(2))
    expect(test.make() == 3, "release 3")


def chunk(kind: bytes, body: bytes) -> bytes:
    return b"\x89PNG\r\n\x1a\n" + len(body).to_bytes(4, "big") + kind + body + b"\0\0\0\0"


def picture(text: bytes) -> bytes:
    return chunk(b"zTXt", b"Comment\0\0" + zlib.compress(text))


def newer_picture(text: bytes) -> bytes:
    return chunk(b"iTXt", b"Comment\0\1\0en\0\0" + zlib.compress(text))


def archive(text: bytes) -> bytes:
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as file:
        file.writestr("notes.txt", text)
    return packed.getvalue()


@case("R8b each kind of secret is found, also in a picture, a save and an archive, and nothing harmless is")
def kinds_of_secret(test: Case) -> None:
    secrets = {"the server's address": b"play.friends.example"}

    def kinds(data: bytes, path: str = "docs/page.md") -> set[str]:
        return {finding.kind for finding in search(path, data, secrets)}

    # In two parts, or this file will be found itself.
    bad: Iterable[tuple[str, bytes]] = [
        ("private key", b"-----BEGIN OPENSSH PRI" + b"VATE KEY-----"),
        ("GitHub token", b"github" + b"_pat_" + b"A1b2" * 8),
        ("Google key", b"AI" + b"za" + b"Sy0-" * 9),
        ("API key", b"sk" + b"-ant-" + b"a1B2" * 6),
        ("AWS key", b"AK" + b"IA" + b"A1B2" * 4),
        ("login in a link", b"https://me:" + b"hunter22" + b"@host.example/"),
        ("key or password", b"rcon_pass" + b'word = "correcthorse99"'),
        ("private link", b"claude" + b".ai/share/abc"),
        ("home path", b"/ho" + b"me/somebody/file"),
        ("home path", b"C:\\Us" + b"ers\\Somebody"),
        ("email", b"somebody" + b"@mail.host.se"),
        ("network address", b"host 93.184" + b".216.34:3979"),
        ("network address", b"host 2a01:4f8" + b":c0c:1::2 up"),
        ("the server's address", b"join PLAY.friends.example now"),
        ("private key", b"PuTTY-User-" + b"Key-File-3: ssh-ed25519"),
        ("Google key", b"AQ" + b".Ab8R" * 1 + b"x1_Y" * 8),
        ("other service's token", b"hf" + b"_" + b"aB3d" * 8),
        ("link that posts", b"https://discord" + b".com/api/webhooks/123/ab-c"),
        ("login token", b"Authorization: Ba" + b"sic dXNlcjpwYXNz"),
        ("key or password", b"rcon_pass" + b'word = "s3cr&t"'),
        ("private link", b"claude" + b".site/artifacts/abc"),
        ("home path", b"/run" + b"/media/somebody/disk"),
    ]
    for kind, data in bad:
        save = b"OTTZ\0\0\0\0" + zlib.compress(data)
        for form, hidden in {
            "a text": data,
            "a picture": picture(data),
            "a newer picture": newer_picture(data),
            "a Windows text": data.decode().encode("utf-16"),
            "a save": save,
            "an archive": archive(data),
        }.items():
            expect(kind in kinds(hidden), f"the {kind} in {form} found, got {kinds(hidden)}")
    for fine in (
        b"127.0.0.1 10.0.0.5 203.0.113.31",
        b"version 1.2.3.4.5",
        b"translators@openttd.org",
        b"ana@example.net",
        b"password = os.environ",
        b"secrets = secrets_here()",
        b"at 20:26:12 in fe80::1 and 2001:db8::1",
    ):
        expect(not kinds(fine), f"nothing in {fine!r}, got {kinds(fine)}")
    expect("the server's address" in kinds(b"", "shots/play.friends.example.png"), "the address in a file's name")
    shown = str(Finding("API key", "a", 1, ("sk" + "-ant-a1B2" * 9)[:12]))
    expect(len(shown) < 60, "a key never printed whole")


@case("R9 the upload is cut off: friends see nothing, and the next try starts it over")
def cut_upload(test: Case) -> None:
    test.make()
    test.hub.cuts_upload = True
    test.stops("not whole")
    test.hub.cuts_upload = False
    expect(test.make() == 2, "release 2, not 3")
    expect(len(list((test.hub.release(2) / "files").iterdir())) == 5, "every file there")


@case("R9b a draft stays hidden, and the same command without --draft puts it out")
def draft(test: Case) -> None:
    expect(test.make(draft=True) == 1 and not test.hub.numbers(), "a draft nobody sees")
    expect(test.make() == 1 and test.hub.numbers() == [1], "release 1 out")


@case("R10 something is not committed or built, or the notes are empty: stops first")
def not_ready(test: Case) -> None:
    test.not_ready = "not built since their last change: trainset"
    test.stops("trainset")
    test.not_ready = ""
    test.stops("the notes are empty", notes=" \n")
    expect(not test.hub.root.exists(), "nothing done")


@case("R10b the real check names a changed game file, a changed set and a set that is not built")
def names_what_is_not_ready(test: Case) -> None:
    root, sets = test.main, ("trainset", "shipset")
    for name in sets:
        test.change(root, f"{name}/Makefile", "build.grf: source.nml\n\ttouch build.grf\n", commit=False)
        test.change(root, f"{name}/source.nml", "a set", commit=False)
        test.change(root, f"{name}/.gitignore", "build.grf\n", commit=False)
        (root / name / "build.grf").touch()
    test.commit(root)
    kept = release.SETS, release.INPUTS
    release.SETS, release.INPUTS = sets, (*sets, *ART)
    sources = Sources(test.main, test.game)

    def stopped() -> str:
        try:
            release.check_sources(sources, ("linux",))
        except Stopped as reason:
            return str(reason)
        return ""

    try:
        expect(stopped() == "", f"nothing to say at first, not {stopped()}")
        test.change(root, "art/new/picture.png", "not used yet", commit=False)
        test.change(root, "docs/page.md", "not finished", commit=False)
        expect(stopped() == "", f"nothing about files no release holds, not {stopped()}")
        test.change(root, "art/new/new_sprites.png", "a sheet", commit=False)
        expect("art/new/new_sprites.png" in stopped(), f"the new sheet, not {stopped()}")
        (root / "art/new/new_sprites.png").unlink()
        (root / "trainset/build.grf").unlink()
        expect("change: trainset." in stopped(), f"the set that is not built, not {stopped()}")
        test.change(root, "shipset/source.nml", "changed", commit=False)
        expect("shipset/source.nml" in stopped(), f"the changed set, not {stopped()}")
        test.change(test.game, "src/openttd.cpp", "changed", commit=False)
        expect("src/openttd.cpp" in stopped(), f"the changed game, not {stopped()}")
        test.commit(test.game)
        expect("another commit was made" in stopped(), f"a commit since the first look, not {stopped()}")
    finally:
        release.SETS, release.INPUTS = kept


@case("GitHub builds the programs that a release brings for each system")
def programs_built(test: Case) -> None:
    workflow = (release.ROOT / WORKFLOW_FILE).read_text()
    for system, programs in PROGRAMS.items():
        job = re.split(r"\n  (?=\w)", workflow.partition(f"\n  programs_{system}:\n")[2])[0]
        built = re.findall(r"target/release/openttd-alive-(\w+)", job)
        expect(sorted(built) == sorted(programs), f"{programs} for {system}, not {built}")


class AskedHub(GitHub):
    """GitHub up to the moment it would start a run."""

    def run_of(self, name: str) -> int | None:
        return None

    def runs(self, workflow: str, title: str) -> list[dict]:
        return []

    def start_run(self, workflow: str, title: str, wanted: Mapping[str, object]) -> int:
        text = (release.ROOT / ".github/workflows" / workflow).read_text()
        # YAML 1.1 reads the key `on` as true.
        inputs = yaml.safe_load(text)[True]["workflow_dispatch"]["inputs"]
        expect(wanted.keys() == inputs.keys(), f"{workflow} takes {', '.join(inputs)}, and gets {', '.join(wanted)}")
        raise Stopped(workflow)


@case("GitHub can read both workflows, and they take what the command gives them")
def workflows_take(test: Case) -> None:
    hub = AskedHub()
    snapshot = take_snapshot(Sources(test.main, test.game), test.folder / "one.git")
    builds = [Build(f"{kind}_{system}", "key", 1) for kind in ("game", "programs") for system in hub.systems]
    for workflow, start in (
        (WORKFLOW, lambda: hub.build(builds, snapshot, test.folder)),
        (WINDOWS_CHECK, lambda: hub.try_on_windows(1, snapshot.commit, True, test.folder)),
    ):
        try:
            start()
        except Stopped as reason:
            expect(str(reason) == workflow, f"{workflow} asked to run, not {reason}")


@case("The same files make the same commit, with no parent, no upstream version and no name of ours")
def snapshot(test: Case) -> None:
    sources = Sources(test.main, test.game)
    first = take_snapshot(sources, test.folder / "one.git")
    second = take_snapshot(Sources(test.main, test.game), test.folder / "two.git")
    expect(first.commit == second.commit, "one commit")
    shown = git("cat-file", "commit", first.commit, folder=first.store)
    expect("parent" not in shown and "test@example.invalid" not in shown, f"no parent and no address, not {shown}")
    files = git("ls-tree", "-r", "--name-only", first.commit, folder=first.store).splitlines()
    expect("jgrpp/.ottdrev" in files and "jgrpp/.ottdrev-vc" not in files, "only our version file")
    named = git("show", f"{first.commit}:jgrpp/.ottdrev", folder=first.store).split("\t")
    expect(named[0] == sources.revision and named[3] == sources.game_commit, f"the game's revision, not {named}")


def main() -> int:
    failed = 0
    for name, run in CASES.items():
        folder = Path(tempfile.mkdtemp(prefix="release_test_"))
        problem = ""
        try:
            run(Case(folder))
        except Wrong as wrong:
            problem = f"expected {wrong}"
        except Exception:
            problem = traceback.format_exc(limit=-4)
        shutil.rmtree(folder)
        failed += bool(problem)
        print(f"{'FAIL' if problem else 'ok  '}  {name}" + (f"\n      {problem}" if problem else ""), flush=True)
    print(f"{len(CASES) - failed} of {len(CASES)} ok")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
