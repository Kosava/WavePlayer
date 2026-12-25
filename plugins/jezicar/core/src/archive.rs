//! ZIP i RAR čitamo samo u memoriji. Nijedna putanja iz arhive se ne raspakuje.
use crate::{encoding, Document};
use std::{
    path::Path,
    sync::atomic::{AtomicBool, Ordering},
};

pub fn supported(path: &Path) -> bool {
    path.extension()
        .and_then(|v| v.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("zip") || e.eq_ignore_ascii_case("rar"))
}

type Visit<'a> = dyn FnMut(&str, Document) -> Result<(), String> + 'a;

pub fn visit(path: &Path, stop: &AtomicBool, visitor: &mut Visit<'_>) -> Result<usize, String> {
    if !supported(path) {
        let doc = Document::read(path, None).map_err(|e| e.to_string())?;
        visitor(&path.file_name().unwrap_or_default().to_string_lossy(), doc)?;
        return Ok(1);
    }
    read_archive(path, stop, visitor)
}

#[cfg(not(target_os = "linux"))]
fn read_archive(_: &Path, _: &AtomicBool, _: &mut Visit<'_>) -> Result<usize, String> {
    Err("Obrada arhiva je dostupna na Linuxu.".into())
}

#[cfg(target_os = "linux")]
fn read_archive(path: &Path, stop: &AtomicBool, visitor: &mut Visit<'_>) -> Result<usize, String> {
    use std::io::Read;
    const LIMIT: u64 = 128 * 1024 * 1024;
    let mut data = Vec::new();
    let file = std::fs::File::open(path).map_err(|e| e.to_string())?;
    if !file.metadata().map_err(|e| e.to_string())?.is_file() {
        return Err("Arhiva mora biti običan fajl.".into());
    }
    file.take(LIMIT + 1)
        .read_to_end(&mut data)
        .map_err(|e| e.to_string())?;
    if data.len() as u64 > LIMIT {
        return Err("Arhiva prelazi 128 MB.".into());
    }
    let mut budget = native::Budget {
        entries: 4096,
        bytes: 256 * 1024 * 1024,
        files: 0,
    };
    native::walk(&data, 0, &mut budget, stop, visitor)?;
    if budget.files == 0 {
        return Err("Nema SRT ili TXT fajlova u arhivi.".into());
    }
    Ok(budget.files)
}

#[cfg(target_os = "linux")]
mod native {
    use super::*;
    use std::ffi::{c_char, c_int, c_void, CStr};
    type Handle = *mut c_void;

    #[link(name = "archive")]
    unsafe extern "C" {
        fn archive_read_new() -> Handle;
        fn archive_read_free(a: Handle) -> c_int;
        fn archive_read_support_format_zip(a: Handle) -> c_int;
        fn archive_read_support_format_rar(a: Handle) -> c_int;
        fn archive_read_support_format_rar5(a: Handle) -> c_int;
        fn archive_read_open_memory(a: Handle, p: *const u8, len: usize) -> c_int;
        fn archive_read_next_header(a: Handle, e: *mut Handle) -> c_int;
        fn archive_entry_pathname_utf8(e: Handle) -> *const c_char;
        fn archive_entry_pathname(e: Handle) -> *const c_char;
        fn archive_entry_filetype(e: Handle) -> u32;
        fn archive_entry_hardlink(e: Handle) -> *const c_char;
        fn archive_read_data(a: Handle, p: *mut u8, len: usize) -> isize;
        fn archive_error_string(a: Handle) -> *const c_char;
    }

    // libarchive koristi LC_CTYPE pri čitanju imena. Menjamo samo tekuću nit.
    struct Locale(libc::locale_t, libc::locale_t);
    impl Locale {
        fn utf8() -> Result<Self, String> {
            unsafe {
                let local = libc::newlocale(
                    libc::LC_CTYPE_MASK,
                    c"C.UTF-8".as_ptr(),
                    std::ptr::null_mut(),
                );
                if local.is_null() {
                    return Err("Nije dostupan C.UTF-8.".into());
                }
                let old = libc::uselocale(local);
                if old.is_null() {
                    libc::freelocale(local);
                    return Err("Nije moguće podesiti UTF-8.".into());
                }
                Ok(Self(old, local))
            }
        }
    }
    impl Drop for Locale {
        fn drop(&mut self) {
            unsafe {
                if !libc::uselocale(self.0).is_null() {
                    libc::freelocale(self.1);
                }
            }
        }
    }

