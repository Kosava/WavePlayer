//! Leksikon zapisan preko osnova. Jedan red opisuje osnovu i vrstu reči, a program
//! izvodi sve oblike. Format je opisan u `data/README.md`.

/// Nastavci zajednički za obe strane, razdvojeni razmakom. `_` je prazan nastavak.
fn endings(class: &str) -> Option<&'static str> {
    Some(match class {
        // Pridevi: bez kratkog muškog oblika, sa njim, i meki (komparativi, sljedeći).
        "adj" => "a o e i u og oga om ome omu oj im ima ih",
        "adj0" => "_ a o e i u og oga om ome omu oj im ima ih",
        "adjm" => "i a e eg ega em emu u oj om im ima ih",
        // Muški rod: kratka množina, bez množine, množina na -ovi (posebna osnova).
        "m" => "_ a u e om i ima",
        "ms" => "_ a u e em i ima",
        "mj" => "_ a u e om",
        "ov" => "ovi ova ove ovima",
        "ev" => "evi eva eve evima",
        // Ženski rod na -a i na suglasnik, srednji rod tvrdi i meki.
        "f" => "a e i u o om ama",
        "fi" => "_ i ima",
        "n" => "o a u om ima",
        "nj" => "e a u em ima",
        // Glagoli na -iti (-im), -ati (-am), -ovati (-ujem), -ati (samo infinitivna osnova).
        "vi" => "iti it im iš i imo ite e io ila ilo ili ile ivši iću ićeš iće ićemo ićete ih ismo iste iše",
        "va" => "ati at am aš a amo ate aju ao ala alo ali ale ajući avši aj ajmo ajte aću aćeš aće aćemo aćete ah asmo aste aše",
        "vuj" => "ovati ovat ujem uješ uje ujemo ujete uju ovao ovala ovalo ovali ovale ujući ovavši uj ujmo ujte ovaću ovaćeš ovaće ovaćemo ovaćete",
        "viv" => "ivati ivat ujem uješ uje ujemo ujete uju ivao ivala ivalo ivali ivale ujući ivavši uj ujmo ujte ivaću ivaćeš ivaće ivaćemo ivaćete ivan ivana ivano ivani ivane ivanje ivanja ivanju ivanjem",
        "vat" => "ati at ao ala alo ali ale avši aću aćeš aće aćemo aćete ah asmo aste aše",
        // Prezent i imperativ, za glagole sa posebnom osnovom: -im, -em.
        "pi" => "im iš i imo ite e eći",
        "pe" => "em eš e emo ete u i imo ite ući",
        _ => return None,
    })
}

/// Glagoli na -jeti / -eti: (ijekavski, ekavski) nastavci.
const JETI: [(&str, &str); 18] = [
    ("jeti", "eti"), ("jet", "et"), ("io", "eo"), ("jela", "ela"), ("jelo", "elo"), ("jeli", "eli"), ("jele", "ele"),
    ("jevši", "evši"), ("jeću", "eću"), ("jećeš", "ećeš"), ("jeće", "eće"), ("jećemo", "ećemo"), ("jećete", "ećete"),
    ("jeh", "eh"), ("jesmo", "esmo"), ("jeste", "este"), ("ješe", "eše"), ("jen", "en"),
];

/// Glasovna promena k, g, h → c, z, s na kraju osnove.
pub(crate) fn sibilant(stem: &str) -> String {
    for (from, to) in [('k', 'c'), ('g', 'z'), ('h', 's')] {
        if let Some(s) = stem.strip_suffix(from) {
            return format!("{s}{to}");
        }
    }
    stem.to_owned()
}

pub type Pair = (String, String);

/// Par iz ugrađene baze. `one_way` znači da važi samo sleva nadesno.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Entry {
    pub pair: Pair,
    pub one_way: bool,
}

/// Spisak gotovih parova: `levo<TAB>desno`, uz opcionu treću kolonu `>` za jednosmerne.
pub fn read_tsv(source: &str) -> Result<Vec<Entry>, String> {
    let mut out = Vec::new();
    for (n, line) in source.lines().enumerate().filter(|(_, l)| !l.trim().is_empty() && !l.starts_with('#')) {
        let mut cells = line.split('\t').map(str::trim);
        match (cells.next(), cells.next(), cells.next()) {
            (Some(a), Some(b), mark) if !a.is_empty() && !b.is_empty() => {
                out.push(Entry { pair: (a.into(), b.into()), one_way: mark == Some(">") });
            }
            _ => return Err(format!("red {}: očekuje se reč, tabulator, reč", n + 1)),
        }
    }
    Ok(out)
}

