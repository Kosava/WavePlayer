//! Dodaci su folderi sa fajlom `plugin.json` i spiskom reči. Ne izvršavaju nikakav kod.

use crate::{dictionary::Database, encoding, lexemes, storage::Paths, subtitles::Format};
use serde::Deserialize;
use std::{fs, path::{Path, PathBuf}};

#[derive(Debug, Clone, Deserialize)]
pub struct Manifest {
    pub id: String,
    pub name: String,
    #[serde(default)]
    pub version: String,
    #[serde(default)]
    pub description: String,
    /// Nazivi strana, npr. „Srpski” i „Engleski”.
    pub left: String,
    pub right: String,
    /// `.tsv` (levo, tabulator, desno) ili `.lex`.
    pub words: String,
    #[serde(default)]
    pub blacklist: Vec<String>,
    /// Dodatni nastavci fajlova koje program sme da otvori.
    #[serde(default)]
    pub extensions: Vec<String>,
    /// Kako se ti fajlovi čitaju: `text` ili `subtitles`.
    #[serde(default)]
    pub input: String,
}

impl Manifest {
    pub fn format(&self) -> Format {
        if self.input == "subtitles" { Format::Subtitles } else { Format::Text }
    }

    fn check(&self) -> Result<(), String> {
        let valid = |c: char| c.is_ascii_lowercase() || c.is_ascii_digit() || c == '-' || c == '_';
        if self.id.is_empty() || !self.id.chars().all(valid) {
            return Err("polje id sme da ima samo mala slova a-z, cifre, - i _".into());
        }
        if ["leksika", "dijalekat", "pismo"].contains(&self.id.as_str()) {
            return Err(format!("id „{}” je zauzet", self.id));
        }
        if self.name.trim().is_empty() || self.left.trim().is_empty() || self.right.trim().is_empty() {
            return Err("polja name, left i right su obavezna".into());
        }
        if Path::new(&self.words).file_name().map(|f| f.to_string_lossy() != self.words).unwrap_or(true) {
            return Err("polje words mora biti ime fajla u istom folderu".into());
        }
        Ok(())
    }
}

#[derive(Debug, Clone)]
pub struct Plugin {
    pub manifest: Manifest,
    pub path: PathBuf,
}

pub fn dir(paths: &Paths) -> PathBuf {
    paths.data.join("dodaci")
}

impl Plugin {
    pub fn open(path: &Path) -> Result<Self, String> {
        let json = fs::read_to_string(path.join("plugin.json")).map_err(|e| format!("plugin.json: {e}"))?;
        let manifest: Manifest = serde_json::from_str(&json).map_err(|e| format!("plugin.json: {e}"))?;
        manifest.check()?;
        Ok(Self { manifest, path: path.into() })
    }

    pub fn load(&self) -> Result<Database, String> {
        let m = &self.manifest;
        let doc = encoding::Document::read(&self.path.join(&m.words), None).map_err(|e| format!("{}: {e}", m.words))?;
        let pairs = if m.words.ends_with(".lex") {
            lexemes::expand(&doc.text)?
        } else {
            lexemes::read_tsv(&doc.text).map_err(|e| format!("{}, {e}", m.words))?
        };
        Ok(Database::new(&m.id, &m.name, &m.left, &m.right, pairs).with_blacklist(m.blacklist.iter().map(String::as_str)))
    }
}

/// Svi ispravni dodaci, po imenu. Neispravni se preskaču uz upozorenje.
pub fn discover(dir: &Path) -> (Vec<Plugin>, Vec<String>) {
    let mut found: Vec<Plugin> = Vec::new();
    let mut warnings = Vec::new();
    let Ok(entries) = fs::read_dir(dir) else { return (found, warnings) };
    let mut folders: Vec<PathBuf> = entries.flatten().map(|e| e.path()).filter(|p| p.is_dir()).collect();
    folders.sort();
    for path in folders {
        match Plugin::open(&path) {
            Ok(p) if found.iter().any(|f| f.manifest.id == p.manifest.id) => {
                warnings.push(format!("Dodatak {}: id „{}” već postoji", path.display(), p.manifest.id))
            }
            Ok(p) => found.push(p),
            Err(e) => warnings.push(format!("Dodatak {}: {e}", path.display())),
        }
    }
    (found, warnings)
}

/// Kopira dodatak u folder programa. Kopiraju se samo `plugin.json` i spisak reči.
pub fn install(source: &Path, dir: &Path) -> Result<Plugin, String> {
    let plugin = Plugin::open(source)?;
    plugin.load()?;
    let target = dir.join(&plugin.manifest.id);
    if target.exists() {
        return Err(format!("Dodatak „{}” je već instaliran.", plugin.manifest.name));
    }
    let copy = || -> std::io::Result<()> {
        fs::create_dir_all(&target)?;
        for f in ["plugin.json", &plugin.manifest.words] {
            fs::copy(source.join(f), target.join(f))?;
        }
        Ok(())
    };
    copy().map_err(|e| {
        let _ = fs::remove_dir_all(&target);
        format!("Kopiranje nije uspelo: {e}")
    })?;
    Plugin::open(&target)
}

pub fn uninstall(id: &str, dir: &Path) -> Result<(), String> {
    let (found, _) = discover(dir);
    let p = found.iter().find(|p| p.manifest.id == id).ok_or("Dodatak nije pronađen")?;
    fs::remove_dir_all(&p.path).map_err(|e| e.to_string())
}
