#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JavOS / Wakka
# SPDX-License-Identifier: GPL-2.0-or-later
"""Archalien-style .deb to Arch Linux .pkg.tar.zst converter for Wakka."""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ARCH_MAP = {
    "amd64": "x86_64",
    "x86_64": "x86_64",
    "i386": "i686",
    "i686": "i686",
    "arm64": "aarch64",
    "aarch64": "aarch64",
    "armhf": "armv7h",
    "all": "any",
    "any": "any",
}

DEBIAN_TO_ARCH_DEPS = {
    "libc6": "glibc",
    "libgcc-s1": "gcc-libs",
    "libgcc1": "gcc-libs",
    "libstdc++6": "gcc-libs",
    "zlib1g": "zlib",
    "libssl3": "openssl",
    "libssl1.1": "openssl",
    "libx11-6": "libx11",
    "libxext6": "libxext",
    "libxi6": "libxi",
    "libxrender1": "libxrender",
    "libxtst6": "libxtst",
    "libxrandr2": "libxrandr",
    "libxfixes3": "libxfixes",
    "libxcursor1": "libxcursor",
    "libxcomposite1": "libxcomposite",
    "libxdamage1": "libxdamage",
    "libxcb1": "libxcb",
    "libxkbcommon0": "libxkbcommon",
    "libxkbcommon-x11-0": "libxkbcommon-x11",
    "libgtk-3-0": "gtk3",
    "libgtk-4-1": "gtk4",
    "libgdk-pixbuf-2.0-0": "gdk-pixbuf2",
    "libglib2.0-0": "glib2",
    "libpango-1.0-0": "pango",
    "libcairo2": "cairo",
    "libatk1.0-0": "atk",
    "libatk-bridge2.0-0": "at-spi2-core",
    "libatspi2.0-0": "at-spi2-core",
    "libnss3": "nss",
    "libnspr4": "nspr",
    "libasound2": "alsa-lib",
    "libasound2t64": "alsa-lib",
    "libpulse0": "libpulse",
    "libcups2": "libcups",
    "libdbus-1-3": "dbus",
    "libdrm2": "libdrm",
    "libgbm1": "mesa",
    "libgl1": "libglvnd",
    "libegl1": "libglvnd",
    "libvulkan1": "vulkan-icd-loader",
    "libexpat1": "expat",
    "libfontconfig1": "fontconfig",
    "libfreetype6": "freetype2",
    "libnotify4": "libnotify",
    "libsecret-1-0": "libsecret",
    "libappindicator3-1": "libappindicator-gtk3",
    "libayatana-appindicator3-1": "libayatana-appindicator",
    "libfuse2": "fuse2",
    "libfuse3-3": "fuse3",
    "libcurl4": "curl",
    "libsqlite3-0": "sqlite",
    "libxml2": "libxml2",
    "libxslt1.1": "libxslt",
    "libudev1": "systemd-libs",
    "libsystemd0": "systemd-libs",
    "libuuid1": "util-linux-libs",
    "libpng16-16": "libpng",
    "libjpeg-turbo8": "libjpeg-turbo",
    "libwebp7": "libwebp",
    "python3": "python",
    "xdg-utils": "xdg-utils",
    "desktop-file-utils": "desktop-file-utils",
    "shared-mime-info": "shared-mime-info",
    "hicolor-icon-theme": "hicolor-icon-theme",
    "ca-certificates": "ca-certificates",
    "bash": "bash",
    "curl": "curl",
    "wget": "wget",
    "git": "git",
    "ffmpeg": "ffmpeg",
}


def parse_control(text: str) -> dict[str, str]:
    fields: dict[str, str] = {}
    current_key: str | None = None
    for line in text.splitlines():
        if not line.strip():
            continue
        if line[0] in (" ", "\t") and current_key is not None:
            continuation = line.strip()
            if continuation == ".":
                continuation = ""
            fields[current_key] = fields[current_key] + "\n" + continuation
        elif ":" in line:
            key, val = line.split(":", 1)
            current_key = key.strip()
            fields[current_key] = val.strip()
    return fields


def sanitize_pkgname(name: str) -> str:
    cleaned = re.sub(r"[^a-z0-9@._+-]", "-", name.lower()).strip("-")
    return cleaned or "converted-deb-pkg"


def sanitize_pkgver(version: str) -> str:
    # Remove epoch and Debian revision separators that pacman dislikes (keep alphanumeric, ., _)
    ver = version.strip()
    if ":" in ver:
        ver = ver.split(":", 1)[1]
    ver = re.sub(r"[^a-zA-Z0-9._+]", ".", ver)
    ver = re.sub(r"\.+", ".", ver).strip(".")
    return ver or "1.0.0"


