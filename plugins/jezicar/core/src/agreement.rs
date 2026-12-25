//! Slaganje roda i padeža kad zamena menja rod imenice: „taj gumb” → „to dugme”,
//! „daj mi ubrus” → „daj mi salvetu”. Menjaju se samo pridevi i zamenice iz
//! zatvorenog spiska neposredno ispred imenice, da se ne bi dirali glagoli.

use crate::script;
use std::{collections::HashMap, sync::OnceLock};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(crate) enum Case { Nominative, Accusative, Base, Genitive, Dative, Instrumental, Plural, PluralAccusative }

struct Noun { from: char, to: char, nominative: String, accusative: String, plural: Option<(&'static str, &'static str)>, base: bool, case: Case }

/// Oblici iz `data/rod.lex`, po reči koja se menja.
fn nouns() -> &'static HashMap<String, Noun> {
    static MAP: OnceLock<HashMap<String, Noun>> = OnceLock::new();
    MAP.get_or_init(|| {
        let mut map = HashMap::new();
        for line in include_str!("../data/rod.lex").lines().filter(|l| !l.is_empty() && !l.starts_with('#')) {
            let cells: Vec<&'static str> = line.split('|').map(str::trim).collect();
            let (&[kind, name, stem, nominative, accusative], plural) = (match cells.len() {
                5 => (cells[..5].try_into().unwrap(), None),
                7 => (cells[..5].try_into().unwrap(), Some((cells[5], cells[6]))),
                _ => panic!("rod.lex: {line}"),
            }) as (&[&'static str; 5], Option<(&'static str, &'static str)>);
            let (from, to) = (kind.chars().next().unwrap(), kind.chars().nth(1).unwrap());
            use Case::*;
            let forms: &[(&str, Case)] = match from {
                'm' => &[("a", Genitive), ("u", Dative), ("om", Instrumental), ("em", Instrumental), ("i", Plural),
                    ("ovi", Plural), ("evi", Plural), ("e", PluralAccusative), ("ove", PluralAccusative), ("eve", PluralAccusative)],
                'f' => &[("e", Genitive), ("i", Dative), ("u", Accusative), ("om", Instrumental)],
                'n' => &[("a", Genitive), ("u", Dative), ("om", Instrumental), ("em", Instrumental)],
                _ => &[("i", Genitive)],
            };
            let mut add = |key: String, base, case| {
                map.insert(key, Noun { from, to, nominative: nominative.to_owned(), accusative: accusative.to_owned(), plural, base, case });
            };
            for (ending, case) in forms {
                add(format!("{stem}{ending}"), false, *case);
            }
            if from == 'f' || from == 'm' {
                add(format!("{}i", crate::lexemes::sibilant(stem)), false, if from == 'f' { Dative } else { Plural });
            }
            add(name.to_owned(), true, if from == 'f' { Nominative } else { Base });
        }
        map
    })
}

const QUANTITY: &str = " pet šest sedam osam devet deset jedanaest dvanaest petnaest dvadeset trideset četrdeset pedeset sto stotinu hiljadu \
    mnogo puno nekoliko više manje previše koliko toliko dosta milion ";
const HARD: &str = " ov t on njegov njihov njen njezin jedn svak nek ist nov star velik mal dobr lijep lep cijel cel čitav \
    bijel bel crn crven plav žut zelen siv smeđ čist prljav prv drug četvrt pet zadnj posljednj prošl opasn jedin vlastit sopstven \
    hladn topl skup jeftin mlad posebn ozbiljn ogromn golem malen grozn čudn glup običn zajedničk privatn javn \
    obiteljsk porodičn školsk gradsk nikakv kakv takv ovakv onakv prazn pun prav poznat tajn službен iskren montiran državn modn voćn lažn gumen jeben proklet sporedn tjedn mjesečn nedeljn noćn dnevn glavn širok dug kratk visok nisk usk \
    lijev lev desn prekrasn divn odličn dosadn važn jak slab brz spor debel tank prastar svak staln životn iznenadn neočekivan rajsk ljetn letn zimsk morsk ";
const SOFT: &str = " moj tvoj svoj naš vaš koj čij treć domać vruć iduć sljedeć sledeć najbolj najgor najveć najmanj \
    bolj gor već manj današnj jučerašnj sutrašnj novogodišnj viš niž slijedeć godišnj večernj stražnj prednj gornj donj srednj loš ";

/// Nastavci prideva po rodu i padežu.
fn split(word: &str, gender: char, case: Case) -> Option<(String, bool)> {
    use Case::*;
    let word = match word {
        "mog" | "moga" => "mojeg", "tvog" | "tvoga" => "tvojeg", "svog" | "svoga" => "svojeg",
        "mom" | "mome" if gender != 'f' => "mojem", "tvom" | "tvome" if gender != 'f' => "tvojem", "svom" | "svome" if gender != 'f' => "svojem",
        w => w,
    };
    if gender == 'm' && matches!(case, Base | Nominative | Accusative) {
        let stem = match word {
            "ovaj" => "ov", "taj" => "t", "onaj" => "on", "jedan" => "jedn",
            "takav" => "takv", "ovakav" => "ovakv", "onakav" => "onakv", "kakav" => "kakv", "nikakav" => "nikakv",
            "njegov" | "njihov" | "njen" | "njezin" | "moj" | "tvoj" | "svoj" | "naš" | "vaš" => word,
            // „ti” i „oni” su druge zamenice, a „pravi” i „puni” su i glagoli.
            "ti" | "oni" | "ovi" | "jedni" | "pravi" | "puni" | "napasti" => return None,
            _ => match word.strip_suffix('i') {
                Some(stem) => stem,
                // „Ogroman otok”, „dobar vrt”: kratki oblik.
                None => return short_stem(word).map(|stem| { let soft = is_soft(&stem); (stem, soft) }),
            },
        };
        return known(stem).or_else(|| by_ending(stem, false));
    }
    // Kraći oblici: „o njihovu okolišu”, „iz njezina ureda”.
    if gender != 'f' {
        let short = match case { Genitive if gender == 'm' => word.strip_suffix('a'), Dative => word.strip_suffix('u'), _ => None };
        if let Some(stem) = short.filter(|s| matches!(*s, "njegov" | "njihov" | "njen" | "njezin")) {
            return Some((stem.to_owned(), false));
        }
    }
    let endings: &[&str] = match (gender, case) {
        ('m' | 'n', Genitive) => &["oga", "ega", "og", "eg"],
        ('m' | 'n', Dative) => &["ome", "omu", "emu", "om", "em"],
        ('m' | 'n', Instrumental) => &["im"],
        ('m', Plural) => &["i"],
        ('m', PluralAccusative) => &["e"],
        ('n', Base) => &["o", "e"],
        ('f', Nominative) => &["a"],
        ('f', Accusative) => &["u"],
        ('f', Genitive) => &["e"],
        ('f', Dative) => &["oj"],
        ('f', Instrumental) => &["om"],
        _ => return None,
    };
    if gender == 'n' && case == Base && ADVERBS.split_whitespace().any(|a| a == word) {
        return None;
    }
    endings.iter().filter_map(|e| word.strip_suffix(e)).find_map(|stem| known(stem).or_else(|| by_ending(stem, true)))
}

fn is_soft(stem: &str) -> bool {
    stem.ends_with(['ć', 'č', 'š', 'ž', 'đ', 'j'])
}

/// Prilozi koji liče na prideve srednjeg roda: „vjerojatno razdoblje…”.
const ADVERBS: &str = " stvarno vjerojatno vjerovatno verovatno navodno trenutno konačno sigurno potpuno ponovno ponovo posebno izravno redovno redovito \
    obično uobičajeno slično istodobno istovremeno naravno nužno zasebno normalno službeno osobno očajno stalno normalno zajedno ";

/// Pridevi po završetku osnove, kojih nema u spiskovima. Osnove na koje se završavaju
/// i glagoli („pritisni”, „padne”) nisu ovde.
fn by_ending(stem: &str, inflected: bool) -> Option<(String, bool)> {
    const ENDINGS: [&str; 46] = ["ntn", "ln", "jn", "vn", "šn", "žn", "čn", "arn", "ern", "orn", "turn", "otn", "atn", "odn", "redn", "bn", "usn", "asn", "osn",
        "azn", "ezn", "ozn", "zdan", "ljen", "šen", "žen", "čen", "ćen", "đen", "šten", "tven", "zden", "aren", "oren", "ovan", "isan", "iran", "azan", "ovit",
        "ljiv", "ajuć", "ujuć", "teć", "vruć", "ahn", "ast"];
    let long = stem.chars().count();
    let verb = matches!(stem, "počn" | "začn" | "otpočn" | "započn" | "ubodn" | "probodn" | "pokaren" | "otvoren");
    let comparative = long > 6 && ["nij", "tij", "vij", "čij"].iter().any(|e| stem.ends_with(e));
    let participle = inflected && long > 5 && stem.ends_with("nut");
    (long > 4 && !verb && ENDINGS.iter().any(|e| stem.ends_with(e)) || comparative || participle
        || matches!(stem, "otvoren" | "tešk" | "žensk" | "mušk" | "božićn" | "vražj"))
        .then(|| (stem.to_owned(), is_soft(stem)))
}

/// „Ogroman” → „ogromn”, „plodan” → „plodn”, „zatvoren” → „zatvoren”.
fn short_stem(word: &str) -> Option<String> {
    if let Some(form) = adjective(word, 'm', 'f') {
        return form.strip_suffix('a').map(str::to_owned);
    }
    if matches!(word, "kapetan" | "ocean" | "okean" | "divan" | "orman" | "roman" | "šaman" | "organ" | "plan" | "ekran") {
        return None;
    }
    if let Some(stem) = word.strip_suffix("an").map(|s| format!("{s}n")).filter(|s| by_ending(s, true).is_some()) {
        return Some(stem);
    }
    if word.chars().count() > 5 && ["ovit", "ljiv", "ast", "čen", "šen", "žen", "ljen", "đen"].iter().any(|e| word.ends_with(e)) || word == "čitav" {
        return Some(word.to_owned());
    }
    None
}

/// Opisni pridevi u muškom rodu bez „ovaj”, „moj”: „dobar izgovor”, a ne „dobri izgovor”.
fn indefinite(stem: &str) -> Option<&'static str> {
    // „Novi put”, „crni džemper”, „javni čas”: ovde je i dugi oblik običan.
    if matches!(stem, "nov" | "star" | "velik" | "mal" | "cijel" | "cel" | "crn" | "bijel" | "bel" | "plav" | "crven" | "zelen" | "žut" | "siv" | "javn" | "privatn" | "poznat" | "brz" | "pun") {
        return None;
    }
    SHORT.split_whitespace().filter_map(|p| p.split_once(':')).find(|(_, s)| *s == stem).map(|(m, _)| m)
}

