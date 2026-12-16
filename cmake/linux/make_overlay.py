#!/usr/bin/env python3
# ******************************************************************************
# Copyright (c) 2026 Masters of Albion Reforged developers
# ******************************************************************************
"""Write a file system overlay for clang-cl and lld-link that ignores the letter case in the Windows SDK and MSVC.

python3 make_overlay.py <winsysroot> <overlay.json>
"""

import json
import os
import sys
from pathlib import Path


def entry(path: Path, name: str) -> dict:
    """Describe a file or a folder with all its contents."""
    if path.is_dir():
        children = sorted(path.iterdir(), key=lambda child: child.name)
        return {
            "name": name,
            "type": "directory",
            "contents": [entry(child, child.name) for child in children],
        }
    return {"name": name, "type": "file", "external-contents": str(path)}


def main() -> int:
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    root, output = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
    folders = sorted(root.glob("VC/Tools/MSVC/*/include")) + sorted(
        root.glob("VC/Tools/MSVC/*/lib")
    )
    folders += sorted(root.glob("Windows Kits/10/Include/*")) + sorted(
        root.glob("Windows Kits/10/Lib/*")
    )
    if len(folders) < 4:
        sys.exit(
            f"{root} does not have the headers and the libraries of MSVC and the Windows SDK"
        )
    overlay = {
        "version": 0,
        "case-sensitive": "false",
        "roots": [entry(folder, str(folder)) for folder in folders],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(f"{output.name}.{os.getpid()}")
    temporary.write_text(json.dumps(overlay), encoding="utf-8")
    temporary.replace(output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
