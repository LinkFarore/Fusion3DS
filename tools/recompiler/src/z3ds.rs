//! reads a dump, plain or packed by azahar and fusion3ds (.zcci, .zcxi, .zcia)
//! a packed one is a small header, notes about how it was made, then the dump cut into zstd frames
//! a table at the end says how long each frame is, so any part can be read without unpacking what's before it

use crate::rom::Error;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};

const HEADER_SIZE: usize = 0x20;
/// end of the table: number of frames, flags, magic
const FOOTER_SIZE: u64 = 9;
const TABLE_MAGIC: u32 = 0x8F92_EAB1;
/// the table hides in a frame every zstd reader skips
const SKIPPABLE_MAGIC: u32 = 0x184D_2A5E;
/// zstd's own limits for such files
const MAX_FRAMES: u64 = 0x0800_0000;
const MAX_FRAME_SIZE: u32 = 0x4000_0000;

#[derive(Clone, Copy)]
struct Frame {
    /// where it starts in the file and in the dump
    packed: u64,
    plain: u64,
    packed_size: u32,
    plain_size: u32,
}

struct Packed {
    frames: Vec<Frame>,
    /// frame unpacked last and what was in it, reads mostly go on where the last one ended
    last: Option<(usize, Vec<u8>)>,
}

pub struct Dump {
    file: File,
    packed: Option<Packed>,
}

fn damaged<T>(what: &str) -> Result<T, Error> {
    Err(Error::new(format!("the compressed dump is damaged, {what}")))
}

fn read_at(file: &mut File, offset: u64, len: usize) -> Result<Vec<u8>, Error> {
    let mut bytes = vec![0; len];
    file.seek(SeekFrom::Start(offset))?;
    file.read_exact(&mut bytes)?;
    Ok(bytes)
}

fn u32_at(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(bytes[at..at + 4].try_into().unwrap())
}

impl Dump {
    pub fn new(mut file: File) -> Result<Dump, Error> {
        let mut magic = [0; 4];
        file.seek(SeekFrom::Start(0))?;
        file.read_exact(&mut magic)?;
        let packed = if &magic == b"Z3DS" { Some(Packed::read(&mut file)?) } else { None };
        Ok(Dump { file, packed })
    }

    pub fn read(&mut self, offset: u64, len: usize) -> Result<Vec<u8>, Error> {
        match &mut self.packed {
            Some(packed) => packed.read_dump(&mut self.file, offset, len),
            None => read_at(&mut self.file, offset, len),
        }
    }
}

impl Packed {
    fn read(file: &mut File) -> Result<Packed, Error> {
        let header = read_at(file, 0, HEADER_SIZE)?;
        if header[8] != 1 {
            return Err(Error::new("the dump is compressed in a newer way than this recompiler knows".into()));
        }
        let start = u16::from_le_bytes([header[10], header[11]]) as u64 + u32_at(&header, 12) as u64;
        let end = file.seek(SeekFrom::End(0))?;
        if end < start + 8 + FOOTER_SIZE {
            return damaged("it ends too early");
        }
        let footer = read_at(file, end - FOOTER_SIZE, FOOTER_SIZE as usize)?;
        let count = u32_at(&footer, 0) as u64;
        // low bits may mean anything, the five above them must be 0
        if u32_at(&footer, 5) != TABLE_MAGIC || footer[4] & 0x7C != 0 || count > MAX_FRAMES {
            return damaged("its table of contents is missing");
        }
        let entry_size = if footer[4] & 0x80 != 0 { 12 } else { 8 };
        let table_size = count * entry_size + FOOTER_SIZE;
        let Some(table) = (end - start).checked_sub(table_size + 8).map(|size| start + size) else {
            return damaged("its table of contents is too long");
        };
        let bytes = read_at(file, table, (8 + count * entry_size) as usize)?;
        if u32_at(&bytes, 0) != SKIPPABLE_MAGIC || u32_at(&bytes, 4) as u64 != table_size {
            return damaged("its table of contents doesn't fit");
        }
        let mut frames = Vec::with_capacity(count as usize);
        let (mut packed, mut plain) = (start, 0);
        for entry in bytes[8..].chunks_exact(entry_size as usize) {
            let frame = Frame { packed, plain, packed_size: u32_at(entry, 0), plain_size: u32_at(entry, 4) };
            packed += frame.packed_size as u64;
            plain += frame.plain_size as u64;
            if packed > table || frame.plain_size > MAX_FRAME_SIZE {
                return damaged("its table of contents doesn't fit");
            }
            frames.push(frame);
        }
        Ok(Packed { frames, last: None })
    }

    fn read_dump(&mut self, file: &mut File, offset: u64, len: usize) -> Result<Vec<u8>, Error> {
        let mut out = Vec::new();
        while out.len() < len {
            let at = offset + out.len() as u64;
            // last frame that starts at or before it, empty ones are never the last
            let index = self.frames.partition_point(|frame| frame.plain <= at).wrapping_sub(1);
            let Some(&frame) = self.frames.get(index) else {
                return damaged("it has no contents");
            };
            let skip = (at - frame.plain) as usize;
            if skip >= frame.plain_size as usize {
                return Err(Error::new("the dump ends too early".into()));
            }
            let contents = self.frame(file, index)?;
            let part = &contents[skip..contents.len().min(skip + len - out.len())];
            out.extend_from_slice(part);
        }
        Ok(out)
    }