/// Čita leksikon. Greška sadrži broj reda, da se neispravan unos lako nađe.
pub fn expand(source: &str) -> Result<Vec<Entry>, String> {
    let mut out: Vec<Entry> = Vec::new();
    for (n, raw) in source.lines().enumerate() {
        let line = raw.split('#').next().unwrap_or("").trim();
        if line.is_empty() {
            continue;
        }
        // Red koji počinje znakom > važi samo sleva nadesno.
        let (line, one_way) = match line.strip_prefix('>') {
            Some(rest) => (rest.trim(), true),
            None => (line, false),
        };
        let mut push = |a: String, b: String| {
            // Jednosmerni identični izrazi štite od zamene pojedinačnih reči.
            if a != b || (one_way && a.contains(' ')) {
                out.push(Entry { pair: (a, b), one_way });
            }
        };
        let err = |msg: &str| format!("red {}: {msg}: {raw}", n + 1);

        // "= levo | desno" je tačan par, sme da ima razmake.
        if let Some(pair) = line.strip_prefix('=') {
            let (a, b) = pair.split_once('|').ok_or_else(|| err("nedostaje |"))?;
            push(a.trim().into(), b.trim().into());
            continue;
        }

        // Samo navedeni glagoli. Imenice poput „rezultat” ostaju odvojene.
        if let Some(verbs) = line.strip_prefix("fut ") {
            for pair in verbs.split_whitespace() {
                let (verb, target) = pair.split_once('=').unwrap_or((pair, pair));
                let stem = target.strip_suffix('t').filter(|s| !s.is_empty())
                    .ok_or_else(|| err("očekuje se skraćeni infinitiv na -t"))?;
                // Odvest + ću → odvešću, ukrast + ću → ukrašću.
                let stem = stem.strip_suffix('s').map_or_else(|| stem.to_owned(), |s| format!("{s}š"));
                for aux in ["ću", "ćeš", "će", "ćemo", "ćete"] {
                    push(format!("{verb} {aux}"), format!("{stem}{aux}"));
                }
            }
            continue;
        }

        let mut parts = line.split_whitespace();
        let (Some(class), Some(a), Some(b)) = (parts.next(), parts.next(), parts.next()) else {
            return Err(err("očekuje se: vrsta osnova osnova"));
        };
        let prefixes: Vec<&str> = match parts.next() {
            None => vec![""],
            Some(p) => p
                .strip_prefix('+')
                .ok_or_else(|| err("prefiksi počinju znakom +"))?
                .split(',')
                .map(|x| if x == "_" { "" } else { x })
                .collect(),
        };
        let pairs: Vec<(&str, &str)> = match class {
            "jeti" => JETI.to_vec(),
            "ati_ovati" => vec![
                ("ati", "ovati"), ("at", "ovat"), ("am", "ujem"), ("aš", "uješ"),
                ("a", "uje"), ("amo", "ujemo"), ("ate", "ujete"), ("aju", "uju"),
                ("ao", "ovao"), ("ala", "ovala"), ("alo", "ovalo"), ("ali", "ovali"),
                ("ale", "ovale"), ("aj", "uj"), ("ajmo", "ujmo"), ("ajte", "ujte"),
                ("ajući", "ujući"), ("avši", "ovavši"), ("aću", "ovaću"),
                ("aćeš", "ovaćeš"), ("aće", "ovaće"), ("aćemo", "ovaćemo"), ("aćete", "ovaćete"),
            ],
            // Osnova bez „irati” levo i bez „ati” desno: kritiz kritikov, kontrol kontrolis.
            "irati" => {
                let (stem, vowel) = b.strip_suffix("ov").map(|s| (format!("{s}u"), 'j'))
                    .or_else(|| b.strip_suffix('s').map(|s| (s.to_owned(), 'š')))
                    .ok_or_else(|| err("desna osnova mora biti na -ov ili -is"))?;
                for (from, to) in [("am", "em"), ("aš", "eš"), ("a", "e"), ("amo", "emo"), ("ate", "ete"), ("aju", "u"), ("ajući", "ući")] {
                    push(format!("{a}ir{from}"), format!("{stem}{vowel}{to}"));
                }
                for (from, to) in [("aj", ""), ("ajmo", "mo"), ("ajte", "te")] {
                    let bare = if vowel == 'j' { format!("{stem}j") } else { format!("{stem}ši") };
                    push(format!("{a}ir{from}"), format!("{bare}{to}"));
                }
                for ending in "ati at ao ala alo ali ale avši aću aćeš aće aćemo aćete an ana ano ani ane anu anog anoga anom anome anomu anoj anim anima anih anje anja anju anjem".split(' ') {
                    push(format!("{a}ir{ending}"), format!("{b}{ending}"));
                }
                continue;
            }
            "telj" => vec![
                ("telj", "lac"), ("telja", "oca"), ("telju", "ocu"),
                ("teljem", "ocem"), ("telji", "oci"), ("telje", "oce"),
                ("teljima", "ocima"),
            ],
            _ => endings(class)
                .ok_or_else(|| err("nepoznata vrsta"))?
                .split(' ')
                .map(|e| if e == "_" { ("", "") } else { (e, e) })
                .collect(),
        };
        for p in &prefixes {
            // Genitiv množine ima isti izvorni oblik kao genitiv jednine.
            // Duži izrazi imaju prednost, uz uobičajenu zaštitu razmaka i oznaka.
            if class == "telj" {
                for cue in ["dragi", "poštovani", "uvaženi"] {
                    push(format!("{cue} {p}{a}telju"), format!("{cue} {p}{b}oče"));
                }
                for cue in ["pet", "šest", "sedam", "osam", "devet", "deset",
                            "nekoliko", "mnogo", "malo", "više", "svih", "broj"] {
                    push(format!("{cue} {p}{a}telja"), format!("{cue} {p}{b}laca"));
                }
            }
            for (ea, eb) in &pairs {
                // Ispred „i” u množini: liječnik → liječnici, svaka strana po svojoj osnovi.
                if matches!(class, "m" | "ms") && matches!(*ea, "i" | "ima") {
                    push(format!("{p}{}{ea}", sibilant(a)), format!("{p}{}{eb}", sibilant(b)));
                    continue;
                }
                push(format!("{p}{a}{ea}"), format!("{p}{b}{eb}"));
            }
        }
    }
    Ok(out)
}
