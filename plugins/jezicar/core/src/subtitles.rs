//! Titlovi se obrađuju red po red: menja se samo tekst, a svaki drugi red se prepisuje
//! bajt po bajt. Zato nijedan titl ne može da nestane, ni kada fajl nije ispravan.

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Format {
    #[default]
    Text,
    Subtitles,
}

impl Format {
    pub fn from_path(path: &std::path::Path) -> Self {
        match path.extension().and_then(|e| e.to_str()) {
            Some(e) if e.eq_ignore_ascii_case("srt") => Format::Subtitles,
            _ => Format::Text,
        }
    }
}

fn is_timing(line: &str) -> bool {
    let Some((from, to)) = line.split_once("-->") else { return false };
    let stamp = |s: &str| {
        let s = s.split_whitespace().next().unwrap_or("");
        s.contains(':') && s.chars().all(|c| c.is_ascii_digit() || matches!(c, ':' | ',' | '.'))
    };
    stamp(from.trim_start_matches('\u{feff}')) && stamp(to)
}

fn is_index(line: &str) -> bool {
    let t = line.trim().trim_start_matches('\u{feff}');
    !t.is_empty() && t.chars().all(|c| c.is_ascii_digit())
}

/// Za svaki red: da li je tekst koji sme da se menja. `lines` mogu imati kraj reda.
pub fn text_lines(lines: &[&str], format: Format) -> Vec<bool> {
    lines
        .iter()
        .enumerate()
        .map(|(i, line)| {
            format == Format::Text
                || !(is_timing(line) || (is_index(line) && lines.get(i + 1).is_some_and(|n| is_timing(n))))
        })
        .collect()
}

pub fn count(text: &str) -> usize {
    text.lines().filter(|l| is_timing(l)).count()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn recognises_timing_variants() {
        assert!(is_timing("00:00:01,000 --> 00:00:02,000"));
        assert!(is_timing("0:00:01.5 --> 0:00:02.0 X1:10 X2:20"));
        assert!(!is_timing("idemo --> tamo"));
        assert!(!is_timing("--> 00:00:01,000"));
    }

    #[test]
    fn number_in_dialogue_is_text() {
        let l = ["7", "00:00:01,000 --> 00:00:02,000", "42", "kraj"];
        assert_eq!(text_lines(&l, Format::Subtitles), [false, false, true, true]);
    }
}