/// Određen je pridev iza pokazne ili prisvojne zamenice.
fn definite(stem: &str) -> bool {
    matches!(stem, "ov" | "t" | "on" | "moj" | "tvoj" | "svoj" | "naš" | "vaš" | "njegov" | "njihov" | "njen" | "njezin" | "prv" | "drug" | "jedin")
}

fn known(stem: &str) -> Option<(String, bool)> {
    let inside = |list: &str| !stem.is_empty() && list.split_whitespace().any(|s| s == stem);
    // Odnosni pridevi na -ski, -čki, -ški („italijanska”) ne mogu se pomešati sa glagolom.
    let relational = stem.chars().count() > 5 && ["sk", "čk", "šk", "aln", "ičn", "ivn", "ovit", "evn", "ovn", "avn", "ajn", "ojn", "ebn", "obn", "učn", "ečn", "ažn", "ožn", "ljen", "šen", "žen", "čen", "ćen", "đen", "ovan", "isan", "iran"].iter().any(|e| stem.ends_with(e));
    (relational || inside(HARD) || inside(SOFT)).then(|| (stem.to_owned(), stem.ends_with(['ć', 'č', 'š', 'ž', 'đ', 'j'])))
}

fn join(stem: &str, soft: bool, gender: char, case: Case) -> String {
    use Case::*;
    let ending = match (gender, case) {
        ('f', Nominative | Base) => "a",
        ('f', Accusative) => "u",
        ('f', Genitive | Plural | PluralAccusative) => "e",
        ('f', Dative) => "oj",
        ('f', Instrumental) => "om",
        ('n', Nominative | Accusative | Base) => if soft { "e" } else { "o" },
        ('n', Plural | PluralAccusative) => "a",
        ('m', Plural) => "i",
        ('m', PluralAccusative) => "e",
        (_, Genitive) => if soft { "eg" } else { "og" },
        (_, Dative) => if soft { "em" } else { "om" },
        (_, Instrumental) => "im",
        _ => match stem {
            "ov" => return "ovaj".into(),
            "t" => return "taj".into(),
            "on" => return "onaj".into(),
            "jedn" => return "jedan".into(),
            "takv" | "ovakv" | "onakv" | "kakv" | "nikakv" => return format!("{}av", &stem[..stem.len() - 1]),
            "njegov" | "njihov" | "njen" | "njezin" | "moj" | "tvoj" | "svoj" | "naš" | "vaš" => "",
            // Prisvojni: „očev sanduk”, „Markov sanduk”, a ne „očevi”.
            _ if stem.chars().count() > 3 && ["ov", "ev", "in"].iter().any(|e| stem.ends_with(e))
                && !matches!(stem, "gotov" | "surov" | "sirov" | "jedin") => "",
            _ => "i",
        },
    };
    match (stem, ending) {
        ("moj" | "tvoj" | "svoj", "eg") => format!("{}g", &stem[..stem.len() - 1]),
        ("moj" | "tvoj" | "svoj", "em") => format!("{}m", &stem[..stem.len() - 1]),
        _ => format!("{stem}{ending}"),
    }
}

