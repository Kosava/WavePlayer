//! Jezgro Jezicara. Ne zna ništa o grafičkom interfejsu.
//!
//! Ulaz u biblioteku je [`Engine`]: drži rečnike i izvršava niz transformacija.

mod agreement;
pub mod analysis;
pub mod archive;
pub mod batch;
pub mod dictionary;
pub mod encoding;
pub mod engine;
pub mod learning;
pub mod lexemes;
pub mod plugins;
pub mod review;
pub mod script;
pub mod settings;
pub mod storage;
pub mod subtitles;
pub mod tokens;

pub use encoding::{Document, Encoding};
pub use engine::{Engine, Output, Stats, TransformInfo};
pub use subtitles::Format;
