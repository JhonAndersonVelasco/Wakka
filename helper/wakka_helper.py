#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JavOS / Wakka
# SPDX-License-Identifier: GPL-2.0-or-later
"""Privileged helper for Wakka (Arch Linux / JavOS)."""

from __future__ import annotations

import argparse
import errno
import fcntl
import json
import os
import pty
import pwd
import re
import shutil
import signal
import stat
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

QUARANTINE_DIR = Path("/var/lib/wakka/quarantine")
BG_ALLOWED_COMMANDS = {"sync-cache", "scheduled-clean", "clamav-update", "journal-vacuum", "paccache-clean", "analyze-system"}

# Strict allowlist of system temp/cache directories that can be cleaned as root
ALLOWED_SYSTEM_CLEAN_PATHS = {
    "var_tmp": Path("/var/tmp"),
    "coredump": Path("/var/lib/systemd/coredump"),
    "pacman_sync_unneeded": Path("/var/cache/pacman/pkg"),
    "man_cache": Path("/var/cache/man"),
}

VALID_PKG_NAME_RE = re.compile(r"^[a-zA-Z0-9@._+-]+$")
VALID_REPO_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_-]{0,31}$")


def validate_pkg_names(pkgs: list[str]) -> list[str]:
    if not pkgs:
        raise ValueError("No package names specified")
    for p in pkgs:
        if not VALID_PKG_NAME_RE.match(p) or p.startswith("-"):
            raise ValueError(f"Invalid package name: {p}")
    return pkgs


ANSI_ESCAPE_RE = re.compile(r"\x1b\[[0-9;?]*[ -/]*[@-~]|\x1b\][^\x07]*\x07")
YESNO_PROMPT_RE = re.compile(r"\[(?:[yY]/[nN]|[nN]/[yY])\]\s*$")
PROCEED_INSTALL_RE = re.compile(r"Proceed with installation\?\s*\[Y/n\]", re.IGNORECASE)
DEFAULT_SELECT_RE = re.compile(r"\(default=[^)]+\):\s*$")


def run_streaming(cmd: list[str], env: dict[str, str] | None = None) -> int:
    merged_env = os.environ.copy()
    merged_env["LC_ALL"] = "C.UTF-8"
    if env:
        merged_env.update(env)
    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
        env=merged_env,
    )
    assert proc.stdout is not None
    for line in proc.stdout:
        print(line, end="", flush=True)
    return proc.wait()


