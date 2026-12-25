//! Izvršavanje niza transformacija nad tekstom.

use crate::{
    agreement,
    dictionary::{Database, Direction},
    lexemes, plugins, script,
    storage::Paths,
    subtitles::{self, Format},
    tokens::{tokenize, Kind, Token},
};
use std::collections::{BTreeMap, HashSet};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TransformInfo {
    pub id: String,
    pub name: String,
    /// Suprotan smer. Ne mogu biti uključeni istovremeno.
    pub opposite: String,
    pub database: String,
}

#[derive(Debug, Clone, Copy)]
enum Operation {
    Words(Direction),
    ToCyrillic,
    ToLatin,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ambiguous {
    pub word: String,
    pub used: String,
    pub options: Vec<String>,
    pub count: usize,
}

#[derive(Debug, Default, Clone)]
pub struct Stats {
    pub replaced: usize,
    pub blacklisted: usize,
    ambiguous: BTreeMap<String, Ambiguous>,
}

impl Stats {
    /// Reči kod kojih rečnik ne može sam da odluči, od najčešće.
    pub fn ambiguous(&self) -> Vec<&Ambiguous> {
        let mut all: Vec<_> = self.ambiguous.values().collect();
        all.sort_by_key(|a| std::cmp::Reverse(a.count));
        all
    }
}

#[derive(Debug, Default, Clone)]
pub struct Output {
    pub text: String,
    pub stats: Stats,
}

#[derive(Debug, Clone, Default)]
pub struct Engine {
    databases: Vec<Database>,
    transforms: Vec<(TransformInfo, Operation)>,
    /// Nastavci fajlova koje dodaju dodaci.
    pub extensions: Vec<(String, Format)>,
}

impl Engine {
    /// Samo ugrađene baze, bez korisničkih izmena i dodataka.
    pub fn builtin() -> Self {
        let read = |src| lexemes::expand(src).expect("ugrađeni leksikon mora biti ispravan");
        let mut e = Self::default();

        // Ručno pisan leksikon ima prednost; provereni spisak dopunjuje samo reči kojih u njemu nema.
        let mut dialect = read(include_str!("../data/dijalekat.lex"));
        let known: HashSet<String> = dialect.iter().map(|x| x.pair.0.clone()).collect();
        let verified = lexemes::read_tsv(include_str!("../data/dijalekat.provereno.tsv")).expect("ugrađeni spisak mora biti ispravan");
        dialect.extend(verified.into_iter().filter(|x| !known.contains(&x.pair.0)));

        e.add_dictionary(
            Database::new("leksika", "Hrvatski ⇄ Srpski", "Hrvatski", "Srpski", read(include_str!("../data/leksika.lex")))
                .with_preferred(include_str!("../data/leksika.dvosmisleno")),
            ("hr_sr", "sr_hr"),
        );
        e.add_dictionary(
            Database::new("dijalekat", "Ijekavica ⇄ Ekavica", "Ijekavica", "Ekavica", dialect)
                .with_preferred(include_str!("../data/dijalekat.dvosmisleno"))
                .with_blacklist(["baterije", "genije"]),
            ("ije_eka", "eka_ije"),
        );
        e.databases.push(Database::new("pismo", "Latinica ⇄ Ćirilica", "", "", vec![]));
        for (id, name, opposite, op) in [
            ("lat_cyr", "Latinica → Ćirilica", "cyr_lat", Operation::ToCyrillic),
            ("cyr_lat", "Ćirilica → Latinica", "lat_cyr", Operation::ToLatin),
        ] {
            let info = TransformInfo {
                id: id.into(), name: name.into(), opposite: opposite.into(), database: "pismo".into(),
            };
            e.transforms.push((info, op));
        }
        e
    }

    /// Ugrađene baze, uključeni dodaci i korisničke izmene. Vraća i upozorenja za prikaz.
    pub fn load(paths: &Paths, disabled_plugins: &[String]) -> (Self, Vec<String>) {
        let mut e = Self::builtin();
        let (found, mut warnings) = plugins::discover(&plugins::dir(paths));
        for p in found.into_iter().filter(|p| !disabled_plugins.contains(&p.manifest.id)) {
            match p.load() {
                Ok(db) => {
                    let id = db.id.clone();
                    e.extensions.extend(p.manifest.extensions.iter().map(|x| (x.to_lowercase(), p.manifest.format())));
                    e.add_dictionary(db, (&format!("{id}:napred"), &format!("{id}:nazad")));
                }
                Err(err) => warnings.push(format!("Dodatak {}: {err}", p.manifest.name)),
            }
        }
        for db in &mut e.databases {
            warnings.extend(db.load_user(&paths.data.join("recnici")));
        }
        (e, warnings)
    }

    fn add_dictionary(&mut self, db: Database, (forward, backward): (&str, &str)) {
        for (id, opposite, from, to, dir) in [
            (forward, backward, &db.left, &db.right, Direction::LeftToRight),
            (backward, forward, &db.right, &db.left, Direction::RightToLeft),
        ] {
            let info = TransformInfo {
                id: id.into(), name: format!("{from} → {to}"), opposite: opposite.into(), database: db.id.clone(),
            };
            self.transforms.push((info, Operation::Words(dir)));
        }
        self.databases.push(db);
    }

    pub fn transforms(&self) -> impl Iterator<Item = &TransformInfo> {
        self.transforms.iter().map(|t| &t.0)
    }

    pub fn databases(&self) -> &[Database] {
        &self.databases
    }

    pub fn database(&self, id: &str) -> Option<&Database> {
        self.databases.iter().find(|d| d.id == id)
    }

