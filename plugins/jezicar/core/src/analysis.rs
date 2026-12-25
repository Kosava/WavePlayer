//! Kandidati za ručnu proveru. Odsustvo iz baze zamena nije dokaz greške.
use crate::{
    dictionary::Direction,
    engine::{latin_lower, sentence_start},
    script, subtitles,
    tokens::{tokenize, Kind},
    Engine, Format,
};
use std::{
    collections::{BTreeSet, HashMap, HashSet},
    path::Path,
    sync::{
        atomic::{AtomicBool, Ordering},
        LazyLock,
    },
};

/// Reči koje su iste u oba jezika, prikupljene iz pregledanih titlova.
static COMMON: LazyLock<HashSet<&str>> =
    LazyLock::new(|| include_str!("../data/obicne.txt").lines().filter(|l| !l.starts_with('#')).collect());

/// Koje se reči prikazuju u pregledu.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Show {
    Suggested,
    WithoutNames,
    All,
}

#[derive(Clone, Debug)]
pub struct Candidate {
    pub word: String,
    pub count: usize,
    pub example: String,
    pub source: String,
    /// Liči na hrvatski ili ijekavski oblik.
    pub suggested: bool,
    /// U sredini rečenice uvek počinje velikim slovom.
    pub name: bool,
    /// Ponuđena zamena, samo kad je dobijena reč već poznata.
    pub guess: String,
}

#[derive(Default)]
pub struct Analysis {
    words: HashMap<String, Candidate>,
    accepted: BTreeSet<String>,
    /// Reči viđene bar jednom malim slovom, pa nisu imena.
    lowercase: HashSet<String>,
    pub limited: bool,
}

const HINTS: &str = "vje bje pje mje rje tje dje sje cje ljep ljek tjed uvjet zračno glazb izvješ sudjel računalo računala iznimk iznimn tisuć sveuč obitelj \
    povij predsjed kemi milijun tisk surad zlorab zlouporab protu teljic opskrb tvornic kolodvor zrakoplov \
    izira ficira juira endira";
/// Zajednički delovi u kojima „je” i „ije” nisu jat.
const SHARED: &str = "nijed ijedn hijeroglif vijetnam ubije pije dobije krije bije karijer karjer klijen higijen pacijent objekt objek subjek premijer \
    barijer interijer eksterijer sovjet objedin objašnj objav hijerarh orijent orijen audijenc arijev obijest razvijen razvije dolije sjedinj \
    prijem predjel odjel odje podje objes prijest fijesk sijena sijeda alkem \
    iziriti analiz signaliz falsific obračun sjeb perje prijateljic učiteljic pritis potis otisk natisk protum mojsije";
fn has(list: &str, word: &str) -> bool {
    list.split_whitespace().any(|part| word.contains(part))
}

fn possible_variant(word: &str) -> bool {
    // „starijeg”, „Mojsijeva” i „morfijem” nisu ijekavski oblici.
    let ending = ["ije", "ijeg", "ijega", "ijem", "ijemu"].iter().any(|e| word.ends_with(e));
    let possessive = word.contains("ijev") && !has("odijev lijev dijev sijev zijev pijev grijev smijev", word);
    let jat = word.contains("ije") && !ending && !possessive;
    (jat || has(HINTS, word)) && !has(SHARED, word)
}

/// Ekavski oblik, ako je takva reč već poznata.
fn guess(engine: &Engine, word: &str) -> String {
    let options = [word.replace("ije", "e"), word.replace("ije", "e").replace("je", "e"), word.replace("je", "e")];
    let known = |w: &str| COMMON.contains(w) || engine.database("dijalekat").is_some_and(|db| db.lookup(w, Direction::RightToLeft).is_some());
    options.into_iter().find(|w| w != word && known(w)).unwrap_or_default()
}

/// Baza u koju spada nova zamena: jat ide u dijalekat, a druga reč u leksiku.
pub fn database_for(left: &str, right: &str) -> &'static str {
    let plain = |s: &str| latin_lower(s.trim()).replace("ije", "e").replace("je", "e");
    if plain(left) == plain(right) { "dijalekat" } else { "leksika" }
}

/// Reči za koje je korisnik potvrdio da ostaju iste.
pub fn load_accepted(path: &Path) -> (BTreeSet<String>, Option<String>) {
    crate::storage::load_json(path)
}

impl Analysis {
    pub fn new(accepted: BTreeSet<String>) -> Self {
        Self { accepted, ..Self::default() }
    }

