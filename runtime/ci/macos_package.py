#!/usr/bin/env python3
"""Build the macOS release app and DMG from a throwaway release origin.

    macos_package.py --tureen <staging tureen> --release <tureen-release> \
        --runtime <tureen-runtime> --src <runtime dir> --work <dir> \
        --minisign <minisign> --keys <pub/sec dir> [--codesign ID] [--notarize PROFILE]

The staging CLI is built with a throwaway minisign key so it can verify a
local origin. The resulting .app/.dmg are unsigned unless `--codesign` is
given; only a real Developer ID and notary profile make Gatekeeper evidence
possible. Writes target.txt and version.txt for release_outputs.sh.
"""
import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path


def run(argv, **kwargs):
    subprocess.run([str(x) for x in argv], check=True, **kwargs)


def output(argv, **kwargs):
    return subprocess.run([str(x) for x in argv], check=True, capture_output=True, text=True, **kwargs).stdout


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--tureen", required=True, type=Path)
    p.add_argument("--release", required=True, type=Path)
    p.add_argument("--runtime", required=True, type=Path)
    p.add_argument("--src", required=True, type=Path)
    p.add_argument("--work", required=True, type=Path)
    p.add_argument("--minisign", required=True, type=Path)
    p.add_argument("--keys", required=True, type=Path)
    p.add_argument("--codesign")
    p.add_argument("--notarize")
    a = p.parse_args()
    if a.notarize and not a.codesign:
        sys.exit("--notarize requires --codesign")

    machine = platform.machine()
    target = {"arm64": "macos-arm64", "x86_64": "macos-x64"}.get(machine)
    if not target:
        sys.exit("unsupported macOS architecture: " + machine)

    work = a.work
    origin = work / "origin"
    home = work / "home"
    stage = work / "stage"
    for d in (work, origin, home, stage):
        d.mkdir(parents=True, exist_ok=True)

    version = json.loads(output([a.tureen, "version", "--json"]))["version"]
    shutil.copy2(a.runtime, stage / "tureen-runtime")
    shutil.copy2(a.src / "NOTICES.txt", stage / "THIRD_PARTY_NOTICES.txt")
    os.chmod(stage / "tureen-runtime", 0o755)
    os.chmod(stage / "THIRD_PARTY_NOTICES.txt", 0o644)
    manifest = Path(output([a.release, "runtime", "--version", version, "--target", target, "--profile", "minimal",
                            "--flavor", "release", "--out", origin,
                            stage / "tureen-runtime", stage / "THIRD_PARTY_NOTICES.txt"]).strip())
    run([a.minisign, "-S", "-s", a.keys / "sec", "-m", manifest, "-t", "tureen release staging"])
    env = dict(os.environ, TUREEN_HOME=str(home))
    run([a.tureen, "runtime", "fetch", "--origin", origin, "--no-lock", "--target", target,
         "--flavor", "release", "--json"], env=env)

    project = work / "modules"
    if project.exists():
        shutil.rmtree(project)
    shutil.copytree(a.src / "apps" / "modules", project)
    (project / "main.cpp").unlink(missing_ok=True)

    shared = [a.tureen, "build", "--project", project, "--target", target, "--profile", "minimal",
              "--skip-frontend", "--offline", "--json"]
    if a.codesign:
        shared += ["--codesign", a.codesign]
    if a.notarize:
        shared += ["--notarize", a.notarize]
    app_out = work / "app"
    dmg_out = work / "dmg"
    app = json.loads(output(shared + ["--out", app_out], env=env))
    dmg = json.loads(output(shared + ["--out", dmg_out, "--format", "dmg"], env=env))
    app_zip, dmg_file = Path(app["artifact"]), Path(dmg["artifact"])
    if app.get("format") != "app" or not app_zip.is_file():
        sys.exit("the app build did not produce a zipped .app")
    if dmg.get("format") != "dmg" or not dmg_file.is_file():
        sys.exit("the dmg build did not produce a .dmg")

    with zipfile.ZipFile(app_zip) as z:
        names = z.namelist()
        if not any(n.endswith(".app/Contents/Info.plist") for n in names):
            sys.exit("the zipped app has no Info.plist")
        if not any(re.search(r"\.app/Contents/MacOS/[^/]+$", n) for n in names):
            sys.exit("the zipped app has no executable")
    if a.codesign:
        verified = work / "verified-app"
        if verified.exists():
            shutil.rmtree(verified)
        with zipfile.ZipFile(app_zip) as z:
            z.extractall(verified)
        app_dir, = verified.glob("*.app")
        run(["codesign", "--verify", "--strict", app_dir])
    run(["hdiutil", "verify", dmg_file])

    match = re.fullmatch(r"(.+)-([0-9][0-9A-Za-z.+-]*)-" + re.escape(target) + r"\.zip", app_zip.name)
    if not match:
        sys.exit("unexpected app artifact name: " + app_zip.name)
    (work / "target.txt").write_text(target + "\n", encoding="utf-8")
    (work / "version.txt").write_text(match.group(2) + "\n", encoding="utf-8")
    print(json.dumps({"target": target, "version": version, "appVersion": match.group(2),
                      "app": app_zip.name, "dmg": dmg_file.name,
                      "signed": bool(a.codesign), "notarized": bool(a.notarize)}))


if __name__ == "__main__":
    main()