def run_interactive_pacman(cmd: list[str]) -> int:
    """Run pacman in a PTY, forwarding confirmation prompts via JAV_PROMPT: lines."""
    merged_env = os.environ.copy()
    merged_env["LC_ALL"] = "C.UTF-8"
    # Pacman uses the terminal type to decide whether to emit its configured
    # colors and ILoveCandy progress bar. The parent PTY runner provides the
    # same fixed width used below.
    merged_env["TERM"] = "xterm-256color"
    merged_env.pop("NO_COLOR", None)
    # Match pacman's progress-bar width to the update output panel. Without a
    # PTY window size, pacman draws 120 columns and the QML text area wraps it.
    terminal_columns = 100
    merged_env["COLUMNS"] = str(terminal_columns)

    master_fd, slave_fd = pty.openpty()
    fcntl.ioctl(slave_fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, terminal_columns, 0, 0))
    proc = subprocess.Popen(
        cmd,
        stdin=slave_fd,
        stdout=slave_fd,
        stderr=slave_fd,
        close_fds=True,
        start_new_session=True,
        env=merged_env,
    )
    os.close(slave_fd)

    def _forward_sigterm(_signum: int, _frame: object) -> None:
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except OSError:
            pass

    old_handler = signal.signal(signal.SIGTERM, _forward_sigterm)

    buf = ""
    last_line = ""

    def handle_confirmation(prompt: str) -> bool:
        nonlocal last_line
        stripped_prompt = prompt.strip()
        if not (PROCEED_INSTALL_RE.search(stripped_prompt) or YESNO_PROMPT_RE.search(stripped_prompt)):
            return False
        if not stripped_prompt.startswith("::") and last_line.startswith("::"):
            stripped_prompt = f"{last_line} {stripped_prompt}"
        clean_prompt = stripped_prompt.lstrip(":").strip()
        print(f"JAV_PROMPT:{clean_prompt}", flush=True)
        answer = sys.stdin.readline()
        reply = b"y\n" if answer.strip().lower().startswith("y") else b"n\n"
        os.write(master_fd, reply)
        last_line = ""
        return True

    try:
        while True:
            try:
                raw = os.read(master_fd, 4096)
            except OSError as exc:
                if exc.errno == errno.EIO:
                    break
                raise
            if not raw:
                break

            text = raw.decode("utf-8", errors="replace")
            text = text.replace("\r\n", "\n")
            buf += text

            while "\n" in buf or "\r" in buf:
                newline = buf.find("\n")
                carriage = buf.find("\r")
                if carriage >= 0 and (newline < 0 or carriage < newline):
                    separator = carriage
                    terminator = "\r"
                else:
                    separator = newline
                    terminator = "\n"
                line, buf = buf[:separator], buf[separator + 1:]
                clean_line = ANSI_ESCAPE_RE.sub("", line)
                if not handle_confirmation(clean_line):
                    if clean_line.strip():
                        last_line = clean_line.strip()
                    sys.stdout.write(line + terminator)
                    sys.stdout.flush()

            stripped = buf.strip()
            if not stripped:
                continue

            clean_stripped = ANSI_ESCAPE_RE.sub("", stripped)
            if handle_confirmation(clean_stripped):
                buf = ""
            elif DEFAULT_SELECT_RE.search(clean_stripped):
                print(stripped, flush=True)
                buf = ""
                os.write(master_fd, b"\n")

        if buf.strip():
            print(buf.strip(), flush=True)
    finally:
        signal.signal(signal.SIGTERM, old_handler)
        try:
            os.close(master_fd)
        except OSError:
            pass

    return proc.wait()


def cmd_sync_cache(_args: argparse.Namespace) -> int:
    # checkupdates -d uses a temporary DB and downloads pending updates to /var/cache/pacman/pkg
    # safely without creating a partial-upgrade state in /var/lib/pacman/sync.
    rc = run_streaming(["/usr/bin/checkupdates", "-d", "--nocolor"])
    # checkupdates returns exit code 2 when no updates are available.
    if rc == 2:
        print("JAV_STATUS:NO_UPDATES", flush=True)
        return 0
    if rc != 0:
        return rc
    print("JAV_STATUS:CACHE_SYNCED", flush=True)
    return 0


def cmd_install(args: argparse.Namespace) -> int:
    pkgs = validate_pkg_names(args.packages)
    return run_streaming(["/usr/bin/pacman", "-S", "--noconfirm", "--needed", *pkgs])


def cmd_install_local(args: argparse.Namespace) -> int:
    pkg_path = Path(args.file).resolve()
    if not pkg_path.is_file():
        print(f"Error: file not found: {pkg_path}", file=sys.stderr)
        return 1
    if not (pkg_path.name.endswith(".pkg.tar.zst") or pkg_path.name.endswith(".pkg.tar.xz") or pkg_path.name.endswith(".pkg.tar.gz")):
        print(f"Error: unsupported Arch package archive: {pkg_path.name}", file=sys.stderr)
        return 1
    return run_streaming(["/usr/bin/pacman", "-U", "--noconfirm", str(pkg_path)])


def cmd_remove(args: argparse.Namespace) -> int:
    pkgs = validate_pkg_names(args.packages)
    flags = "-Rns" if args.purge else "-R"
    return run_streaming(["/usr/bin/pacman", flags, "--noconfirm", *pkgs])


def cmd_upgrade(args: argparse.Namespace) -> int:
    cmd = ["/usr/bin/pacman", "-Syu"]
    if not args.interactive:
        cmd.append("--noconfirm")
    if args.packages:
        pkgs = validate_pkg_names(args.packages)
        # Safe Arch upgrade: always sync first, then upgrade full system or requested targets with -Syu
        # Using -Syu ensures no partial upgrades occur.
        cmd.extend(pkgs)
    if args.interactive:
        return run_interactive_pacman(cmd)
    return run_streaming(cmd)