    pub fn database_mut(&mut self, id: &str) -> Option<&mut Database> {
        self.databases.iter_mut().find(|d| d.id == id)
    }

    pub fn format_of(&self, path: &std::path::Path) -> Format {
        let ext = path.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase();
        self.extensions.iter().find(|e| e.0 == ext).map(|e| e.1).unwrap_or_else(|| Format::from_path(path))
    }

    /// U paru hr_sr i ije_eka leksika uvek ima prednost. Broj redova u izlazu je uvek isti kao u ulazu.
    pub fn run(&self, text: &str, format: Format, ids: &[String]) -> Result<Output, String> {
        let mut steps = Vec::new();
        for id in ids {
            let (info, op) = self.transforms.iter().find(|t| &t.0.id == id).ok_or_else(|| format!("Nepoznata transformacija: {id}"))?;
            if ids.contains(&info.opposite) {
                return Err(format!("„{}” i suprotan smer ne mogu zajedno.", info.name));
            }
            let db = self.database(&info.database).ok_or("Baza nije učitana")?;
            steps.push((info.id.as_str(), db, *op));
        }

        order_steps(&mut steps, |step| step.0);

        let text = script::compose(text);
        let lines: Vec<&str> = text.split_inclusive('\n').collect();
        let mut out = Output { text: String::with_capacity(text.len() * 2), stats: Stats::default() };
        let editable = subtitles::text_lines(&lines, format);
        let mut i = 0;
        while i < lines.len() {
            let start = i;
            let line = lines[i];
            let is_text = editable[i];
            i += 1;
            if !is_text {
                out.text.push_str(line);
                continue;
            }
            // Više redova jednog titla može sadržati jedan izraz.
            if format == Format::Subtitles && !line.trim().is_empty() {
                while i < lines.len() && editable[i] && !lines[i].trim().is_empty() {
                    i += 1;
                }
            }
            let mut current = lines[start..i].concat();
            for (_, db, op) in &steps {
                current = apply(&current, db, *op, &mut out.stats);
            }
            out.text.push_str(&current);
        }
        Ok(out)
    }
}

// „Lijesu” mora stići do leksike pre nego što postane „lesu”.
// Samo ovaj par menja mesta. Pismo i dodaci zadržavaju svoje pozicije.
pub(crate) fn order_steps<T>(steps: &mut [T], id: impl Fn(&T) -> &str) {
    let eka = steps.iter().position(|s| id(s) == "ije_eka");
    let sr = steps.iter().position(|s| id(s) == "hr_sr");
    if let (Some(eka), Some(sr)) = (eka, sr) {
        if eka < sr {
            steps.swap(eka, sr);
        }
    }
}

fn apply(line: &str, db: &Database, op: Operation, stats: &mut Stats) -> String {
    let tokens = tokenize(line);
    let mut out = String::with_capacity(line.len() + 16);
    // Imenice promenjenog roda; reči posle njih se slažu kad je ceo tekst gotov.
    let mut links = Vec::new();
    let mut i = 0;
    while i < tokens.len() {
        let t = tokens[i];
        if t.kind == Kind::Fixed {
            out.push_str(t.text);
            i += 1;
            continue;
        }
        // „X-zraka” označava zračenje, a „što je 5 puta” poređenje.
        if db.id == "leksika" && matches!(op, Operation::Words(Direction::LeftToRight)) {
            let key = latin_lower(t.text);
            let radiation = key.starts_with("zrak") && i >= 2 && (matches!(tokens[i - 1].text, "-" | "‑" | "–")
                && matches!(latin_lower(tokens[i - 2].text).as_str(), "x" | "uv" | "gama" | "alfa" | "beta" | "delta")
                || tokens[i - 1].text.trim().is_empty() && agreement::light_beam(&key, &latin_lower(tokens[i - 2].text)));
            let comparison = matches!(t.text, "što" | "Što" | "ŠTO")
                && tokens.get(i + 1).is_some_and(|t| t.text.trim().is_empty())
                && tokens.get(i + 2).is_some_and(|t| t.text.eq_ignore_ascii_case("je"))
                && tokens.get(i + 3).is_some_and(|t| t.text.trim().parse::<u32>().is_ok())
                && tokens.get(i + 4).is_some_and(|t| t.text.eq_ignore_ascii_case("puta"));
            if radiation || comparison || stays(&tokens, i, &key) {
                out.push_str(t.text);
                i += 1;
                continue;
            }
        }
        if db.id == "leksika" && matches!(op, Operation::Words(Direction::LeftToRight)) {
            if let Some(new) = by_context(&tokens, i) {
                let new = match_case(t.text, new);
                let cyrillic = t.text.chars().next().is_some_and(script::is_cyrillic);
                out.push_str(&if cyrillic { script::to_cyrillic(&new).unwrap_or(new) } else { new });
                stats.replaced += 1;
                i += 1;
                continue;
            }
        }
        i += match op {
            Operation::Words(dir) => replace_words(&tokens, i, db, dir, &mut out, stats, &mut links),
            Operation::ToCyrillic | Operation::ToLatin => {
                let new = if matches!(op, Operation::ToCyrillic) { script::to_cyrillic(t.text) } else { script::to_latin(t.text) };
                match new.filter(|n| n != t.text) {
                    Some(_) if db.is_blacklisted(&latin_lower(t.text)) => {
                        stats.blacklisted += 1;
                        out.push_str(t.text);
                    }
                    Some(n) => {
                        stats.replaced += 1;
                        out.push_str(&n);
                    }
                    None => out.push_str(t.text),
                }
                1
            }
        };
    }
    for link in links.iter().rev() {
        agreement::follow(&mut out, link);
    }
    out
}

/// Reči koje su iste u oba jezika, a menjaju se samo u određenom okruženju.
fn by_context(tokens: &[Token], index: usize) -> Option<&'static str> {
    let raw = tokens[index].text;
    let key = latin_lower(raw);
    let joined = |i: usize| tokens.get(i).is_some_and(|t| t.text.trim().is_empty());
    let next = |n: usize| (0..n).all(|k| joined(index + 2 * k + 1)).then(|| tokens.get(index + 2 * n).map(|t| latin_lower(t.text))).flatten();
    let before: Vec<String> = (1..=5).map_while(|n| {
        let gap = index.checked_sub(2 * n - 1)?;
        (gap > 0 && joined(gap)).then(|| latin_lower(tokens[gap - 1].text))
    }).collect();
    let previous = before.first().map_or("", String::as_str);
    match key.as_str() {
        // „Vidio sam ju” → „video sam je”, ali „vidio ju je” i „nije ju vidio” ostaje.
        "ju" => (raw.chars().all(char::is_lowercase) && next(1).as_deref() != Some("je") && !matches!(previous, "" | "je" | "nije")).then_some("je"),
        "sekunda" => {
            let number = index.checked_sub(1).is_some_and(|i| plural_count(tokens[i].text));
            let word = matches!(previous, "pet" | "šest" | "sedam" | "osam" | "devet" | "dvanaest" | "petnaest" | "dvadeset" | "trideset" | "četrdeset" | "pedeset");
            (number || word).then_some("sekundi")
        }
        // „Minuta i 12 sekundi”, a ne „šest minuta i 47 sekundi”.
        "minuta" if sentence_start(tokens, index) => {
            let and_number = next(1).as_deref() == Some("i") && tokens.get(index + 3).is_some_and(|t| t.text.trim_start().starts_with(|c: char| c.is_ascii_digit()));
            let number = index.checked_sub(1).is_some_and(|i| tokens[i].text.trim_end().ends_with(|c: char| c.is_ascii_digit()));
            (!number && (and_number || matches!(next(1).as_deref(), Some("odmora" | "šutnje")))).then_some("minut")
        }
        "doma" => home(&before, next(1).as_deref()),
        _ => None,
    }
}