def known_arch_packages() -> set[str]:
    known: set[str] = set()
    for cmd in (["pacman", "-Ssq"], ["pacman", "-Qq"]):
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode == 0:
            for line in res.stdout.splitlines():
                line = line.strip()
                if line:
                    known.add(line)
    return known


def map_dependencies(raw_depends: str) -> tuple[list[str], list[str]]:
    if not raw_depends.strip():
        return [], []
    arch_pkgs = known_arch_packages()
    resolved: list[str] = []
    unmapped_opt: list[str] = []

    for clause in raw_depends.split(","):
        # Handle alternatives "a | b" -> pick first resolvable
        alternatives = [alt.strip() for alt in clause.split("|") if alt.strip()]
        chosen = None
        fallback_name = None
        for alt in alternatives:
            deb_name = re.split(r"[\s(:]", alt, maxsplit=1)[0].strip().lower()
            if not deb_name:
                continue
            if fallback_name is None:
                fallback_name = deb_name
            candidate = DEBIAN_TO_ARCH_DEPS.get(deb_name, deb_name)
            if candidate in arch_pkgs:
                chosen = candidate
                break
            # Try stripping Debian ABI suffix like libfoo2 -> libfoo
            stripped = re.sub(r"t64$", "", deb_name)
            stripped = re.sub(r"-\d+(\.\d+)?(-\d+)?$", "", stripped)
            if stripped in arch_pkgs:
                chosen = stripped
                break
        if chosen:
            if chosen not in resolved:
                resolved.append(chosen)
        elif fallback_name and fallback_name not in unmapped_opt:
            unmapped_opt.append(fallback_name)

    return resolved, unmapped_opt


def extract_control_metadata(deb_path: Path) -> dict[str, object]:
    with tempfile.TemporaryDirectory(prefix="jav-deb-inspect-") as tmp:
        tmp_dir = Path(tmp)
        subprocess.run(["bsdtar", "-xf", str(deb_path), "-C", str(tmp_dir)], check=True)
        control_archives = list(tmp_dir.glob("control.tar*"))
        if not control_archives:
            raise RuntimeError("Invalid .deb package: missing control.tar.*")
        ctrl_dir = tmp_dir / "ctrl"
        ctrl_dir.mkdir()
        subprocess.run(["bsdtar", "-xf", str(control_archives[0]), "-C", str(ctrl_dir)], check=True)
        control_file = ctrl_dir / "control"
        if not control_file.is_file():
            raise RuntimeError("Invalid .deb package: missing control file")
        fields = parse_control(control_file.read_text(encoding="utf-8", errors="replace"))

    raw_desc = fields.get("Description", "")
    desc_lines = raw_desc.splitlines()
    summary = desc_lines[0].strip() if desc_lines else fields.get("Package", deb_path.stem)
    long_desc = "\n".join(desc_lines[1:]).strip() if len(desc_lines) > 1 else summary

    raw_name = fields.get("Package", deb_path.stem)
    raw_ver = fields.get("Version", "1.0.0")
    raw_arch = fields.get("Architecture", "amd64").lower()
    depends, unmapped = map_dependencies(fields.get("Depends", ""))
    installed_kb = int(re.sub(r"\D", "", fields.get("Installed-Size", "0")) or "0")

    return {
        "deb_package": raw_name,
        "deb_version": raw_ver,
        "deb_arch": raw_arch,
        "pkgname": sanitize_pkgname(raw_name),
        "pkgver": sanitize_pkgver(raw_ver),
        "arch": ARCH_MAP.get(raw_arch, "x86_64"),
        "pkgdesc": summary,
        "long_desc": long_desc,
        "url": fields.get("Homepage", ""),
        "maintainer": fields.get("Maintainer", "Wakka Deb2Arch"),
        "depends": depends,
        "unmapped_depends": unmapped,
        "installed_size_bytes": installed_kb * 1024,
    }


def merge_dir_tree(src: Path, dst: Path) -> None:
    if not src.exists():
        return
    dst.mkdir(parents=True, exist_ok=True)
    for item in list(src.iterdir()):
        target = dst / item.name
        if item.is_dir() and not item.is_symlink():
            merge_dir_tree(item, target)
            shutil.rmtree(item, ignore_errors=True)
        else:
            if target.exists() or target.is_symlink():
                if target.is_dir() and not target.is_symlink():
                    shutil.rmtree(target)
                else:
                    target.unlink()
            shutil.move(str(item), str(target))


