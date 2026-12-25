"""Puts FFmpeg's ffmpeg and ffprobe into a release folder, so that motion from video and video
export work without a separately installed FFmpeg (issue #95).

Downloads a pinned LGPL build by BtbN (https://github.com/BtbN/FFmpeg-Builds), checks its SHA-256
and copies the programs with their libraries into <folder>/bin and <folder>/lib, next to the
licence notice. The shared build keeps the libraries replaceable, as the LGPL asks, and ffmpeg and
ffprobe share them, which halves the size.

Usage: python tools/fetch_ffmpeg.py windows|linux <folder>
"""

import hashlib
import shutil
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

VERSION = "9.1"
BUILD = "ffmpeg-n9.1-7-gb19b76de55"
RELEASE = "autobuild-2026-11-30-12-45"
DOWNLOADS = f"https://github.com/BtbN/FFmpeg-Builds/releases/download/{RELEASE}"
SOURCE = "https://github.com/FFmpeg/FFmpeg/tree/b19b76de55"
BUILD_SCRIPTS = f"https://github.com/BtbN/FFmpeg-Builds/releases/tag/{RELEASE}"

ARCHIVES = {
    "windows": (
        f"{BUILD}-win64-lgpl-shared-{VERSION}.zip",
        "6a8af335105d39a89a4314b03d913e5e2d37a54301ba3c88e9d4a02b04fdced7",
    ),
    "linux": (
        f"{BUILD}-linux64-lgpl-shared-{VERSION}.tar.xz",
        "aa4a7da5ba80ffa819dd4eed785a40a5b3e28b513d72e48670208ec8f2afbbfc",
    ),
}

PROGRAMS = ("ffmpeg", "ffprobe")

NOTICE = f"""FFmpeg
======

The ffmpeg and ffprobe programs and their libraries in this folder are FFmpeg {VERSION}
({BUILD}), built by BtbN's FFmpeg-Builds ({RELEASE}, variant lgpl-shared).
Kinetik runs them as separate programs to read and write videos.

FFmpeg is free software licensed under the GNU Lesser General Public License, version 2.1 or
later (LGPL v2.1+). The full licence text is in LICENSE.txt in this folder, and at
https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html

The libraries are shared libraries: you may replace them with your own build of FFmpeg.

Source code:
- FFmpeg, this exact version: {SOURCE}
- How this build was made (build scripts and their sources): {BUILD_SCRIPTS}
  and https://github.com/BtbN/FFmpeg-Builds
- FFmpeg releases: https://ffmpeg.org/download.html

FFmpeg is a trademark of Fabrice Bellard, originator of the FFmpeg project.
"""


def download(url: str, target: Path) -> None:
    with urllib.request.urlopen(url) as response, target.open("wb") as file:
        shutil.copyfileobj(response, file)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file:
        for chunk in iter(lambda: file.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def is_wanted(name: str, platform: str) -> bool:
    """The programs Kinetik runs, their libraries and the licence; no ffplay, headers or docs."""
    parts = name.split("/")
    if len(parts) != 3:
        return False
    folder, file = parts[1], parts[2]
    if folder == "bin":
        stem = file.removesuffix(".exe")
        return (stem in PROGRAMS) or (platform == "windows" and file.endswith(".dll"))
    # Linux: the libraries under the name the programs ask for (libavcodec.so.63)
    return folder == "lib" and file.rsplit(".so.", 1)[-1].isdigit()


def extract(archive: Path, platform: str, folder: Path) -> None:
    if platform == "windows":
        with zipfile.ZipFile(archive) as zip_file:
            members = [(info.filename, lambda info=info: zip_file.open(info)) for info in zip_file.infolist()]
            copy_members(members, platform, folder)
    else:
        with tarfile.open(archive) as tar_file:
            members = [
                (member.name, lambda member=member: tar_file.extractfile(member))
                for member in tar_file.getmembers()
                if member.isfile() or member.issym()
            ]
            copy_members(members, platform, folder)


def copy_members(members, platform: str, folder: Path) -> None:
    for name, open_member in members:
        if name.endswith("/LICENSE.txt") and name.count("/") == 1:
            target = folder / "LICENSE.txt"
        elif is_wanted(name, platform):
            target = folder / name.split("/", 1)[1]
        else:
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        # tarfile follows a link to the file it names, so a library is copied once, as a file
        with open_member() as source, target.open("wb") as file:
            shutil.copyfileobj(source, file)
        if (platform == "linux") and (target.parent.name == "bin"):
            target.chmod(0o755)


def main() -> int:
    if (len(sys.argv) != 3) or (sys.argv[1] not in ARCHIVES):
        print(__doc__)
        return 2
    platform, folder = sys.argv[1], Path(sys.argv[2])
    name, expected = ARCHIVES[platform]
    with tempfile.TemporaryDirectory() as temporary:
        archive = Path(temporary) / name
        download(f"{DOWNLOADS}/{name}", archive)
        actual = sha256(archive)
        if actual != expected:
            print(f"{name}: SHA-256 is {actual}, expected {expected}", file=sys.stderr)
            return 1
        folder.mkdir(parents=True, exist_ok=True)
        extract(archive, platform, folder)
    (folder / "FFMPEG-LICENSE.txt").write_text(NOTICE, encoding="utf-8", newline="\n")
    print(f"FFmpeg {VERSION} ({platform}) in {folder}:")
    for path in sorted(folder.rglob("*")):
        if path.is_file():
            print(f"  {path.relative_to(folder)}  {path.stat().st_size // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
