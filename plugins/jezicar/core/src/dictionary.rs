//! Baza reči: ugrađeni parovi, korisničke izmene i blacklista.
//!
//! Ugrađeni deo se nikad ne menja. Izmene korisnika su u posebnom fajlu, pa ih
//! nadogradnja programa ne briše.

use crate::{lexemes::{Entry, Pair}, storage};
use serde::{Deserialize, Serialize};
use std::{collections::{BTreeSet, HashMap, HashSet}, io, path::{Path, PathBuf}};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Direction {
    LeftToRight,
    RightToLeft,
}

#[derive(Debug, Default, Clone, Serialize, Deserialize)]
#[serde(default)]
struct UserLayer {
    added: Vec<Pair>,
    removed: Vec<Pair>,
    blacklist_added: BTreeSet<String>,
    blacklist_removed: BTreeSet<String>,
}

#[derive(Debug, Default, Clone)]
struct Index {
    map: HashMap<String, Vec<String>>,
    max_words: usize,
}

impl Index {
    fn build<'a>(base: impl Iterator<Item = (&'a str, &'a str)>, user: impl Iterator<Item = (&'a str, &'a str)>) -> Self {
        let mut index = Index { map: HashMap::new(), max_words: 1 };
        for (k, v) in base {
            index.push(k, v);
        }
        // Reč koju je uneo korisnik potpuno zamenjuje ugrađene prevode te reči.
        let mut replaced = HashSet::new();
        for (k, v) in user {
            let key = search_key(k);
            if replaced.insert(key.clone()) {
                index.map.remove(&key);
            }
            index.push(k, v);
        }
        index
    }

    fn push(&mut self, key: &str, value: &str) {
        self.max_words = self.max_words.max(key.split(' ').count());
        let options = self.map.entry(search_key(key)).or_default();
        if !options.iter().any(|o| o.to_lowercase() == value.to_lowercase()) {
            options.push(value.to_owned());
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Row {
    pub left: String,
    pub right: String,
    pub user: bool,
}

#[derive(Debug, Clone)]
pub struct Database {
    pub id: String,
    pub name: String,
    pub left: String,
    pub right: String,
    base: Vec<Entry>,
    base_blacklist: BTreeSet<String>,
    /// Redosled mogućih prevoda za dvosmislene reči sa desne strane.
    preferred: HashMap<String, Vec<String>>,
    user: UserLayer,
    user_file: PathBuf,
    forward: Index,
    backward: Index,
}

impl Database {
    pub fn new(id: &str, name: &str, left: &str, right: &str, base: Vec<Entry>) -> Self {
        let mut db = Self {
            id: id.into(),
            name: name.into(),
            left: left.into(),
            right: right.into(),
            base,
            base_blacklist: BTreeSet::new(),
            preferred: HashMap::new(),
            user: UserLayer::default(),
            user_file: PathBuf::new(),
            forward: Index::default(),
            backward: Index::default(),
        };
        db.rebuild();
        db
    }

    pub fn with_blacklist<'a>(mut self, words: impl IntoIterator<Item = &'a str>) -> Self {
        self.base_blacklist = words.into_iter().map(|w| w.trim().to_lowercase()).filter(|w| !w.is_empty()).collect();
        self
    }

    /// Čita redove oblika `reč: prvi, drugi`.
    pub fn with_preferred(mut self, source: &str) -> Self {
        for line in source.lines().map(|l| l.split('#').next().unwrap_or("").trim()) {
            if let Some((word, options)) = line.split_once(':') {
                let options = options.split(',').map(|o| o.trim().to_owned()).filter(|o| !o.is_empty()).collect();
                self.preferred.insert(word.trim().to_lowercase(), options);
            }
        }
        self.rebuild();
        self
    }

    /// Učitava korisničke izmene iz `dir/<id>.json`.
    pub fn load_user(&mut self, dir: &Path) -> Option<String> {
        self.user_file = dir.join(format!("{}.json", self.id));
        let (user, warning) = storage::load_json(&self.user_file);
        self.user = user;
        self.rebuild();
        warning
    }

    fn rebuild(&mut self) {
        let removed: HashSet<&Pair> = self.user.removed.iter().collect();
        let base: Vec<&Entry> = self.base.iter().filter(|e| !removed.contains(&e.pair)).collect();
        // Ugrađene baze čuvaju latinicu, a pismo rezultata prati tekst. Kod dodataka
        // ćirilica može biti drugi jezik, pa njihovi prevodi ostaju kako su upisani.
        let latin = matches!(self.id.as_str(), "leksika" | "dijalekat");
        let script = |s: &str| if latin { latin_words(s) } else { s.to_owned() };
        let added: Vec<Pair> = self.user.added.iter().map(|p| (script(&p.0), script(&p.1))).collect();
        self.forward =
            Index::build(base.iter().map(|e| (&*e.pair.0, &*e.pair.1)), added.iter().map(|p| (&*p.0, &*p.1)));
        self.backward =
            Index::build(base.iter().filter(|e| !e.one_way).map(|e| (&*e.pair.1, &*e.pair.0)), added.iter().map(|p| (&*p.1, &*p.0)));
        let by_user: HashSet<String> = added.iter().map(|p| search_key(&p.1)).collect();
        for (word, options) in &self.preferred {
            // Ako je korisnik obrisao sve parove te reči, ni pravilo o redosledu ne važi.
            if !by_user.contains(word) && self.backward.map.contains_key(word) {
                self.backward.map.insert(word.clone(), options.clone());
            }
        }
    }

    fn save(&self) -> io::Result<()> {
        if self.user_file.as_os_str().is_empty() {
            return Ok(());
        }
        storage::save_json(&self.user_file, &self.user)
    }

    /// Menja korisnički sloj. Ako snimanje ne uspe, izmena se poništava.
    fn change(&mut self, edit: impl FnOnce(&mut UserLayer)) -> Result<(), String> {
        let before = self.user.clone();
        edit(&mut self.user);
        if let Err(e) = self.save() {
            self.user = before;
            return Err(format!("Snimanje rečnika nije uspelo: {e}"));
        }
        self.rebuild();
        Ok(())
    }

    /// Mogući prevodi. Ključ mora biti malim slovima.
    pub fn lookup(&self, key: &str, dir: Direction) -> Option<&[String]> {
        self.index(dir).map.get(key).map(Vec::as_slice)
    }

    pub fn max_words(&self, dir: Direction) -> usize {
        self.index(dir).max_words
    }

    fn index(&self, dir: Direction) -> &Index {
        match dir {
            Direction::LeftToRight => &self.forward,
            Direction::RightToLeft => &self.backward,
        }
    }

    pub fn has_pairs(&self) -> bool {
        !self.left.is_empty()
    }

    pub fn len(&self) -> usize {
        self.forward.map.len()
    }

    pub fn is_empty(&self) -> bool {
        self.forward.map.is_empty()
    }

    pub fn add(&mut self, left: &str, right: &str) -> Result<(), String> {
        let (left, right) = (clean(left)?, clean(right)?);
        let pair = (left, right);
        if self.user.added.contains(&pair) {
            return Err("Taj par već postoji.".into());
        }
        self.change(|u| {
            u.removed.retain(|p| p != &pair);
            u.added.push(pair);
        })
    }

    pub fn remove(&mut self, left: &str, right: &str) -> Result<(), String> {
        let pair = (left.to_owned(), right.to_owned());
        let in_base = self.base.iter().any(|e| e.pair == pair);
        self.change(|u| {
            u.added.retain(|p| p != &pair);
            if in_base && !u.removed.contains(&pair) {
                u.removed.push(pair);
            }
        })
    }

    /// Prvo korisnički parovi, zatim ugrađeni. Vraća redove i ukupan broj pogodaka.
    pub fn search(&self, query: &str, limit: usize) -> (Vec<Row>, usize) {
        let q = query.trim().to_lowercase();
        let hit = |p: &&Pair| q.is_empty() || p.0.to_lowercase().contains(&q) || p.1.to_lowercase().contains(&q);
        let removed: HashSet<&Pair> = self.user.removed.iter().chain(&self.user.added).collect();
        let mut seen = HashSet::new();
        let all = (self.user.added.iter().map(|p| (p, true)))
            .chain(self.base.iter().map(|e| &e.pair).filter(|p| !removed.contains(p)).map(|p| (p, false)))
            .filter(|(p, _)| hit(p) && seen.insert(*p));
        let mut rows: Vec<Row> =
            all.map(|(p, user)| Row { left: p.0.clone(), right: p.1.clone(), user }).collect();
        // Tačan pogodak na vrh, pa reči koje počinju traženim.
        rows.sort_by_key(|r| {
            let (l, d) = (r.left.to_lowercase(), r.right.to_lowercase());
            (!r.user, if l == q || d == q { 0 } else if l.starts_with(&q) || d.starts_with(&q) { 1 } else { 2 })
        });
        let total = rows.len();
        rows.truncate(limit);
        (rows, total)
    }

    pub fn is_blacklisted(&self, lower: &str) -> bool {
        self.user.blacklist_added.contains(lower)
            || (self.base_blacklist.contains(lower) && !self.user.blacklist_removed.contains(lower))
    }

    pub fn blacklist(&self) -> Vec<String> {
        let mut words: BTreeSet<&String> = self.base_blacklist.difference(&self.user.blacklist_removed).collect();
        words.extend(&self.user.blacklist_added);
        words.into_iter().cloned().collect()
    }

    pub fn blacklist_add(&mut self, word: &str) -> Result<(), String> {
        let word = clean(word)?.to_lowercase();
        if word.contains(|c: char| !c.is_alphabetic()) {
            return Err("Blacklista prima pojedinačne reči, bez razmaka i znakova.".into());
        }
        // Blacklista se čuva latinicom, da važi za oba pisma.
        let word = crate::script::to_latin(&word).unwrap_or(word);
        if self.is_blacklisted(&word) {
            return Err("Reč je već na blacklisti.".into());
        }
        self.change(|u| {
            u.blacklist_removed.remove(&word);
            u.blacklist_added.insert(word);
        })
    }

    pub fn blacklist_remove(&mut self, word: &str) -> Result<(), String> {
        let in_base = self.base_blacklist.contains(word);
        self.change(|u| {
            u.blacklist_added.remove(word);
            if in_base {
                u.blacklist_removed.insert(word.to_owned());
            }
        })
    }
}

/// Prebacuje reč po reč; reči koje nisu na srpskoj ćirilici ostaju iste.
fn latin_words(text: &str) -> String {
    text.split(' ')
        .map(|w| crate::script::to_latin(w).unwrap_or_else(|| w.to_owned()))
        .collect::<Vec<_>>()
        .join(" ")
}

/// Tekst se uvek traži latinicom i malim slovima, pa i ključevi moraju biti takvi.
fn search_key(text: &str) -> String {
    latin_words(text).to_lowercase()
}

fn clean(word: &str) -> Result<String, String> {
    let word = word.split_whitespace().collect::<Vec<_>>().join(" ");
    if word.is_empty() {
        return Err("Popuni polje.".into());
    }
    if word.chars().count() > 200 {
        return Err("Unos je predugačak.".into());
    }
    Ok(word)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn db() -> Database {
        Database::new("t", "T", "a", "b", crate::lexemes::expand("= lijep | lep\n= zrak | vazduh").unwrap())
    }

    #[test]
    fn user_word_wins_and_survives_reload() {
        let dir = std::env::temp_dir().join(format!("jezicar-db-{}", std::process::id()));
        let mut d = db();
        assert!(d.load_user(&dir).is_none());
        d.add("lijep", "krasan").unwrap();
        d.add("Beč", "Vijena").unwrap();
        d.remove("zrak", "vazduh").unwrap();
        d.blacklist_add("Онлајн").unwrap();

        let mut again = db();
        again.load_user(&dir);
        assert_eq!(again.lookup("lijep", Direction::LeftToRight).unwrap(), ["krasan"]);
        assert_eq!(again.lookup("beč", Direction::LeftToRight).unwrap(), ["Vijena"]);
        assert!(again.lookup("zrak", Direction::LeftToRight).is_none());
        assert!(again.lookup("vazduh", Direction::RightToLeft).is_none());
        assert!(again.is_blacklisted("onlajn"));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn plugin_translations_keep_their_script() {
        let mut d = db();
        d.add("кућа", "дом").unwrap();
        assert_eq!(d.lookup("kuća", Direction::LeftToRight).unwrap(), ["дом"]);
        assert_eq!(d.lookup("dom", Direction::RightToLeft).unwrap(), ["кућа"]);
    }

    #[test]
    fn rejects_bad_input() {
        assert!(db().add(" ", "x").is_err());
        assert!(db().blacklist_add("dve reči").is_err());
    }
}
