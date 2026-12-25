//! Putanje i bezbedno pisanje fajlova.

use serde::{de::DeserializeOwned, Serialize};
use std::{env, fs, io, io::Write, path::{Path, PathBuf}};

#[derive(Debug, Clone)]
pub struct Paths {
    pub config: PathBuf,
    pub data: PathBuf,
}

impl Paths {
    /// `JEZICAR_HOME` menja obe lokacije, što je korisno za probu i prenosivu instalaciju.
    pub fn system() -> Self {
        if let Some(home) = env::var_os("JEZICAR_HOME").filter(|v| !v.is_empty()) {
            return Self::at(Path::new(&home));
        }
        let var = |k: &str| env::var_os(k).filter(|v| !v.is_empty()).map(PathBuf::from);
        let home = var("HOME").or_else(|| var("USERPROFILE")).unwrap_or_else(|| PathBuf::from("."));
        if cfg!(windows) {
            let base = var("APPDATA").unwrap_or(home).join("Jezicar");
            Self { config: base.clone(), data: base }
        } else if cfg!(target_os = "macos") {
            let base = home.join("Library/Application Support/Jezicar");
            Self { config: base.clone(), data: base }
        } else {
            Self {
                config: var("XDG_CONFIG_HOME").unwrap_or_else(|| home.join(".config")).join("jezicar"),
                data: var("XDG_DATA_HOME").unwrap_or_else(|| home.join(".local/share")).join("jezicar"),
            }
        }
    }

    pub fn at(root: &Path) -> Self {
        Self { config: root.join("config"), data: root.join("data") }
    }
}

/// Piše u privremeni fajl pa ga preimenuje. Ako bilo šta ne uspe, stari fajl ostaje ceo.
pub fn write_atomic(path: &Path, bytes: &[u8]) -> io::Result<()> {
    // Kroz simboličku vezu se menja pravi fajl, a ne sama veza.
    let path = &fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf());
    let dir = path.parent().filter(|p| !p.as_os_str().is_empty()).unwrap_or(Path::new("."));
    fs::create_dir_all(dir)?;
    let name = path.file_name().ok_or_else(|| io::Error::new(io::ErrorKind::InvalidInput, "nema imena fajla"))?;
    let tmp = dir.join(format!(".{}.{}.tmp", name.to_string_lossy(), std::process::id()));
    let result = (|| {
        let mut f = fs::File::create(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
        if let Ok(meta) = fs::metadata(path) {
            let _ = fs::set_permissions(&tmp, meta.permissions());
        }
        fs::rename(&tmp, path)
    })();
    if result.is_err() {
        let _ = fs::remove_file(&tmp);
    }
    result
}

pub fn save_json<T: Serialize>(path: &Path, value: &T) -> io::Result<()> {
    write_atomic(path, &serde_json::to_vec_pretty(value)?)
}

/// Ako fajl ne postoji, vraća podrazumevanu vrednost. Oštećen fajl se ne briše, nego
/// preimenuje u `*.osteceno`, a poruka se vraća da bi je korisnik video.
pub fn load_json<T: DeserializeOwned + Default>(path: &Path) -> (T, Option<String>) {
    let bytes = match fs::read(path) {
        Ok(b) => b,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return (T::default(), None),
        Err(e) => return (T::default(), Some(format!("{}: {e}", path.display()))),
    };
    match serde_json::from_slice(&bytes) {
        Ok(v) => (v, None),
        Err(e) => {
            let kept = path.with_extension("osteceno");
            let _ = fs::rename(path, &kept);
            (T::default(), Some(format!("Fajl {} nije ispravan ({e}). Sačuvan je kao {}.", path.display(), kept.display())))
        }
    }
}