def cmd_pacman_forward(args: argparse.Namespace) -> int:
    """Run yay's privileged pacman phases through one reusable Polkit action."""
    pacman_args = list(args.pacman_args)
    if pacman_args and pacman_args[0] == "--":
        pacman_args.pop(0)
    if pacman_args and pacman_args[0] in {"pacman", "/usr/bin/pacman"}:
        pacman_args.pop(0)

    # yay invokes pacman more than once while resolving and installing an AUR
    # package. Keep this helper limited to package mutations and system config.
    has_mutating_operation = any(
        arg.startswith("-") and not arg.startswith("--") and any(flag in arg[1:] for flag in "SURD")
        for arg in pacman_args
    )
    if not has_mutating_operation:
        print("Only pacman package install, upgrade, and removal operations are allowed.", file=sys.stderr)
        return 2
    blocked_options = {"--root", "--sysroot", "--dbpath", "--gpgdir", "--hookdir", "--logfile"}
    if any(arg.split("=", 1)[0] in blocked_options for arg in pacman_args):
        print("Alternate pacman roots and database paths are not allowed.", file=sys.stderr)
        return 2
    for index, arg in enumerate(pacman_args):
        if arg == "--config" and (index + 1 >= len(pacman_args) or pacman_args[index + 1] != "/etc/pacman.conf"):
            print("Only /etc/pacman.conf may be used.", file=sys.stderr)
            return 2
        if arg.startswith("--config=") and arg.partition("=")[2] != "/etc/pacman.conf":
            print("Only /etc/pacman.conf may be used.", file=sys.stderr)
            return 2
    rc = run_streaming(["/usr/bin/pacman", *pacman_args])
    installs_or_updates = any(
        arg.startswith("-") and not arg.startswith("--") and any(flag in arg[1:] for flag in "SU")
        for arg in pacman_args
    )
    if rc == 0 and installs_or_updates:
        keep_previous = 1
        try:
            uid = int(os.environ.get("PKEXEC_UID", os.environ.get("SUDO_UID", "")))
            user_home = Path(pwd.getpwuid(uid).pw_dir)
            settings_path = user_home / ".config" / "wakka" / "settings.json"
            if not settings_path.exists():
                settings_path = user_home / ".config" / "jav-pkgadmin" / "settings.json"
            settings = json.loads(settings_path.read_text(encoding="utf-8"))
            keep_previous = max(0, min(3, int(settings.get("packageVersionsToKeep", 1))))
        except (ValueError, KeyError, OSError, json.JSONDecodeError, TypeError):
            pass
        # Keep the current archive plus the configured number of rollback versions.
        paccache_result = subprocess.run(
            ["/usr/bin/paccache", "-r", "-k", str(keep_previous + 1)],
            env={**os.environ, "LC_ALL": "C.UTF-8"},
        )
        if paccache_result.returncode != 0:
            print("Warning: package installation succeeded, but the configured cache retention could not be applied.", file=sys.stderr)
    return rc


