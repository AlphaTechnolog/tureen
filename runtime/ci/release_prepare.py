#!/usr/bin/env python3
"""Lay out an unsigned release candidate from verified release outputs.

    release_prepare.py --outputs <RELEASE_OUT> --tool <tureen-release> --out <dir>

The candidate holds a runtime origin (Linux minimal and full, plus the macOS
minimal runtime when present), the collected deliverables, SHA256SUMS, release
notes taken from CHANGELOG.md and TO_SIGN.txt, which lists every file a
maintainer signs offline with minisign. Nothing here signs or publishes
anything.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def notes(version):
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    for heading in (f"## [{version}]", "## [Unreleased]"):
        start = text.find(heading)
        if start >= 0:
            body = text[start + len(heading):]
            end = re.search(r"^## \[", body, re.M)
            return f"# Tureen {version}\n" + body[: end.start() if end else len(body)].rstrip() + "\n"
    sys.exit("CHANGELOG.md has no section for this release")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--outputs", required=True, help="release output directory with linux/ and/or macos/")
    p.add_argument("--tool", required=True, help="path to tureen-release")
    p.add_argument("--out", required=True)
    a = p.parse_args()
    outputs = Path(a.outputs)
    linux = outputs / "linux"
    macos = outputs / "macos"
    if not linux.is_dir() and not macos.is_dir():
        sys.exit("release outputs have no linux/ or macos/ directory")
    out = Path(a.out)
    if out.exists() and any(out.iterdir()):
        sys.exit("expected an empty candidate directory")
    out.mkdir(parents=True, exist_ok=True)

    cli = (linux if linux.is_dir() else macos) / "tureen"
    version = json.loads(subprocess.run([str(cli), "version", "--json"], check=True,
                                        capture_output=True, text=True).stdout)["version"]
    tag = os.environ.get("RELEASE_TAG")
    if tag and tag != f"v{version}":
        sys.exit("release tag does not match built runtime version")

    # The origin stores files by content; their manifest names must be the
    # names a project expects, so stage each profile under canonical names.
    origin = out / "origin"
    manifests = []
    if linux.is_dir():
        notices = linux / "THIRD_PARTY_NOTICES.txt"
        for profile in ("minimal", "full"):
            stage = out / ".stage" / profile
            stage.mkdir(parents=True)
            shutil.copy2(linux / f"tureen-runtime-{profile}", stage / "tureen-runtime")
            shutil.copy2(notices, stage / "THIRD_PARTY_NOTICES.txt")
            os.chmod(stage / "tureen-runtime", 0o755)
            os.chmod(stage / "THIRD_PARTY_NOTICES.txt", 0o644)
            r = subprocess.run([a.tool, "runtime", "--version", version, "--target", "linux-x64", "--profile", profile,
                                "--flavor", "release", "--out", str(origin),
                                str(stage / "tureen-runtime"), str(stage / "THIRD_PARTY_NOTICES.txt")],
                               check=True, capture_output=True, text=True)
            manifests.append(Path(r.stdout.strip()))
    macos_target = ""
    if macos.is_dir():
        macos_target = (macos / "target.txt").read_text(encoding="utf-8").strip()
        if not re.fullmatch(r"macos-(arm64|x64)", macos_target):
            sys.exit("invalid macOS release target")
        stage = out / ".stage" / "macos"
        stage.mkdir(parents=True)
        shutil.copy2(macos / "tureen-runtime", stage / "tureen-runtime")
        shutil.copy2(macos / "THIRD_PARTY_NOTICES.txt", stage / "THIRD_PARTY_NOTICES.txt")
        os.chmod(stage / "tureen-runtime", 0o755)
        os.chmod(stage / "THIRD_PARTY_NOTICES.txt", 0o644)
        r = subprocess.run([a.tool, "runtime", "--version", version, "--target", macos_target, "--profile", "minimal",
                            "--flavor", "release", "--out", str(origin),
                            str(stage / "tureen-runtime"), str(stage / "THIRD_PARTY_NOTICES.txt")],
                           check=True, capture_output=True, text=True)
        manifests.append(Path(r.stdout.strip()))
    shutil.rmtree(out / ".stage")

    assets = out / "assets"
    if linux.is_dir():
        shutil.copytree(linux, assets)
    else:
        assets.mkdir()
    if macos.is_dir():
        dest = assets / macos_target
        shutil.copytree(macos, dest)
        for meta in ("target.txt", "version.txt"):
            (dest / meta).unlink(missing_ok=True)
    files = sorted(p for p in out.rglob("*") if p.is_file())
    sums = "".join(f"{sha256(p)}  {p.relative_to(out).as_posix()}\n" for p in files)
    (out / "SHA256SUMS").write_text(sums, encoding="utf-8")
    (out / "RELEASE_NOTES.md").write_text(notes(version), encoding="utf-8")
    to_sign = [m.relative_to(out).as_posix() for m in manifests] + ["SHA256SUMS"]
    (out / "TO_SIGN.txt").write_text("".join(f"{x}\n" for x in to_sign), encoding="utf-8")
    print(json.dumps({"version": version, "files": len(files), "toSign": to_sign}))


if __name__ == "__main__":
    main()
