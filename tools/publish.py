"""Puts the e-ink board's built firmware where the synth fetches it (newbuild.cpp): this repo's builds branch, which anyone can read.
    python3 tools/publish.py           the firmware that was just built, and the songs
    python3 tools/publish.py songs     only the songs: songs/update/NUMBER NAME.sng, the next number for each new one
`build.sh publish` builds it without a secrets.h and then runs this; a load by build.sh does the same after it.
Nothing goes out if the build has anything from secrets.h in it, or changes that are not committed.
The branch has one commit and no history, as each build is 2.6 MB."""
import hashlib, re, shutil, subprocess, sys, tempfile, time, urllib.error, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NAME = "eink-synth"
BIN = ROOT / "tools/out/one_board_full_build/one_board_full.ino.bin"
STAGE = ROOT / "tools/out/one_board_full"
RAW = "https://raw.githubusercontent.com/gitgiant/espsynth/builds/"


def git(*args, cwd=ROOT):
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def secrets():
    """Every text in this computer's secrets.h, commented out or not."""
    f = ROOT / "secrets.h"
    return [s for s in re.findall(r'#define\s+\w+\s+"([^"]+)"', f.read_text(encoding="utf-8")) if len(s) > 3] if f.exists() else []


def songs():
    """songs/update/NUMBER NAME.sng as one file, and its line for the .txt: the last number, MD5, size."""
    pack, last = b"", 0
    for f in sorted((ROOT / "songs/update").glob("*.sng")):
        m = re.fullmatch(r"(\d{3}) ([A-Za-z0-9 _-]{1,24})", f.stem)
        if not m:
            sys.exit(f"songs/update/{f.name}: not NUMBER NAME.sng, with three digits and a name the synth takes")
        last, data = int(m[1]), f.read_bytes()
        pack += f"{last} {len(data)} {m[2]}\n".encode() + data
    return pack, f"{last} {hashlib.md5(pack).hexdigest()} {len(pack)}"


def built():
    """The firmware that build.sh publish just made, and its BUILD_ID, if it may go out."""
    build = re.search(r'#define BUILD_ID "(.*)"', (STAGE / "board.h").read_text()).group(1)
    firmware = BIN.read_bytes()
    if build.encode() not in firmware:
        sys.exit("the built firmware is not the one that board.h describes: run build.sh publish")
    if re.search(r'"[^"\n]+"', (STAGE / "secrets.h").read_text()) or any(s.encode() in firmware for s in secrets()):
        sys.exit("this build has passwords or network names from secrets.h in it: run build.sh publish; nothing sent")
    if "dirty" in build:
        sys.exit("this build has changes that are not committed; nothing sent")
    return firmware, build


def main():
    at, origin = Path(tempfile.mkdtemp()), git("remote", "get-url", "origin")
    try:
        if sys.argv[1:] == ["songs"]:   # the firmware that is there stays
            git("clone", "-q", "--depth", "1", "-b", "builds", origin, str(at / "was"))
            build, size, md5 = (at / "was" / f"{NAME}.txt").read_text().split("\n")[:3]
            firmware = (at / "was" / f"{NAME}-{md5}.bin").read_bytes()
        else:
            firmware, build = built()
        md5 = hashlib.md5(firmware).hexdigest()
        pack, line = songs()
        new = at / "new"
        new.mkdir()
        git("init", "-q", "-b", "builds", cwd=new)
        (new / "README.md").write_text("The newest firmware and songs of the e-ink synth, which it fetches itself (newbuild.cpp on main). Written by tools/publish.py.\n")
        (new / f"{NAME}-{md5}.bin").write_bytes(firmware)
        text = f"{build}\n{len(firmware)}\n{md5}\n"
        if pack:
            (new / f"{NAME}-songs-{line.split()[1]}.bin").write_bytes(pack)
            text += line + "\n"
        (new / f"{NAME}.txt").write_text(text)
        git("add", ".", cwd=new)
        git("-c", f"user.name={git('log', '-1', '--format=%an')}", "-c", f"user.email={git('log', '-1', '--format=%ae')}", "commit", "-q", "-m", build, cwd=new)
        git("push", "-q", "--force", origin, "builds", cwd=new)
    except subprocess.CalledProcessError as e:
        sys.exit(f"not published: {e.stderr.strip()}")
    finally:
        shutil.rmtree(at, ignore_errors=True)
    print(f"published {build}, {len(firmware) / 1024:.0f} KB, and songs up to number {line.split()[0]}; GitHub shows it within 5 minutes", flush=True)
    for _ in range(14):   # it keeps the old one that long
        try:
            if urllib.request.urlopen(f"{RAW}{NAME}.txt", timeout=10).read().decode() == text:
                return print("there: Setup, System, Update on the synth loads it")
        except OSError:
            pass
        time.sleep(25)
    sys.exit("published, but GitHub does not show it yet")


if __name__ == "__main__":
    main()