/// „Idem doma” → „idem kući”, „bio je doma” → „bio je kod kuće”. Genitiv imenice
/// dom („iz doma”, „vrata doma”) ostaje isti.
fn home(before: &[String], next: Option<&str>) -> Option<&'static str> {
    const GO: &str = " ići ide idem ideš idemo idete idu idi idite idući ić ";
    const GO_STEMS: [&str; 44] = ["otiš", "otić", "odlaz", "odlaž", "dođ", "doć", "došl", "došao", "dolaz", "vrati", "vrać", "vodi", "vodim", "odved", "odves", "odvod",
        "odvez", "odvoz", "dovest", "doved", "poš", "poć", "pođ", "polaz", "krenu", "kreće", "krećem", "stig", "stić", "stiž", "trči", "trčim", "žuri", "nosi", "ponesi", "donesi", "odnes",
        "otprati", "prati", "pošalj", "bježi", "vozi", "vozim", "poveo"];
    const BE: &str = " sam si smo ste su je nisam nisi nije nismo niste nisu bio bila bilo bili bile biti budem budeš bude budi budite budemo se \
        ostani ostanite ostao ostala ostali ostati ostajem ostaje ostajemo sjedi sjedim sjediš sjediti opet već još tek ";
    const AFTER: &str = " sam si smo ste je su ću ćeš će ćemo ćete nema imam imamo ";
    let has = |list: &str, w: &str| list.split_whitespace().any(|x| x == w);
    let previous = before.first().map_or("", String::as_str);
    if next.is_some_and(|w| matches!(w, "kulture" | "zdravlja" | "naroda" | "za" | "umirovljenika" | "armije" | "omladine" | "sindikata")) {
        return None;
    }
    if previous == "do" {
        return Some("kuće");
    }
    if previous.chars().count() > 3 && ["og", "eg", "oga", "ega"].iter().any(|e| previous.ends_with(e)) || matches!(previous, "mog" | "tog"
        | "iz" | "od" | "bez" | "kraj" | "kod" | "oko" | "blizu" | "ispred" | "iza" | "izvan" | "van" | "pored" | "pokraj" | "zbog" | "protiv" | "unutar" | "između" | "preko" | "vrata")
    {
        return None;
    }
    // Najbliži glagol odlučuje.
    for w in before {
        if has(GO, w) || w != "voditelj" && GO_STEMS.iter().any(|s| w.starts_with(s)) {
            return Some("kući");
        }
        if w.starts_with("osta") {
            return Some("kod kuće");
        }
    }
    (has(BE, previous) || before.is_empty() && next.is_some_and(|w| has(AFTER, w))).then_some("kod kuće")
}

