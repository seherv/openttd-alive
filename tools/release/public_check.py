"""Search every file of a public commit for keys, private links and personal details.

  python3 tools/release/public_check.py

Checks what is committed now in the two repos. release.py runs it before each push.
"""

import io
import ipaddress
import lzma
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from collections.abc import Iterator
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

from snapshot import Snapshot, Sources, take_snapshot

AT_ONCE = 8
LAUNCHER_FOLDER = Path.home() / ".local/share/openttd-alive"
KEYS = {
    "private key": rb"-----BEGIN [A-Z ]*PRIVATE KEY|PuTTY-User-Key-File-\d",
    "GitHub token": rb"\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})",
    "Google key": rb"AIza[0-9A-Za-z_\-]{30,}|\b(?:AQ\.|ya29\.)[0-9A-Za-z_\-]{20,}",
    "API key": rb"\bsk-[A-Za-z0-9_\-]{16,}",
    "AWS key": rb"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b",
    "Slack token": rb"\bxox[abprs]-[A-Za-z0-9-]{10,}",
    "other service's token": rb"\b(?:hf_[A-Za-z0-9]{20,}|glpat-[\w\-]{16,}|npm_[A-Za-z0-9]{30,}|[rs]k_live_[A-Za-z0-9]{16,})",
    "link that posts": rb"discord(?:app)?\.com/api/webhooks/\d+/[\w\-]+|hooks\.slack\.com/services/[\w/]{10,}",
    "login token": rb"\beyJ[A-Za-z0-9_\-]{10,}\.eyJ[A-Za-z0-9_\-]{10,}|(?i:\bbearer)\s+[A-Za-z0-9._\-]{20,}"
    rb"|(?i:\bauthorization)[\"']?\s*[:=]\s*[\"']?(?i:basic)\s+[A-Za-z0-9+/=]{8,}",
    "login in a link": rb"(?i)\b[a-z]+://[^/\s:@\"'<>{}$]{1,60}:[^/\s@\"'<>{}$]{3,60}@",
}
# The game's own code has many a line that looks like one.
KEYS_OUTSIDE_THE_GAME = {
    "key or password": rb"(?i)\b[\w\-]*(?:api_?key|secret|passwd|password|token|invite_code)[\w\-]*[\"']?\s*[:=]\s*"
    # A value followed by one of these is code that fetches it.
    rb"(?:[\"']?[A-Za-z0-9+/_\-]{12,}(?![A-Za-z0-9+/_\-(.\[])|\"[^\"\s{}$]{6,}\"|'[^'\s{}$]{6,}')",
}
PERSONAL = {
    "private link": rb"claude\.(?:ai|site)/\w[\w/\-]*",
    "scratch path": rb"\.claude/(?:jobs|projects)|/tmp/[c]laude",
    "home path": rb"(?i)/home/[a-z0-9_.\-]+|[a-z]:\\+users\\+[a-z0-9_.\-]+|/Users/[a-z]+|/run/media/[\w.\-]+",
    "email": rb"[A-Za-z0-9._%+\-]{2,}@(?:[A-Za-z0-9\-]+\.)+[A-Za-z]{2,12}\b",
    # The second half is an IPv6 address of the kind the internet uses.
    "network address": rb"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?![\d.])"
    rb"|(?<![\w:.])[23][0-9a-fA-F]{3}:[0-9a-fA-F]{1,4}:(?:[0-9a-fA-F]{0,4}:){1,5}[0-9a-fA-F]{0,4}(?![\w:])",
}
# Upstream authors, examples and numbers that only look like an address.
ACCEPTED = {
    b"/home/end", b"/home/vici", b"/home/web_user", b"/Users/Public", rb"C:\\Users\\Public", rb"C:\Users\Public",
    b"anonymous@openttd.org", b"translators@openttd.org", b"luca.fio45@gmail.com", b"lasse.collin@tukaani.org",
    b"j.g.rennison@gmail.com", b"ghost@aladdin.com", b"purschke@bnl.gov", b"bjoern@hoehrmann.de", b"evan@nemerson.com",
    b"martin.ankerl@gmail.com", b"627709+seherv@users.noreply.github.com",
    b"1.1.1.1", b"1.2.3.3", b"1.2.3.4", b"1.2.3.5", b"1.2.3.42", b"2.5.29.19", b"2.5.29.37",
}  # fmt: skip


@dataclass(frozen=True)
class Finding:
    kind: str
    path: str
    line: int
    # The start of it, since a whole key belongs in no log.
    start: str

    def __str__(self) -> str:
        return f"{self.path}:{self.line}  {self.kind}, starts with {self.start!r}"


