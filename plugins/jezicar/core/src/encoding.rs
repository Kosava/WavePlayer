//! Prepoznavanje enkodinga, čitanje i zapisivanje bez gubitka.

use encoding_rs::{Encoding as Rs, ISO_8859_2, WINDOWS_1250, WINDOWS_1251, WINDOWS_1252};
use serde::{Deserialize, Serialize};
use std::{collections::BTreeSet, fmt, io, path::Path};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum Encoding {
    #[default]
    Utf8,
    Utf8Bom,
    Utf16Le,
    Utf16Be,
    Windows1250,
    Iso8859_2,
    Windows1251,
}

impl Encoding {
    pub const ALL: [Encoding; 7] = [
        Self::Utf8, Self::Utf8Bom, Self::Windows1250, Self::Iso8859_2, Self::Windows1251, Self::Utf16Le, Self::Utf16Be,
    ];

    pub fn name(self) -> &'static str {
        match self {
            Self::Utf8 => "UTF-8",
            Self::Utf8Bom => "UTF-8 sa BOM",
            Self::Utf16Le => "UTF-16 LE",
            Self::Utf16Be => "UTF-16 BE",
            Self::Windows1250 => "Windows-1250",
            Self::Iso8859_2 => "ISO-8859-2",
            Self::Windows1251 => "Windows-1251",
        }
    }

    pub fn from_name(name: &str) -> Option<Self> {
        Self::ALL.into_iter().find(|e| e.name() == name)
    }

    fn single_byte(self) -> Option<&'static Rs> {
        match self {
            Self::Windows1250 => Some(WINDOWS_1250),
            Self::Iso8859_2 => Some(ISO_8859_2),
            Self::Windows1251 => Some(WINDOWS_1251),
            _ => None,
        }
    }
}

impl fmt::Display for Encoding {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.name())
    }
}

/// Koliko tekst liči na ispravan srpski. Veće je bolje.
fn score(text: &str) -> i64 {
    text.chars()
        .filter(|c| !c.is_ascii())
        .map(|c| match c {
            'č' | 'ć' | 'đ' | 'š' | 'ž' | 'Č' | 'Ć' | 'Đ' | 'Š' | 'Ž' => 3,
            'а'..='и' | 'к'..='ш' | 'А'..='И' | 'К'..='Ш' | 'ђ' | 'ј' | 'љ' | 'њ' | 'ћ' | 'џ' | 'Ђ' | 'Ј' | 'Љ'
            | 'Њ' | 'Ћ' | 'Џ' => 2,
            '„' | '“' | '”' | '‘' | '’' | '–' | '—' | '…' | '«' | '»' | '°' | '€' | '\u{a0}' | '♪' => 0,
            c if c.is_control() || c == '\u{fffd}' => -10,
            _ => -3,
        })
        .sum()
}

pub fn decode_as(bytes: &[u8], encoding: Encoding) -> String {
    match encoding {
        Encoding::Utf8 | Encoding::Utf8Bom => {
            String::from_utf8_lossy(bytes.strip_prefix(b"\xEF\xBB\xBF").unwrap_or(bytes)).into_owned()
        }
        Encoding::Utf16Le | Encoding::Utf16Be => {
            let le = encoding == Encoding::Utf16Le;
            let units = bytes.chunks(2).map(|p| {
                let p = [p[0], *p.get(1).unwrap_or(&0)];
                if le { u16::from_le_bytes(p) } else { u16::from_be_bytes(p) }
            });
            let text: String = char::decode_utf16(units).map(|r| r.unwrap_or('\u{fffd}')).collect();
            text.strip_prefix('\u{feff}').map(str::to_owned).unwrap_or(text)
        }
        other => other.single_byte().unwrap().decode_without_bom_handling(bytes).0.into_owned(),
    }
}

pub fn detect(bytes: &[u8]) -> Encoding {
    if bytes.starts_with(b"\xEF\xBB\xBF") {
        return Encoding::Utf8Bom;
    }
    if bytes.starts_with(b"\xFF\xFE") {
        return Encoding::Utf16Le;
    }
    if bytes.starts_with(b"\xFE\xFF") {
        return Encoding::Utf16Be;
    }
    if std::str::from_utf8(bytes).is_ok() {
        return Encoding::Utf8;
    }
    let mut best = (Encoding::Windows1250, i64::MIN);
    for e in [Encoding::Windows1250, Encoding::Iso8859_2, Encoding::Windows1251] {
        let s = score(&decode_as(bytes, e));
        if s > best.1 {
            best = (e, s);
        }
    }
    best.0
}

