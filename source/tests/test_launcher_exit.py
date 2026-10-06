"""Exercise both early-host-exit paths without a DAZ process or mouse input."""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
QT_BIN = ROOT.parent / "_ThirdParty/Qt/6.8.3/msvc2022_64/bin"
QT_MODULES = ("Core", "Gui", "Widgets", "Qml", "Quick", "QuickWidgets")
WM_CLOSE = 0x0010
user32 = ctypes.WinDLL("user32", use_last_error=True)
CALLBACK = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [CALLBACK, wintypes.LPARAM]
user32.EnumWindows.restype = wintypes.BOOL
user32.EnumChildWindows.argtypes = [wintypes.HWND, CALLBACK, wintypes.LPARAM]
user32.EnumChildWindows.restype = wintypes.BOOL
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowTextW.restype = ctypes.c_int
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM,
                                wintypes.LPARAM]
user32.PostMessageW.restype = wintypes.BOOL


def window_text(window: int) -> str:
    text = ctypes.create_unicode_buffer(1024)
    user32.GetWindowTextW(window, text, len(text))
    return text.value


def own_message_box(pid: int) -> tuple[int, list[str]] | None:
    matches: list[tuple[int, list[str]]] = []

    @CALLBACK
    def inspect(window: int, _context: int) -> bool:
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value != pid or window_text(window) != "DAZ Studio 中文补丁":
            return True
        children: list[str] = []

        @CALLBACK
        def collect(child: int, _unused: int) -> bool:
            children.append(window_text(child))
            return True

        user32.EnumChildWindows(window, collect, 0)
        matches.append((window, children))
        return True

    assert user32.EnumWindows(inspect, 0)
    return matches[0] if matches else None


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: test_launcher_exit.py launcher.exe stub_daz.exe")
    source_launcher = Path(sys.argv[1]).resolve()
    source_stub = Path(sys.argv[2]).resolve()
    source_hook = ROOT / "build/out/DazStudio6ChineseHook.dll"
    assert all(path.is_file() for path in (source_launcher, source_stub, source_hook))
    assert all((QT_BIN / f"Qt6{module}.dll").is_file() for module in QT_MODULES)

    with tempfile.TemporaryDirectory(prefix="daz-launch-exit-") as temporary:
        host = Path(temporary) / "DAZStudio6"
        patch = host / "ChineseLauncher"
        patch.mkdir(parents=True)
        shutil.copy2(source_stub, host / "DAZStudio.exe")
        shutil.copy2(source_launcher, patch / "DazStudio6ChineseLauncher.exe")
        shutil.copy2(source_hook, patch / "DazStudio6ChineseHook.dll")
        for module in QT_MODULES:
            shutil.copy2(QT_BIN / f"Qt6{module}.dll", host / f"Qt6{module}.dll")

        for requested, expected in (("0", 0), ("17", 3)):
            marker = Path(temporary) / f"started-{requested}.txt"
            environment = dict(os.environ, DAZ_TEST_MARKER=str(marker),
                               DAZ_TEST_EXIT=requested)
            process = subprocess.Popen([str(patch / "DazStudio6ChineseLauncher.exe")],
                                       cwd=host, env=environment)
            seen_prompt = False
            deadline = time.monotonic() + 15
            try:
                while process.poll() is None and time.monotonic() < deadline:
                    message = own_message_box(process.pid)
                    if message:
                        seen_prompt = True
                        window, children = message
                        assert requested != "0", children
                        assert any("异常退出" in value for value in children), children
                        assert user32.PostMessageW(window, WM_CLOSE, 0, 0)
                    time.sleep(0.02)
                assert process.wait(timeout=2) == expected, requested
                assert marker.read_text(encoding="utf-8") == "started"
                assert seen_prompt == (requested != "0"), requested
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=2)

        old_marker = Path(temporary) / "closing-old.txt"
        new_marker = Path(temporary) / "opening-new.txt"
        old_environment = dict(os.environ, DAZ_TEST_MARKER=str(old_marker),
                               DAZ_TEST_EXIT="0", DAZ_TEST_SLEEP_MS="2200")
        new_environment = dict(os.environ, DAZ_TEST_MARKER=str(new_marker),
                               DAZ_TEST_EXIT="0", DAZ_TEST_SLEEP_MS="0")
        old = subprocess.Popen([str(host / "DAZStudio.exe")], cwd=host,
                               env=old_environment)
        try:
            deadline = time.monotonic() + 5
            while not old_marker.exists() and time.monotonic() < deadline:
                time.sleep(0.02)
            assert old_marker.exists() and old.poll() is None
            quick_open = subprocess.Popen([str(patch / "DazStudio6ChineseLauncher.exe")],
                                          cwd=host, env=new_environment)
            try:
                time.sleep(0.5)
                assert not new_marker.exists(), "new host started before old host exited"
                assert quick_open.poll() is None
                assert old.wait(timeout=5) == 0
                assert quick_open.wait(timeout=5) == 0
                assert new_marker.read_text(encoding="utf-8") == "started"
            finally:
                if quick_open.poll() is None:
                    quick_open.terminate()
                    quick_open.wait(timeout=2)
        finally:
            if old.poll() is None:
                old.terminate()
                old.wait(timeout=2)

    print("PASS: launcher handles normal/error exits and waits for a closing instance")


if __name__ == "__main__":
    main()