/// Reč koja u ovom okruženju nije ona iz rečnika: „što bliže”, „van našeg grada”,
/// Van Gogh, asteroid Vesta, Steve Miller Band.
fn stays(tokens: &[Token], index: usize, key: &str) -> bool {
    let next = tokens.get(index + 2).filter(|_| tokens[index + 1].text.trim().is_empty()).map(|t| (t.text, latin_lower(t.text)));
    let previous = index.checked_sub(2).filter(|_| tokens[index - 1].text.trim().is_empty()).map(|i| latin_lower(tokens[i].text));
    let capital = |w: &str| w.starts_with(char::is_uppercase) && w.contains(char::is_lowercase);
    match key {
        // Ime fajla: „1080p.WEB.h264”.
        "web" => tokens.get(index + 1).is_some_and(|t| t.text == ".") && tokens.len() > index + 2 || index > 1 && tokens[index - 1].text == ".",
        "što" if stays_conjunction(tokens, index) => true,
        "što" => next.is_some_and(|(_, w)| {
            let long = w.chars().count() > 4;
            matches!(w.as_str(), "više" | "manje" | "bolje" | "gore" | "brže" | "bliže" | "dalje" | "duže" | "dulje" | "dublje" | "kraće" | "jače" | "tiše"
                | "lakše" | "teže" | "veći" | "veća" | "veće" | "manji" | "manja" | "prije" | "pre" | "češće" | "jednostavnije" | "skorije" | "ranije" | "kasnije")
                || long && w.ends_with("nije") && !matches!(w.as_str(), "linije" | "manije" | "kampanije")
        }) && !(tokens.get(index + 2).is_some_and(|t| latin_lower(t.text) == "više")
            && tokens.get(index + 4).is_some_and(|t| matches!(latin_lower(t.text).as_str(), "želiš" | "želite" | "hoćeš" | "hoćete" | "da" | "mogu" | "može" | "možemo" | "ti" | "nije"))),
        "van" => next.is_some_and(|(raw, w)| capital(raw) && raw.chars().count() > 2 || matches!(w.as_str(), "der" | "den" | "de")
            || w.chars().count() > 4 && ["og", "eg", "ih"].iter().any(|e| w.ends_with(e))),
        // Već srpsko „jezgro”: „oko jezgra”, „čvrstog jezgra”, „u jezgru”.
        "jezgra" => previous.is_some_and(|w| w.ends_with("og") || matches!(w.as_str(), "oko" | "iz" | "od" | "do" | "iznad" | "ispod" | "unutar" | "izvan" | "bez" | "blizu"))
            || next.is_some_and(|(_, w)| w == "su"),
        "jezgru" => previous.is_some_and(|w| w == "u" || w.ends_with("om")),
        "band" | "stanka" | "stanke" | "stanku" | "stanki" | "vesta" | "veste" | "vestu" | "vestom" => capital(tokens[index].text) && !sentence_start(tokens, index),
        _ => false,
    }
}

/// „Drago mi je što si tu”, „onaj što jede”, „što se mene tiče”, „što sam brže mogao”:
/// veznik i odnosna zamenica ostaju „što” i u srpskom.
fn stays_conjunction(tokens: &[Token], index: usize) -> bool {
    // Reči ispred i iza, dok ih razdvaja samo razmak (i prelom reda).
    let before = || (1..=5).map_while(|n| {
        let gap = index.checked_sub(2 * n - 1)?;
        (gap > 0 && tokens[gap].text.trim().is_empty()).then(|| latin_lower(tokens[gap - 1].text))
    });
    let after = |n: usize| (0..n).map_while(|k| {
        tokens.get(index + 2 * k + 1).filter(|gap| gap.text.trim().is_empty())?;
        tokens.get(index + 2 * k + 2).map(|t| latin_lower(t.text))
    }).last().filter(|_| tokens.len() > index + 2 * n);
    const HEADS: &str = " onaj oni onih onima one onim onime ovaj ovi ovih ovim ovima svim svima nečem nečemu nečeg nečega svemu svega mnogi ";
    const FILLERS: &str = " me te ga nas vas ih se je si sam smo ste su mi ti nam vam mu joj im bio bila bilo to jako tako vrlo baš njena njegova imamo ";
    const REASONS: [&str; 45] = ["lijepo", "lepo", "žalosno", "strašno", "zastrašujuće", "plemenito", "nevjerojatno", "neverovatno", "zanimljivo", "čudno",
        "drago", "žao", "super", "loše", "dobro", "šteta", "sreća", "sreće", "sreću", "hvala", "problem", "činjenica", "smeta", "čudo",
        "oprosti", "oprostite", "oprostio", "oprostila", "oprostili", "proklet", "sramota", "krivo", "boli", "boljelo", "fali", "slavim", "slavimo", "prokletstvo", "razlog", "pomoglo", "frustriralo", "frustrira", "krivica", "krivnja", "radovao"];
    const STEMS: [&str; 28] = ["sretan", "sretn", "srećan", "srećn", "zadovolj", "zahval", "ponos", "uvrijeđ", "uvređ", "požali", "žali", "raduje", "veselim", "veselit",
        "sramim", "začudi", "čudi", "cijenim", "cenim", "pogriješi", "zaprepašt", "razočara", "ljubomor", "oduševljen", "iznenađen", "šokiran", "radoval", "riskira"];
    let first = before().next();
    if first.as_deref().is_some_and(|w| HEADS.split_whitespace().any(|h| h == w) || w.starts_with("naj") && (w.ends_with('e') || w.ends_with("om")) && w.chars().count() > 5) {
        return true;
    }
    if before().find(|w| !FILLERS.split_whitespace().any(|f| f == w))
        .is_some_and(|w| REASONS.contains(&w.as_str()) || STEMS.iter().any(|s| w.starts_with(s)))
    {
        return true;
    }
    // „Razlog je taj što”, „najtužnije je što se rastajemo”.
    if before().find(|w| !matches!(w.as_str(), "je" | "bilo" | "taj")).is_some_and(|w| w == "razlog" || w.starts_with("naj") && w.ends_with('e') && w.chars().count() > 6) {
        return true;
    }
    if opens_clause(tokens, index) || the_more(tokens, index) {
        return true;
    }
    let comparative = |w: &str| matches!(w, "brže" | "bolje" | "više" | "prije" | "pre" | "duže" | "dalje" | "jače" | "manje") || w.chars().count() > 5 && w.ends_with("niji");
    after(1).is_some_and(|w| w.chars().count() > 5 && w.ends_with("niji"))
        || after(1).is_some_and(|w| matches!(w.as_str(), "sam" | "si" | "smo" | "ste" | "se")) && after(2).is_some_and(|w| comparative(&w) && w != "više")
        || after(1).as_deref() == Some("se") && after(2).as_deref() != Some("to") && (after(3).as_deref() == Some("tiče") || after(4).as_deref() == Some("tiče"))
}