def atomic_system_config_write(path: Path, content: str, backup_suffix: str) -> None:
    info = path.stat() if path.exists() else None
    backup = path.with_name(path.name + backup_suffix)
    if info and not backup.exists():
        shutil.copy2(path, backup)

    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as tmp:
            tmp.write(content)
            tmp.flush()
            os.fsync(tmp.fileno())
        os.chmod(tmp_name, stat.S_IMODE(info.st_mode) if info else 0o644)
        os.replace(tmp_name, path)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def cmd_repo_add(args: argparse.Namespace) -> int:
    name = args.name.strip()
    if not VALID_REPO_NAME_RE.fullmatch(name) or name.lower() == "options":
        print("Invalid repository name.", file=sys.stderr)
        return 2

    if args.server:
        value = args.server.strip()
        if not value.startswith(("https://", "http://")) or any(ord(ch) < 32 or ch.isspace() for ch in value):
            print("Server must be an HTTP or HTTPS URL without whitespace.", file=sys.stderr)
            return 2
        directive = f"Server = {value}"
    else:
        include = Path(args.include)
        try:
            resolved_include = include.resolve(strict=True)
        except OSError:
            resolved_include = Path("/")
        if not include.is_absolute() or not resolved_include.is_relative_to(Path("/etc/pacman.d")) or not resolved_include.is_file():
            print("Include must be an existing file under /etc/pacman.d/.", file=sys.stderr)
            return 2
        directive = f"Include = {include}"

    config = Path("/etc/pacman.conf")
    if config.is_symlink() or not config.is_file():
        print("/etc/pacman.conf is missing or is a symbolic link.", file=sys.stderr)
        return 2
    content = config.read_text(encoding="utf-8")
    if re.search(rf"(?m)^\s*\[{re.escape(name)}\]\s*(?:#.*)?$", content):
        print(f"Repository [{name}] already exists in /etc/pacman.conf.", file=sys.stderr)
        return 2

    block = f"# BEGIN Wakka managed repository: {name}\n[{name}]\nSigLevel = Required DatabaseOptional\n{directive}\n# END Wakka managed repository: {name}\n\n"
    first_repo = re.search(r"(?m)^\s*\[(?!options\])[A-Za-z0-9_-]+\]\s*(?:#.*)?$", content)
    if first_repo:
        updated = content[:first_repo.start()] + block + content[first_repo.start():]
    else:
        updated = content.rstrip() + "\n\n" + block
    atomic_system_config_write(config, updated, ".wakka.bak")
    print(f"Added repository [{name}]. Restart Wakka and refresh updates to load it.", flush=True)
    return 0


def cmd_repo_remove(args: argparse.Namespace) -> int:
    name = args.name.strip()
    if not VALID_REPO_NAME_RE.fullmatch(name):
        print("Invalid repository name.", file=sys.stderr)
        return 2
    config = Path("/etc/pacman.conf")
    if config.is_symlink() or not config.is_file():
        print("/etc/pacman.conf is missing or is a symbolic link.", file=sys.stderr)
        return 2
    lines = config.read_text(encoding="utf-8").splitlines(keepends=True)
    begin = f"# BEGIN Wakka managed repository: {name}"
    end = f"# END Wakka managed repository: {name}"
    starts = [i for i, line in enumerate(lines) if line.strip() == begin]
    if len(starts) != 1:
        print(f"Wakka-managed repository [{name}] was not found.", file=sys.stderr)
        return 2
    start = starts[0]
    stop = next((i for i in range(start + 1, len(lines)) if lines[i].strip() == end), -1)
    if stop < 0 or not any(line.strip() == f"[{name}]" for line in lines[start + 1:stop]):
        print("The managed repository block is malformed; /etc/pacman.conf was not changed.", file=sys.stderr)
        return 2
    del lines[start:stop + 1]
    atomic_system_config_write(config, "".join(lines), ".wakka.bak")
    print(f"Removed Wakka-managed repository [{name}]. Restart Wakka and refresh updates to reload sources.", flush=True)
    return 0