def normalize_arch_rootfs(root: Path) -> int:
    # Arch Linux merges /bin, /sbin, /usr/sbin -> /usr/bin and /lib, /lib64, /usr/lib64 -> /usr/lib
    for old_bin in (root / "bin", root / "sbin", root / "usr" / "sbin"):
        if old_bin.is_dir() and not old_bin.is_symlink():
            merge_dir_tree(old_bin, root / "usr" / "bin")
            shutil.rmtree(old_bin, ignore_errors=True)

    for old_lib in (root / "lib", root / "lib64", root / "usr" / "lib64", root / "usr" / "lib" / "x86_64-linux-gnu"):
        if old_lib.is_dir() and not old_lib.is_symlink():
            merge_dir_tree(old_lib, root / "usr" / "lib")
            shutil.rmtree(old_lib, ignore_errors=True)

    # Fix desktop/icon permissions & compute actual installed size
    total_size = 0
    for p in root.rglob("*"):
        try:
            if p.is_file() and not p.is_symlink():
                total_size += p.stat().st_size
        except OSError:
            pass
    return total_size


def convert_deb(deb_path: Path, output_dir: Path) -> dict[str, object]:
    meta = extract_control_metadata(deb_path)
    output_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="jav-deb2arch-") as tmp:
        tmp_dir = Path(tmp)
        unpack_dir = tmp_dir / "deb"
        pkg_root = tmp_dir / "pkgroot"
        unpack_dir.mkdir()
        pkg_root.mkdir()

        subprocess.run(["bsdtar", "-xf", str(deb_path), "-C", str(unpack_dir)], check=True)
        data_archives = list(unpack_dir.glob("data.tar*"))
        if not data_archives:
            raise RuntimeError("Invalid .deb package: missing data.tar.*")

        subprocess.run(["bsdtar", "-xf", str(data_archives[0]), "-C", str(pkg_root)], check=True)
        actual_size = normalize_arch_rootfs(pkg_root)

        pkginfo_lines = [
            "# Generated by Wakka deb2arch (Archalien-style)",
            f"pkgname = {meta['pkgname']}",
            f"pkgbase = {meta['pkgname']}",
            f"pkgver = {meta['pkgver']}-1",
            f"pkgdesc = {str(meta['pkgdesc']).replace(chr(10), ' ')}",
            f"url = {meta['url']}",
            f"builddate = {int(time.time())}",
            f"packager = Wakka <javos@local>",
            f"size = {actual_size or meta['installed_size_bytes']}",
            f"arch = {meta['arch']}",
            "license = custom",
        ]
        for dep in meta["depends"]:  # type: ignore[union-attr]
            pkginfo_lines.append(f"depend = {dep}")
        for opt in meta["unmapped_depends"]:  # type: ignore[union-attr]
            pkginfo_lines.append(f"optdepend = {opt}: Debian dependency (unmapped)")

        (pkg_root / ".PKGINFO").write_text("\n".join(pkginfo_lines) + "\n", encoding="utf-8")

        out_name = f"{meta['pkgname']}-{meta['pkgver']}-1-{meta['arch']}.pkg.tar.zst"
        out_path = output_dir / out_name

        entries = [p.name for p in sorted(pkg_root.iterdir(), key=lambda x: x.name)]
        # Put .PKGINFO first for pacman compatibility
        if ".PKGINFO" in entries:
            entries.remove(".PKGINFO")
            entries.insert(0, ".PKGINFO")

        subprocess.run(
            ["bsdtar", "--zstd", "-cf", str(out_path), "-C", str(pkg_root), *entries],
            check=True,
        )

    meta["output_package"] = str(out_path)
    return meta


def main() -> int:
    parser = argparse.ArgumentParser(prog="jav-deb2arch")
    parser.add_argument("deb_file", type=Path)
    parser.add_argument("--inspect", action="store_true", help="Print JSON metadata without converting")
    parser.add_argument("--output-dir", type=Path, default=Path("/tmp"))
    args = parser.parse_args()

    if not args.deb_file.is_file():
        print(json.dumps({"error": f"File not found: {args.deb_file}"}), file=sys.stderr)
        return 1

    try:
        if args.inspect:
            result = extract_control_metadata(args.deb_file)
        else:
            result = convert_deb(args.deb_file, args.output_dir)
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return 0
    except Exception as exc:
        print(json.dumps({"error": str(exc)}), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
