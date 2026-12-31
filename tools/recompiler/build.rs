//! stamps the program w/ a hash of its own source, so tools/checks/packed_recompiler.py can tell whether a download has the right one

use std::path::{Path, PathBuf};

fn collect(path: &Path, files: &mut Vec<PathBuf>) {
    if path.is_dir() {
        for entry in std::fs::read_dir(path).expect("readable").flatten() {
            collect(&entry.path(), files);
        }
    } else {
        files.push(path.to_owned());
    }
}

fn main() {
    let mut files = Vec::new();
    for part in ["src", "abi", "hints.txt", "Cargo.toml", "Cargo.lock", "build.rs"] {
        println!("cargo:rerun-if-changed={part}");
        collect(Path::new(part), &mut files);
    }
    // names w/ / on every system, and no carriage returns, a checkout on windows can have them
    let mut files: Vec<(String, PathBuf)> = files.into_iter().map(|path| (path.to_str().expect("a plain name").replace('\\', "/"), path)).collect();
    files.sort();
    let mut hash = 0xCBF2_9CE4_8422_2325u64;
    for (name, path) in files {
        let bytes = std::fs::read(&path).expect("readable");
        for byte in name.bytes().chain([0]).chain(bytes.into_iter().filter(|b| *b != b'\r')).chain([0]) {
            hash = (hash ^ byte as u64).wrapping_mul(0x100_0000_01B3);
        }
    }
    println!("cargo:rustc-env=RECOMP_SOURCE={hash:016x}");

    if std::env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        let file = Path::new(&std::env::var("OUT_DIR").expect("set by cargo")).join("version.res");
        std::fs::write(&file, version_resource()).expect("writable");
        println!("cargo:rustc-link-arg-bins={}", file.display());
    }
}

/// what windows shows in the file's properties, as the .res file rc.exe would make, that isn't on every PC w/ rust
/// programs that say nothing about themselves look fishy to virus scanners
fn version_resource() -> Vec<u8> {
    fn pad(out: &mut Vec<u8>) {
        out.resize(out.len().next_multiple_of(4), 0);
    }
    /// length, length of the value, whether it's text, the name, then value and children, each on 4 bytes
    fn block(name: &str, text: bool, value: &[u8], children: &[Vec<u8>]) -> Vec<u8> {
        let units = if text { value.len() / 2 } else { value.len() } as u16;
        let mut out = vec![0, 0];
        out.extend(units.to_le_bytes());
        out.extend((text as u16).to_le_bytes());
        out.extend(name.encode_utf16().chain([0]).flat_map(u16::to_le_bytes));
        pad(&mut out);
        out.extend(value);
        for child in children {
            pad(&mut out);
            out.extend(child);
        }
        let length = out.len() as u16;
        out[..2].copy_from_slice(&length.to_le_bytes());
        out
    }
    let string = |name: &str, value: &str| {
        block(name, true, &value.encode_utf16().chain([0]).flat_map(u16::to_le_bytes).collect::<Vec<u8>>(), &[])
    };
    let version = std::env::var("CARGO_PKG_VERSION").expect("set by cargo");
    let mut parts = version.split(|c: char| !c.is_ascii_digit()).map(|part| part.parse::<u32>().unwrap_or(0));
    let mut next = || parts.next().unwrap_or(0);
    let (high, low) = (next() << 16 | next(), next() << 16);
    // VS_FIXEDFILEINFO: signature, its version, file and product version, flags, windows, a program
    let fixed = [0xFEEF_04BD, 0x0001_0000, high, low, high, low, 0x3F, 0, 0x0004_0004, 1, 0, 0, 0];
    let strings = [
        string("CompanyName", "Fusion3DS Project"),
        string("FileDescription", "Fusion3DS recompiler"),
        string("FileVersion", &version),
        string("InternalName", "3dsrecomp"),
        string("LegalCopyright", "See the licences beside Fusion3DS"),
        string("OriginalFilename", "3dsrecomp.exe"),
        string("ProductName", "Fusion3DS"),
        string("ProductVersion", &version),
    ];
    let data = block(
        "VS_VERSION_INFO",
        false,
        &fixed.map(u32::to_le_bytes).concat(),
        &[
            block("StringFileInfo", true, &[], &[block("040904B0", true, &[], &strings)]),
            block("VarFileInfo", true, &[], &[block("Translation", false, &[0x09, 0x04, 0xB0, 0x04], &[])]),
        ],
    );
    // an empty entry starts every .res file, then type 16 (version), name 1, US English
    let mut out = Vec::new();
    for (size, kind, name, flags, language) in [(0, 0u16, 0u16, 0u16, 0u16), (data.len() as u32, 16, 1, 0x30, 0x409)] {
        out.extend([size, 32].map(u32::to_le_bytes).concat());
        out.extend([0xFFFF, kind, 0xFFFF, name].map(u16::to_le_bytes).concat());
        out.extend(0u32.to_le_bytes());
        out.extend([flags, language].map(u16::to_le_bytes).concat());
        out.extend([0u8; 8]);
    }
    out.extend(data);
    pad(&mut out);
    out
}
