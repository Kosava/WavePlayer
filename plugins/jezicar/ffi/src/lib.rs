//! Prevod titla sa hrvatskog na srpski za WavePlayer. C potpisi su u `jezicar.h`.

use jezicar_core::{Document, Engine, Format};
use std::ffi::{c_char, c_int, CStr};
use std::os::unix::ffi::OsStrExt;
use std::path::Path;
use std::sync::LazyLock;

static ENGINE: LazyLock<Engine> = LazyLock::new(Engine::builtin);

#[derive(Debug)]
pub struct Translation {
    pub text: String,
    pub replaced: usize,
}

/// `None`: titl nije hrvatski, a prevod nije izričito tražen.
pub fn translate(path: &Path, force: bool, cyrillic: bool) -> Result<Option<Translation>, String> {
    let ext = path.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase();
    if !matches!(ext.as_str(), "srt" | "vtt" | "ass" | "ssa" | "sub") {
        return Err("format nije tekstualni titl".into());
    }
    let doc = Document::read(path, None).map_err(|e| e.to_string())?;
    // `.sub` može biti i slikovni VobSub.
    if doc.text.contains('\0') {
        return Err("titl nije tekst".into());
    }
    let ass = matches!(ext.as_str(), "ass" | "ssa");
    let source = if ass { Ass::read(&doc.text).cues } else { doc.text.clone() };
    if !force && !is_croatian(&source) {
        return Ok(None);
    }
    let mut steps = vec!["hr_sr".to_owned(), "ije_eka".to_owned()];
    if cyrillic {
        steps.push("lat_cyr".into());
    }
    let format = if ext == "sub" { Format::Text } else { Format::Subtitles };
    let out = ENGINE.run(&source, format, &steps)?;
    let text = if ass { Ass::read(&doc.text).write(&out.text)? } else { out.text };
    Ok(Some(Translation { text, replaced: out.stats.replaced }))
}

/// Dijalozi ASS fajla kao SRT blokovi. Stilovi, fontovi i zaglavlje se ne diraju.
struct Ass<'a> {
    lines: Vec<(&'a str, Option<&'a str>)>,
    cues: String,
}

const CUE: &str = "1\n00:00:00,000 --> 00:00:01,000\n";

impl<'a> Ass<'a> {
    fn read(text: &'a str) -> Self {
        let mut fields = 10;
        let mut events = false;
        let mut cues = String::new();
        let mut lines = Vec::new();
        for line in text.split_inclusive('\n') {
            let trimmed = line.trim();
            if trimmed.starts_with('[') {
                events = trimmed.eq_ignore_ascii_case("[events]");
            } else if let Some(format) = trimmed.strip_prefix("Format:").filter(|_| events) {
                fields = format.split(',').count();
            }
            // Tekst je poslednje polje i sme da sadrži zareze.
            let start = Some(line).filter(|l| events && l.starts_with("Dialogue:"))
                .and_then(|l| l.match_indices(',').nth(fields.max(2) - 2)).map(|(i, _)| i + 1);
            let Some(start) = start else {
                lines.push((line, None));
                continue;
            };
            let body = line[start..].trim_end_matches(['\r', '\n']);
            lines.push((&line[..start], Some(&line[start + body.len()..])));
            cues += CUE;
            cues += &body.replace("\\N", "\n").replace("\\n", "\n");
            cues += "\n\n";
        }
        Self { lines, cues }
    }

    fn write(&self, translated: &str) -> Result<String, String> {
        let mut bodies = translated.split(CUE).skip(1);
        let mut out = String::with_capacity(translated.len() * 2);
        for (head, tail) in &self.lines {
            out += head;
            if let Some(tail) = tail {
                let body = bodies.next().ok_or("broj titlova se ne slaže")?;
                out += &body.strip_suffix("\n\n").unwrap_or(body).replace('\n', "\\N");
                out += tail;
            }
        }
        if bodies.next().is_some() {
            return Err("broj titlova se ne slaže".into());
        }
        Ok(out)
    }
}