/// Reči od `index` do kraja rečenice i znak kojim se ona završava.
fn sentence_rest(tokens: &[Token], index: usize) -> (Vec<String>, Option<char>) {
    let mut words = Vec::new();
    for t in &tokens[index + 1..] {
        if t.kind == Kind::Word {
            words.push(latin_lower(t.text));
        } else if let Some(mark) = t.text.chars().find(|c| matches!(c, '.' | '!' | '?' | '…')) {
            return (words, Some(mark));
        }
    }
    (words, None)
}

/// „Nije došao, što me čudi.” Zavisna rečenica iza zareza ili na početku titla koji
/// nastavlja prethodni („⏎ što je bilo teško.”). Pitanja i rečenice sa „znati”, „reći”
/// i sličnim glagolima nisu takve.
fn opens_clause(tokens: &[Token], index: usize) -> bool {
    let (rest, mark) = sentence_rest(tokens, index);
    let Some(first) = rest.first().map(String::as_str) else { return false };
    let asks = |w: &str| ["zna", "sjeti", "sjeć", "reci", "reć", "rekn", "rekao", "rekla", "kaž", "vidi", "vidj", "gleda", "pogleda", "pita", "upita", "zanima", "shva", "razumij", "čuj", "slušaj",
        "misli", "pokaž", "objasni", "zamisli", "dakle", "hej"].iter().any(|s| w.starts_with(s));
    let own = matches!(first, "da" | "želiš" | "želite" | "želi" | "hoćeš" | "hoće" | "hoćete" | "može" | "mogu" | "možeš" | "možemo" | "možete" | "smije" | "smijete" | "misliš"
        | "mislite" | "radiš" | "radite" | "radi" | "god" | "već" | "bilo" | "do" | "ako" | "kažeš" | "ti" | "ćemo" | "ćeš" | "ću" | "još" | "ono" | "treba" | "sad" | "sada" | "ljudi" | "doživljavaju")
        || first.len() > 4 && first.ends_with("ti") || rest.len() < 2
        || rest.iter().take(3).any(|w| ["događa", "dogodi", "dešava", "desi", "zbi"].iter().any(|s| w.starts_with(s)))
        || first == "me" && rest.get(1).is_some_and(|w| w.starts_with("ček"))
        // „tko je bio, ⏎ što je bio.”
        || first == "je" && rest.len() < 3;
    if own || mark == Some('?') || !tokens[index].text.starts_with(char::is_lowercase) {
        return false;
    }
    let gap = index.checked_sub(1).map_or("", |i| tokens[i].text);
    let start = index == 0 || index == 1 && !gap.contains(char::is_alphanumeric) && !gap.contains(['-', '–', '"', '„', '?', '!', ':']);
    if start {
        return first != "ja";
    }
    if gap.trim() != "," || mark.is_none() {
        return false;
    }
    let mut words = 0;
    for t in tokens[..index - 1].iter().rev() {
        if t.kind == Kind::Word {
            words += 1;
            if asks(&latin_lower(t.text)) {
                return false;
            }
        } else if t.text.contains(['.', '!', '?', '…', ':']) {
            break;
        }
    }
    words > 2
}

/// „Što je teže, to je bolje”, „sve sporiji što ga više udaraš”.
fn the_more(tokens: &[Token], index: usize) -> bool {
    let comparative = |w: &str| matches!(w, "više" | "manje" | "teže" | "teži" | "lakše" | "lakši" | "veći" | "veća" | "veće" | "manji" | "manja" | "jači" | "jača" | "jače" | "bolji" | "bolja" | "bolje"
        | "gori" | "gore" | "gora" | "duži" | "duže" | "duža" | "dublje" | "brže" | "brži" | "bliže" | "dalje" | "prije")
        || w.chars().count() > 6 && ["niji", "nija", "nije", "riji", "rije"].iter().any(|e| w.ends_with(e));
    if index >= 2 && tokens[index - 1].text.trim().is_empty() && comparative(&latin_lower(tokens[index - 2].text))
        && (index + 2..tokens.len().min(index + 8)).step_by(2).any(|i| latin_lower(tokens[i].text) == "više")
    {
        return true;
    }
    let mut found = false;
    for i in (index + 1..tokens.len().min(index + 18)).step_by(2) {
        let gap = tokens[i].text;
        let Some(word) = tokens.get(i + 1).map(|t| latin_lower(t.text)) else { return false };
        if gap.trim() == "," {
            return found && (word == "to" || comparative(&word));
        }
        if !gap.trim().is_empty() {
            return false;
        }
        found |= comparative(&word);
    }
    false
}

pub(crate) fn latin_lower(word: &str) -> String {
    script::to_latin(word).unwrap_or_else(|| word.to_owned()).to_lowercase()
}

/// Traži najduži izraz iz rečnika koji počinje prvom rečju. Vraća broj potrošenih tokena.
// Broj ostaje u netaknutom delu teksta. Decimalni brojevi i redni brojevi
// nisu pouzdan signal za genitiv množine.
pub(crate) fn plural_count(separator: &str) -> bool {
    if !separator.ends_with(char::is_whitespace) {
        return false;
    }
    let Some(number) = separator.split_whitespace().last() else { return false };
    let Ok(n) = number.parse::<u64>() else { return false };
    n % 10 == 0 || n % 10 >= 5 || (11..=14).contains(&(n % 100))
}