def cmd_run_reflector(args: argparse.Namespace) -> int:
    if not Path("/usr/bin/reflector").is_file():
        print("Reflector is not installed. Install the reflector package first.", file=sys.stderr)
        return 2
    latest = max(1, min(200, int(args.latest)))
    countries = args.country.strip()
    if countries and not re.fullmatch(r"[A-Za-z][A-Za-z -]{0,39}(?:,[A-Za-z][A-Za-z -]{0,39})*", countries):
        print("Country names contain unsupported characters.", file=sys.stderr)
        return 2

    mirrorlist = Path("/etc/pacman.d/mirrorlist")
    if not mirrorlist.parent.is_dir() or mirrorlist.is_symlink():
        print("The system mirrorlist path is unavailable or unsafe.", file=sys.stderr)
        return 2
    fd, tmp_name = tempfile.mkstemp(prefix=".wakka-mirrorlist-", dir=mirrorlist.parent)
    os.close(fd)
    tmp_path = Path(tmp_name)
    command = ["/usr/bin/reflector", "--latest", str(latest), "--protocol", "https", "--sort", args.sort]
    if countries:
        command.extend(["--country", countries])
    command.extend(["--save", str(tmp_path)])
    try:
        rc = run_streaming(command)
        if rc != 0:
            return rc
        generated = tmp_path.read_text(encoding="utf-8")
        mirror_count = len(re.findall(r"(?m)^\s*Server\s*=\s*\S+", generated))
        if mirror_count < min(3, latest):
            print("Reflector returned too few usable HTTPS mirrors; the current mirrorlist was kept.", file=sys.stderr)
            return 1
        if mirrorlist.exists():
            os.chmod(tmp_path, stat.S_IMODE(mirrorlist.stat().st_mode))
            shutil.copy2(mirrorlist, mirrorlist.with_name(mirrorlist.name + ".wakka.bak"))
        atomic_system_config_write(mirrorlist, generated, ".wakka.bak")
        print(f"Updated {mirrorlist} with {latest} HTTPS mirrors.", flush=True)
        return 0
    finally:
        tmp_path.unlink(missing_ok=True)


def cmd_paccache_clean(args: argparse.Namespace) -> int:
    keep = max(0, min(10, int(args.keep)))
    cmd = ["/usr/bin/paccache", "-r", "-k", str(keep)]
    if args.uninstalled:
        # Also clean uninstalled packages from cache
        rc1 = run_streaming(cmd)
        rc2 = run_streaming(["/usr/bin/paccache", "-r", "-u", "-k", "0"])
        return rc1 if rc1 != 0 else rc2
    return run_streaming(cmd)


def cmd_remove_orphans(_args: argparse.Namespace) -> int:
    res = subprocess.run(["/usr/bin/pacman", "-Qdtq"], capture_output=True, text=True)
    orphans = [line.strip() for line in res.stdout.splitlines() if line.strip()]
    if not orphans:
        print("No orphan packages found.", flush=True)
        return 0
    return run_streaming(["/usr/bin/pacman", "-Rns", "--noconfirm", *orphans])


def cmd_journal_vacuum(args: argparse.Namespace) -> int:
    size = args.size
    if not re.match(r"^\d+[KMGT]$", size):
        print(f"Invalid journal vacuum size: {size}", file=sys.stderr)
        return 1
    # Rotate active journal first so vacuum-size actually trims archived logs down to the target limit
    subprocess.run(["/usr/bin/journalctl", "--rotate"], capture_output=True)
    return run_streaming(["/usr/bin/journalctl", f"--vacuum-size={size}"])


def clean_dir_contents(directory: Path, min_age_hours: int = 24) -> tuple[int, int]:
    if not directory.is_dir():
        return 0, 0
    now = time.time()
    cutoff = now - (min_age_hours * 3600)
    freed = 0
    count = 0
    for entry in list(directory.iterdir()):
        try:
            st = entry.lstat()
            if st.st_mtime > cutoff and min_age_hours > 0:
                continue
            if entry.is_dir() and not entry.is_symlink():
                for sub in entry.rglob("*"):
                    try:
                        if sub.is_file() or sub.is_symlink():
                            freed += sub.lstat().st_size
                            count += 1
                    except OSError:
                        pass
                shutil.rmtree(entry, ignore_errors=True)
            else:
                freed += st.st_size
                entry.unlink(missing_ok=True)
                count += 1
        except OSError as exc:
            print(f"Warning: skipped {entry}: {exc}", file=sys.stderr)
    return freed, count


def dir_size_and_count(directory: Path, min_age_hours: int = 0) -> tuple[int, int]:
    if not directory.is_dir():
        return 0, 0
    now = time.time()
    cutoff = now - (min_age_hours * 3600)
    total = 0
    count = 0
    for entry in directory.iterdir():
        try:
            st = entry.lstat()
            if min_age_hours > 0 and st.st_mtime > cutoff:
                continue
            if entry.is_dir() and not entry.is_symlink():
                for sub in entry.rglob("*"):
                    try:
                        if sub.is_file() or sub.is_symlink():
                            total += sub.lstat().st_size
                            count += 1
                    except OSError:
                        pass
            else:
                total += st.st_size
                count += 1
        except OSError:
            pass
    return total, count


