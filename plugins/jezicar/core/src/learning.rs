//! Učenje jezika: lekcije sa karticama i ponavljanje po Lajtnerovom sistemu.

use crate::storage;
use serde::{Deserialize, Serialize};
use std::{path::{Path, PathBuf}, time::{SystemTime, UNIX_EPOCH}};

/// Broj dana do sledećeg ponavljanja, po kutiji.
const INTERVALS: [u64; 6] = [0, 1, 3, 7, 16, 35];

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Card {
    pub word: String,
    pub translation: String,
    #[serde(default)]
    pub example: String,
    #[serde(default)]
    pub note: String,
    #[serde(default)]
    pub level: usize,
    /// Dan (od 1970) od kog je kartica na redu.
    #[serde(default)]
    pub due: u64,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Lesson {
    pub name: String,
    #[serde(default)]
    pub language: String,
    #[serde(default)]
    pub cards: Vec<Card>,
}

#[derive(Debug, Default)]
pub struct Course {
    pub lessons: Vec<Lesson>,
    file: PathBuf,
}

pub fn today() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs() / 86_400).unwrap_or(0)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Answer {
    Correct,
    /// Tačno, osim kvačica i velikih slova.
    Almost,
    Wrong,
}

/// Prevod može imati više rešenja, razdvojenih zarezom ili kosom crtom.
pub fn check_answer(card: &Card, answer: &str) -> Answer {
    let plain = |s: &str| {
        s.trim().to_lowercase().replace('đ', "dj").chars().map(|c| match c {
            'č' | 'ć' => 'c', 'š' => 's', 'ž' => 'z', 'ä' => 'a', 'ö' => 'o', 'ü' => 'u', 'é' | 'è' => 'e', c => c,
        }).collect::<String>()
    };
    let options = || card.translation.split([',', '/']).map(str::trim).filter(|o| !o.is_empty());
    if options().any(|o| o == answer.trim()) {
        Answer::Correct
    } else if !answer.trim().is_empty() && options().any(|o| plain(o) == plain(answer)) {
        Answer::Almost
    } else {
        Answer::Wrong
    }
}

impl Course {
    pub fn load(file: &Path) -> (Self, Option<String>) {
        let (lessons, warning) = storage::load_json(file);
        (Self { lessons, file: file.into() }, warning)
    }

    fn change(&mut self, edit: impl FnOnce(&mut Vec<Lesson>)) -> Result<(), String> {
        let before = self.lessons.clone();
        edit(&mut self.lessons);
        storage::save_json(&self.file, &self.lessons).map_err(|e| {
            self.lessons = before;
            format!("Snimanje nije uspelo: {e}")
        })
    }

    pub fn add_lesson(&mut self, name: &str, language: &str) -> Result<(), String> {
        let name = name.trim();
        if name.is_empty() {
            return Err("Upiši naziv lekcije.".into());
        }
        if self.lessons.iter().any(|l| l.name == name) {
            return Err("Lekcija sa tim nazivom već postoji.".into());
        }
        let lesson = Lesson { name: name.into(), language: language.trim().into(), cards: vec![] };
        self.change(|l| l.push(lesson))
    }

    pub fn remove_lesson(&mut self, i: usize) -> Result<(), String> {
        self.change(|l| {
            if i < l.len() {
                l.remove(i);
            }
        })
    }

    pub fn add_card(&mut self, lesson: usize, card: Card) -> Result<(), String> {
        if card.word.trim().is_empty() || card.translation.trim().is_empty() {
            return Err("Reč i prevod su obavezni.".into());
        }
        if lesson >= self.lessons.len() {
            return Err("Prvo napravi lekciju.".into());
        }
        self.change(|l| l[lesson].cards.push(card))
    }

    pub fn remove_card(&mut self, lesson: usize, card: usize) -> Result<(), String> {
        self.change(|l| {
            if let Some(cards) = l.get_mut(lesson).map(|l| &mut l.cards).filter(|c| card < c.len()) {
                cards.remove(card);
            }
        })
    }

    /// Kartice koje su danas na redu, najslabije prve.
    pub fn due(&self, lesson: usize, today: u64) -> Vec<usize> {
        let Some(l) = self.lessons.get(lesson) else { return vec![] };
        let mut due: Vec<usize> = (0..l.cards.len()).filter(|&i| l.cards[i].due <= today).collect();
        due.sort_by_key(|&i| (l.cards[i].level, l.cards[i].due));
        due
    }

    pub fn grade(&mut self, lesson: usize, card: usize, known: bool, today: u64) -> Result<(), String> {
        self.change(|l| {
            if let Some(c) = l.get_mut(lesson).and_then(|l| l.cards.get_mut(card)) {
                c.level = if known { (c.level + 1).min(INTERVALS.len() - 1) } else { 0 };
                c.due = today + INTERVALS[c.level];
            }
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn answers() {
        let c = Card { word: "Mädchen".into(), translation: "devojčica, curica".into(), ..Default::default() };
        assert_eq!(check_answer(&c, "devojčica"), Answer::Correct);
        assert_eq!(check_answer(&c, "Devojcica"), Answer::Almost);
        assert_eq!(check_answer(&c, "dečak"), Answer::Wrong);
        assert_eq!(check_answer(&c, " "), Answer::Wrong);
    }

    #[test]
    fn spacing() {
        let dir = std::env::temp_dir().join(format!("jezicar-uci-{}", std::process::id()));
        let (mut c, _) = Course::load(&dir.join("ucenje.json"));
        c.add_lesson("Osnove", "Nemački").unwrap();
        assert!(c.add_lesson("Osnove", "").is_err());
        c.add_card(0, Card { word: "Haus".into(), translation: "kuća".into(), ..Default::default() }).unwrap();
        assert_eq!(c.due(0, 100), [0]);
        c.grade(0, 0, true, 100).unwrap();
        assert!(c.due(0, 100).is_empty());
        assert_eq!(c.due(0, 101), [0]);
        c.grade(0, 0, false, 101).unwrap();
        assert_eq!(c.due(0, 101), [0]);
        assert_eq!(Course::load(&dir.join("ucenje.json")).0.lessons, c.lessons);
        std::fs::remove_dir_all(dir).unwrap();
    }
}