/// „Laserska zraka”, „lasersku zraku”: pridev ženskog roda otkriva zrak(u) svetlosti,
/// a ne vazduh („svježeg zraka”).
pub(crate) fn light_beam(key: &str, before: &str) -> bool {
    use Case::*;
    let case = match key {
        "zraka" => Nominative,
        "zraku" => Accusative,
        "zrakom" => Instrumental,
        _ => return false,
    };
    if key == "zraka" && before.chars().count() > 4 && before.ends_with("ih") {
        return true;
    }
    split(before, 'f', case).is_some() || ["svjetlosn", "svetlosn", "sunčev", "gama", "mjesečev"].iter().any(|s| match case {
        Nominative => before.strip_suffix('a') == Some(s),
        Accusative => before.strip_suffix('u') == Some(s),
        _ => before.strip_suffix("om") == Some(s),
    })
}

/// Prisvojni pridev od ličnog imena: „Busterov”, „Ronninom”.
fn possessive(raw: &str, latin: &str, gender: char, case: Case) -> Option<(String, bool)> {
    let named = raw.starts_with(char::is_uppercase) || latin.starts_with("tatin") || latin.starts_with("mamin");
    let stem = match (gender, case) {
        ('m', Case::Base) => latin,
        ('m', Case::Genitive) => latin.strip_suffix("og")?,
        ('m', Case::Dative) => latin.strip_suffix("om").or_else(|| latin.strip_suffix('u'))?,
        ('n', Case::Base) => latin.strip_suffix('o')?,
        ('f', Case::Nominative) => latin.strip_suffix('a')?,
        ('f', Case::Accusative) => latin.strip_suffix('u')?,
        _ => return None,
    };
    // „Očeva škrinja” → „očev sanduk”.
    let family = matches!(stem, "očev" | "majčin" | "bratov" | "sestrin" | "bakin" | "djedov" | "dedov" | "ujakov" | "stričev" | "tetkin" | "tetin" | "mužev" | "ženin" | "susjedov");
    (family || named && stem.chars().count() > 4 && ["ov", "ev", "in"].iter().any(|e| stem.ends_with(e))).then(|| (stem.to_owned(), false))
}

/// Da li reč ispred imenice traži akuzativ. `gender` je rod imenice pre zamene.
fn takes_object(words: &[String], gender: char) -> bool {
    let mut words = words.iter().rev().map(String::as_str)
        .skip_while(|w| matches!(*w, "mi" | "ti" | "mu" | "joj" | "nam" | "vam" | "im" | "i" | "malo" | "opet" | "odmah" | "samo" | "potpuno" | "sasvim" | "posve" | "vrlo" | "jako"));
    let Some(last) = words.next() else { return false };
    let auxiliary = |w: &str| matches!(w, "sam" | "si" | "smo" | "ste" | "nisam" | "nisi" | "nismo" | "niste");
    let copula = |w: &str| matches!(w, "bio" | "bila" | "bilo" | "bili" | "bile" | "biti" | "postati" | "ostati" | "postao" | "postala"
        | "postali" | "ostao" | "ostala" | "ostali" | "došao" | "došla" | "prošao" | "prošla" | "prošlo");
    let ends = |w: &str, list: &[&str]| list.iter().any(|e| w.ends_with(e));
    if matches!(last, "u" | "na" | "za" | "kroz" | "uz" | "niz" | "već") {
        return true;
    }
    // „Kontaktirat ću ured”: krnji infinitiv ispred enklitike.
    if matches!(last, "ću" | "ćeš" | "ćemo" | "ćete")
        && words.clone().next().is_some_and(|w| ends(w, &["at", "it", "et", "ut"]) && !matches!(w, "bit" | "postat" | "ostat" | "opet" | "pet"))
    {
        return true;
    }
    if copula(last) {
        return false;
    }
    if auxiliary(last) {
        return words.next().is_some_and(|w| !copula(w) && w.chars().count() > 3
            && ends(w, &["ao", "io", "eo", "uo", "la", "li", "le"]) && !matches!(w, "ali" | "bila" | "hvala" | "dole"));
    }
    // „Ugradio je stolac”: prelazni glagol ima objekat i u trećem licu.
    if transitive(last) || last == "je" && words.clone().next().is_some_and(|w| transitive(w)) {
        return true;
    }
    // „Osvojili su teritorij”: imenica u jednini nije subjekat množine.
    if last == "su" && words.clone().next().is_some_and(|w| !copula(w) && w.chars().count() > 4 && w.ends_with("li")) {
        return true;
    }
    // „Nisam obraćala pozornost”: subjekat je prvo ili drugo lice.
    if last.chars().count() > 3 && ends(last, &["ao", "io", "eo", "uo", "la", "li", "le"]) && words.take(4).any(auxiliary) {
        return true;
    }
    // Radni pridev u drugom rodu ne može imati ovu imenicu kao subjekat.
    if last.chars().count() > 4 {
        if gender != 'm' && ends(last, &["ao", "io", "eo", "uo"]) || gender == 'm' && ends(last, &["ala", "ila", "ela", "ula"]) {
            return true;
        }
        if last.ends_with("li") || ends(last, &["iću", "aću", "eću", "uću"]) {
            return true;
        }
        if ends(last, &["ati", "iti", "eti", "uti", "sti", "ći"]) && !ends(last, &["osti", "veći", "sreći"]) {
            return true;
        }
    }
    if matches!(last, "sam" | "nisam" | "jesam" | "budem" | "budemo" | "budete" | "budeš" | "ćemo" | "nećemo" | "ćete" | "nećete" | "ćeš"
        | "nećeš" | "naš" | "vaš" | "baš" | "samo" | "tamo" | "ovamo" | "ovim" | "tim" | "onim" | "njim" | "svim" | "kojim" | "zatim"
        | "sasvim" | "postajem" | "dolazim" | "jesmo" | "jeste" | "dakle" | "problem" | "osim" | "napamet") {
        return false;
    }
    matches!(last, "poštedi" | "uništi" | "spasi" | "napusti" | "rezerviši" | "naruči" | "napravi" | "dam" | "daš" | "daj" | "dajte" | "dodaj" | "dodajte" | "uzmi" | "uzmite" | "otvori" | "zatvori" | "zovi" | "nazovi" | "nazovite"
        | "provjeri" | "proveri" | "pogledaj" | "naći" | "steći" | "gledaj" | "pokaži" | "pošalji" | "drži" | "donesi" | "stavi" | "kupi" | "zalij"
        | "čuvaj" | "pritisni" | "pusti" | "traži" | "ima" | "imaš" | "voli" | "želi" | "hoće" | "hoću" | "neće" | "neću" | "vode" | "vodi" | "vodim" | "vidi" | "shvaća" | "shvata" | "otvara"
        | "pravi" | "odvlači" | "odvlače" | "privlači" | "privlače" | "skreću" | "skreće" | "imaju" | "vole" | "žele" | "vide")
        || last.chars().count() > 3 && ends(last, &["am", "em", "im", "amo", "emo", "imo", "aš", "eš", "iš", "ate", "ete", "ite"])
}

/// Imenica promenjenog roda, da bi se posle nje prilagodili glagol, pridev i „koji”.
pub(crate) struct Link { pub after: usize, from: char, to: char, case: Case, copula: bool }

