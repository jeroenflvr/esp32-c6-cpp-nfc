#!/usr/bin/env python3
"""Install and run the pinned ESP-IDF without modifying the user's shell."""

import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / ".tools"
IDF = TOOLS / "esp-idf"
VERSION = "v6.1.1"
TARGETS = ("esp32c5", "esp32c6")


def run(command, **kwargs):
    subprocess.run([str(part) for part in command], check=True, **kwargs)


def setup():
    TOOLS.mkdir(exist_ok=True)
    if not IDF.exists():
        run([
            "git", "clone", "--recursive", "--depth", "1",
            "--shallow-submodules", "--branch", VERSION,
            "https://github.com/espressif/esp-idf.git", IDF,
        ])
    else:
        version = subprocess.run(
            ["git", "-C", str(IDF), "describe", "--tags", "--exact-match"],
            check=True, capture_output=True, text=True,
        ).stdout.strip()
        if version != VERSION:
            raise RuntimeError(f"{IDF} is {version}, expected {VERSION}")
        run(["git", "-C", IDF, "submodule", "update", "--init", "--recursive"])

    env = os.environ.copy()
    env["IDF_TOOLS_PATH"] = str(TOOLS / "espressif")
    env.pop("IDF_PYTHON_ENV_PATH", None)
    if os.name == "nt":
        run(["cmd", "/d", "/c", str(IDF / "install.bat"), ",".join(TARGETS)], env=env)
    else:
        run(["bash", IDF / "install.sh", ",".join(TARGETS)], env=env)


def idf_environment():
    if not (IDF / "tools" / "idf_tools.py").is_file():
        raise RuntimeError("ESP-IDF is not installed; run 'task setup' first")

    env = os.environ.copy()
    env["IDF_PATH"] = str(IDF)
    env["IDF_TOOLS_PATH"] = str(TOOLS / "espressif")
    env.pop("IDF_PYTHON_ENV_PATH", None)
    env.pop("IDF_TARGET", None)
    result = subprocess.run(
        [sys.executable, str(IDF / "tools" / "idf_tools.py"),
         "export", "--format", "key-value"],
        stdout=subprocess.PIPE, text=True, env=env,
    )
    result.check_returncode()
    for line in result.stdout.splitlines():
        key, value = line.split("=", 1)
        if key == "PATH":
            placeholder = "%PATH%" if os.name == "nt" else "$PATH"
            value = value.replace(placeholder, env.get("PATH", ""))
        env[key] = value
    return env


def main():
    if len(sys.argv) != 2:
        raise RuntimeError("Use task --list to see available commands")
    action = sys.argv[1]
    if action == "setup":
        setup()
        return
    actions = {
        "build": ["build"],
        "flash": ["flash"],
        "monitor": ["monitor"],
        "flash-monitor": ["flash", "monitor"],
        "menuconfig": ["menuconfig"],
        "clean": ["clean"],
    }
    if action not in actions:
        raise RuntimeError(f"Unknown action: {action}")
    board = os.environ.get("BOARD", "esp32c5")
    if board not in TARGETS:
        raise RuntimeError(f"Unsupported BOARD {board!r}; choose esp32c5 or esp32c6")

    env = idf_environment()
    python = Path(env["IDF_PYTHON_ENV_PATH"]) / (
        "Scripts/python.exe" if os.name == "nt" else "bin/python"
    )
    build = ROOT / "build" / board
    command = [
        python, IDF / "tools" / "idf.py", "-C", ROOT, "-B", build,
        "-D", f"SDKCONFIG={build / 'sdkconfig'}", "-D", f"IDF_TARGET={board}",
    ]
    port = os.environ.get("PORT")
    if port:
        command.extend(["-p", port])
    command.extend(actions[action])
    run(command, env=env)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)
