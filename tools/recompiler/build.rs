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
}