/// Vraća bolji oblik zamene i po potrebi prepravlja prideve na kraju `out`.
/// Uz njega ide i veza za reči posle imenice; `after` upisuje pozivalac.
pub(crate) fn agree(key: &str, target: &str, out: &mut String) -> (Option<String>, Option<Link>) {
    // „moj ured” → „moja kancelarija” je gotov izraz: ostaje samo ono posle njega.
    let direct = nouns().get(key).filter(|n| !n.base || n.nominative == target);
    let Some(noun) = direct else {
        let inner = key.match_indices(' ').find_map(|(i, _)| nouns().get(&key[i + 1..]));
        // „odvjetnički ured” je izraz, ali „taj” i „kontaktiraj” ispred njega i dalje važe.
        if let Some(n) = inner.filter(|n| n.base && n.from != 'i' && n.from != 'f' && n.to == 'f' && target.ends_with(&n.nominative)
            && target.split(' ').all(|w| w.ends_with('a')))
        {
            let accusative = target.split(' ').map(|w| format!("{}u", &w[..w.len() - 1])).collect::<Vec<_>>().join(" ");
            let whole = Noun { from: n.from, to: 'f', nominative: target.to_owned(), accusative, plural: None, base: true, case: Case::Base };
            let mut case = Case::Base;
            let form = reshape(key, &whole, out, &mut case, false);
            copula_before(out, n.from, 'f', case);
            return (form, Some(Link { after: 0, from: n.from, to: 'f', case, copula: false }));
        }
        let link = inner.and_then(|n| {
            let ends = |form: &str| target.strip_suffix(form).is_some_and(|rest| rest.is_empty() || rest.ends_with(' '));
            let preposition = key.split(' ').next().is_some_and(|w| matches!(w, "u" | "na" | "za" | "kroz" | "uz" | "pod" | "pred"));
            let case = if !n.base { n.case }
                else if !preposition && ends(&n.nominative) { Case::Nominative }
                else if ends(&n.accusative) { Case::Accusative } else { return None };
            Some(Link { after: 0, from: gender(n.from), to: n.to, case, copula: false })
        });
        return (None, link.filter(|l| l.from != l.to));
    };
    let mut case = noun.case;
    let apart = detached(out, noun);
    // „Kako bi planet postao”: pomoćni glagol je već ispred imenice.
    let conditional = out.split_whitespace().rev().take(2).any(|w| matches!(w, "bi" | "би")) && out.ends_with(char::is_whitespace);
    let form = reshape(key, noun, out, &mut case, apart.as_ref().is_some_and(|a| a.object));
    if let Some(a) = &apart {
        replace(out, a.start, a.start + a.raw.len(), &a.raw, &join(&a.stem, a.soft, noun.to, case));
    }
    if noun.base {
        copula_before(out, gender(noun.from), noun.to, case);
    }
    let link = Link { after: 0, from: gender(noun.from), to: noun.to, case, copula: apart.is_some_and(|a| !a.object) || conditional };
    (form, Some(link).filter(|l| l.from != l.to))
}

/// „Ovo bi vam bio” + „kancelarija” → „bila”. Samo kad rečenica do glagola nema drugi
/// mogući subjekat: „Indija je bila” + „ostrvo” ostaje isto.
fn copula_before(out: &mut String, from: char, to: char, case: Case) {
    if from == to || !matches!(case, Case::Nominative | Case::Base) {
        return;
    }
    let form = |g: char| match g { 'm' => "bio", 'f' => "bila", _ => "bilo" };
    let clause = out.rfind(['.', '!', '?', ',', ':', ';', '…', '"', '„', '>', '-', '–', '(']).map_or(0, |i| i + out[i..].chars().next().map_or(1, char::len_utf8));
    let words: Vec<(usize, String)> = out[clause..].split_whitespace()
        .map(|w| (w.as_ptr() as usize - out.as_ptr() as usize, script::to_latin(w).unwrap_or_else(|| w.to_owned()).to_lowercase())).collect();
    let Some(at) = words.iter().rposition(|(_, w)| w == form(from)) else { return };
    const EMPTY: &str = " to ovo ono tamo ovdje ovde ondje onde tu je bi nije ne da i a ali jer ako kad kada mi ti mu joj nam vam im možda sigurno danas sutra sinoć jučer juče \
        nekad nekada jednom prije pre onda tada zar li ";
    let empty = |w: &str| EMPTY.split_whitespace().any(|e| e == w);
    let start = words[..at].iter().rposition(|(_, w)| matches!(w.as_str(), "da" | "jer" | "ako" | "kad" | "kada")).unwrap_or(0);
    // Između glagola i imenice sme biti samo opis te imenice.
    let described = words[at + 1..].iter().all(|(_, w)| {
        empty(w) || matches!(w.as_str(), "vrlo" | "jako" | "baš" | "samo" | "zaista" | "stvarno" | "jedan" | "jedna" | "jedno" | "naš" | "naša" | "naše")
            || split(w, to, Case::Nominative).is_some() || split(w, to, Case::Base).is_some()
    });
    // „Bilo kakva garancija” nije glagol.
    let any = words.get(at + 1).is_some_and(|(_, w)| ["kakv", "koj", "čij", "kolik"].iter().any(|s| w.starts_with(s)));
    if any || !described || words.len() - at > 5 || !words[start..at].iter().all(|(_, w)| empty(w)) {
        return;
    }
    let start = words[at].0;
    let raw = out[start..].split_whitespace().next().unwrap_or_default().to_owned();
    replace(out, start, start + raw.len(), &raw, form(to));
}

fn gender(kind: char) -> char {
    if kind == 'i' { 'f' } else { kind }
}

/// Zamenica koju od imenice deli enklitika: „vaš je ured”, „cijeli ću ured”.
struct Detached { start: usize, raw: String, stem: String, soft: bool, object: bool }

fn detached(out: &str, noun: &Noun) -> Option<Detached> {
    let from = gender(noun.from);
    if from == noun.to || !matches!(noun.case, Case::Base | Case::Nominative | Case::Accusative) {
        return None;
    }
    let mut end = out.len();
    let mut object = None;
    let mut adjectives = 0;
    for _ in 0..6 {
        let head = out[..end].trim_end();
        let start = head.char_indices().rev().take_while(|(_, c)| c.is_alphabetic()).last().map(|(i, _)| i)?;
        if head.len() == end {
            return None;
        }
        end = start;
        let raw = &head[start..];
        let word = script::to_latin(raw).unwrap_or_else(|| raw.to_owned()).to_lowercase();
        match word.as_str() {
            "je" | "će" | "bi" => object = Some(object.unwrap_or(false)),
            // Prvo i drugo lice, i množina, ne mogu imati ovu imenicu kao subjekat.
            "sam" | "si" | "smo" | "ste" | "su" | "ću" | "ćeš" | "ćemo" | "ćete" => object = Some(true),
            "se" | "mi" | "ti" | "mu" | "joj" | "nam" | "vam" | "im" => {}
            _ => {
                let (stem, soft) = split(&word, from, noun.case)?;
                let Some(object) = object else {
                    adjectives += 1;
                    if adjectives > 2 { return None }
                    continue;
                };
                // „To je računalo”: „to” je ovde subjekat.
                let own = matches!(stem.as_str(), "moj" | "tvoj" | "svoj" | "naš" | "vaš" | "njegov" | "njihov" | "njen" | "njezin" | "cijel" | "cel")
                    || from != 'n' && matches!(stem.as_str(), "ov" | "t" | "on");
                return own.then(|| Detached { start, raw: raw.to_owned(), stem, soft, object });
            }
        }
    }
    None
}

