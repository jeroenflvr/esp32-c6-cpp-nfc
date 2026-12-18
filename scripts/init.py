#!/usr/bin/env python3
"""Rename a project created from this template."""

import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
TEMPLATE_NAME = "xiao_starter"
PROJECT = re.compile(r"^project\(([^)\s]+)\)", re.MULTILINE)
VALID_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_-]*")
TEMPLATE_SECTION = re.compile(
    r"<!-- template:start -->.*?<!-- template:end -->\r?\n(\r?\n)?", re.DOTALL
)


def read(path):
    with open(path, encoding="utf-8", newline="") as file:
        return file.read()


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="") as file:
        file.write(text)


def default_name(root):
    return re.sub(r"[^A-Za-z0-9_-]", "_", root.name)


def init(root, name):
    if not VALID_NAME.fullmatch(name):
        raise RuntimeError(
            f"Invalid NAME {name!r}: use letters, digits, '_' or '-', "
            "starting with a letter"
        )

    cmake = root / "CMakeLists.txt"
    text = read(cmake)
    match = PROJECT.search(text)
    if not match:
        raise RuntimeError(f"No project(...) line found in {cmake}")
    if match.group(1) != TEMPLATE_NAME:
        raise RuntimeError(f"Project is already initialized as {match.group(1)!r}")
    write(cmake, text[:match.start(1)] + name + text[match.end(1):])

    readme = root / "README.md"
    text = TEMPLATE_SECTION.sub("", read(readme))
    title, newline, rest = text.partition("\n")
    if title.startswith("# "):
        text = f"# {name}" + ("\r" if title.endswith("\r") else "") + newline + rest
    write(readme, text)
    print(f"Initialized project {name!r}. Review the changes and commit them.")


def main():
    if len(sys.argv) != 1:
        raise RuntimeError("Usage: task init [NAME=project_name]")
    init(ROOT, os.environ.get("NAME") or default_name(ROOT))


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        print(f"Error: {error}", file=sys.stderr)
        sys.exit(1)
