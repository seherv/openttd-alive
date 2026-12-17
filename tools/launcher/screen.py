"""A screen of its own for a program with a window: an Xvfb display that is clicked, typed into and looked at."""

import ctypes
import os
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

CLIENT_MESSAGE = 33


class ClientMessage(ctypes.Structure):
    """Xlib's XClientMessageEvent, filled up to the size of any XEvent."""

    _fields_ = [
        ("type", ctypes.c_int),
        ("serial", ctypes.c_ulong),
        ("send_event", ctypes.c_int),
        ("display", ctypes.c_void_p),
        ("window", ctypes.c_ulong),
        ("message_type", ctypes.c_ulong),
        ("format", ctypes.c_int),
        ("data", ctypes.c_long * 5),
        ("rest", ctypes.c_long * 12),
    ]


@dataclass
class Screen:
    """With no window manager, so a window's place on it is the place in the window."""

    size: tuple[int, int] = (1280, 720)
    display: str = field(init=False)

    def __post_init__(self) -> None:
        width, height = self.size
        read_end, write_end = os.pipe()
        command = ["Xvfb", "-displayfd", str(write_end), "-screen", "0", f"{width}x{height}x24", "-nolisten", "tcp"]
        self.process = subprocess.Popen(command, pass_fds=[write_end], stderr=subprocess.DEVNULL)
        os.close(write_end)
        with os.fdopen(read_end) as told:
            number = told.readline().strip()
        if not number:
            raise RuntimeError("Xvfb did not start")
        self.display = f":{number}"

    @property
    def environment(self) -> dict[str, str]:
        # A desktop's own Wayland screen would win over this one.
        kept = {name: value for name, value in os.environ.items() if name != "WAYLAND_DISPLAY"}
        return {**kept, "DISPLAY": self.display, "WINIT_X11_SCALE_FACTOR": "1", "XDG_SESSION_TYPE": "x11"}

    def call(self, *command: str) -> bytes:
        done = subprocess.run(command, env=self.environment, check=True, capture_output=True, timeout=30)
        return done.stdout

    def shows(self, title: str) -> bool:
        found = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", title], env=self.environment, capture_output=True, timeout=30)
        return found.returncode == 0

    def wait_for(self, title: str) -> None:
        """Wait for a window, put it in front and give it the keys."""
        self.call("xdotool", "search", "--sync", "--onlyvisible", "--name", title, "windowraise", "windowfocus", "--sync")

    def close(self, title: str) -> None:
        """Send what a window manager sends for the cross in a window's corner, since none runs here."""
        window = int(self.call("xdotool", "search", "--onlyvisible", "--name", title).split()[0])
        xlib = ctypes.CDLL("libX11.so.6")
        xlib.XOpenDisplay.restype = ctypes.c_void_p
        xlib.XInternAtom.restype = ctypes.c_ulong
        display = ctypes.c_void_p(xlib.XOpenDisplay(self.display.encode()))
        protocols = xlib.XInternAtom(display, b"WM_PROTOCOLS", False)
        delete = xlib.XInternAtom(display, b"WM_DELETE_WINDOW", False)
        message = ClientMessage(type=CLIENT_MESSAGE, window=window, message_type=protocols, format=32)
        message.data[0] = delete
        xlib.XSendEvent(display, ctypes.c_ulong(window), False, ctypes.c_long(0), ctypes.byref(message))
        xlib.XCloseDisplay(display)

    def move(self, place: tuple[int, int]) -> None:
        self.call("xdotool", "mousemove", *map(str, place))

    def click(self, place: tuple[int, int]) -> None:
        self.call("xdotool", "mousemove", *map(str, place), "click", "1")

    def type(self, text: str) -> None:
        self.call("xdotool", "type", "--delay", "20", text)

    def key(self, *keys: str) -> None:
        self.call("xdotool", "key", *keys)

    def colour(self, place: tuple[int, int]) -> tuple[int, int, int]:
        x, y = place
        pixel = self.call("import", "-window", "root", "-crop", f"1x1+{x}+{y}", "-depth", "8", "rgb:-")
        return pixel[0], pixel[1], pixel[2]

    def save(self, path: Path) -> None:
        self.call("import", "-window", "root", str(path))

    def stop(self) -> None:
        self.process.terminate()
        self.process.wait(timeout=30)