def parse_human_size_to_bytes(val_str: str, unit_str: str) -> int:
    val = float(val_str)
    u = unit_str.lower()
    if u.startswith("g"):
        return int(val * 1024 * 1024 * 1024)
    if u.startswith("m"):
        return int(val * 1024 * 1024)
    if u.startswith("k"):
        return int(val * 1024)
    return int(val)


def measure_paccache_candidates(keep: int = 2) -> tuple[int, int]:
    total_bytes = 0
    total_files = 0
    for cmd in (
        ["/usr/bin/paccache", "-d", "-k", str(keep)],
        ["/usr/bin/paccache", "-d", "-u", "-k", "0"],
    ):
        res = subprocess.run(cmd, capture_output=True, text=True, env={**os.environ, "LC_ALL": "C.UTF-8"})
        m = re.search(r"(\d+)\s+candidate packages.*disk space saved:\s*([\d.]+)\s*(\w+)", res.stdout, re.IGNORECASE)
        if m:
            total_files += int(m.group(1))
            total_bytes += parse_human_size_to_bytes(m.group(2), m.group(3))
    return total_bytes, total_files


def measure_journal_reclaimable(target_mb: int = 50) -> int:
    res = subprocess.run(["/usr/bin/journalctl", "--disk-usage"], capture_output=True, text=True, env={**os.environ, "LC_ALL": "C.UTF-8"})
    m = re.search(r"([\d.]+)\s*([GMKB])", res.stdout)
    if not m:
        return 0
    cur = parse_human_size_to_bytes(m.group(1), m.group(2))
    return max(0, cur - target_mb * 1024 * 1024)


def build_analysis_report(keep: int = 2) -> dict[str, dict[str, int]]:
    pc_bytes, pc_files = measure_paccache_candidates(keep)
    j_bytes = measure_journal_reclaimable(50)
    vt_bytes, vt_files = dir_size_and_count(Path("/var/tmp"), min_age_hours=24)
    cd_bytes, cd_files = dir_size_and_count(Path("/var/lib/systemd/coredump"), min_age_hours=0)

    res_orph = subprocess.run(["/usr/bin/pacman", "-Qdtq"], capture_output=True, text=True)
    orph_list = [l.strip() for l in res_orph.stdout.splitlines() if l.strip()]

    return {
        "paccache": {"bytes": pc_bytes, "fileCount": pc_files},
        "journal": {"bytes": j_bytes, "fileCount": 1 if j_bytes > 0 else 0},
        "var_tmp": {"bytes": vt_bytes, "fileCount": vt_files},
        "coredump": {"bytes": cd_bytes, "fileCount": cd_files},
        "orphans": {"bytes": 0, "fileCount": len(orph_list)},
    }


def cmd_analyze_system(args: argparse.Namespace) -> int:
    keep = max(0, min(10, int(args.keep)))
    print(json.dumps(build_analysis_report(keep)), flush=True)
    return 0


def cmd_system_clean(args: argparse.Namespace) -> int:
    targets = set(args.targets or [])
    total_freed = 0
    total_files = 0
    exit_code = 0

    if "paccache" in targets:
        est_bytes, est_files = measure_paccache_candidates(args.keep)
        rc = cmd_paccache_clean(argparse.Namespace(keep=args.keep, uninstalled=True))
        if rc != 0:
            exit_code = rc
        else:
            total_freed += est_bytes
            total_files += est_files
    if "orphans" in targets:
        rc = cmd_remove_orphans(argparse.Namespace())
        if rc != 0:
            exit_code = rc
    if "journal" in targets:
        est_j = measure_journal_reclaimable(50)
        rc = cmd_journal_vacuum(argparse.Namespace(size=args.journal_size))
        if rc != 0:
            exit_code = rc
        else:
            total_freed += est_j
            total_files += 1 if est_j > 0 else 0
    if "var_tmp" in targets:
        freed, cnt = clean_dir_contents(Path("/var/tmp"), min_age_hours=24)
        total_freed += freed
        total_files += cnt
    if "coredump" in targets:
        freed, cnt = clean_dir_contents(Path("/var/lib/systemd/coredump"), min_age_hours=0)
        total_freed += freed
        total_files += cnt
    if "man_cache" in targets:
        freed, cnt = clean_dir_contents(Path("/var/cache/man"), min_age_hours=0)
        total_freed += freed
        total_files += cnt

    payload: dict[str, object] = {"freed_bytes": total_freed, "removed_files": total_files}
    if getattr(args, "post_analyze", False):
        payload["post_analysis"] = build_analysis_report(max(0, min(10, int(args.keep))))
    print(json.dumps(payload), flush=True)
    return exit_code


