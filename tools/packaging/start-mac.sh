#!/bin/bash
# Copyright Fusion3DS Emulator Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Starts the packed app on one of GitHub's Macs: first its home screen, then a tiny program.
#     tools/packaging/start-mac.sh packed/Fusion3DS.app
# The pictures are in the log as base64, because the files of a run cannot be fetched everywhere.
set -e
app=$1
mkdir -p started && cd started
case $app in /*) ;; *) app=$OLDPWD/$app ;; esac

picture() {
    screencapture -x "$1.png" || return 0
    sips -Z 1000 -s format jpeg -s formatOptions 60 "$1.png" --out "$1.jpg" > /dev/null
    echo "picture-$1:$(base64 -i "$1.jpg" | tr -d '\n')"
}
# On GitHub's Intel Macs macOS never answers when a program asks for an icon, whichever program
# it is, so the window would not come up. For this test only, nobody asks.
cat > noicons.m <<'X'
#import <AppKit/AppKit.h>
#import <objc/runtime.h>
__attribute__((constructor)) static void start(void) {
    NSImage *empty = [[NSImage alloc] initWithSize:NSMakeSize(32, 32)];
    for (NSString *name in @[@"iconForContentType:", @"iconForFile:", @"iconForFileType:"])
        method_setImplementation(class_getInstanceMethod(NSWorkspace.class, NSSelectorFromString(name)),
                                 imp_implementationWithBlock(^(id s, id a) { return empty; }));
    Method manager = class_getClassMethod(NSClassFromString(@"ISIconManager"), @selector(sharedInstance));
    if (manager) method_setImplementation(manager, imp_implementationWithBlock(^(id s) { return (id)nil; }));
}
X
clang -dynamiclib -fobjc-arc -framework AppKit -o noicons.dylib noicons.m
run() { (MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0 MVK_CONFIG_USE_MTLHEAP=0 DYLD_INSERT_LIBRARIES="$PWD/noicons.dylib" "$app/Contents/MacOS/fusion3ds" "$@" > out.txt 2>&1 &) }
mkdir -p "$HOME/Library/Application Support/Fusion3DS/config"
# Without the pages that open at the first start, they would cover the home screen
printf '%s\n' '[Miscellaneous]' 'check_for_update_on_start\default=false' \
    'check_for_update_on_start=false' '[UI]' 'setup_seen=true' 'news_seen=99.0' \
    > "$HOME/Library/Application Support/Fusion3DS/config/qt-config.ini"
# GitHub's virtual graphics chip lacks argument buffers and gives heaps a size of 0
run
for t in 10 30; do
    sleep 25
    picture "$t"
    pgrep -lx fusion3ds || { cat out.txt; sleep 8; cat "$HOME"/Library/Logs/DiagnosticReports/fusion3ds*.ips | tail -n +2 | python3 -c '
import json, sys
r = json.load(sys.stdin); print(r["exception"], r.get("asi"), r.get("termination"))
t = r["threads"][r["faultingThread"]]
for f in t["frames"][:45]: print(r["usedImages"][f["imageIndex"]].get("name"), f.get("symbol"), hex(f["imageOffset"]))
'; exit 1; }
    # Then a program of four instructions that only sleeps
    [ "$t" = 30 ] && break
    killall -9 fusion3ds; sleep 2
    python3 -c "import base64, zlib; open('idle.3dsx', 'wb').write(zlib.decompress(base64.b64decode('eNrtwaERABAAhtFfcU4ygh2sYAPFeHbTFAMINFl233splxrldAU9MbZ1hda9NNfeQwAAAAAA4DsHQ8kJVA==')))"
    run "$PWD/idle.3dsx"
done
grep -v 'VK_[A-Z]*_[a-z0-9_]* v[0-9]*$' out.txt | tail -60
cat "$HOME/Library/Application Support/Fusion3DS/log/"*.txt | tail -60