/// Znakovi koje izabrani enkoding ne može da zapiše.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Unencodable {
    pub encoding: Encoding,
    pub chars: String,
}

impl fmt::Display for Unencodable {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{} ne može da zapiše znakove: {}", self.encoding, self.chars)
    }
}

pub fn encode(text: &str, encoding: Encoding) -> Result<Vec<u8>, Unencodable> {
    Ok(match encoding {
        Encoding::Utf8 => text.as_bytes().to_vec(),
        Encoding::Utf8Bom => [b"\xEF\xBB\xBF", text.as_bytes()].concat(),
        Encoding::Utf16Le => "\u{feff}".encode_utf16().chain(text.encode_utf16()).flat_map(u16::to_le_bytes).collect(),
        Encoding::Utf16Be => "\u{feff}".encode_utf16().chain(text.encode_utf16()).flat_map(u16::to_be_bytes).collect(),
        other => {
            let rs = other.single_byte().unwrap();
            let (bytes, _, failed) = rs.encode(text);
            if failed {
                let bad: BTreeSet<char> =
                    text.chars().filter(|c| !c.is_ascii() && rs.encode(c.encode_utf8(&mut [0; 4])).2).collect();
                return Err(Unencodable { encoding, chars: bad.into_iter().take(12).collect() });
            }
            bytes.into_owned()
        }
    })
}

/// Popravlja tekst koji je ranije pročitan pogrešnim enkodingom („èeka” → „čeka”, „Å¡” → „š”).
/// Vraća `None` ako nijedna popravka nije bolja od originala.
pub fn repair(text: &str) -> Option<String> {
    let mut best = (score(text), None);
    for wrong in [WINDOWS_1252, WINDOWS_1250] {
        let (bytes, _, failed) = wrong.encode(text);
        if failed {
            continue;
        }
        let as_utf8 = std::str::from_utf8(&bytes).ok().map(str::to_owned);
        for fixed in [as_utf8, Some(decode_as(&bytes, Encoding::Windows1250))].into_iter().flatten() {
            let s = score(&fixed);
            if s > best.0 {
                best = (s, Some(fixed));
            }
        }
    }
    best.1
}

/// Tekst fajla zajedno sa enkodingom u kome je bio. Krajevi redova ostaju kakvi jesu.
#[derive(Debug, Clone, Default)]
pub struct Document {
    pub text: String,
    pub encoding: Encoding,
}

pub const MAX_FILE_BYTES: u64 = 50 * 1024 * 1024;

impl Document {
    pub fn read(path: &Path, forced: Option<Encoding>) -> io::Result<Self> {
        let meta = std::fs::metadata(path)?;
        if !meta.is_file() {
            return Err(io::Error::new(io::ErrorKind::InvalidInput, "nije fajl"));
        }
        if meta.len() > MAX_FILE_BYTES {
            return Err(io::Error::new(io::ErrorKind::InvalidInput, "fajl je veći od 50 MB"));
        }
        let bytes = std::fs::read(path)?;
        let encoding = forced.unwrap_or_else(|| detect(&bytes));
        Ok(Self { text: decode_as(&bytes, encoding), encoding })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const LAT: &str = "Čeka đake: šta će biti sa žabom?\r\n";
    const CYR: &str = "Чека ђаке: шта ће бити са жабом?";

    #[test]
    fn detects_and_round_trips() {
        for (text, enc) in [
            (LAT, Encoding::Utf8), (LAT, Encoding::Utf8Bom), (LAT, Encoding::Windows1250), (LAT, Encoding::Iso8859_2),
            (LAT, Encoding::Utf16Le), (CYR, Encoding::Windows1251), (CYR, Encoding::Utf16Be),
        ] {
            let bytes = encode(text, enc).unwrap();
            assert_eq!(detect(&bytes), enc);
            assert_eq!(decode_as(&bytes, enc), text);
        }
    }

    #[test]
    fn refuses_lossy_encoding() {
        let e = encode("Лепо", Encoding::Windows1250).unwrap_err();
        assert_eq!(e.chars, "Лепо".chars().collect::<BTreeSet<_>>().into_iter().collect::<String>());
    }

    #[test]
    fn repairs_mojibake() {
        assert_eq!(repair("èeka ðake").unwrap(), "čeka đake");
        assert_eq!(repair("Å¡ta Ä‡e biti").unwrap(), "šta će biti");
        assert!(repair("šta će biti").is_none());
        assert!(repair("obican tekst").is_none());
    }
}
