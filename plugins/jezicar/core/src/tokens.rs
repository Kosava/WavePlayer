//! Podela teksta na reči i delove koji se nikad ne menjaju (oznake, linkovi, adrese).

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    /// Niz slova koji sme da se konvertuje.
    Word,
    /// Sve ostalo: razmaci, interpunkcija, brojevi, oznake, linkovi.
    Fixed,
}

#[derive(Debug, Clone, Copy)]
pub struct Token<'a> {
    pub text: &'a str,
    pub kind: Kind,
}

const URL_STARTS: [&str; 4] = ["http://", "https://", "ftp://", "www."];

/// Dužina oznake na početku `s` (`<i>`, `</font>`, `{\an8}`, `{y:i}`), ako postoji.
fn markup_len(s: &str) -> Option<usize> {
    let mut chars = s.chars();
    let (close, ok) = match chars.next()? {
        '<' => ('>', matches!(chars.next(), Some(c) if c == '/' || c.is_ascii_alphabetic())),
        '{' => ('}', matches!(chars.next(), Some(c) if c == '\\') || s[1..].chars().nth(1) == Some(':')),
        _ => return None,
    };
    if !ok {
        return None;
    }
    for (i, c) in s.char_indices().skip(1) {
        if c == close {
            return Some(i + 1);
        }
        if c == '\n' || c == '<' || c == '{' || i > 300 {
            return None;
        }
    }
    None
}

/// Dužina linka ili e-adrese na početku `s`, bez završne interpunkcije.
fn address_len(s: &str) -> Option<usize> {
    let end = s
        .find(|c: char| c.is_whitespace() || matches!(c, '<' | '>' | '"' | '„' | '”' | '“'))
        .unwrap_or(s.len());
    let run = s[..end].trim_end_matches(['.', ',', ';', ':', '!', '?', ')', ']', '\'']);
    let is_url = URL_STARTS
        .iter()
        .any(|p| run.len() > p.len() && run.get(..p.len()).is_some_and(|h| h.eq_ignore_ascii_case(p)));
    let is_mail = run
        .split_once('@')
        .is_some_and(|(user, host)| !user.is_empty() && host.contains('.'));
    (is_url || is_mail).then_some(run.len())
}

pub fn tokenize(text: &str) -> Vec<Token<'_>> {
    let mut out = Vec::new();
    let mut fixed_from = 0;
    let mut i = 0;
    let mut word_boundary = true;

    while i < text.len() {
        let rest = &text[i..];
        let c = rest.chars().next().unwrap();

        let skip = markup_len(rest)
            .or_else(|| (word_boundary && c.is_alphanumeric()).then(|| address_len(rest)).flatten());
        if let Some(n) = skip {
            i += n;
            word_boundary = true;
            continue;
        }

        if c.is_alphabetic() {
            let len = rest.find(|c: char| !c.is_alphabetic()).unwrap_or(rest.len());
            // "mp3" i "B2" su oznake, ne reči.
            let digits = rest[len..].find(|c: char| !c.is_alphanumeric()).unwrap_or(rest.len() - len);
            if digits == 0 {
                if fixed_from < i {
                    out.push(Token { text: &text[fixed_from..i], kind: Kind::Fixed });
                }
                out.push(Token { text: &rest[..len], kind: Kind::Word });
                fixed_from = i + len;
            }
            i += len + digits;
            word_boundary = false;
            continue;
        }
        word_boundary = !c.is_alphanumeric();
        i += c.len_utf8();
    }
    if fixed_from < text.len() {
        out.push(Token { text: &text[fixed_from..], kind: Kind::Fixed });
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    fn words(s: &str) -> Vec<&str> {
        let t = tokenize(s);
        assert_eq!(t.iter().map(|t| t.text).collect::<String>(), s, "tokeni moraju da daju isti tekst");
        t.into_iter().filter(|t| t.kind == Kind::Word).map(|t| t.text).collect()
    }

    #[test]
    fn protects_markup_links_and_codes() {
        assert_eq!(words("<i>Zdravo</i> svete"), ["Zdravo", "svete"]);
        assert_eq!(words("{\\an8}Gore {y:i}desno"), ["Gore", "desno"]);
        assert_eq!(words("Vidi https://a.rs/lepo, i www.b.rs."), ["Vidi", "i"]);
        assert_eq!(words("piši na ana.lepa@posta.rs odmah"), ["piši", "na", "odmah"]);
        assert_eq!(words("mp3 i B2, 90ih"), ["i", "ih"]);
        assert_eq!(words("a < b > c"), ["a", "b", "c"]);
        assert_eq!(words("<nezatvoreno"), ["nezatvoreno"]);
    }
}