fn reshape(key: &str, noun: &Noun, out: &mut String, link_case: &mut Case, forced: bool) -> Option<String> {
    // Reči pre imenice, dok ih deli samo razmak ili prelom istog titla.
    let mut tail: Vec<(usize, String)> = Vec::new();
    let mut end = out.len();
    while tail.len() < 6 && out[..end].ends_with(char::is_whitespace) {
        let head = out[..end].trim_end();
        let start = head.char_indices().rev().take_while(|(_, c)| c.is_alphabetic()).last().map(|(i, _)| i);
        let Some(start) = start else { break };
        tail.push((start, script::to_latin(&head[start..]).unwrap_or_else(|| head[start..].to_owned())));
        end = start;
    }
    let lower: Vec<String> = tail.iter().map(|(_, w)| w.to_lowercase()).collect();

    // Imenica ženskog roda na suglasnik: pridevi su već u ženskom rodu.
    if noun.from == 'i' {
        let last = lower.first().map_or("", String::as_str);
        if !noun.base && noun.to == 'f' {
            let stem = noun.nominative.strip_suffix('a')?;
            // „Radničkih obitelji” → „radničkih porodica”.
            if last.ends_with("ih") && last.chars().count() > 4 && key == "obitelji" {
                return Some(noun.nominative.clone());
            }
            let ending = if last.ends_with("oj") && !matches!(last, "moj" | "tvoj" | "svoj") { "i" }
                else if last.ends_with("om") && last.len() > 3 { "om" } else { return None };
            return Some(format!("{stem}{ending}"));
        }
        let context: Vec<String> = lower.iter().rev().cloned().collect();
        let modified = last.ends_with('u') && last.len() > 1
            && !matches!(last, "su" | "nisu" | "jesu" | "budu" | "ću" | "neću" | "postaju" | "mu" | "tu");
        if noun.to == 'f' {
            return (modified || takes_object(&context, 'f')).then(|| noun.accusative.clone());
        }
    }

    let from = gender(noun.from);
    // Koliko reči ispred imenice pripada njoj.
    let options: &[Case] = if noun.from == 'i' && !noun.base { &[Case::Genitive, Case::Dative] } else if noun.from == 'i' { &[Case::Accusative, Case::Nominative] } else { std::slice::from_ref(&noun.case) };
    let (case, found) = options.iter().map(|&case| {
        let found: Vec<(String, bool)> = tail.iter().zip(&lower).take(3)
            .map_while(|((_, raw), w)| split(w, from, case).or_else(|| possessive(raw, w, from, case))).collect();
        (case, found)
    }).max_by_key(|(_, found)| found.len())?;
    // „Prekrivajući ovaj planet”: ispred zamenice je glagolski prilog, a ne pridev.
    let verbal = (1..found.len()).find(|&i| definite(&found[i - 1].0) && lower[i].ends_with("ući"));
    let found = &found[..verbal.unwrap_or(found.len())];

    let before = lower.get(found.len()).map_or("", String::as_str);
    if case == Case::Genitive {
        // „dva desetljeća” → „dvije decenije”, „dvije snimke” → „dva snimka”.
        let numeral = match (before, noun.to) {
            ("dva", 'f') => "dvije",
            ("oba", 'f') => "obje",
            ("dvije" | "dve", 'm' | 'n') => "dva",
            ("obje" | "obe", 'm' | 'n') => "oba",
            _ => "",
        };
        if !numeral.is_empty() && from != noun.to {
            let (start, raw) = &tail[found.len()];
            let end = *start + out[*start..].find(char::is_whitespace)?;
            replace(out, *start, end, raw, numeral);
            return None;
        }
        if matches!(before, "tri" | "četiri") {
            return None;
        }
        // „pet desetljeća”, „starih bombona”: genitiv množine.
        if noun.to == 'f' && from != 'f' && (before.ends_with("ih") && before.len() > 4 || QUANTITY.split_whitespace().any(|q| q == before)
            || tail.is_empty() && crate::engine::plural_count(out.rsplit(['\n', '-', '>']).next().unwrap_or(""))) {
            let stem = noun.nominative.strip_suffix('a')?;
            let mut end = stem.chars().rev();
            let vowel = |c: Option<char>| c.is_none_or(|c| "aeiou".contains(c));
            let cluster = !vowel(end.next()) && !vowel(end.next());
            return Some(if cluster { format!("{stem}i") } else { noun.nominative.clone() });
        }
    }
    // „Mnogo razina” → „mnogo nivoa”, „nekoliko snimaka” → „nekoliko snimaka”.
    if noun.from == 'f' && noun.base && QUANTITY.split_whitespace().any(|q| q == before && !matches!(q, "više" | "manje")) {
        return Some(match (noun.nominative.as_str(), noun.plural) {
            ("snimak", _) => "snimaka".to_owned(),
            (_, Some((plural, _))) if plural.ends_with("vi") || plural.ends_with("oi") => format!("{}a", &plural[..plural.len() - 1]),
            (nominative, _) => format!("{}a", nominative.trim_end_matches(['o', 'e'])),
        });
    }
    // „Ove razine” je i množina, pa se jednina uzima samo iza predloga.
    if noun.from == 'f' && case == Case::Genitive && !lower.get(found.len()).is_some_and(|w| matches!(w.as_str(),
        "do" | "od" | "iz" | "s" | "sa" | "bez" | "zbog" | "nakon" | "poslije" | "posle" | "kod" | "oko" | "preko" | "protiv" | "uslijed" | "usled"
        | "evo" | "eto" | "nema" | "radi" | "pola" | "broj" | "vrata" | "kraja" | "ispod" | "iznad" | "iza" | "ispred" | "između" | "umjesto" | "umesto" | "kraj" | "pored" | "pokraj" | "duž" | "blizu" | "unutar" | "izvan")) {
        // Bez predloga: „Gdje su putovnice” → „pasoši”, „uzmi putovnice” → „pasoše”.
        let (nominative, accusative) = noun.plural?;
        let context: Vec<String> = lower[found.len()..].iter().rev().cloned().collect();
        let (case, form) = if takes_object(&context, from) { (Case::PluralAccusative, accusative) }
            else if ["aj", "ajte", "jte"].iter().any(|e| before.ends_with(e)) && !matches!(before, "kraj" | "čaj" | "sjaj" | "zmaj" | "raj") {
                (Case::PluralAccusative, accusative)
            }
            else if matches!(before, "" | "su" | "nisu" | "i" | "ali" | "a" | "gdje" | "gde" | "bi" | "da" | "kad" | "kada" | "kako" | "jer" | "dok" | "ako" | "ni" | "ili" | "jesu") { (Case::Plural, nominative) }
            else if !found.is_empty() { (Case::PluralAccusative, accusative) }
            else { return None };
        *link_case = case;
        for ((start, raw), (stem, soft)) in tail.iter().zip(found) {
            let end = *start + out[*start..].find(char::is_whitespace)?;
            replace(out, *start, end, raw, &join(stem, *soft, noun.to, case));
        }
        return Some(form.to_owned());
    }
    let mut case = case;
    let mut result = None;
    if case == Case::Base {
        let context: Vec<String> = lower[found.len()..].iter().rev().cloned().collect();
        let object = forced || takes_object(&context, from);
        case = if object { Case::Accusative } else { Case::Nominative };
        if object && noun.nominative != noun.accusative {
            result = Some(noun.accusative.clone());
        }
    }
    if noun.from == 'i' && noun.base && found.is_empty() {
        let context: Vec<String> = lower.iter().rev().cloned().collect();
        case = if takes_object(&context, from) { Case::Accusative } else { Case::Nominative };
    }
    *link_case = case;
    // „Prošao je tjedan”, „kako ti je prošao prvi tjedan”: glagol ispred subjekta.
    if case == Case::Nominative && from != noun.to {
        let mut before = found.len();
        if lower.get(before).is_some_and(|w| w == "je") {
            before += 1;
        }
        // „Trebao mi je stroj”.
        let dative = before > found.len() && lower.get(before).is_some_and(|w| matches!(w.as_str(), "mi" | "ti" | "mu" | "joj" | "nam" | "vam" | "im"));
        if dative {
            before += 1;
        }
        // „Je li se javio ured”: uz „se” imenica ne može biti objekat.
        let reflexive = lower.iter().skip(before + 1).take(2).any(|w| w == "se");
        if let Some(new) = lower.get(before).filter(|w| {
            reflexive && participle(w, from, noun.to).is_some() || participle(w, from, 'm').is_some_and(|m| dative && m == "trebao" || matches!(m.as_str(), "prošao" | "došao" | "stigao" | "ostao" | "nestao" | "propao" | "pao" | "trajao"))
        }).and_then(|w| participle(w, from, noun.to)) {
            let (start, raw) = &tail[before];
            let end = *start + out[*start..].find(char::is_whitespace)?;
            // Dužina se menja samo iza `start`, pa prvo sredi prideve bliže imenici.
            for ((start, raw), (stem, soft)) in tail.iter().zip(found) {
                let end = *start + out[*start..].find(char::is_whitespace)?;
                replace(out, *start, end, raw, &join(stem, *soft, noun.to, case));
            }
            replace(out, *start, end, raw, &new);
            return result;
        }
    }
    let singular = noun.to == 'm' && from != 'm' && matches!(case, Case::Nominative | Case::Accusative | Case::Base);
    let fixed = found.iter().any(|(stem, _)| definite(stem));
    for ((start, raw), (stem, soft)) in tail.iter().zip(found) {
        let end = *start + out[*start..].find(char::is_whitespace)?;
        let short = if singular && !fixed { indefinite(stem) } else { None };
        replace(out, *start, end, raw, &short.map_or_else(|| join(stem, *soft, noun.to, case), str::to_owned));
    }
    result
}

