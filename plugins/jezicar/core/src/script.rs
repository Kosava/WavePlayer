//! Latinica ⇄ ćirilica, reč po reč.

const PAIRS: [(char, char); 27] = [
    ('a', 'а'), ('b', 'б'), ('v', 'в'), ('g', 'г'), ('d', 'д'), ('đ', 'ђ'), ('e', 'е'), ('ž', 'ж'),
    ('z', 'з'), ('i', 'и'), ('j', 'ј'), ('k', 'к'), ('l', 'л'), ('m', 'м'), ('n', 'н'), ('o', 'о'),
    ('p', 'п'), ('r', 'р'), ('s', 'с'), ('t', 'т'), ('ć', 'ћ'), ('u', 'у'), ('f', 'ф'), ('h', 'х'),
    ('c', 'ц'), ('č', 'ч'), ('š', 'ш'),
];

/// Reči u kojima su n+j ili d+ž dva glasa: deo reči i mesto prvog slova para u njemu.
const SPLIT: [(&str, usize); 14] = [
    ("injekc", 1), ("injekt", 1), ("konjug", 2), ("konjunk", 2), ("tanjug", 2), ("vanjezi", 2), ("nadživ", 2),
    ("nadžnj", 2), ("nadžup", 2), ("podžup", 2), ("podžanr", 2), ("podžar", 2), ("odžal", 1), ("odživ", 1),
];

pub fn is_cyrillic(c: char) -> bool {
    ('\u{0400}'..='\u{04FF}').contains(&c)
}

fn lower(c: char) -> char {
    c.to_lowercase().next().unwrap_or(c)
}

fn upper(c: char) -> char {
    c.to_uppercase().next().unwrap_or(c)
}

/// Rimski brojevi sa više cifara (II, IV, XX). VI se ne računa jer je i zamenica.
fn is_roman(word: &str) -> bool {
    word.len() >= 2 && word != "VI" && word.chars().all(|c| matches!(c, 'I' | 'V' | 'X'))
}

/// Nazivi poput iPhone, iPad i eBay: malo početno slovo, pa veliko.
fn is_brand(word: &str) -> bool {
    word.starts_with(char::is_lowercase) && word.contains(char::is_uppercase)
}

/// Vraća `None` ako reč ne treba prebacivati: strana slova (q, w, x, y), rimski broj, naziv poput iPhone
/// ili reč koja je već na ćirilici.
pub fn to_cyrillic(word: &str) -> Option<String> {
    if is_roman(word) || is_brand(word) {
        return None;
    }
    let chars: Vec<char> = word.chars().collect();
    let low: String = chars.iter().map(|&c| lower(c)).collect();
    let mut split = vec![false; chars.len()];
    for (root, offset) in SPLIT {
        for (at, _) in low.match_indices(root) {
            split[low[..at].chars().count() + offset] = true;
        }
    }

    let mut out = String::with_capacity(word.len() * 2);
    let mut i = 0;
    while i < chars.len() {
        let c = chars[i];
        let l = lower(c);
        let next = chars.get(i + 1).map(|&n| lower(n));
        let digraph = match (l, next) {
            _ if split[i] => None,
            ('l', Some('j')) => Some('љ'),
            ('n', Some('j')) => Some('њ'),
            ('d', Some('ž')) => Some('џ'),
            _ => None,
        };
        let (cyr, used) = match (digraph, l) {
            (Some(d), _) => (d, 2),
            (_, 'ǆ' | 'ǅ') => ('џ', 1),
            (_, 'ǉ' | 'ǈ') => ('љ', 1),
            (_, 'ǌ' | 'ǋ') => ('њ', 1),
            _ => (PAIRS.iter().find(|p| p.0 == l)?.1, 1),
        };
        out.push(if c.is_lowercase() { cyr } else { upper(cyr) });
        i += used;
    }
    Some(out)
}

