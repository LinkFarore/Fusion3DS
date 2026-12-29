#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Fails when the texts about what is new are wrong, or not ready for a release.

    python tools/checks/whats_new.py [--release 0.3.0]

Without a release: whether the files made by tools/whats_new.py are up to date, and the newest texts
are those that the program asks for. With one, which the scripts in tools/packaging do: whether there
are texts for it, and nothing in them waits for a part that is not finished.
"""

import argparse
import importlib.util
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SPEC = importlib.util.spec_from_file_location("whats_new", os.path.join(ROOT, "tools", "whats_new.py"))
WHATS_NEW = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(WHATS_NEW)


def newest_in_program():
    with open(os.path.join(ROOT, "src", "fusion", "news", "news.h"), encoding="utf-8") as file:
        return re.search(r'Newest = "([^"]*)"', file.read()).group(1)


def problems(version):
    """What is wrong, for a version like 0.3.0 if there is one."""
    releases = WHATS_NEW.read()  # Stops by itself if a text is wrong
    newest = releases[0][0]
    for path in WHATS_NEW.outdated():
        yield "{} is not up to date. Run tools/whats_new.py.".format(path)
    if newest != newest_in_program():
        yield "The newest texts are of {}, but Newest in src/fusion/news/news.h is {}.".format(
            newest, newest_in_program())
    if version is None:
        return
    # 0.3.1 repairs 0.3.0 and has nothing of its own. What follows a "-" does not count.
    match = re.fullmatch(r"(\d+\.\d+)\.\d+(-.*)?", version)
    if not match:
        yield "\"{}\" is not a version like 0.3.0.".format(version)
    elif match.group(1) != newest:
        yield "The newest texts are of {}, not of {}. Each release needs its own in dist/whats_new.".format(
            newest, version)
    for release, entries in releases:
        for entry in entries:
            for system in WHATS_NEW.TARGETS:
                if system in entry and WHATS_NEW.waits_for(entry, system):
                    yield "{}.json: \"{}\" for {} waits for: {}".format(
                        release, entry["id"], system, WHATS_NEW.waits_for(entry, system))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--release")
    found = list(problems(parser.parse_args().release))
    for problem in found:
        print(problem)
    if not found:
        print("The texts about what is new are in order.")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