fn replace(out: &mut String, start: usize, end: usize, raw: &str, new: &str) -> usize {
    let mut new = crate::engine::match_case(raw, new);
    if out[start..end].chars().next().is_some_and(script::is_cyrillic) {
        new = script::to_cyrillic(&new).unwrap_or(new);
    }
    out.replace_range(start..end, &new);
    start + new.len()
}

/// Glagoli na -jeti: „htio”, ali „htjela”.
const YAT: [&str; 17] = ["ht", "usp", "živ", "žel", "vol", "vid", "let", "sm", "gor", "trp", "vrijed", "vis", "sjed", "star", "bol", "smrd", "um"];

/// Radni pridev u drugom rodu: „bio” → „bila”, „došao” → „došla”.
fn participle(word: &str, from: char, to: char) -> Option<String> {
    // Osnova je oblik ženskog roda bez završnog „a”.
    let stem = if from == 'm' {
        if matches!(word, "išao" | "došao" | "prošao" | "otišao" | "našao" | "izašao" | "ušao" | "zašao" | "prešao" | "sišao" | "pošao" | "obišao") {
            format!("{}l", word.strip_suffix("ao")?)
        } else if ["rekao", "mogao", "stigao", "ispekao", "vukao", "digao", "legao", "pukao", "crkao", "istekao"].iter().any(|e| word.ends_with(e)) {
            format!("{}l", word.strip_suffix("ao")?)
        } else if word == "umro" {
            "umrl".to_owned()
        } else if let Some(s) = word.strip_suffix("io").filter(|s| s.chars().count() > 1 && YAT.iter().any(|y| s.ends_with(y))) {
            format!("{s}jel")
        } else if ["ao", "io", "eo", "uo"].iter().any(|e| word.ends_with(e)) && word.chars().count() > 2
            && !matches!(word, "kao" | "dio" | "deo" | "radio" | "video" | "studio" | "posao" | "ceo" | "cio" | "beo" | "zao" | "topao" | "veseo" | "kiseo" | "debeo" | "zreo" | "duo" | "trio" | "rodeo") {
            format!("{}l", &word[..word.len() - 1])
        } else {
            return None;
        }
    } else {
        let stem = word.strip_suffix(if from == 'f' { 'a' } else { 'o' })?;
        if !stem.ends_with('l') || matches!(stem, "mal" | "bijel" | "bel" | "cijel" | "cel" | "vesel" | "topl" | "zl" | "gol" | "debel" | "zrel"
            | "kisel" | "smjel" | "smel" | "svijetl" | "svetl" | "okrugl" | "nagl" | "škol" | "hval" | "sal" | "šal" | "kol" | "smol" | "trul"
            | "sel" | "tijel" | "tel" | "djel" | "del" | "čel" | "odijel" | "odel" | "dol" | "gril" | "svil" | "vil" | "pil" | "sil") {
            return None;
        }
        stem.to_owned()
    };
    Some(match to {
        'f' => format!("{stem}a"),
        'n' => format!("{stem}o"),
        _ => {
            let body = stem.strip_suffix('l')?;
            match body.strip_suffix("je").filter(|b| b.chars().count() > 1 && YAT.iter().any(|y| b.ends_with(y))) {
                Some(b) => format!("{b}io"),
                None if body.ends_with('r') => format!("{body}o"),
                None if body.ends_with(['a', 'i', 'e', 'u']) => format!("{body}o"),
                None => format!("{body}ao"),
            }
        }
    })
}

