#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the texts of the "What's new" page from dist/whats_new, for the computer and for Android.

    python tools/whats_new.py [--check]

Run it after each change there, and put the files that it writes into the same commit. After a merge
run it again instead of merging them by hand. With --check it writes nothing and names the files that
are not up to date.

There is one file for each release that has something to tell, <major>.<minor>.json. An entry has
    id        a short name, only for these files
    title     at most 40 characters
    needs     the part of the release that has to be finished before the entry is true. Until then it
              is left out of the page, and tools/checks/whats_new.py lets nobody pack a release.
              Take it away once the text is right. Also allowed for one system only
    computer  what is shown there. Without it, the entry is not for that system
    android   the same
and each of the last two has
    text      at most 320 characters
    open      which page the button opens, one of TARGETS below. Without it, there is no button
    button    the text of that button, if it is not "Show me"
"""

import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SOURCE = os.path.join("dist", "whats_new")
APP = os.path.join("src", "android", "app", "src", "main")

TARGETS = {
    "computer": {"looks": "Looks", "hotkeys": "Hotkeys", "azahar": "Azahar",
                 "enhanced": "Enhanced", "first_steps": "FirstSteps", "mii_faces": "MiiFaces",
                 "lower_screen_key": "LowerScreenKey"},
    "android": {"graphics": "GRAPHICS", "general": "GENERAL", "enhanced": "ENHANCED",
                "system_files": "SYSTEM_FILES"},
}
MADE = "Made by tools/whats_new.py from dist/whats_new. Do not change it here."
LICENSE = """\
// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.
"""


def number(release):
    """0.10 comes after 0.9."""
    return tuple(int(part) for part in release.split("."))


def problems(entry, ids):
    """What is wrong with an entry."""
    if set(entry) - {"id", "title", "needs", *TARGETS}:
        yield "has something that is not known: {}".format(", ".join(entry))
    if not re.fullmatch(r"[a-z0-9_]+", entry.get("id", "")) or ids.count(entry["id"]) > 1:
        yield "needs an id of its own, of a-z, 0-9 and _"
    texts = {"title": (entry.get("title", ""), 40)}
    for system in TARGETS:
        if system not in entry:
            continue
        there = entry[system]
        if set(there) - {"text", "open", "button", "needs"}:
            yield "has something that is not known: {}".format(", ".join(there))
        texts["text for " + system] = (there.get("text", ""), 320)
        if "button" in there:
            texts["button for " + system] = (there["button"], 20)
            if "open" not in there:
                yield "has a button that opens nothing"
        if there.get("open", "") not in {"", *TARGETS[system]}:
            yield "cannot open \"{}\" on {}".format(there["open"], system)
    if len(texts) == 1:
        yield "is for no system"
    for name, (text, longest) in texts.items():
        if not 0 < len(text) <= longest or text != " ".join(text.split()):
            yield "needs a {} of 1 to {} characters in one line".format(name, longest)
        if "\u2013" in text or "\u2014" in text:
            yield "has a long dash in its {}".format(name)
        if "&" in text and not name.startswith("text"):
            yield "has a \"&\" in its {}, which Qt takes for a shortcut".format(name)


def read(root=ROOT):
    """All releases, the newest first: [(number, entries)]. Stops if something is wrong with them."""
    releases = []
    for name in os.listdir(os.path.join(root, SOURCE)):
        with open(os.path.join(root, SOURCE, name), encoding="utf-8") as file:
            data = json.load(file)
        if not re.fullmatch(r"\d+\.\d+\.json", name) or data["release"] + ".json" != name:
            sys.exit("{}: the name has to be that of the release in it, like 0.3.json".format(name))
        ids = [entry.get("id") for entry in data["entries"]]
        wrong = ["{}: \"{}\" {}".format(name, entry.get("id"), what)
                 for entry in data["entries"] for what in problems(entry, ids)]
        for system in TARGETS:
            if not shown(data["entries"], system):
                wrong.append("{}: there is nothing for {}".format(name, system))
        if wrong:
            sys.exit("\n".join(wrong))
        releases.append((data["release"], data["entries"]))
    return sorted(releases, key=lambda release: number(release[0]), reverse=True)


def waits_for(entry, system):
    return entry.get("needs") or entry[system].get("needs")


def shown(entries, system):
    """The entries that a system shows."""
    return [entry for entry in entries if system in entry and not waits_for(entry, system)]


def cpp_text(text):
    return 'QT_TRANSLATE_NOOP("WhatsNew", "{}")'.format(
        text.replace("\\", "\\\\").replace('"', '\\"'))


def cpp(releases):
    lines = [LICENSE, "// " + MADE, "", "// clang-format off", "",
             '#include "fusion/news/entries.h"', "",
             "// This folder does without Qt. lupdate finds the texts by this name.",
             "#ifndef QT_TRANSLATE_NOOP", "#define QT_TRANSLATE_NOOP(context, text) text", "#endif",
             "", "namespace Fusion::News {", "", "namespace {", ""]
    for release, entries in releases:
        lines.append("constexpr Entry Entries_{}[]{{".format(release.replace(".", "_")))
        for entry in shown(entries, "computer"):
            there = entry["computer"]
            button = cpp_text(there["button"]) if "button" in there else "nullptr"
            target = TARGETS["computer"][there["open"]] if "open" in there else "None"
            lines += ["    {{{},".format(cpp_text(entry["title"])),
                      "     {},".format(cpp_text(there["text"])),
                      "     {}, Target::{}}},".format(button, target)]
        lines += ["};", ""]
    lines.append("constexpr Release Releases[]{")
    lines += ['    {{"{}", Entries_{}}},'.format(release, release.replace(".", "_"))
              for release, _ in releases]
    lines += ["};", "", "} // Anonymous namespace", "", "std::span<const Release> All() {",
              "    return Releases;", "}", "", "} // namespace Fusion::News", ""]
    return "\n".join(lines)


def resource(release, entry, part):
    return "news_{}_{}_{}".format(release.replace(".", "_"), entry["id"], part)


def android_text(text):
    text = text.replace("&", "&amp;").replace("<", "&lt;").replace("\\", "\\\\")
    text = text.replace("'", "\\'").replace('"', '\\"')
    return "\\" + text if text[0] in "@?" else text


def xml(releases):
    lines = ['<?xml version="1.0" encoding="utf-8"?>', "<!-- {} -->".format(MADE), "<resources>"]
    for release, entries in releases:
        for entry in shown(entries, "android"):
            texts = {"title": entry["title"], **entry["android"]}
            lines += ['    <string name="{}">{}</string>'.format(
                resource(release, entry, part), android_text(texts[part]))
                      for part in ("title", "text", "button") if part in texts]
    return "\n".join(lines + ["</resources>", ""])


def kotlin(releases):
    lines = [LICENSE, "// " + MADE, "", "package org.citra.citra_emu.fusion", "",
             "import androidx.annotation.StringRes", "import org.citra.citra_emu.R", "",
             "/** What the button of an entry opens */",
             "enum class NewsTarget {{ {} }}".format(", ".join(TARGETS["android"].values())), "",
             '/** One thing on the page "What\'s New". A button without a text says "Show me". */',
             "class NewsEntry(", "    @StringRes val title: Int,", "    @StringRes val text: Int,",
             "    @StringRes val button: Int?,", "    val target: NewsTarget?", ")", "",
             "class NewsRelease(val number: String, val entries: List<NewsEntry>)", "",
             "object WhatsNewEntries {", "    /** The newest first */", "    val releases = listOf("]
    blocks = []
    for release, entries in releases:
        inner = []
        for entry in shown(entries, "android"):
            there = entry["android"]
            arguments = ["R.string." + resource(release, entry, "title"),
                         "R.string." + resource(release, entry, "text"),
                         "R.string." + resource(release, entry, "button")
                         if "button" in there else "null",
                         "NewsTarget." + TARGETS["android"][there["open"]]
                         if "open" in there else "null"]
            inner.append("                NewsEntry(\n" + ",\n".join(
                " " * 20 + argument for argument in arguments) + "\n                )")
        blocks.append('        NewsRelease(\n            "{}",\n            listOf(\n{}\n'
                      "            )\n        )".format(release, ",\n".join(inner)))
    return "\n".join(lines + [",\n".join(blocks), "    )", "}", ""])


def outputs(root=ROOT):
    """The files that are made from the texts: {path below the root: content}."""
    releases = read(root)
    return {
        os.path.join("src", "fusion", "news", "entries.cpp"): cpp(releases),
        os.path.join(APP, "res", "values", "whats_new.xml"): xml(releases),
        os.path.join(APP, "java", "org", "citra", "citra_emu", "fusion", "WhatsNewEntries.kt"):
            kotlin(releases),
    }


def outdated(root=ROOT):
    """The files that differ from what would be written."""
    found = []
    for path, content in outputs(root).items():
        try:
            with open(os.path.join(root, path), encoding="utf-8", newline="") as file:
                same = file.read().replace("\r\n", "\n") == content
        except FileNotFoundError:
            same = False
        if not same:
            found.append(path)
    return found


def main():
    if sys.argv[1:] == ["--check"]:
        found = outdated()
        for path in found:
            print("{} is not up to date. Run tools/whats_new.py.".format(path))
        return 1 if found else 0
    if sys.argv[1:]:
        sys.exit(__doc__)
    for path, content in outputs().items():
        with open(os.path.join(ROOT, path), "w", encoding="utf-8", newline="\n") as file:
            file.write(content)
        print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
