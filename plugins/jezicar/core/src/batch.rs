//! Čitanje, konverzija i snimanje fajlova. Original se nikad ne prepisuje.

use crate::{encoding, engine::Stats, settings::Settings, storage, Document, Encoding, Engine};
use std::path::{Path, PathBuf};

#[derive(Debug)]
pub struct Report {
    pub target: PathBuf,
    pub encoding: Encoding,
    /// Tekst nije stao u traženi enkoding, pa je snimljen kao UTF-8.
    pub fell_back: bool,
    pub stats: Stats,
}

/// Priprema bajtove za snimanje po pravilima iz podešavanja.
pub fn encode_for_saving(text: &str, original: Encoding, s: &Settings) -> Result<(Vec<u8>, Encoding, bool), String> {
    let wanted = s.output_encoding.unwrap_or(original);
    match encoding::encode(text, wanted) {
        Ok(bytes) => Ok((bytes, wanted, false)),
        Err(_) if s.fallback_utf8 => Ok((
            encoding::encode(text, Encoding::Utf8).map_err(|e| e.to_string())?,
            Encoding::Utf8,
            true,
        )),
        Err(e) => Err(e.to_string()),
    }
}

/// Slobodno ime u izlaznom folderu: `film.srt`, pa `film_konvertovano.srt`, pa `film_konvertovano_2.srt`.
pub fn target_path(source: &Path, out_dir: Option<&Path>, suffix: &str) -> PathBuf {
    let dir = out_dir.or(source.parent()).unwrap_or(Path::new("."));
    let stem = source.file_stem().unwrap_or_default().to_string_lossy();
    let ext = source
        .extension()
        .map(|e| format!(".{}", e.to_string_lossy()))
        .unwrap_or_default();
    let suffix = if suffix.trim().is_empty() || suffix.contains(['/', '\\']) {
        "_konvertovano"
    } else {
        suffix
    };
    let same = dir.join(format!("{stem}{ext}"));
    if out_dir.is_some() && !same.exists() {
        return same;
    }
    let mut n = 1;
    loop {
        let extra = if n == 1 { String::new() } else { format!("_{n}") };
        let p = dir.join(format!("{stem}{suffix}{extra}{ext}"));
        if !p.exists() {
            return p;
        }
        n += 1;
    }
}

pub fn convert_file(
    engine: &Engine,
    settings: &Settings,
    source: &Path,
    out_dir: Option<&Path>,
) -> Result<Report, String> {
    let doc = Document::read(source, None).map_err(|e| e.to_string())?;
    let out = engine.run(&doc.text, engine.format_of(source), &settings.active_steps())?;
    let (bytes, encoding, fell_back) = encode_for_saving(&out.text, doc.encoding, settings)?;
    let target = target_path(source, out_dir, &settings.batch_suffix);
    storage::write_atomic(&target, &bytes).map_err(|e| e.to_string())?;
    Ok(Report {
        target,
        encoding,
        fell_back,
        stats: out.stats,
    })
}

pub struct ArchiveReport {
    pub target: PathBuf,
    pub count: usize,
    pub replaced: usize,
    pub fallback: usize,
}

/// Svaka arhiva dobija svoj nov folder. Redni broj razdvaja istoimene titlove.
pub fn convert_archive(
    engine: &Engine,
    settings: &Settings,
    source: &Path,
    out_dir: Option<&Path>,
    stop: &std::sync::atomic::AtomicBool,
) -> Result<ArchiveReport, String> {
    use std::{fs, io::Write};
    let stem = source.file_stem().ok_or("Nedostaje naziv arhive.")?.to_string_lossy();
    let dir = out_dir.or(source.parent()).unwrap_or(Path::new("."));
    let mut suffix = settings.batch_suffix.as_str();
    if suffix.trim().is_empty() || suffix.contains(['/', '\\']) {
        suffix = "_konvertovano";
    }
    let mut index = 1;
    let target = loop {
        let extra = if index == 1 { String::new() } else { format!("_{index}") };
        let path = dir.join(format!("{stem}{suffix}{extra}"));
        match fs::create_dir(&path) {
            Ok(()) => break path,
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => index += 1,
            Err(e) => return Err(e.to_string()),
        }
    };
    let mut written = Vec::new();
    let mut replaced = 0;
    let mut fallback = 0;
    let ids = settings.active_steps();
    let result = crate::archive::visit(source, stop, &mut |name, doc| {
        let format = engine.format_of(Path::new(name));
        let out = engine.run(&doc.text, format, &ids)?;
        let (bytes, _, used_utf8) = encode_for_saving(&out.text, doc.encoding, settings)?;
        let leaf = name.replace(char::is_control, "_");
        let path = target.join(format!("{:04}-{leaf}", written.len() + 1));
        let mut file = fs::File::create_new(&path).map_err(|e| e.to_string())?;
        written.push(path);
        file.write_all(&bytes).map_err(|e| e.to_string())?;
        replaced += out.stats.replaced;
        fallback += usize::from(used_utf8);
        Ok(())
    });
    match result {
        Ok(count) => Ok(ArchiveReport {
            target,
            count,
            replaced,
            fallback,
        }),
        Err(e) => {
            for path in written {
                let _ = fs::remove_file(path);
            }
            let _ = fs::remove_dir(target);
            Err(e)
        }
    }
}
