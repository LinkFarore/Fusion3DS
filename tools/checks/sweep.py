#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Recompiles games and plays the start of each on the hybrid CPU and on Azahar's JIT.

    python tools/checks/sweep.py --recompiler <3dsrecomp> --player <fusion_headless> --out <folder>
        [--frames 6000] [--use-list] [--input <script>] [--only <text>] <game or folder>...

Everything made from the games goes in the out folder, which must be outside the repository. Games
already in its results.json are skipped, delete their entries to run them again.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time
import zlib

GAME_SUFFIXES = (".3ds", ".cci", ".cxi")
LIBRARY_SUFFIXES = (".dll", ".so", ".dylib")
PICTURES = 6


def games(paths):
    for path in paths:
        if os.path.isdir(path):
            for name in sorted(os.listdir(path)):
                if name.lower().endswith(GAME_SUFFIXES):
                    yield os.path.join(path, name)
        else:
            yield path


def general_input(frames):
    """Presses that get many games past their title screens."""
    lines = []
    for frame in range(600, frames, 60):
        turn = (frame // 60) % 10
        if turn == 4:
            lines.append("{} press START 5".format(frame))
        elif turn == 9:
            lines.append("{} touch 160 120 5".format(frame))
        elif turn == 7:
            lines.append("{} stick 0 -1 30".format(frame))
        else:
            lines.append("{} press A 5".format(frame))
    return "\n".join(lines) + "\n"


def run(command, log, limit, env=None):
    start = time.monotonic()
    with open(log, "w", encoding="utf-8", errors="replace") as file:
        try:
            code = subprocess.run(command, stdout=file, stderr=subprocess.STDOUT, timeout=limit,
                                  env=env, check=False).returncode
        except subprocess.TimeoutExpired:
            code = "timeout"
    return code, round(time.monotonic() - start, 1)


def last_lines(path, count=4):
    with open(path, encoding="utf-8", errors="replace") as file:
        return [line.strip()[:300] for line in file if line.strip()][-count:]


def play(options, game, folder, cpu, library):
    report = os.path.join(folder, cpu + ".json")
    if os.path.exists(report):
        os.remove(report)
    # Short, the paths of saves add about 170 characters and Windows refuses more than 260.
    user = os.path.join(options.out, "users",
                        "{:08x}-{}".format(zlib.crc32(os.path.basename(game).encode()), cpu))
    # The player falls back to the real user folder when it cannot create this one.
    os.makedirs(user, exist_ok=True)
    at = [options.frames * (i + 1) // PICTURES - 1 for i in range(PICTURES)]
    command = [options.player, game, "--cpu", cpu, "--frames", str(options.frames), "--no-drawing",
               "--input", os.path.join(options.out, "input.txt"), "--report", report,
               "--user", user,
               "--pictures", os.path.join(folder, "pictures"),
               "--picture-at", ",".join(map(str, at))]
    if library:
        command += ["--library", library, "--hints", os.path.join(folder, "missed.txt")]
    log = os.path.join(folder, cpu + ".log")
    code, seconds = run(command, log, options.limit)
    result = {"exit": code, "wall_seconds": seconds}
    if os.path.exists(report):
        with open(report, encoding="utf-8") as file:
            data = json.load(file)
        for name in ("frames", "game_frames", "code_seconds", "recompiled_ticks",
                     "interpreted_ticks", "missed_addresses", "problem"):
            if name in data:
                result[name] = data[name]
    if code != 0:
        result["log"] = last_lines(log)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--recompiler", required=True)
    parser.add_argument("--player", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--frames", type=int, default=6000)
    parser.add_argument("--limit", type=int, default=1800, help="seconds a step may take")
    parser.add_argument("--input", help="a script of buttons instead of the general one")
    parser.add_argument("--only", default="", help="only games with this in their name")
    parser.add_argument("--use-list", action="store_true",
                        help="use the recompiler's list of addresses found by playing")
    parser.add_argument("games", nargs="+")
    options = parser.parse_args()
    options.out = os.path.abspath(options.out)
    os.makedirs(options.out, exist_ok=True)
    text = general_input(options.frames)
    if options.input:
        with open(options.input, encoding="utf-8") as file:
            text = file.read()
    with open(os.path.join(options.out, "input.txt"), "w", encoding="utf-8") as file:
        file.write(text)

    results_path = os.path.join(options.out, "results.json")
    results = {}
    if os.path.exists(results_path):
        with open(results_path, encoding="utf-8") as file:
            results = json.load(file)
    env = dict(os.environ)
    if not options.use_list:
        env["RECOMP_NO_LIST"] = "1"

    for game in games(options.games):
        name = os.path.splitext(os.path.basename(game))[0]
        if options.only.lower() not in name.lower() or name in results:
            continue
        folder = os.path.join(options.out, re.sub(r"[^A-Za-z0-9]+", "-", name).strip("-")[:60])
        built = os.path.join(folder, "library")
        os.makedirs(built, exist_ok=True)
        log = os.path.join(folder, "build.log")
        code, seconds = run([options.recompiler, "build", game, built], log, options.limit, env)
        libraries = [os.path.join(built, f) for f in os.listdir(built)
                     if f.endswith(LIBRARY_SUFFIXES)]
        result = {"build": {"exit": code, "seconds": seconds, "log": last_lines(log)}}
        if code == 0 and libraries:
            result["build"]["bytes"] = os.path.getsize(libraries[0])
            result["recompiled"] = play(options, game, folder, "recompiled", libraries[0])
            # The C and object files are many times the size of the library.
            for file in os.listdir(built):
                if file.endswith((".c", ".o", ".obj")):
                    os.remove(os.path.join(built, file))
        result["jit"] = play(options, game, folder, "jit", None)
        results[name] = result
        with open(results_path, "w", encoding="utf-8") as file:
            json.dump(results, file, indent=1, ensure_ascii=False)
        print(name, json.dumps(result), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
