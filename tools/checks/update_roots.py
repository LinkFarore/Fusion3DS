#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Checks that the certificates in src/fusion/update/roots.h are enough for GitHub.

Windows can lack all others, so an update must work with these alone. Needs a connection without a
proxy that opens it on the way.
"""

import pathlib
import re
import socket
import ssl
import sys

ROOTS = pathlib.Path(__file__).parents[2] / "src/fusion/update/roots.h"
HOSTS = ("api.github.com", "github.com", "release-assets.githubusercontent.com",
         "objects.githubusercontent.com")


def name_of(parts):
    return ", ".join(value for part in parts for key, value in part
                     if key in ("organizationName", "commonName"))


def main():
    pem = re.findall(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----\n",
                     ROOTS.read_text(encoding="utf-8"), re.S)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.load_verify_locations(cadata="".join(pem))
    print("{} certificates".format(len(pem)))
    failed = False
    for host in HOSTS:
        try:
            with socket.create_connection((host, 443), 15) as connection:
                with context.wrap_socket(connection, server_hostname=host) as secure:
                    print("ok     {}: {}".format(host, name_of(secure.getpeercert()["issuer"])))
        except (OSError, ssl.SSLError) as error:
            print("FAILED {}: {}".format(host, error))
            failed = True
    return failed


if __name__ == "__main__":
    sys.exit(main())