// „Bok” na početku replike ili iza rečenične pauze. Običan razmak
// i prelom unutar titla nisu dovoljni („lezi na bok”).
fn greeting(tokens: &[Token], index: usize) -> bool {
    let before = index.checked_sub(1).map_or("", |i| tokens[i].text);
    let after = tokens.get(index + 1).map_or("", |t| t.text);
    let last = before.trim_end().trim_end_matches("<i>").trim_end_matches("<b>").trim_end();
    let start = index == 0 || (index == 1 && last.is_empty())
        || last.ends_with(['.', '!', '?', '…', '-', '–', '—', '„', '"']);
    let next = after.trim_start();
    start && (next.starts_with([',', '.', '!', '?', '…', '"', '”'])
        || index + 2 >= tokens.len() && (next.is_empty() || next.starts_with("</")))
}

/// Da li reč stoji na početku rečenice, replike ili reda običnog teksta.
/// Prelom unutar titla sam po sebi nije početak rečenice.
pub(crate) fn sentence_start(tokens: &[Token], index: usize) -> bool {
    let Some(before) = index.checked_sub(1).map(|i| tokens[i].text) else { return true };
    let mark = before.trim_end_matches(|c: char| c.is_whitespace() || matches!(c, '„' | '“' | '"' | '(' | '>' | '}'));
    // Oznaka ili razmak na samom početku reda.
    index == 1 || mark.ends_with(['.', '!', '?', '…', ':', '-', '–', '—'])
        || before.contains(['.', '!', '?', '…']) && before.contains(['<', '{'])
}

