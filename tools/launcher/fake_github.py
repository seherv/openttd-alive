"""A web server on this PC that answers as GitHub's release API does, and can be told to fail in each way GitHub can."""

import json
import socket
import sys
import threading
import time
from contextlib import suppress
from dataclasses import dataclass, field
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

sys.path.insert(0, str(Path(__file__).resolve().parent))
from system import WINDOWS

JSON = "application/vnd.github+json"


class Ipv6Server(ThreadingHTTPServer):
    address_family = socket.AF_INET6


@dataclass
class Release:
    tag: str
    files: dict[str, Path]
    notes: str = ""


@dataclass
class FakeGitHub:
    busy: bool = False
    # Takes every request and answers none.
    silent: bool = False
    # Sends packs a little at a time.
    slow: bool = False
    # Names of assets and how often each is still sent cut off or with a wrong byte.
    cut: dict[str, int] = field(default_factory=dict)
    damaged: dict[str, int] = field(default_factory=dict)
    sent: list[str] = field(default_factory=list)
    releases: list[Release] = field(default_factory=list)

    def __post_init__(self) -> None:
        self.assets: list[Path] = []
        self.start()

    def start(self, port: int = 0) -> None:
        server = ThreadingHTTPServer(("127.0.0.1", port), self.handler())
        self.port = server.server_address[1]
        self.url = f"http://127.0.0.1:{self.port}/repos/owner/feed"
        self.servers = [server]
        if WINDOWS:
            # It takes localhost for this address first, and 2 seconds to go on to the other when nobody answers.
            self.servers.append(Ipv6Server(("::1", self.port), self.handler()))
        for one in self.servers:
            threading.Thread(target=one.serve_forever, daemon=True).start()

    def stop(self) -> None:
        for server in self.servers:
            server.shutdown()
            server.server_close()

    def publish(self, tag: str, files: dict[str, Path], notes: str = "") -> None:
        self.releases = [release for release in self.releases if release.tag != tag]
        self.releases.append(Release(tag, files, notes))

    def describe(self, release: Release) -> dict[str, object]:
        assets = []
        for name, path in release.files.items():
            if path not in self.assets:
                self.assets.append(path)
            number = self.assets.index(path)
            assets.append({"id": number, "name": name, "browser_download_url": f"http://127.0.0.1:{self.port}/browser/{number}"})
        return {"tag_name": release.tag, "body": release.notes, "published_at": "2026-12-16T10:00:00Z", "draft": False, "assets": assets}

    def handler(self) -> type[BaseHTTPRequestHandler]:
        github = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, format: str, *args: object) -> None:
                pass

            def answer(self, status: int, body: bytes = b"", kind: str = JSON, length: int | None = None) -> None:
                self.send_response(status)
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(body) if length is None else length))
                self.end_headers()
                # A launcher killed or satisfied halfway hangs up.
                with suppress(ConnectionResetError, BrokenPipeError):
                    self.wfile.write(body)

            def do_GET(self) -> None:
                url = urlparse(self.path)
                parts = url.path.strip("/").split("/")
                while github.silent:
                    time.sleep(0.1)
                if parts[0] == "storage":
                    self.send_asset(int(parts[1]))
                    return
                if github.busy:
                    self.answer(403)
                    return
                if parts[0] == "browser":
                    self.redirect(parts[1])
                elif parts[-1] == "releases":
                    query = parse_qs(url.query)
                    size, page = int(query["per_page"][0]), int(query["page"][0])
                    shown = list(reversed(github.releases))[(page - 1) * size : page * size]
                    self.answer(200, json.dumps([github.describe(release) for release in shown]).encode())
                else:
                    self.answer(404)

            def redirect(self, number: str) -> None:
                self.send_response(302)
                self.send_header("Location", f"http://localhost:{github.port}/storage/{number}")
                self.send_header("Content-Length", "0")
                self.end_headers()

            def send_asset(self, number: int) -> None:
                path = github.assets[number]
                body = path.read_bytes()
                github.sent.append(path.name)
                if github.cut.get(path.name, 0) > 0:
                    github.cut[path.name] -= 1
                    self.answer(200, body[: len(body) // 2], "application/octet-stream", len(body))
                    self.close_connection = True
                    return
                if github.damaged.get(path.name, 0) > 0:
                    github.damaged[path.name] -= 1
                    body = body[:-1] + bytes([body[-1] ^ 1])
                if not (github.slow and path.name.endswith(".pack")):
                    self.answer(200, body, "application/octet-stream")
                    return
                self.answer(200, kind="application/octet-stream", length=len(body))
                with suppress(ConnectionResetError, BrokenPipeError):
                    for start in range(0, len(body), 2000):
                        self.wfile.write(body[start : start + 2000])
                        time.sleep(0.5 if github.slow else 0)

        return Handler