def cmd_scheduled_clean(args: argparse.Namespace) -> int:
    # Safe preset for automated background system cleaning
    ns = argparse.Namespace(
        targets=args.targets or ["paccache", "journal", "var_tmp", "coredump"],
        keep=args.keep,
        journal_size=args.journal_size,
    )
    return cmd_system_clean(ns)


def cmd_clamav_update(_args: argparse.Namespace) -> int:
    freshclam = shutil.which("freshclam")
    if not freshclam:
        print("freshclam not installed", file=sys.stderr)
        return 1
    return run_streaming([freshclam])


def cmd_quarantine(args: argparse.Namespace) -> int:
    src = Path(args.file).resolve()
    if not src.exists() or not src.is_file():
        print(f"File not found: {src}", file=sys.stderr)
        return 1
    QUARANTINE_DIR.mkdir(parents=True, exist_ok=True)
    os.chmod(QUARANTINE_DIR, 0o700)
    qid = f"{int(time.time())}_{os.getpid()}_{src.name}"
    dst = QUARANTINE_DIR / f"{qid}.quar"
    meta_path = QUARANTINE_DIR / f"{qid}.json"

    orig_mode = stat.S_IMODE(src.stat().st_mode)
    shutil.move(str(src), str(dst))
    os.chmod(dst, 0o000)

    meta = {
        "id": qid,
        "original_path": str(src),
        "original_mode": orig_mode,
        "threat": args.threat or "Detected threat",
        "timestamp": int(time.time()),
    }
    meta_path.write_text(json.dumps(meta, indent=2), encoding="utf-8")
    os.chmod(meta_path, 0o600)
    print(json.dumps(meta), flush=True)
    return 0


def cmd_quarantine_restore(args: argparse.Namespace) -> int:
    qid = Path(args.id).name
    dst = QUARANTINE_DIR / f"{qid}.quar"
    meta_path = QUARANTINE_DIR / f"{qid}.json"
    if not dst.exists() or not meta_path.is_file():
        print(f"Quarantine item not found: {qid}", file=sys.stderr)
        return 1
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    orig = Path(meta["original_path"])
    orig.parent.mkdir(parents=True, exist_ok=True)
    os.chmod(dst, meta.get("original_mode", 0o644))
    shutil.move(str(dst), str(orig))
    meta_path.unlink(missing_ok=True)
    print(f"Restored {orig}", flush=True)
    return 0