fn replace_words(all: &[Token], index: usize, db: &Database, dir: Direction, out: &mut String, stats: &mut Stats, links: &mut Vec<agreement::Link>) -> usize {
    let tokens = &all[index..];
    let previous = index.checked_sub(1).map(|j| all[j].text);
    let first = tokens[0].text;
    let cyrillic = first.chars().next().is_some_and(script::is_cyrillic);

    // Normalizuj razmake samo za pretragu u rečniku.
    let mut keys = vec![latin_lower(first)];
    if db.is_blacklisted(&keys[0]) {
        stats.blacklisted += 1;
        out.push_str(first);
        return 1;
    }
    for pair in tokens[1..].chunks(2).take(db.max_words(dir) - 1) {
        let [space, word] = pair else { break };
        let lower = latin_lower(word.text);
        if word.kind != Kind::Word || db.is_blacklisted(&lower) {
            break;
        }
        // Zarez ispred „što” može razdvojiti zaštićen izraz („ono, što…”).
        // Preko njega se ne vrše zamene i ne spajaju se glagoli.
        if lower == "što" && space.text.trim() == "," {
            let key = format!("{} što", keys.last().unwrap());
            // „Dobro, što ćemo” je novo pitanje, a „ono, što…” nije.
            let question = matches!(keys.last().unwrap().as_str(), "dobro" | "malo" | "samo" | "tek" | "lijepo" | "čudno" | "prvo" | "drugo");
            if !question && db.lookup(&key, dir).is_some_and(|opts| opts.len() == 1 && opts[0] == key) {
                keys.push(key);
            }
            break;
        }
        if !space.text.chars().all(char::is_whitespace) {
            break;
        }
        keys.push(format!("{} {lower}", keys.last().unwrap()));
    }

    // „onoga</i> <i>što”: oznake između reči kriju izraz iz rečnika.
    if keys[0] == "što" && index > 1 && previous.is_some_and(|gap| gap.contains('<') && !gap.contains(['.', '!', '?', ',', ':']))
        && matches!(latin_lower(all[index - 2].text).as_str(), "ono" | "onog" | "onoga" | "onome" | "onim" | "sve" | "svega" | "nešto" | "ništa" | "nečega" | "to" | "toga")
    {
        out.push_str(first);
        return 1;
    }
    for (n, key) in keys.iter().enumerate().rev() {
        let Some(options) = db.lookup(key, dir) else {
            if n == 1 && db.id == "leksika" && matches!(dir, Direction::LeftToRight) {
                if let Some((new, used)) = short_future(&keys[0], &latin_lower(tokens[2].text), db).and_then(|new| join_future(tokens, &new, cyrillic)) {
                    out.push_str(&new);
                    stats.replaced += 1;
                    return used;
                }
            }
            // „Translokacijski” → „translokacioni”: pridevi od imenica na -acija.
            if n == 0 && db.id == "leksika" && matches!(dir, Direction::LeftToRight) {
                let new = ["i", "a", "o", "e", "u", "og", "oga", "om", "ome", "oj", "im", "ima", "ih"].iter()
                    .find_map(|e| Some(format!("{}acion{e}", key.strip_suffix(e)?.strip_suffix("acijsk").filter(|s| s.chars().count() > 2 && !matches!(*s, "gener" | "feder" | "konfeder" | "civiliz"))?)));
                if let Some(new) = new {
                    let new = match_case(first, &new);
                    out.push_str(&if cyrillic { script::to_cyrillic(&new).unwrap_or(new) } else { new });
                    stats.replaced += 1;
                    return 1;
                }
            }
            // „prodrijeću” → „prodreću” preko infinitiva „prodrijeti”.
            if n == 0 && db.id == "dijalekat" && matches!(dir, Direction::LeftToRight) {
                let future = FUTURE.iter().find_map(|e| {
                    let target = db.lookup(&format!("{}ti", key.strip_suffix(e)?), dir)?.first()?.strip_suffix("ti")?.to_owned();
                    Some(target + e)
                });
                if let Some(new) = future.filter(|new| new != key) {
                    let new = match_case(first, &new);
                    out.push_str(&if cyrillic { script::to_cyrillic(&new).unwrap_or(new) } else { new });
                    stats.replaced += 1;
                    return 1;
                }
            }
            continue;
        };
        // „Kinu” je Kina, a „kinu” bioskop. „Kopar” je grad, a „kopar” mirođija.
        if n == 0 && db.id == "leksika" && matches!(dir, Direction::LeftToRight)
            && matches!(key.as_str(), "kina" | "kinu" | "kinom" | "kopar" | "kopra" | "kopru" | "koprom")
            && first.starts_with(char::is_uppercase)
        {
            out.push_str(first);
            return 1;
        }
        // Kate je ime, a „kate” su spratovi.
        if n == 0 && db.id == "leksika" && matches!(dir, Direction::LeftToRight) && matches!(key.as_str(), "kat" | "kata" | "kate")
            && first.starts_with(char::is_uppercase) && first.contains(char::is_lowercase)
        {
            out.push_str(first);
            return 1;
        }
        let used = 2 * n + 1;
        let source: String = tokens[..used].iter().map(|t| t.text).collect();
        let chosen = &options[0];
        if key == "bok" && chosen == "ćao" && db.id == "leksika" && !greeting(all, index) {
            continue;
        }
        if n > 0 && chosen == key && options.len() == 1 {
            out.push_str(&source);
            return used;
        }
        let custom_spacing = tokens[..used].iter().skip(1).step_by(2).any(|t| t.text != " ");
        // Kod sažimanja izraza ne smemo izgubiti prelom ili posebne razmake.
        if custom_spacing && chosen.split(' ').count() != n + 1 {
            // „Odvest ⏎ ću ga” → „Odvešću ⏎ ga”.
            if n == 1 && !chosen.contains(' ') && FUTURE.contains(&latin_lower(tokens[2].text).as_str()) {
                if let Some((new, used)) = join_future(tokens, chosen, cyrillic) {
                    out.push_str(&new);
                    stats.replaced += 1;
                    return used;
                }
            }
            continue;
        }
        // Grad Rijeka ostaje isti i u ekavici. Na početku rečenice veliko slovo
        // ne razlikuje grad od reke, pa se reč prijavljuje kao nesigurna.
        if n == 0 && db.id == "dijalekat" && matches!(dir, Direction::LeftToRight)
            && matches!(key.as_str(), "rijeka" | "rijeke" | "rijeci" | "rijeku" | "rijeko" | "rijekom")
            && first.starts_with(char::is_uppercase) && first.contains(char::is_lowercase)
        {
            if !sentence_start(all, index) {
                out.push_str(first);
                return 1;
            }
            let entry = stats.ambiguous.entry(key.clone()).or_insert_with(|| Ambiguous {
                word: key.clone(), used: chosen.clone(), options: vec![chosen.clone(), match_case(first, key)], count: 0,
            });
            entry.count += 1;
        } else if options.len() > 1 {
            let entry = stats.ambiguous.entry(key.clone()).or_insert_with(|| Ambiguous {
                word: key.clone(), used: chosen.clone(), options: options.to_vec(), count: 0,
            });
            entry.count += 1;
        }
        // Koristi isti množinski oblik kao za „nekoliko”, samo za poznate
        // parove na -telja/-oca. Ne diraj korisničke prevode drugih oblika.
        let mut target = chosen.as_str();
        // „u Španjolskoj” je država, a „španjolskoj kući” pridev.
        if n == 0 && db.id == "leksika" && matches!(dir, Direction::LeftToRight)
            && first.starts_with(char::is_uppercase) && first.contains(char::is_lowercase) && !sentence_start(all, index)
            // „Na Španjolskom Grand Prixu” je pridev.
            && !tokens.get(2).is_some_and(|t| tokens[1].text.trim().is_empty() && latin_lower(t.text) == "grand")
        {
            target = match key.as_str() {
                "španjolska" => "Španija",
                "španjolske" => "Španije",
                "španjolskoj" => "Španiji",
                "španjolsku" => "Španiju",
                "španjolskom" => "Španijom",
                _ => target,
            };
        }
        // „30 zaposlenika” → „30 zaposlenih”.
        let mut counted = String::new();
        if n == 0 && db.id == "leksika" && key.ends_with("enika") && target.ends_with("nog") && previous.is_some_and(plural_count) {
            counted = format!("{}ih", &target[..target.len() - 2]);
        }
        if !counted.is_empty() {
            target = &counted;
        }
        if n == 0 && db.id == "leksika" && matches!(dir, Direction::LeftToRight)
            && key.ends_with("telja") && target.ends_with("oca")
            && previous.is_some_and(plural_count)
        {
            if let Some(plural) = db.lookup(&format!("nekoliko {key}"), dir)
                .and_then(|forms| forms.first())
                .and_then(|phrase| phrase.strip_prefix("nekoliko "))
                .filter(|word| word.strip_suffix("laca") == target.strip_suffix("oca"))
            {
                target = plural;
            }
        }
        // Zamena drugog roda: „taj gumb” → „to dugme”, „daj ubrus” → „daj salvetu”.
        let (agreed, link) = if db.id == "leksika" && matches!(dir, Direction::LeftToRight) { agreement::agree(key, target, out) } else { (None, None) };
        let mut new = match_case(&source, agreed.as_deref().unwrap_or(target));
        // „Protiv Imperija”: veliko slovo ostaje i na sledećim rečima izraza.
        if n > 0 && !cyrillic && new.split(' ').count() == n + 1 {
            new = new.split(' ').zip(source.split_whitespace()).map(|(word, old)| {
                if old.starts_with(char::is_uppercase) && word.starts_with(char::is_lowercase) { match_case(old, word) } else { word.to_owned() }
            }).collect::<Vec<_>>().join(" ");
        }
        if cyrillic {
            new = new
                .split(' ')
                .map(|w| {
                    // Crtica nije slovo: „veš-mašina” se prebacuje deo po deo.
                    let parts = w.split('-').map(|p| script::to_cyrillic(p).unwrap_or_else(|| p.to_owned()));
                    parts.collect::<Vec<_>>().join("-")
                })
                .collect::<Vec<_>>()
                .join(" ");
        }
        if custom_spacing {
            let mut spaced = String::with_capacity(source.len());
            for (j, word) in new.split(' ').enumerate() {
                if j > 0 {
                    spaced.push_str(tokens[2 * j - 1].text);
                }
                spaced.push_str(word);
            }
            new = spaced;
        }
        if new != source {
            stats.replaced += 1;
        }
        out.push_str(&new);
        if let Some(mut link) = link {
            link.after = out.len();
            links.push(link);
        }
        return used;
    }
    out.push_str(first);
    1
}