/// Vraća `None` ako reč ima slova koja nisu iz srpske ćirilice.
pub fn to_latin(word: &str) -> Option<String> {
    let chars: Vec<char> = word.chars().collect();
    let mut out = String::with_capacity(word.len());
    for (i, &c) in chars.iter().enumerate() {
        let l = lower(c);
        let two = match l {
            'љ' => Some(('l', 'j')),
            'њ' => Some(('n', 'j')),
            'џ' => Some(('d', 'ž')),
            _ => None,
        };
        if let Some((a, b)) = two {
            if c.is_lowercase() {
                out.extend([a, b]);
            } else {
                let near = chars.get(i + 1).or_else(|| i.checked_sub(1).map(|p| &chars[p]));
                let all_caps = near.is_some_and(|n| n.is_uppercase());
                out.extend([upper(a), if all_caps { upper(b) } else { b }]);
            }
            continue;
        }
        let lat = PAIRS.iter().find(|p| p.1 == l)?.0;
        out.push(if c.is_lowercase() { lat } else { upper(lat) });
    }
    Some(out)
}

/// Spaja slova zapisana kao osnovno slovo + poseban znak kvačice (NFD).
pub fn compose(text: &str) -> std::borrow::Cow<'_, str> {
    if !text.contains(['\u{030C}', '\u{0301}']) {
        return text.into();
    }
    let mut out = String::with_capacity(text.len());
    for c in text.chars() {
        let joined = match (out.chars().last(), c) {
            (Some('c'), '\u{030C}') => 'č',
            (Some('C'), '\u{030C}') => 'Č',
            (Some('s'), '\u{030C}') => 'š',
            (Some('S'), '\u{030C}') => 'Š',
            (Some('z'), '\u{030C}') => 'ž',
            (Some('Z'), '\u{030C}') => 'Ž',
            (Some('c'), '\u{0301}') => 'ć',
            (Some('C'), '\u{0301}') => 'Ć',
            _ => {
                out.push(c);
                continue;
            }
        };
        out.pop();
        out.push(joined);
    }
    out.into()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn digraphs_and_exceptions() {
        assert_eq!(to_cyrillic("Ljubav").unwrap(), "Љубав");
        assert_eq!(to_cyrillic("NJEGOŠ").unwrap(), "ЊЕГОШ");
        assert_eq!(to_cyrillic("džep").unwrap(), "џеп");
        assert_eq!(to_cyrillic("nadživeti").unwrap(), "надживети");
        assert_eq!(to_cyrillic("Injekcija").unwrap(), "Инјекција");
        assert_eq!(to_cyrillic("đak").unwrap(), "ђак");
        assert_eq!(to_cyrillic("podžupan").unwrap(), "поджупан");
        assert_eq!(to_cyrillic("NjEGOŠ").unwrap(), "ЊЕГОШ");
        assert!(to_cyrillic("iPhone").is_none());
        assert!(to_cyrillic("Windows").is_none());
        assert!(to_cyrillic("XIV").is_none());
    }

    #[test]
    fn capitals_back_to_latin() {
        assert_eq!(to_latin("ЉУБАВ").unwrap(), "LJUBAV");
        assert_eq!(to_latin("Његош").unwrap(), "Njegoš");
        assert_eq!(to_latin("КОЊ").unwrap(), "KONJ");
        assert!(to_latin("ы").is_none());
    }

    #[test]
    fn whole_alphabet_round_trip() {
        for w in ["abvgdđežzijklljmnnjoprstćufhcčdžš", "Čvrkljanje", "ĐURĐEVAK"] {
            assert_eq!(to_latin(&to_cyrillic(w).unwrap()).unwrap(), w);
        }
    }

    #[test]
    fn composes_split_letters() {
        assert_eq!(compose("c\u{030C}e\u{030C}s\u{030C} c\u{0301}"), "čě\u{0}".replace("ě\u{0}", "e\u{030C}š ć"));
    }
}
