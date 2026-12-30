#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Takes the place of GitHub for an Android app of the build type "updateTest".

Build the app twice, the newer version last, because its versionCode comes from the clock:
    cd src/android
    FUSION3DS_VERSION=0.3.0 ./gradlew :app:assembleVanillaUpdateTest     (install this one)
    FUSION3DS_VERSION=0.4.0 ./gradlew :app:assembleVanillaUpdateTest
Then, with the device connected:
    adb reverse tcp:8099 tcp:8099
    tools/checks/update_server.py 0.4.0 path/to/the/second.apk
"""

import argparse
import hashlib
import http.server
import json
import pathlib
import sys
import time

parser = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("version", help="the tag of the release, such as 0.4.0")
parser.add_argument("apk", type=pathlib.Path)
parser.add_argument("--speed", type=float, help="megabytes in a second")
parser.add_argument("--break-after", type=int, help="ends each connection after so many bytes")
parser.add_argument("--damage", action="store_true", help="changes one byte of the file")
parser.add_argument("--refuse", type=int, metavar="CODE", help="answers everything with this code")
parser.add_argument("--lead-to", default="https://release-assets.githubusercontent.com/test",
                    help="where the address of the file leads")
options = parser.parse_args()

data = bytearray(options.apk.read_bytes())
name = f"Fusion3DS-{options.version}-android.apk"
releases = "/repos/LinkFarore/Fusion3DS/releases"
url = f"https://github.com/LinkFarore/Fusion3DS/releases/download/{options.version}/{name}"
answer = json.dumps([{
    "tag_name": options.version, "draft": False, "prerelease": False,
    "assets": [{"name": name, "size": len(data), "browser_download_url": url,
                "digest": "sha256:" + hashlib.sha256(data).hexdigest()}],
}]).encode()
if options.damage:
    data[len(data) // 2] ^= 1


class Handler(http.server.BaseHTTPRequestHandler):
    """The app asks for http://127.0.0.1:8099/HOST/PATH instead of https://HOST/PATH."""

    def do_GET(self):
        address = "https:/" + self.path
        print({key: value for key, value in self.headers.items() if key != "Host"}, flush=True)
        if options.refuse:
            self.send_error(options.refuse)
        elif address == "https://api.github.com" + releases:
            self.start(200, len(answer))
            self.wfile.write(answer)
        elif address == url:
            self.start(302, 0, Location=options.lead_to)
        elif address == options.lead_to:
            self.send_file()
        else:
            self.send_error(404)

    def start(self, code, size, **headers):
        self.send_response(code)
        self.send_header("Content-Length", str(size))
        for key, value in headers.items():
            self.send_header(key.replace("_", "-"), value)
        self.end_headers()

    def send_file(self):
        wanted = self.headers.get("Range")
        at = int(wanted.removeprefix("bytes=").removesuffix("-")) if wanted else 0
        if at:
            self.start(206, len(data) - at,
                       Content_Range=f"bytes {at}-{len(data) - 1}/{len(data)}")
        else:
            self.start(200, len(data))
        end = min(len(data), at + (options.break_after or len(data)))
        while at < end:
            piece = data[at:min(end, at + 65536)]
            self.wfile.write(piece)
            at += len(piece)
            if options.speed:
                time.sleep(len(piece) / options.speed / 1e6)
        self.close_connection = True


print(f"{name}, {len(data)} bytes")
try:
    http.server.ThreadingHTTPServer(("127.0.0.1", 8099), Handler).serve_forever()
except KeyboardInterrupt:
    sys.exit()
