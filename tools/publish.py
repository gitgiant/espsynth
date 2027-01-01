"""Puts the e-ink board's built firmware into the private repo from which the synth fetches it (newbuild.cpp).
    python3 tools/publish.py
build.sh runs this after every build that it sends, and for `build.sh publish`. The repo, espsynth-builds, is found beside this one's origin and
written with the same GitHub sign-in. It keeps one commit, as each build is 2 MB. The builds hold the Wi-Fi password: it
stays private, which is checked first."""
import hashlib, re, shutil, subprocess, sys, tempfile, urllib.error, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NAME = "eink-synth"
BIN = ROOT / "tools/out/one_board_full_build/one_board_full.ino.bin"
BOARD_H = ROOT / "tools/out/one_board_full/board.h"


def git(*args, cwd=ROOT):
    return subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def main():
    build = re.search(r'#define BUILD_ID "(.*)"', BOARD_H.read_text()).group(1)
    firmware = BIN.read_bytes()
    if build.encode() not in firmware:
        sys.exit("the built firmware is not the one that board.h describes: run build.sh")
    repo = re.sub(r"espsynth(\.git)?/?$", r"espsynth-builds\1", git("remote", "get-url", "origin"))
    try:   # anyone who is not signed in must not see it
        urllib.request.urlopen("https://github.com/gitgiant/espsynth-builds", timeout=20)
        sys.exit("espsynth-builds can be seen without signing in; nothing sent")
    except urllib.error.HTTPError as e:
        if e.code != 404:
            sys.exit(f"can't tell whether espsynth-builds is private (HTTP {e.code}); nothing sent")
    at = Path(tempfile.mkdtemp())
    try:
        git("init", "-q", "-b", "main", cwd=at)
        (at / "README.md").write_text("The newest firmware of the e-ink synth, which it fetches itself. Keep this repo private: the builds hold the Wi-Fi password.\nWritten by espsynth's tools/publish.py.\n")
        (at / f"{NAME}.bin").write_bytes(firmware)
        (at / f"{NAME}.txt").write_text(f"{build}\n{len(firmware)}\n{hashlib.md5(firmware).hexdigest()}\n")
        git("add", ".", cwd=at)
        git("commit", "-q", "-m", build, cwd=at)
        git("push", "-q", "--force", repo, "main", cwd=at)
    except subprocess.CalledProcessError as e:
        sys.exit(f"not published: {e.stderr.strip()}")
    finally:
        shutil.rmtree(at, ignore_errors=True)
    print(f"published {build}, {len(firmware) / 1024:.0f} KB: Setup, System, Update on the synth loads it")


if __name__ == "__main__":
    main()
