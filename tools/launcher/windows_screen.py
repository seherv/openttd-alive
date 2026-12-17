"""The one screen of a Windows PC, with the interface of `screen.Screen`."""

import ctypes
import os
import time
from collections.abc import Callable
from ctypes import wintypes
from dataclasses import dataclass
from pathlib import Path

from PIL import ImageGrab  # ty: ignore[unresolved-import]

user32 = ctypes.WinDLL("user32")  # ty: ignore[unresolved-attribute]
gdi32 = ctypes.WinDLL("gdi32")  # ty: ignore[unresolved-attribute]
user32.FindWindowW.restype = wintypes.HWND
user32.FindWindowW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR]
user32.GetForegroundWindow.restype = wintypes.HWND
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, *[ctypes.c_int] * 4, wintypes.UINT]
user32.ClientToScreen.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.POINT)]
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.GetDC.restype = wintypes.HDC
user32.GetDC.argtypes = [wintypes.HWND]
user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
user32.VkKeyScanW.argtypes = [wintypes.WCHAR]
user32.VkKeyScanW.restype = ctypes.c_short
gdi32.GetPixel.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int]
gdi32.GetPixel.restype = wintypes.DWORD

TOPMOST = wintypes.HWND(-1)
KEEP_SIZE = 0x0001
WM_CLOSE = 0x0010
BUTTON_DOWN, BUTTON_UP = 0x0002, 0x0004
KEY_UP = 0x0002
KEYS = {"Tab": 0x09, "Return": 0x0D, "ctrl": 0x11, "shift": 0x10}
PATIENCE = 120


def until(condition: Callable[[], bool], what: str) -> None:
    end = time.monotonic() + PATIENCE
    while not condition():
        if time.monotonic() > end:
            raise RuntimeError(f"no {what}")
        time.sleep(0.05)


@dataclass
class Screen:
    """Places on it count from the corner of the window last waited for, whose frame is left out."""

    window: int | None = None

    @property
    def environment(self) -> dict[str, str]:
        return dict(os.environ)

    def shows(self, title: str) -> bool:
        window = user32.FindWindowW(None, title)
        return bool(window and user32.IsWindowVisible(window))

    def wait_for(self, title: str) -> None:
        """Wait for a window, put it in front and give it the keys."""
        until(lambda: self.bring_to_front(title), f"{title} in front")

    def bring_to_front(self, title: str) -> bool:
        if not self.shows(title):
            return False
        # Looked up each time, since a launcher that updates itself opens a new window in place of its old one.
        window = user32.FindWindowW(None, title)
        if window != self.window:
            self.window = window
            # It fades in, and its colours are others until then.
            time.sleep(1)
        user32.SetWindowPos(window, TOPMOST, 0, 0, 0, 0, KEEP_SIZE)
        if user32.GetForegroundWindow() != window:
            # Windows gives the keys to a window in the back only when the user clicks it, as on its title.
            self.click((200, -12))
            # A second click within half a second would make the window fill the screen.
            time.sleep(0.6)
        return user32.GetForegroundWindow() == window

    def close(self, title: str) -> None:
        user32.PostMessageW(user32.FindWindowW(None, title), WM_CLOSE, 0, 0)

    def on_screen(self, place: tuple[int, int]) -> tuple[int, int]:
        corner = wintypes.POINT(0, 0)
        user32.ClientToScreen(self.window, ctypes.byref(corner))
        return corner.x + place[0], corner.y + place[1]

    def move(self, place: tuple[int, int]) -> None:
        user32.SetCursorPos(*self.on_screen(place))
        time.sleep(0.05)

    def click(self, place: tuple[int, int]) -> None:
        self.move(place)
        for change in (BUTTON_DOWN, BUTTON_UP):
            user32.mouse_event(change, 0, 0, 0, 0)
            time.sleep(0.05)

    def press(self, *keys: int) -> None:
        """Hold each key down in turn, then let go of them."""
        for key, change in [*((key, 0) for key in keys), *((key, KEY_UP) for key in reversed(keys))]:
            user32.keybd_event(key, user32.MapVirtualKeyW(key, 0), change, 0)
            time.sleep(0.02)

    def type(self, text: str) -> None:
        for character in text:
            scan = user32.VkKeyScanW(character)
            self.press(*([KEYS["shift"]] if scan & 0x100 else []), scan & 0xFF)

    def key(self, *keys: str) -> None:
        """Press keys by the names xdotool gives them, such as `ctrl+a`."""
        for combination in keys:
            self.press(*(KEYS.get(name) or user32.VkKeyScanW(name) & 0xFF for name in combination.split("+")))

    def colour(self, place: tuple[int, int]) -> tuple[int, int, int]:
        screen = user32.GetDC(None)
        colour = gdi32.GetPixel(screen, *self.on_screen(place))
        user32.ReleaseDC(None, screen)
        return colour & 0xFF, colour >> 8 & 0xFF, colour >> 16 & 0xFF

    def save(self, path: Path) -> None:
        ImageGrab.grab().save(path)

    def stop(self) -> None:
        pass
