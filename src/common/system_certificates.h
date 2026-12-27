// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <string>
#include <system_error>

namespace Common {

/// The file with the certificates that a Linux system trusts, or nothing where there is none or the
/// HTTP library finds them by itself. The bundled LibreSSL only looks in /etc/ssl for cert.pem and
/// for a folder with hashed names, which some systems do not have there.
inline std::string SystemCertificates() {
#ifdef __linux__
    for (const char* path : {
             "/etc/ssl/certs/ca-certificates.crt",                // Debian, Ubuntu, Arch, SteamOS
             "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // Fedora
             "/etc/pki/tls/certs/ca-bundle.crt",                  // older Fedora, RHEL
             "/etc/ssl/ca-bundle.pem",                            // openSUSE
         }) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) {
            return path;
        }
    }
#endif
    return {};
}

} // namespace Common