    pub fn scan(
        &mut self,
        engine: &Engine,
        text: &str,
        format: Format,
        source: &str,
        stop: &AtomicBool,
    ) -> Result<(), String> {
        let dbs: Vec<_> = ["dijalekat", "leksika"]
            .iter()
            .filter_map(|id| engine.database(id))
            .collect();
        let normalized = script::compose(text);
        let lines: Vec<_> = normalized.split_inclusive('\n').collect();
        let flags = subtitles::text_lines(&lines, format);
        let mut i = 0;
        while i < lines.len() {
            if stop.load(Ordering::Relaxed) {
                return Err("Zaustavljeno.".into());
            }
            if !flags[i] || lines[i].trim().is_empty() {
                i += 1;
                continue;
            }
            let start = i;
            i += 1;
            while format == Format::Subtitles && i < lines.len() && flags[i] && !lines[i].trim().is_empty() {
                i += 1;
            }
            let block = lines[start..i].concat();
            let tokens = tokenize(&block);
            let mut covered = 0;
            for (j, t) in tokens.iter().enumerate() {
                if j < covered || t.kind != Kind::Word {
                    continue;
                }
                if stop.load(Ordering::Relaxed) {
                    return Err("Zaustavljeno.".into());
                }
                let word = latin_lower(t.text);
                if dbs.iter().any(|db| db.is_blacklisted(&word)) {
                    continue;
                }
                for db in &dbs {
                    let mut phrase = word.clone();
                    for (k, p) in tokens[j + 1..]
                        .chunks_exact(2)
                        .take(db.max_words(Direction::LeftToRight).saturating_sub(1))
                        .enumerate()
                    {
                        if !p[0].text.trim().is_empty() || p[1].kind != Kind::Word {
                            break;
                        }
                        phrase.push(' ');
                        phrase.push_str(&latin_lower(p[1].text));
                        if db.lookup(&phrase, Direction::LeftToRight).is_some() {
                            covered = covered.max(j + 3 + 2 * k);
                        }
                    }
                }
                if j < covered || !(4..=48).contains(&word.chars().count()) || t.text.chars().all(char::is_uppercase) {
                    continue;
                }
                let capital = t.text.starts_with(char::is_uppercase);
                let inside = capital && !sentence_start(&tokens, j);
                if let Some(row) = self.words.get_mut(&word) {
                    row.count += 1;
                    if !capital {
                        self.lowercase.insert(word);
                    } else if inside {
                        row.name = true;
                    }
                    continue;
                }
                if self.accepted.contains(&word) || COMMON.contains(word.as_str()) {
                    continue;
                }
                if dbs.iter().any(|db| {
                    db.lookup(&word, Direction::LeftToRight).is_some()
                        || db.lookup(&word, Direction::RightToLeft).is_some()
                }) {
                    continue;
                }
                // Opšta pravila menjaju i oblike kojih nema u bazi („prodrijeću”).
                if engine.run(&word, Format::Text, &["hr_sr".into(), "ije_eka".into()]).is_ok_and(|o| o.text != word) {
                    continue;
                }
                if self.words.len() >= 50000 {
                    self.limited = true;
                    continue;
                }
                let offset = t.text.as_ptr() as usize - block.as_ptr() as usize;
                let context = &block[..offset];
                let begin = context.char_indices().rev().nth(48).map_or(0, |(n, _)| n);
                let example = block[begin..]
                    .chars()
                    .take(140)
                    .collect::<String>()
                    .replace(['\r', '\n', '\t'], " ");
                if !capital {
                    self.lowercase.insert(word.clone());
                }
                let suggested = possible_variant(&word);
                self.words.insert(
                    word.clone(),
                    Candidate {
                        guess: if suggested { guess(engine, &word) } else { String::new() },
                        word,
                        count: 1,
                        example,
                        source: source.chars().take(130).collect(),
                        suggested,
                        name: inside,
                    },
                );
            }
        }
        Ok(())
    }

    pub fn finish(self) -> Vec<Candidate> {
        let lowercase = self.lowercase;
        let mut words: Vec<_> = self.words.into_values().collect();
        for row in &mut words {
            row.name &= !row.suggested && !lowercase.contains(&row.word);
        }
        words.sort_unstable_by(|a, b| {
            b.suggested
                .cmp(&a.suggested)
                .then(a.name.cmp(&b.name))
                .then(b.count.cmp(&a.count))
                .then(a.word.cmp(&b.word))
        });
        words
    }
}

impl Candidate {
    pub fn matches(&self, query: &str, show: Show) -> bool {
        let visible = match show {
            Show::Suggested => self.suggested,
            Show::WithoutNames => !self.name,
            Show::All => true,
        };
        visible && self.word.contains(query)
    }
}

/// Tabela se otvara u programima za rad sa tabelama. Primer iz titla je
/// običan tekst čak i ako počinje znakom formule.
pub fn export_tsv(rows: &[Candidate], query: &str, show: Show) -> String {
    use std::fmt::Write;
    fn cell(raw: &str) -> String {
        let mut value = raw.replace(char::is_control, " ").replace('"', "”");
        if value.trim_start().starts_with(['=', '+', '-', '@']) {
            value.insert(0, '\'');
        }
        value
    }
    let mut out = String::from("Reč\tPredložena zamena\tPojavljivanja\tIstaknuta\tFajl\tPrimer\n");
    for row in rows.iter().filter(|r| r.matches(query, show)) {
        let flag = if row.suggested { "da" } else { "ne" };
        writeln!(
            out,
            "{}\t{}\t{}\t{flag}\t{}\t{}",
            cell(&row.word),
            cell(&row.guess),
            row.count,
            cell(&row.source),
            cell(&row.example)
        )
        .unwrap();
    }
    out
}
