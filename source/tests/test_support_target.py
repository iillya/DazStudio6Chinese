"""Check that installer validation cannot follow an existing hard-linked file."""

from __future__ import annotations

import ctypes
from pathlib import Path
import tempfile
import sys


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: test_support_target.py support.dll")
    support = ctypes.WinDLL(str(Path(sys.argv[1]).resolve()))
    check = support.CheckTarget
    check.argtypes = [ctypes.c_wchar_p, ctypes.c_int,
                      ctypes.POINTER(ctypes.c_wchar), ctypes.c_uint]
    check.restype = ctypes.c_int

    def validate(root: Path) -> tuple[bool, str]:
        message = ctypes.create_unicode_buffer(1024)
        result = bool(check(str(root), False, message, len(message)))
        return result, message.value

    with tempfile.TemporaryDirectory(prefix="daz-support-") as temporary:
        root = Path(temporary) / "DAZStudio6"
        launcher = root / "ChineseLauncher"
        launcher.mkdir(parents=True)
        outside = Path(temporary) / "outside.txt"
        outside.write_text("untouched", encoding="utf-8")
        linked = launcher / "DazStudio6ChineseHook.dll"
        linked.hardlink_to(outside)
        accepted, message = validate(root)
        assert not accepted and "链接" in message, (accepted, message)
        assert outside.read_text(encoding="utf-8") == "untouched"

        linked.unlink()
        linked.write_text("ordinary file", encoding="utf-8")
        accepted, message = validate(root)
        assert accepted, message
        assert outside.read_text(encoding="utf-8") == "untouched"

        # The installer must validate the actual directory and its contents,
        # not reject a legitimate install merely because the root exceeds the
        # old, arbitrary 180-character threshold.
        long_root = Path(temporary)
        while len(str(long_root / "DAZStudio6")) <= 285:
            long_root /= "long-install-directory-segment"
        long_root /= "DAZStudio6"
        (long_root / "ChineseLauncher").mkdir(parents=True)
        accepted, message = validate(long_root)
        assert accepted, (len(str(long_root)), message)

    print("PASS: installer rejects hard links and accepts normal and long install paths")


if __name__ == "__main__":
    main()