const FUTURE: [&str; 5] = ["ću", "ćeš", "će", "ćemo", "ćete"];

/// Spojeni futur i broj potrošenih tokena. Prelom između glagola i „ću” prelazi iza
/// spojene reči: „Morat ⏎ će doći” → „Moraće ⏎ doći”. Kad iza „ću” nema reči u istom
/// redu, prelom nema gde da ode i tekst ostaje isti.
fn join_future(tokens: &[Token], new: &str, cyrillic: bool) -> Option<(String, usize)> {
    let gap = tokens[1].text;
    let new = match_case(tokens[0].text, new);
    let new = if cyrillic { script::to_cyrillic(&new).unwrap_or(new) } else { new };
    if gap.chars().all(|c| c == ' ') {
        return Some((new, 3));
    }
    let after = tokens.get(3).filter(|_| tokens.len() > 4)?.text;
    if !gap.contains('\n') || !after.ends_with(' ') || after.contains(['\n', '<', '{']) {
        return None;
    }
    // „Ću, …”: znak ostaje uz glagol, a crtica nove replike se ne odvaja od nje.
    let mark = after.trim_end();
    (mark.is_empty() || matches!(mark, "," | "." | "!" | "?" | "...")).then(|| (format!("{new}{mark}{gap}"), 4))
}

/// „primit ćemo” → „primićemo” i za glagole kojih nema u rečniku. Ako je
/// infinitiv u rečniku, koristi se njegov prevod: „financirat ću” → „finansiraću”.
fn short_future(verb: &str, auxiliary: &str, db: &Database) -> Option<String> {
    const NOUNS: &str = " opet pet devet deset put kut sat brat rat kat vrat svat svijet svet planet krevet internet buket paket predmet pokret susret savjet savet \
        cvijet cvet komet balet bilet kvartet klozet kabinet minut institut prut adut advokat kandidat soldat senat zanat sindikat aparat automat \
        certifikat sertifikat rezultat format citat atentat mandat internat alat pirat demokrat diplomat inat hrvat akrobat debat granat agregat \
        kredit profit hit bandit favorit satelit granit limit deficit apetit zauzet proklet kmet zet poet atlet dijabet autoritet kvalitet \
        identitet univerzitet fakultet prioritet imunitet kapacitet intenzitet entitet \
        usput jedanput dvaput triput magnet kvadrat reket stoput mnogoput katkat ";
    // „Krenuti ću” je česta greška u titlovima. Uz „će” može biti i drugi subjekat.
    let short = verb.strip_suffix('i').filter(|v| v.ends_with('t') && !v.ends_with("st") && auxiliary != "će" && v.chars().count() > 3 && !matches!(*v, "ljet" | "pamet"));
    if let Some(short) = short {
        return short_future(short, auxiliary, db);
    }
    if !FUTURE.contains(&auxiliary) || verb.chars().count() < 4 || !["at", "it", "et", "ut"].iter().any(|e| verb.ends_with(e))
        || verb.ends_with("deset") || NOUNS.split_whitespace().any(|n| n == verb)
        // „Ocat će pomoći”: reč koja ima svoj prevod je imenica.
        || db.lookup(verb, Direction::LeftToRight).and_then(|o| o.first()).is_some_and(|noun| {
            db.lookup(&format!("{verb}i"), Direction::LeftToRight).and_then(|o| o.first()) != Some(&format!("{noun}i"))
        })
    {
        return None;
    }
    let infinitive = format!("{verb}i");
    let target = db.lookup(&infinitive, Direction::LeftToRight).and_then(|o| o.first()).filter(|t| t.ends_with("ti") && !t.ends_with("sti") && !t.contains(' '));
    let target = target.map_or(infinitive.as_str(), String::as_str);
    Some(format!("{}{auxiliary}", target.strip_suffix("ti")?))
}

/// Prenosi velika slova: VRIJEME → VREME, Vrijeme → Vreme, vrijeme → vreme.
pub(crate) fn match_case(source: &str, target: &str) -> String {
    let mut letters = source.chars().filter(|c| c.is_alphabetic());
    let first_upper = letters.next().is_some_and(char::is_uppercase);
    let mut rest = letters.peekable();
    if first_upper && rest.peek().is_some() && rest.all(char::is_uppercase) {
        return target.to_uppercase();
    }
    if !first_upper {
        return target.to_owned();
    }
    let mut chars = target.chars();
    chars.next().map(|c| c.to_uppercase().chain(chars).collect()).unwrap_or_default()
}
