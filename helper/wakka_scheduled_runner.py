#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JavOS / Wakka
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
"""Background scheduled task runner for Wakka (updates cache sync, deep clean, malware scan)."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

CONFIG_DIR = Path.home() / ".config" / "wakka"
STATE_DIR = Path.home() / ".local" / "share" / "wakka"
SCHEDULES_FILE = CONFIG_DIR / "schedules.json"
STATUS_FILE = STATE_DIR / "scheduler_status.json"


WAKKA_DBUS_NAME = "org.kde.wakka"
WAKKA_DBUS_PATH = "/Wakka"
WAKKA_DBUS_INTERFACE = "org.javos.wakka"


def dbus_call(method: str, *args: str) -> bool:
    # --print-reply is required so dbus-send reports an error when Wakka is not
    # running; without it dbus-send exits 0 even if the call failed.
    cmd = [
        "dbus-send",
        "--session",
        "--type=method_call",
        "--print-reply",
        f"--dest={WAKKA_DBUS_NAME}",
        WAKKA_DBUS_PATH,
        f"{WAKKA_DBUS_INTERFACE}.{method}",
    ]
    cmd.extend(args)
    try:
        res = subprocess.run(cmd, capture_output=True, timeout=3)
        return res.returncode == 0
    except Exception:
        return False


def notify_running_wakka(urgency: str, title: str, body: str) -> bool:
    return dbus_call("NotifyEvent", f"string:{urgency}", f"string:{title}", f"string:{body}")


def notify_system(title: str, body: str, urgency: str = "normal", icon: str = "wakka") -> None:
    notify_send = shutil.which("notify-send")
    if notify_send:
        subprocess.run(
            [notify_send, "-a", "Wakka", "-i", icon, "-u", urgency, title, body],
            capture_output=True,
        )


def notify_desktop(title: str, body: str, urgency: str = "normal", icon: str = "wakka") -> None:
    # Notify running Wakka via D-Bus if available, otherwise fallback to notify-send
    if notify_running_wakka(urgency, title, body):
        return
    notify_system(title, body, urgency, icon)


def refresh_running_wakka() -> bool:
    """Ask a running Wakka to refresh its update state so tray, window and notifications stay in sync."""
    return dbus_call("RefreshUpdates")


def update_status(task: str, status: str, summary: str) -> None:
    STATE_DIR.mkdir(parents=True, exist_ok=True)
    data = {}
    if STATUS_FILE.is_file():
        try:
            data = json.loads(STATUS_FILE.read_text(encoding="utf-8"))
        except Exception:
            data = {}
    data[task] = {
        "last_run": int(time.time()),
        "status": status,
        "summary": summary,
    }
    STATUS_FILE.write_text(json.dumps(data, indent=2), encoding="utf-8")


def load_config() -> dict:
    if SCHEDULES_FILE.is_file():
        try:
            return json.loads(SCHEDULES_FILE.read_text(encoding="utf-8"))
        except Exception:
            pass
    return {}


def run_updates_task() -> int:
    # Always check and automatically download pending updates to pacman cache
    proc = subprocess.run(
        ["/usr/bin/pkexec", "/usr/lib/wakka/wakka-helper-bg", "sync-cache"],
        capture_output=True,
        text=True,
    )

    # checkupdates returns 0 (updates), 2 (none), or error
    if proc.returncode not in (0, 2) and "JAV_STATUS:NO_UPDATES" not in proc.stdout:
        err = (proc.stderr or proc.stdout).strip()[:300] or f"Exit code {proc.returncode}"
        update_status("updates", "error", err)
        notify_desktop("Wakka: Error al buscar actualizaciones", err, "critical", "dialog-error")
        return 1

    lines = [
        l for l in proc.stdout.splitlines()
        if l.strip() and not l.startswith("JAV_STATUS:") and "->" in l
    ]
    count = len(lines)
    msg = ""
    if count > 0:
        msg = f"Hay {count} actualizaciones disponibles (descargadas a caché listas para instalar)."
        update_status("updates", "updates_available", msg)
    else:
        update_status("updates", "ok", "Sistema al día")

    if refresh_running_wakka():
        # The running app refetches repo + AUR updates and updates its own tray,
        # window and update notification from the canonical count.
        return 0

    if count > 0:
        notify_system("Actualizaciones disponibles en JavOS", msg, "normal", "system-software-update")
    return 0


def clean_user_dir(path: Path) -> int:
    freed = 0
    if not path.is_dir():
        return 0
    for item in list(path.iterdir()):
        try:
            if item.is_dir() and not item.is_symlink():
                for sub in item.rglob("*"):
                    if sub.is_file():
                        freed += sub.stat().st_size
                shutil.rmtree(item, ignore_errors=True)
            else:
                freed += item.lstat().st_size
                item.unlink(missing_ok=True)
        except OSError:
            pass
    return freed


def run_cleaner_task() -> int:
    cfg = load_config().get("cleaner", {})
    profile = cfg.get("profile", "safe")
    package_versions = 1
    try:
        settings_path = Path.home() / ".config" / "wakka" / "settings.json"
        if not settings_path.exists():
            settings_path = Path.home() / ".config" / "jav-pkgadmin" / "settings.json"
        settings = json.loads(settings_path.read_text(encoding="utf-8"))
        package_versions = max(0, min(3, int(settings.get("packageVersionsToKeep", 1))))
    except (OSError, json.JSONDecodeError, TypeError, ValueError):
        pass
    freed = 0

    freed += clean_user_dir(Path.home() / ".cache" / "thumbnails")
    freed += clean_user_dir(Path.home() / ".local" / "share" / "Trash" / "files")
    freed += clean_user_dir(Path.home() / ".local" / "share" / "Trash" / "info")

    targets = ["paccache", "journal", "var_tmp", "coredump"]
    if profile == "deep":
        freed += clean_user_dir(Path.home() / ".cache" / "yay")
        freed += clean_user_dir(Path.home() / ".cache" / "paru")

    proc = subprocess.run(
        ["/usr/bin/pkexec", "/usr/lib/wakka/wakka-helper-bg", "scheduled-clean", "--keep", str(package_versions + 1), "--targets", *targets],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout).strip()[:300]
        update_status("cleaner", "error", err)
        notify_desktop("Wakka: Error en limpieza programada", err, "critical", "dialog-error")
        return 1

    mb = freed / (1024 * 1024)
    summary = f"Limpieza programada completada ({mb:.1f} MiB de caché de usuario + caché del sistema)."
    update_status("cleaner", "ok", summary)
    notify_desktop("Limpieza del sistema completada", summary, "normal", "edit-clear-all")
    return 0


def run_malware_task() -> int:
    cfg = load_config().get("malware", {})
    mode = cfg.get("mode", "quick")
    auto_freshclam = cfg.get("auto_freshclam", True)

    if auto_freshclam and shutil.which("freshclam"):
        subprocess.run(
            ["/usr/bin/pkexec", "/usr/lib/wakka/wakka-helper-bg", "clamav-update"],
            capture_output=True,
        )

    clamscan = shutil.which("clamscan")
    if not clamscan:
        msg = "ClamAV (clamscan) no está instalado."
        update_status("malware", "error", msg)
        notify_desktop("Wakka: Error en análisis de malware", msg, "critical", "dialog-error")
        return 1

    targets = [str(Path.home()), "/tmp", "/var/tmp"] if mode == "quick" else ["/"]
    cmd = [clamscan, "-r", "-i", "--no-summary", "--exclude-dir=^/(proc|sys|dev|run|mnt|media)"]
    cmd.extend(targets)
    proc = subprocess.run(cmd, capture_output=True, text=True)

    # clamscan exit codes: 0 = clean, 1 = virus found, 2 = error
    if proc.returncode == 1:
        threats = [l for l in proc.stdout.splitlines() if "FOUND" in l]
        summary = f"¡Se detectaron {len(threats)} amenazas!"
        update_status("malware", "threats_found", summary)
        notify_desktop("¡Alerta de Malware en JavOS!", summary, "critical", "security-low")
        return 0
    elif proc.returncode == 0:
        summary = "Análisis completado sin amenazas detectadas."
        update_status("malware", "ok", summary)
        notify_desktop("Análisis de malware completado", summary, "normal", "security-high")
        return 0
    else:
        err = (proc.stderr or proc.stdout).strip()[:300]
        update_status("malware", "error", err)
        notify_desktop("Wakka: Error en análisis de malware", err, "critical", "dialog-error")
        return 1


def main() -> int:
    parser = argparse.ArgumentParser(prog="jav-scheduled-runner")
    parser.add_argument("task", choices=["updates", "cleaner", "malware"])
    args = parser.parse_args()

    if args.task == "updates":
        return run_updates_task()
    if args.task == "cleaner":
        return run_cleaner_task()
    return run_malware_task()


if __name__ == "__main__":
    sys.exit(main())