/// Pridevi čiji se kratki muški oblik ne izvodi prostim dodavanjem nastavka.
const SHORT: &str = " normalan:normaln prazan:prazn važan:važn dosadan:dosadn zabavan:zabavn odličan:odličn grozan:grozn strašan:strašn užasan:užasn \
    opasan:opasn udoban:udobn hladan:hladn miran:mirn siguran:sigurn potreban:potrebn besplatan:besplatn sličan:sličn sjajan:sjajn čudan:čudn \
    ružan:ružn tužan:tužn mračan:mračn glasan:glasn jasan:jasn tačan:tačn točan:točn ozbiljan:ozbiljn predivan:predivn divan:divn \
    prekrasan:prekrasn krasan:krasn privatan:privatn javan:javn ukusan:ukusn moćan:moćn snažan:snažn nužan:nužn koristan:korisn \
    bitan:bitn ogroman:ogromn neuredan:neuredn uredan:uredn spreman:spremn dostupan:dostupn dovoljan:dovoljn kratak:kratk težak:tešk \
    sladak:slatk uzak:usk nizak:nisk mokar:mokr dobar:dobr mrtav:mrtv topao:topl veseo:vesel beo:bel ceo:cel cijel:cijel kiseo:kisel debeo:debel \
    lijep:lijep lep:lep nov:nov star:star loš:loš spor:spor brz:brz dug:dug lagan:lagan lak:lak pun:pun skup:skup jeftin:jeftin čist:čist prljav:prljav \
    suh:suh suv:suv vruć:vruć gotov:gotov poznat:poznat crn:crn plav:plav bijel:bijel žut:žut siv:siv svjež:svjež svež:svež jak:jak slab:slab širok:širok \
    dubok:dubok visok:visok glup:glup lud:lud velik:velik zauzet:zauzet mali:mal bolji:bolj gori:gor veći:već manji:manj ljepši:ljepš lepši:lepš jači:jač duži:duž \
    crven:crven zelen:zelen pust:pust umoran:umorn neugodan:neugodn ugodan:ugodn neprijatan:neprijatn prijatan:prijatn stidljiv:stidljiv \
    zanimljiv:zanimljiv uzbudljiv:uzbudljiv smiješan:smiješn smešan:smešn sretan:sretn srećan:srećn iskren:iskren savršen:savršen strog:strog \
    potpun:potpun hitan:hitn čvrst:čvrst mek:mek tvrd:tvrd oštar:oštr dobrodošao:dobrodošl bezopasan:bezopasn neobičan:neobičn \
    otkazan:otkazan zaključan:zaključan napisan:napisan poslan:poslan zvan:zvan \
    moj:moj tvoj:tvoj naš:naš vaš:vaš njegov:njegov njihov:njihov njezin:njezin njen:njen prvi:prv zadnji:zadnj posljednji:posljednj najbolji:najbolj ";

fn adjective(word: &str, from: char, to: char) -> Option<String> {
    let pairs = || SHORT.split_whitespace().filter_map(|p| p.split_once(':'));
    let regular = |s: &str| s.chars().count() > 5 && ["en", "ovan", "iran", "isan", "azan", "jiv"].iter().any(|e| s.ends_with(e))
        && !matches!(s, "plamen" | "korijen");
    const DROPPED: [(&str, &str); 4] = [("ivan", "ivn"), ("alan", "aln"), ("ičan", "ičn"), ("ilan", "iln")];
    let stem = if from == 'm' {
        pairs().find(|(m, _)| *m == word).map(|(_, s)| s.to_owned())
            .or_else(|| DROPPED.iter().find_map(|(a, b)| word.strip_suffix(a).map(|s| format!("{s}{b}"))))
            .or_else(|| regular(word).then(|| word.to_owned()))?
    } else {
        let stem = if from == 'f' { word.strip_suffix('a')? } else { word.strip_suffix(['o', 'e'])? };
        let known = pairs().any(|(_, s)| s == stem) || DROPPED.iter().any(|(_, b)| stem.ends_with(b)) || regular(stem);
        known.then(|| stem.to_owned())?
    };
    Some(match to {
        'f' => format!("{stem}a"),
        'n' => format!("{stem}{}", if stem.ends_with(['ć', 'č', 'š', 'ž', 'đ', 'j']) { "e" } else { "o" }),
        _ => pairs().find(|(_, s)| *s == stem).map(|(m, _)| m.to_owned())
            .or_else(|| DROPPED.iter().find_map(|(a, b)| stem.strip_suffix(b).map(|s| format!("{s}{a}"))))
            .unwrap_or(stem),
    })
}

/// Sledeća reč od `from`: početak, kraj i mali latinični oblik. Između sme biti
/// samo razmak ili, ako je dozvoljen, zarez.
fn next_word(out: &str, from: usize, comma: bool) -> Option<(usize, usize, String)> {
    let rest = &out[from..];
    let start = rest.find(char::is_alphanumeric)?;
    let gap = rest[..start].trim();
    if start == 0 || !(gap.is_empty() || comma && gap == ",") {
        return None;
    }
    let len = rest[start..].find(|c: char| !c.is_alphanumeric()).unwrap_or(rest.len() - start);
    let raw = &rest[start..start + len];
    let latin = script::to_latin(raw).unwrap_or_else(|| raw.to_owned()).to_lowercase();
    Some((from + start, from + start + len, latin))
}

/// Iza reči nema druge imenice kojoj bi pridev mogao da pripada.
fn last_word(out: &str, end: usize) -> bool {
    next_word(out, end, false).is_none_or(|(_, _, n)| matches!(n.as_str(), "i" | "a" | "ali" | "ili" | "pa" | "te" | "za" | "od" | "do" | "u" | "na" | "o"
        | "po" | "s" | "sa" | "iz" | "kao" | "da" | "nego" | "no" | "jer" | "kad" | "kada" | "ako" | "dok" | "zbog" | "bez" | "prije" | "pre" | "poslije" | "posle"
        | "nakon" | "danas" | "sutra" | "sinoć" | "jučer" | "juče" | "već" | "zar" | "kod" | "ispod" | "iznad" | "što" | "šta" | "samo"))
}