    fn frame(&mut self, file: &mut File, index: usize) -> Result<&[u8], Error> {
        if self.last.as_ref().is_none_or(|(last, _)| *last != index) {
            self.last = None;
            let frame = self.frames[index];
            let bytes = read_at(file, frame.packed, frame.packed_size as usize)?;
            let mut contents = Vec::new();
            let mut source = bytes.as_slice();
            // one byte more than it should have, so a longer one shows
            ruzstd::decoding::StreamingDecoder::new(&mut source)
                .map_err(|error| error.to_string())
                .and_then(|decoder| {
                    decoder.take(frame.plain_size as u64 + 1).read_to_end(&mut contents).map_err(|error| error.to_string())
                })
                .or_else(|error| damaged(&error))?;
            if contents.len() != frame.plain_size as usize {
                return damaged("a part of it has the wrong length");
            }
            self.last = Some((index, contents));
        }
        Ok(&self.last.as_ref().unwrap().1)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rom::Title;
    use ruzstd::encoding::{compress_to_vec, CompressionLevel};
    use std::path::PathBuf;

    /// packs dump like azahar does, with frames of that many bytes
    fn pack(dump: &[u8], frame_size: usize, checksums: bool) -> Vec<u8> {
        let notes = b"notes nobody reads here";
        let mut out = b"Z3DSNCCH".to_vec();
        out.extend_from_slice(&[1, 0]);
        out.extend_from_slice(&(HEADER_SIZE as u16).to_le_bytes());
        out.extend_from_slice(&(notes.len() as u32).to_le_bytes());
        out.extend_from_slice(&0u64.to_le_bytes());
        out.extend_from_slice(&(dump.len() as u64).to_le_bytes());
        out.extend_from_slice(notes);
        let mut table = Vec::new();
        for part in dump.chunks(frame_size) {
            let frame = compress_to_vec(part, CompressionLevel::Fastest);
            table.extend_from_slice(&(frame.len() as u32).to_le_bytes());
            table.extend_from_slice(&(part.len() as u32).to_le_bytes());
            if checksums {
                table.extend_from_slice(&[0; 4]);
            }
            out.extend_from_slice(&frame);
        }
        out.extend_from_slice(&SKIPPABLE_MAGIC.to_le_bytes());
        out.extend_from_slice(&(table.len() as u32 + FOOTER_SIZE as u32).to_le_bytes());
        out.extend_from_slice(&table);
        out.extend_from_slice(&(dump.len().div_ceil(frame_size) as u32).to_le_bytes());
        out.push(if checksums { 0x80 } else { 0 });
        out.extend_from_slice(&TABLE_MAGIC.to_le_bytes());
        out
    }

    fn file(name: &str, bytes: &[u8]) -> PathBuf {
        let path = std::env::temp_dir().join(format!("recomp3ds-z3ds-{name}-{}", std::process::id()));
        std::fs::write(&path, bytes).unwrap();
        path
    }

    #[test]
    fn a_packed_dump_reads_like_a_plain_one() {
        let dump: Vec<u8> = (0..5000u32).map(|i| (i * i >> 5) as u8).collect();
        for (frame_size, checksums) in [(1, false), (512, false), (700, true), (9000, false)] {
            let path = file(&format!("same-{frame_size}"), &pack(&dump, frame_size, checksums));
            let mut packed = Dump::new(File::open(&path).unwrap()).unwrap();
            for (offset, len) in [(0, 5000), (4999, 1), (511, 2), (0, 0), (1400, 1401), (699, 1), (3, 4)] {
                assert_eq!(packed.read(offset as u64, len).unwrap(), dump[offset..offset + len], "{offset} {len}");
            }
            for (offset, len) in [(5000, 1), (4999, 2), (1 << 40, 1)] {
                assert!(packed.read(offset, len).is_err(), "{offset} {len}");
            }
            std::fs::remove_file(path).unwrap();
        }
    }

    #[test]
    fn a_packed_title_loads() {
        let plain = crate::rom::tests::rom("packed", &[1, 2, 3, 4], &[("static.crs", b"crs")]);
        let path = file("title", &pack(&std::fs::read(&plain).unwrap(), 0x300, false));
        let title = Title::load(&path).unwrap();
        assert_eq!(title.program_id(), Title::load(&plain).unwrap().program_id());
        assert_eq!(title.code().unwrap(), [1, 2, 3, 4]);
        let entry = title.romfs.as_ref().unwrap().lookup("static.crs").unwrap();
        assert_eq!(title.read_romfs(&entry, 0, 3).unwrap(), b"crs");
        drop(title);
        std::fs::remove_file(plain).unwrap();
        std::fs::remove_file(path).unwrap();
    }

    /// every cut and every changed byte gives an error or bytes, never a crash
    #[test]
    fn a_damaged_one_says_so() {
        let dump: Vec<u8> = (0..300u32).map(|i| (i / 7) as u8).collect();
        let good = pack(&dump, 128, false);
        let path = file("damaged", &good);
        let read = |bytes: &[u8]| {
            std::fs::write(&path, bytes).unwrap();
            Dump::new(File::open(&path).unwrap()).and_then(|mut packed| packed.read(0, dump.len()))
        };
        assert_eq!(read(&good).unwrap(), dump);
        for len in 4..good.len() {
            assert!(read(&good[..len]).is_err(), "cut to {len}");
        }
        for at in 0..good.len() {
            for change in [0x01, 0x80, 0xFF] {
                let mut bytes = good.clone();
                bytes[at] ^= change;
                let _ = read(&bytes);
            }
        }
        let mut newer = good.clone();
        newer[8] = 2;
        assert!(read(&newer).unwrap_err().to_string().contains("newer"));
        std::fs::remove_file(&path).unwrap();
    }
}