def cmd_quarantine_delete(args: argparse.Namespace) -> int:
    qid = Path(args.id).name
    dst = QUARANTINE_DIR / f"{qid}.quar"
    meta_path = QUARANTINE_DIR / f"{qid}.json"
    if dst.exists():
        os.chmod(dst, 0o600)
        dst.unlink()
    meta_path.unlink(missing_ok=True)
    print(f"Deleted quarantine item {qid}", flush=True)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(prog="wakka-helper")
    parser.add_argument("--bg-only", action="store_true", help=argparse.SUPPRESS)
    sub = parser.add_subparsers(dest="command", required=True)

    p_sync = sub.add_parser("sync-cache")
    p_sync.set_defaults(func=cmd_sync_cache)

    p_inst = sub.add_parser("install")
    p_inst.add_argument("packages", nargs="+")
    p_inst.set_defaults(func=cmd_install)

    p_loc = sub.add_parser("install-local")
    p_loc.add_argument("file")
    p_loc.set_defaults(func=cmd_install_local)

    p_rem = sub.add_parser("remove")
    p_rem.add_argument("--purge", action="store_true", default=True)
    p_rem.add_argument("--no-purge", action="store_false", dest="purge")
    p_rem.add_argument("packages", nargs="+")
    p_rem.set_defaults(func=cmd_remove)

    p_upg = sub.add_parser("upgrade")
    p_upg.add_argument("--interactive", action="store_true")
    p_upg.add_argument("packages", nargs="*")
    p_upg.set_defaults(func=cmd_upgrade)

    p_pacman = sub.add_parser("pacman-forward")
    p_pacman.add_argument("pacman_args", nargs=argparse.REMAINDER)
    p_pacman.set_defaults(func=cmd_pacman_forward)

    p_repo_add = sub.add_parser("repo-add")
    p_repo_add.add_argument("name")
    repo_source = p_repo_add.add_mutually_exclusive_group(required=True)
    repo_source.add_argument("--server")
    repo_source.add_argument("--include")
    p_repo_add.set_defaults(func=cmd_repo_add)

    p_repo_remove = sub.add_parser("repo-remove")
    p_repo_remove.add_argument("name")
    p_repo_remove.set_defaults(func=cmd_repo_remove)

    p_reflector = sub.add_parser("run-reflector")
    p_reflector.add_argument("--latest", type=int, default=10)
    p_reflector.add_argument("--country", default="")
    p_reflector.add_argument("--sort", choices=("rate", "age", "score"), default="rate")
    p_reflector.set_defaults(func=cmd_run_reflector)

    p_pc = sub.add_parser("paccache-clean")
    p_pc.add_argument("--keep", type=int, default=2)
    p_pc.add_argument("--uninstalled", action="store_true")
    p_pc.set_defaults(func=cmd_paccache_clean)

    p_orp = sub.add_parser("remove-orphans")
    p_orp.set_defaults(func=cmd_remove_orphans)

    p_jv = sub.add_parser("journal-vacuum")
    p_jv.add_argument("--size", default="50M")
    p_jv.set_defaults(func=cmd_journal_vacuum)

    p_sc = sub.add_parser("system-clean")
    p_sc.add_argument("--targets", nargs="*", default=[])
    p_sc.add_argument("--keep", type=int, default=2)
    p_sc.add_argument("--journal-size", default="50M")
    p_sc.add_argument("--post-analyze", action="store_true")
    p_sc.set_defaults(func=cmd_system_clean)

    p_an = sub.add_parser("analyze-system")
    p_an.add_argument("--keep", type=int, default=2)
    p_an.set_defaults(func=cmd_analyze_system)

    p_sch = sub.add_parser("scheduled-clean")
    p_sch.add_argument("--targets", nargs="*", default=["paccache", "journal", "var_tmp", "coredump"])
    p_sch.add_argument("--keep", type=int, default=2)
    p_sch.add_argument("--journal-size", default="50M")
    p_sch.set_defaults(func=cmd_scheduled_clean)

    p_clam = sub.add_parser("clamav-update")
    p_clam.set_defaults(func=cmd_clamav_update)

    p_q = sub.add_parser("quarantine")
    p_q.add_argument("file")
    p_q.add_argument("--threat", default="")
    p_q.set_defaults(func=cmd_quarantine)

    p_qr = sub.add_parser("quarantine-restore")
    p_qr.add_argument("id")
    p_qr.set_defaults(func=cmd_quarantine_restore)

    p_qd = sub.add_parser("quarantine-delete")
    p_qd.add_argument("id")
    p_qd.set_defaults(func=cmd_quarantine_delete)

    args = parser.parse_args()
    if args.bg_only and args.command not in BG_ALLOWED_COMMANDS:
        print(f"Error: command '{args.command}' is not permitted in background-only helper.", file=sys.stderr)
        return 126

    if os.geteuid() != 0:
        print("Error: wakka-helper must run as root.", file=sys.stderr)
        return 1

    try:
        return args.func(args)
    except ValueError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
