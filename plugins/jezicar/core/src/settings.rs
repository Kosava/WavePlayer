//! Podešavanja. Svako polje ovde se zaista koristi u programu.

use crate::{engine::Engine, storage, Encoding};
use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Step {
    pub id: String,
    pub enabled: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Theme {
    #[default]
    System,
    Light,
    Dark,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Settings {
    pub theme: Theme,
    pub font_size: u32,
    pub confirm_clear: bool,
    /// `None` znači: zadrži enkoding originala.
    pub output_encoding: Option<Encoding>,
    /// Ako tekst ne staje u izabrani enkoding, snimi kao UTF-8 umesto greške.
    pub fallback_utf8: bool,
    pub batch_suffix: String,
    pub last_dir: Option<PathBuf>,
    pub disabled_plugins: Vec<String>,
    pub pipeline: Vec<Step>,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            theme: Theme::System,
            font_size: 14,
            confirm_clear: true,
            output_encoding: None,
            fallback_utf8: true,
            batch_suffix: "_konvertovano".into(),
            last_dir: None,
            disabled_plugins: vec![],
            pipeline: vec![Step { id: "hr_sr".into(), enabled: false }, Step { id: "ije_eka".into(), enabled: true }],
        }
    }
}

impl Settings {
    pub fn load(path: &Path) -> (Self, Option<String>) {
        let (mut s, warning) = storage::load_json::<Self>(path);
        s.font_size = s.font_size.clamp(9, 32);
        (s, warning)
    }

    pub fn save(&self, path: &Path) -> std::io::Result<()> {
        storage::save_json(path, self)
    }

    /// Usklađuje niz sa transformacijama koje trenutno postoje, uz prednost leksike nad ekavizacijom.
    pub fn sync_pipeline(&mut self, engine: &Engine) {
        let known: Vec<_> = engine.transforms().collect();
        self.pipeline.retain(|s| known.iter().any(|t| t.id == s.id));
        for t in &known {
            if !self.pipeline.iter().any(|s| s.id == t.id) {
                self.pipeline.push(Step { id: t.id.clone(), enabled: false });
            }
        }
        self.order_enabled();
    }

    fn order_enabled(&mut self) {
        crate::engine::order_steps(&mut self.pipeline, |s| if s.enabled { &s.id } else { "" });
    }

    pub fn active_steps(&self) -> Vec<String> {
        self.pipeline.iter().filter(|s| s.enabled).map(|s| s.id.clone()).collect()
    }

    /// Uključivanje jednog smera isključuje suprotni.
    pub fn set_step(&mut self, engine: &Engine, id: &str, enabled: bool) {
        let opposite = engine.transforms().find(|t| t.id == id).map(|t| t.opposite.clone());
        for s in &mut self.pipeline {
            if s.id == id {
                s.enabled = enabled;
            } else if enabled && Some(&s.id) == opposite.as_ref() {
                s.enabled = false;
            }
        }
        self.order_enabled();
    }

    pub fn move_step(&mut self, index: usize, up: bool) {
        let other = if up { index.checked_sub(1) } else { Some(index + 1) };
        if let Some(other) = other.filter(|&o| o < self.pipeline.len() && index < self.pipeline.len()) {
            self.pipeline.swap(index, other);
            self.order_enabled();
        }
    }
}