/// Poredi reči koje se u hrvatskom i srpskom pišu različito.
pub fn is_croatian(text: &str) -> bool {
    const HR: &str = " tko netko nitko itko svatko što gdje ovdje ondje negdje nigdje svugdje uvijek vrijeme vremena lijepo dijete dvije prije poslije \
        riječ riječi vidjeti vidio htio želio želim obitelj obitelji tjedan tjedna tjedana tisuća tvrtka tvrtke uopće također točno sretan umjesto \
        ovjde cijeli cijelo smije smijem svijet svijeta čovječe djeca djecu osjećam mjesto posljednji sljedeći vjerojatno kći ured večer uspio ";
    const SR: &str = " ko šta gde ovde onde negde nigde svuda uvek vreme lepo dete dve pre posle reč reči videti video hteo želeo porodica porodice \
        nedelja nedelje hiljada firma uopšte takođe tačno srećan umesto ceo celo sme smem svet sveta čoveče deca decu osećam mesto poslednji sledeći \
        verovatno ćerka kancelarija veče uspeo ";
    // Reči koje postoje u oba jezika ne odlučuju.
    const BOTH: [&str; 4] = ["vremena", "želim", "video", "svuda"];
    let (mut hr, mut sr, mut words) = (0usize, 0usize, 0usize);
    for word in text.split(|c: char| !c.is_alphabetic()).filter(|w| w.chars().count() > 1) {
        words += 1;
        let word = word.to_lowercase();
        if BOTH.contains(&word.as_str()) {
            continue;
        }
        let key = format!(" {word} ");
        hr += usize::from(HR.contains(&key));
        sr += usize::from(SR.contains(&key));
    }
    hr >= 3 && hr >= 3 * sr && hr * 250 >= words
}

/// Rezultat za C: 0 prevedeno, 1 nije hrvatski, -1 greška.
///
/// # Safety
/// `path` je C niska, a izlazni pokazivači su ispravni. Tekst se oslobađa preko `jezicar_free`.
#[no_mangle]
pub unsafe extern "C" fn jezicar_translate(path: *const c_char, force: c_int, cyrillic: c_int, text: *mut *mut u8, len: *mut usize, replaced: *mut usize) -> c_int {
    if path.is_null() || text.is_null() || len.is_null() || replaced.is_null() {
        return -1;
    }
    let path = std::ffi::OsStr::from_bytes(CStr::from_ptr(path).to_bytes());
    // Greška u jezgru ne sme da obori player.
    match std::panic::catch_unwind(|| translate(Path::new(path), force != 0, cyrillic != 0)) {
        Ok(Ok(Some(t))) => {
            let bytes = t.text.into_bytes().into_boxed_slice();
            *len = bytes.len();
            *replaced = t.replaced;
            *text = Box::into_raw(bytes).cast();
            0
        }
        Ok(Ok(None)) => 1,
        _ => -1,
    }
}

/// # Safety
/// Prima samo tekst i dužinu iz `jezicar_translate`, jednom.
#[no_mangle]
pub unsafe extern "C" fn jezicar_free(text: *mut u8, len: usize) {
    if !text.is_null() {
        drop(Box::from_raw(std::ptr::slice_from_raw_parts_mut(text, len)));
    }
}

#[no_mangle]
pub extern "C" fn jezicar_version() -> *const c_char {
    concat!(env!("CARGO_PKG_VERSION"), "\0").as_ptr().cast()
}

#[cfg(test)]
mod tests {
    use super::*;

    const HR: &str = "1\n00:00:01,000 --> 00:00:02,000\nTko je to? Ne znam što želi.\n\n2\n00:00:03,000 --> 00:00:04,000\nUvijek je ovdje, svaki tjedan.\n";

    fn file(name: &str, text: &str) -> std::path::PathBuf {
        let dir = std::env::temp_dir().join(format!("jezicar-ffi-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join(name);
        std::fs::write(&path, text).unwrap();
        path
    }

    #[test]
    fn translates_croatian_only() {
        let t = translate(&file("a.srt", HR), false, false).unwrap().unwrap();
        assert!(t.text.contains("Ko je to? Ne znam šta želi.") && t.text.contains("Uvek je ovde, svake nedelje."), "{}", t.text);
        assert!(t.text.contains("00:00:03,000 --> 00:00:04,000"));
        // Preveden titl više nije hrvatski.
        assert!(translate(&file("b.srt", &t.text), false, false).unwrap().is_none());
        assert!(translate(&file("c.srt", "1\n00:00:01,000 --> 00:00:02,000\nWho is it?\n"), false, false).unwrap().is_none());
        assert!(translate(&file("d.sup", HR), true, false).is_err());
        assert!(translate(&file("e.srt", HR), false, true).unwrap().unwrap().text.contains("Ко је то?"));
    }

    #[test]
    fn ass_keeps_everything_but_dialogue() {
        let head = "[Script Info]\r\nTitle: Tjedan\r\n\r\n[V4+ Styles]\r\nStyle: Tjedan,Arial,20\r\n\r\n[Events]\r\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n";
        let line = |t: &str| format!("Dialogue: 0,0:00:01.00,0:00:02.00,Tjedan,,0,0,0,,{t}\r\n");
        let source = format!("{head}{}{}{}", line("{\\an8}Tko je ovdje,\\Nviše ne znam."), line("Uvijek isto, gdje si?"), line(""));
        let out = translate(&file("a.ass", &source), false, false).unwrap().unwrap();
        assert_eq!(out.text, format!("{head}{}{}{}", line("{\\an8}Ko je ovde,\\Nviše ne znam."), line("Uvek isto, gde si?"), line("")));
    }
}