    struct Reader(Handle);
    impl Drop for Reader {
        fn drop(&mut self) {
            // Jedini vlasnik pokazivača dobijenog iz archive_read_new.
            unsafe {
                archive_read_free(self.0);
            }
        }
    }
    impl Reader {
        fn error(&self) -> String {
            // Poruka pripada čitaču, kopiramo je pre sledećeg poziva.
            unsafe {
                let p = archive_error_string(self.0);
                if p.is_null() {
                    "Neispravna ili zaključana arhiva.".into()
                } else {
                    format!("Arhiva: {}", CStr::from_ptr(p).to_string_lossy())
                }
            }
        }
    }
    pub(super) struct Budget {
        pub entries: usize,
        pub bytes: usize,
        pub files: usize,
    }

    pub(super) fn walk(
        data: &[u8],
        depth: usize,
        budget: &mut Budget,
        stop: &AtomicBool,
        visitor: &mut Visit<'_>,
    ) -> Result<(), String> {
        if depth > 3 {
            return Err("Previše nivoa ugnježdenih arhiva.".into());
        }
        // Ulaz živi do kraja funkcije. Reader se oslobađa i pri ranom izlazu.
        let _locale = Locale::utf8()?;
        let raw = unsafe { archive_read_new() };
        if raw.is_null() {
            return Err("Ne mogu da otvorim arhivu.".into());
        }
        let reader = Reader(raw);
        unsafe {
            archive_read_support_format_zip(raw);
            archive_read_support_format_rar(raw);
            archive_read_support_format_rar5(raw);
            if archive_read_open_memory(raw, data.as_ptr(), data.len()) != 0 {
                return Err(reader.error());
            }
        }
        let mut buf = vec![0u8; 65536];
        loop {
            if stop.load(Ordering::Relaxed) {
                return Err("Zaustavljeno.".into());
            }
            let mut entry = std::ptr::null_mut();
            // Zaglavlje i ime pripadaju trenutnom unosu. Prenosimo samo kopiju imena.
            let name = unsafe {
                match archive_read_next_header(raw, &mut entry) {
                    1 => break,
                    0 if !entry.is_null() => (),
                    _ => return Err(reader.error()),
                }
                budget.entries = budget
                    .entries
                    .checked_sub(1)
                    .ok_or("Previše stavki u arhivi.")?;
                if archive_entry_filetype(entry) != 0o100000
                    || !archive_entry_hardlink(entry).is_null()
                {
                    continue;
                }
                let mut p = archive_entry_pathname_utf8(entry);
                if p.is_null() {
                    p = archive_entry_pathname(entry);
                }
                if p.is_null() {
                    return Err("Nedostaje ime u arhivi.".into());
                }
                CStr::from_ptr(p).to_string_lossy().into_owned()
            };
            let leaf = name.rsplit(['/', '\\']).next().unwrap_or("");
            let path = Path::new(leaf);
            let nested = supported(path);
            if !nested
                && !path
                    .extension()
                    .is_some_and(|e| e.eq_ignore_ascii_case("srt") || e.eq_ignore_ascii_case("txt"))
            {
                continue;
            }
            let mut bytes = Vec::new();
            loop {
                if stop.load(Ordering::Relaxed) {
                    return Err("Zaustavljeno.".into());
                }
                // Biblioteci dajemo samo raspoloživi prostor bafera.
                let n = unsafe { archive_read_data(raw, buf.as_mut_ptr(), buf.len()) };
                if n < 0 {
                    return Err(reader.error());
                }
                if n == 0 {
                    break;
                }
                let n = n as usize;
                budget.bytes = budget
                    .bytes
                    .checked_sub(n)
                    .ok_or("Raspakovani sadržaj prelazi 256 MB.")?;
                if bytes.len() + n > encoding::MAX_FILE_BYTES as usize {
                    return Err(format!("{leaf} prelazi 50 MB."));
                }
                bytes.extend_from_slice(&buf[..n]);
            }
            if nested {
                walk(&bytes, depth + 1, budget, stop, visitor)?;
            } else {
                let encoding = encoding::detect(&bytes);
                let text = encoding::decode_as(&bytes, encoding);
                visitor(leaf, Document { text, encoding })?;
                budget.files += 1;
            }
        }
        Ok(())
    }
}