def picture_texts(data: bytes) -> bytes:
    texts, at = [], 8
    while at + 8 <= len(data):
        size, kind = struct.unpack(">I4s", data[at : at + 8])
        body = data[at + 8 : at + 8 + size]
        at += 12 + size
        if kind in (b"tEXt", b"iTXt", b"eXIf", b"caBX"):
            texts.append(body)
        # After the text's name comes how it is packed, and an iTXt has its language and a second name before the text.
        rest = body.partition(b"\0")[2]
        packed = b""
        if kind == b"zTXt":
            packed = rest[1:]
        elif kind == b"iTXt" and rest[:1] == b"\1":
            packed = rest[2:].split(b"\0", 2)[-1]
        if packed:
            texts.append(zlib.decompress(packed))
    texts.append(data[at:])
    return b"\n".join(texts)


def readable(data: bytes) -> bytes:
    """A file's text, where a picture, an archive or a save hides it."""
    if data.startswith(b"\x89PNG"):
        return picture_texts(data)
    if data.startswith(b"PK\3\4"):
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            return b"\n".join(info.filename.encode() + b"\n" + archive.read(info) for info in archive.infolist())
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16", errors="replace").encode()
    match data[:4]:
        case b"OTTX":
            return lzma.decompress(data[8:])
        case b"OTTZ":
            return zlib.decompress(data[8:])
        case b"OTTS":
            return subprocess.run(["zstd", "-dc"], input=data[8:], capture_output=True, check=True, timeout=120).stdout
    return data


def is_harmless(kind: str, found: bytes) -> bool:
    if kind == "email":
        # Names set aside for examples, which nobody can own.
        return re.search(rb"[@.](?:example\.(?:com|net|org)|invalid)$", found) is not None
    if kind == "network address":
        try:
            return not ipaddress.ip_address(found.decode()).is_global
        except ValueError:
            return True
    return False


def search(path: str, data: bytes, secrets: dict[str, bytes]) -> Iterator[Finding]:
    """What a file holds that a public file must not.

    Args:
        secrets: What only this PC knows, by what it is, such as the server's address.
    """
    # The name is line 0.
    text = path.encode() + b"\n" + readable(data)
    patterns = {**KEYS, **PERSONAL, **({} if path.startswith("jgrpp/") else KEYS_OUTSIDE_THE_GAME)}
    for kind, pattern in patterns.items():
        for match in re.finditer(pattern, text):
            found = match.group()
            if found in ACCEPTED or is_harmless(kind, found):
                continue
            yield Finding(kind, path, text.count(b"\n", 0, match.start()), found[:12].decode("latin1"))
    for kind, secret in secrets.items():
        at = text.lower().find(secret.lower())
        if at >= 0:
            yield Finding(kind, path, text.count(b"\n", 0, at), secret[:3].decode("latin1"))


def host_of(address: str) -> str:
    """An address without its port, as `host`, `host:port` or `[ipv6]:port`."""
    if address.startswith("["):
        return address[1:].partition("]")[0]
    host, _, port = address.rpartition(":")
    return host if port.isdigit() and ":" not in host else address


def server_address(told: Path = LAUNCHER_FOLDER / "server.txt") -> str | None:
    """The server's host, as the launcher on this PC was given it."""
    host = host_of(told.read_text().strip()) if told.exists() else ""
    return host if host not in ("", "127.0.0.1", "::1", "localhost") else None


def secrets_here() -> dict[str, bytes]:
    secrets = {"user name of this PC": Path.home().name.encode()}
    if address := server_address():
        secrets["the server's address"] = address.encode()
    return secrets


def search_files(store: Path, entries: list[tuple[str, str]], secrets: dict[str, bytes]) -> list[Finding]:
    findings: list[Finding] = []
    with subprocess.Popen(["git", "-C", store, "cat-file", "--batch"], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as batch:
        assert batch.stdin and batch.stdout
        for path, blob in entries:
            batch.stdin.write(f"{blob}\n".encode())
            batch.stdin.flush()
            size = int(batch.stdout.readline().split()[2])
            data = batch.stdout.read(size)
            batch.stdout.read(1)
            findings += search(path, data, secrets)
        batch.stdin.close()
    return findings


def check_public(snapshot: Snapshot) -> list[Finding]:
    listing = subprocess.run(
        ["git", "-C", snapshot.store, "ls-tree", "-r", "-z", snapshot.commit], capture_output=True, check=True, timeout=60
    ).stdout.decode()
    entries = []
    for line in filter(None, listing.split("\0")):
        facts, _, path = line.partition("\t")
        entries.append((path, facts.split()[2]))
    secrets = secrets_here()
    shares = [entries[start::AT_ONCE] for start in range(AT_ONCE)]
    with ProcessPoolExecutor(AT_ONCE) as pool:
        found = pool.map(search_files, [snapshot.store] * AT_ONCE, shares, [secrets] * AT_ONCE)
        return sorted((finding for share in found for finding in share), key=lambda finding: (finding.path, finding.line))


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="public_check_") as folder:
        findings = check_public(take_snapshot(Sources(), Path(folder) / "public.git"))
    for finding in findings:
        print(finding)
    print(f"{len(findings)} found")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
