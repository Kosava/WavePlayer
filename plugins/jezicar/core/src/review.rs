//! Poređenje reči u jednom redu i korisnički predlozi bez sadržaja dokumenta.
use crate::{
    storage,
    tokens::{tokenize, Kind},
};
use std::{collections::BTreeMap, path::Path};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Change {
    pub before: String,
    pub after: String,
}

fn words(s: &str) -> Vec<&str> {
    tokenize(s)
        .into_iter()
        .filter(|t| t.kind == Kind::Word)
        .map(|t| t.text)
        .collect()
}

/// Poravnaj jednake reči tako da spajanje „radit ću” ne oboji ostatak reda.
pub fn changes(original: &str, result: &str) -> Vec<Change> {
    let a = words(original);
    let b = words(result);
    let mut out = Vec::new();
    let (mut i, mut j) = (0, 0);
    while i < a.len() || j < b.len() {
        if i < a.len() && a.get(i) == b.get(j) {
            out.push(Change {
                before: a[i].into(),
                after: b[j].into(),
            });
            i += 1;
            j += 1;
            continue;
        }
        // Lokalni prozor ograničava cenu i za redove sa hiljadama reči.
        let mut gap = None;
        for d in 1..=8 {
            for x in 0..=d {
                let y = d - x;
                if i + x < a.len() && a.get(i + x) == b.get(j + y) {
                    gap = Some((x, y));
                    break;
                }
            }
            if gap.is_some() {
                break;
            }
        }
        let (x, y) = gap.unwrap_or((usize::from(i < a.len()), usize::from(j < b.len())));
        for k in 0..x.max(y) {
            out.push(Change {
                before: if k < x {
                    a[i + k].into()
                } else {
                    String::new()
                },
                after: if k < y {
                    b[j + k].into()
                } else {
                    String::new()
                },
            });
        }
        i += x;
        j += y;
    }
    out
}

pub fn proposals(path: &Path) -> Result<BTreeMap<String, String>, String> {
    let entries = match std::fs::read_to_string(path) {
        Ok(s) => s,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(BTreeMap::new()),
        Err(e) => return Err(e.to_string()),
    };
    let mut map = BTreeMap::new();
    let mut lines = entries.lines();
    if lines.next() != Some("Izvor\tZamena") {
        return Err("Nepoznato zaglavlje fajla predloga.".into());
    }
    for line in lines {
        let (a, b) = line.split_once('\t').ok_or("Oštećen fajl predloga.")?;
        validate(a, b)?;
        map.insert(a.to_string(), b.to_string());
    }
    Ok(map)
}
fn validate(a: &str, b: &str) -> Result<(), String> {
    for s in [a, b] {
        if s.trim().is_empty()
            || s.chars().count() > 90
            || !s.starts_with(char::is_alphabetic)
            || !s
                .chars()
                .all(|c| c.is_alphabetic() || matches!(c, ' ' | '-' | '’' | '\''))
        {
            return Err("Unesi reč ili kratak izraz bez brojeva i posebnih znakova.".into());
        }
    }
    if a.to_lowercase() == b.to_lowercase() {
        return Err("Upiši drugačiju zamenu.".into());
    }
    Ok(())
}
pub fn table(map: &BTreeMap<String, String>) -> String {
    let mut s = String::from("Izvor\tZamena\n");
    for (a, b) in map {
        s.push_str(&format!("{a}\t{b}\n"));
    }
    s
}
pub fn update(path: &Path, source: &str, replacement: Option<&str>) -> Result<usize, String> {
    let mut map = proposals(path)?;
    let key = source.trim().to_lowercase();
    if let Some(value) = replacement {
        validate(&key, value.trim())?;
        map.insert(key, value.trim().to_owned());
    } else {
        map.remove(&key).ok_or("Za ovu reč nema predloga.")?;
    }
    storage::write_atomic(path, table(&map).as_bytes()).map_err(|e| e.to_string())?;
    Ok(map.len())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn align_words() {
        let d = changes(
            "<i>Radit ću</i> danas u uredu.",
            "<i>Radiću</i> danas u kancelariji.",
        );
        assert_eq!(d.len(), 5);
        assert_eq!(d[2].before, "danas");
        assert_eq!(d[2].after, "danas");
        assert_eq!(d[4].after, "kancelariji");
        assert!(changes("00:01 --> 00:02", "00:01 --> 00:02").is_empty());
    }
    #[test]
    fn proposals_without_context() {
        let p = std::env::temp_dir().join(format!("jezicar-proposals-{}.tsv", std::process::id()));
        assert_eq!(update(&p, "Kruh", Some("hleb")).unwrap(), 1);
        assert!(update(&p, "Kruh", Some("=1")).is_err());
        assert_eq!(
            table(&proposals(&p).unwrap()),
            "Izvor\tZamena\nkruh\thleb\n"
        );
        assert_eq!(update(&p, "kruh", None).unwrap(), 0);
        std::fs::remove_file(p).unwrap();
    }
}
