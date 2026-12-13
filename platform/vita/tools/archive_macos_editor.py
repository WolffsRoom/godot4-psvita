"""Archive only distributable macOS app bundle files; exclude editor state and import caches."""

import argparse
import hashlib
import os
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--source", type=Path, default=ROOT / "editor-vita-integrado-macos")
parser.add_argument("--release-name", default="Godot-Vita-4.8-stable-macOS")
parser.add_argument("--app-bundle", default="Godot4Vita.app")
parser.add_argument("--exe-name", default=None)
args = parser.parse_args()

source = args.source.resolve()
release = ROOT / "releases"
release.mkdir(exist_ok=True)

name = args.release_name
destination = release / f"{name}.zip"

top_level_candidates = [
    "LEIA-ME.md",
    "TROFEUS.md",
    "RGBA4444.md",
    "LICENSE-Godot.txt",
    "COPYRIGHT.txt",
    "AUTHORS.md",
    "_sc_",
    "validation.json",
]
if args.exe_name:
    top_level_candidates.insert(0, args.exe_name)

entries: list[Path] = []
for filename in top_level_candidates:
    candidate = source / filename
    if candidate.exists():
        entries.append(candidate)

app_dir = source / args.app_bundle if args.app_bundle else None
if app_dir and app_dir.exists():
    for root_str, dirs, files in os.walk(app_dir, followlinks=False):
        root_path = Path(root_str)
        dirs[:] = [
            d
            for d in dirs
            if d != "__MACOSX"
            and not d.startswith(".previous-")
            and not d.startswith(".partial-")
        ]
        for d in list(dirs):
            d_path = root_path / d
            if d_path.is_symlink():
                entries.append(d_path)
                dirs.remove(d)
        for filename in files:
            if filename == ".DS_Store":
                continue
            if ".previous-" in filename or ".partial-" in filename:
                continue
            entries.append(root_path / filename)

for directory in ("vita", "Exemplo", "Exports"):
    dir_path = source / directory
    if not dir_path.exists():
        continue
    for path in dir_path.rglob("*"):
        if path.is_symlink():
            continue
        if not path.is_file():
            continue
        if path.name == ".DS_Store":
            continue
        if any(".previous-" in part or ".partial-" in part for part in path.parts):
            continue
        if directory != "Exports" and (
            ".godot" in path.parts or path.suffix in (".import", ".uid")
        ):
            continue
        entries.append(path)

unique_entries = sorted(set(entries), key=lambda p: p.relative_to(source).as_posix())

with zipfile.ZipFile(
    destination, "w", zipfile.ZIP_DEFLATED, compresslevel=6
) as archive:
    for path in unique_entries:
        arcname = f"{name}/{path.relative_to(source).as_posix()}"
        if path.is_symlink():
            info = zipfile.ZipInfo(arcname)
            info.create_system = 3
            info.external_attr = 0o120777 << 16
            archive.writestr(info, os.readlink(path).encode("utf-8"))
        else:
            archive.write(path, arcname)

with zipfile.ZipFile(destination) as archive:
    assert archive.testzip() is None
    names = archive.namelist()
    assert not any(
        "editor_data/" in n or "/Exemplo/.godot/" in n or "/.DS_Store" in n
        for n in names
    )

DIGEST = hashlib.sha256(destination.read_bytes()).hexdigest()
destination.with_suffix(".zip.sha256").write_text(
    f"{DIGEST}  {destination.name}\n", encoding="utf-8"
)
print(destination)
print(DIGEST)