/// Prilagođava reči posle imenice: „žurka je bio” → „žurka je bila”,
/// „snimak na kojoj” → „snimak na kojem”. Staje kod prve reči koju ne prepoznaje.
pub(crate) fn follow(out: &mut String, link: &Link) {
    let &Link { mut after, from, to, case, copula } = link;
    let mut subject = case == Case::Nominative;
    let plural = case == Case::Plural;

    // Odnosna zamenica, sa predlogom ili bez njega.
    if let Some((mut start, mut end, mut word)) = next_word(out, after, true) {
        let preposition = matches!(word.as_str(), "u" | "na" | "za" | "o" | "po" | "od" | "do" | "iz" | "s" | "sa" | "kod" | "bez" | "prema" | "kroz"
            | "oko" | "pored" | "pokraj" | "ispod" | "iznad" | "iza" | "ispred" | "pred" | "nad" | "pod" | "zbog" | "protiv" | "preko" | "nakon" | "poslije" | "posle");
        let mut before = String::new();
        if preposition {
            if let Some((s, e, w)) = next_word(out, end, false).filter(|(_, _, w)| w.starts_with("koj")) {
                before = std::mem::replace(&mut word, w);
                (start, end) = (s, e);
            }
        }
        if word.starts_with("koj") {
            let direct = before.is_empty();
            use Case::*;
            let role = match (from, word.as_str()) {
                ('m', "koji") if plural => Some(Plural),
                ('m', "koji") | ('n', "koje") if !plural => Some(if !direct || relative_object(out, end, from) { Accusative } else { Nominative }),
                ('m' | 'n', "kojeg" | "kojega") => Some(if direct { Accusative } else { Genitive }),
                ('m' | 'n', "kojem" | "kojemu") => Some(Dative),
                ('m' | 'n', "kojim") if !plural => Some(Instrumental),
                ('f', "koja") => Some(Nominative),
                ('f', "koju") => Some(Accusative),
                ('f', "koje") if plural => Some(Plural),
                ('f', "koje") if !direct => Some(Genitive),
                ('f', "kojoj") => Some(Dative),
                ('f', "kojom") => Some(Instrumental),
                _ => None,
            };
            let Some(role) = role else { return };
            let form = if to == 'm' && matches!(role, Nominative | Accusative | Plural) { "koji".to_owned() } else { join("koj", true, to, role) };
            let raw = out[start..end].to_owned();
            after = replace(out, start, end, &raw, &form);
            subject = role == Nominative || role == Plural;
            if !subject {
                return;
            }
        }
    }
    if !subject && !plural {
        return;
    }

    let mut copula = copula;
    let mut reflexive = false;
    for _ in 0..8 {
        let Some((start, end, word)) = next_word(out, after, false) else { return };
        let raw = out[start..end].to_owned();
        let w = word.as_str();
        after = end;
        match w {
            "je" | "nije" | "će" | "neće" | "bi" | "biti" | "bude" | "izgleda" | "mora" | "može" | "treba" | "postaje" | "postane" | "su" | "nisu" => { copula = true; continue }
            // „Stroj da bi disao”: bez glagola ispred, „da” otvara novu rečenicu.
            "da" if !copula => return,
            "se" => { reflexive = true; copula = true; continue }
            "mi" | "ti" | "mu" | "joj" | "nam" | "vam" | "im" | "ga" | "da" | "baš" | "stvarno" | "zaista" | "zbilja" | "doista" | "već" | "još" | "uvijek" | "uvek"
                | "opet" | "ipak" | "uopšte" | "uopće" | "sada" | "sad" | "danas" | "sinoć" | "juče" | "jučer" | "jako" | "vrlo" | "veoma" | "tako" | "malo" | "previše" | "prilično"
                | "pomalo" | "skoro" | "potpuno" | "samo" | "možda" | "uskoro" | "najzad" | "konačno" | "dugo" | "upravo" | "tek" | "gotovo" | "nekad" | "nekada" => continue,
            _ => {}
        }
        if !copula {
            return;
        }
        if plural {
            if let Some(stem) = w.strip_suffix(if from == 'm' { "li" } else { "le" }).filter(|s| s.chars().count() > 1 && *s != "dob") {
                after = replace(out, start, end, &raw, &format!("{stem}l{}", match to { 'f' => "e", 'n' => "a", _ => "i" }));
                if matches!(stem, "bi" | "posta" | "osta") {
                    continue;
                }
                return;
            }
            // „Ceste su zatvorene” → „putevi su zatvoreni”.
            if let Some(new) = w.strip_suffix(if from == 'm' { 'i' } else { 'e' }).filter(|s| (last_word(out, end) || ["jen", "ren", "ovan", "iran", "isan", "azan"].iter().any(|e| s.ends_with(e))) && matches!(from, 'm' | 'f'))
                .filter(|s| adjective(&format!("{s}a"), 'f', 'f').is_some() || from == 'f' && s.chars().count() > 3 && s.ends_with(['k', 'n', 't', 'v', 'r', 'l', 'ć', 'č'])
                    && !matches!(*s, "više" | "manj" | "ovdj" | "ondj" | "negdj" | "niotkl" | "ispr" | "odotl" | "dovd" | "poslij" | "gotov"))
            {
                replace(out, start, end, &raw, &format!("{new}{}", match to { 'f' => "e", 'n' => "a", _ => "i" }));
            }
            return;
        }
        if let Some(new) = participle(w, from, to) {
            let auxiliary = matches!(new.as_str(), "bio" | "bila" | "bilo" | "postao" | "postala" | "postalo" | "ostao" | "ostala" | "ostalo" | "trebao" | "trebala" | "trebalo" | "mogao" | "mogla" | "moglo");
            // „Ured je otvorio”: imenica je verovatno objekat, a ne subjekat.
            if from == 'm' && !reflexive && !auxiliary && transitive(w) {
                return;
            }
            after = replace(out, start, end, &raw, &new);
            if !auxiliary {
                return;
            }
            continue;
        }
        // Pridev pripada subjektu samo ako za njim ne ide druga imenica („je dobra ideja”).
        let last = last_word(out, end);
        if let Some(new) = adjective(w, from, to).filter(|_| last || matches!(w, "pun" | "puna" | "puno")
            // „Bio je istražen raketom”: trpni pridev.
            || copula && ["žen", "đen", "ćen", "šen", "čen", "ljen"].iter().any(|e| w.trim_end_matches(['a', 'o']).ends_with(e))) {
            after = replace(out, start, end, &raw, &new);
            if next_word(out, after, false).is_some_and(|(_, _, n)| n == "i") {
                after = next_word(out, after, false).map_or(after, |(_, e, _)| e);
                continue;
            }
        }
        return;
    }
}

/// Da li je „koji” u nominativu ili akuzativu: „ured koji volim”, ali „ured koji radi”.
fn relative_object(out: &str, mut at: usize, from: char) -> bool {
    let mut auxiliary = "".to_owned();
    for _ in 0..6 {
        let Some((_, end, w)) = next_word(out, at, false) else { return false };
        at = end;
        match w.as_str() {
            "sam" | "si" | "smo" | "ste" | "nisam" | "nisi" | "nismo" | "niste" | "ja" | "mi" if auxiliary.is_empty() && w != "mi" => return true,
            "su" | "nisu" | "ćemo" | "ćete" | "ćeš" | "ću" | "oni" | "ona" | "on" => return true,
            "je" | "nije" => { auxiliary = w; continue }
            "se" => return false,
            "mi" | "ti" | "mu" | "joj" | "nam" | "vam" | "im" | "ne" | "uvijek" | "uvek" | "još" | "već" | "svi" => continue,
            _ => {}
        }
        if !auxiliary.is_empty() {
            let masculine = ["ao", "io", "eo", "uo"].iter().any(|e| w.ends_with(e));
            return (from == 'm' && (w.ends_with("la") || transitive(&w))) || (from == 'n' && (w.ends_with("la") || masculine));
        }
        let long = w.chars().count() > 3;
        return long && ["am", "im", "em", "aš", "iš", "eš", "amo", "imo", "emo", "ate", "ite", "ete"].iter().any(|e| w.ends_with(e));
    }
    false
}

fn transitive(w: &str) -> bool {
    const STEMS: [&str; 35] = ["poje", "uništi", "poštedi", "napusti", "hti", "hte", "zali", "sredi", "ugradi", "otvori", "zatvori", "kupi", "napravi", "dobi", "vidi", "naša", "uze", "nazva", "priredi", "organizova", "organizira",
        "ima", "shvaća", "pogleda", "popravi", "slomi", "razbi", "izgubi", "doni", "done", "proda", "voli", "vole", "pokaza", "zatraži"];
    STEMS.iter().any(|stem| w.strip_suffix('o') == Some(stem))
}
