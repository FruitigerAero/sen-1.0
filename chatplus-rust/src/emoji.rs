// Emoji autocomplete engine, migrated from the Qt catalog.
use crate::english_words::ENGLISH_WORDS;
use crate::emoji_data::EMOJIS;
use std::collections::HashSet;

fn is_english_word(word: &str) -> bool {
    ENGLISH_WORDS.iter().any(|w| *w == word)
}

fn localized_keywords(all: &str, english: bool) -> String {
    let kept: Vec<&str> = all
        .split(' ')
        .filter(|word| !word.is_empty() && is_english_word(word) == english)
        .collect();
    if kept.is_empty() {
        all.to_owned()
    } else {
        kept.join(" ")
    }
}

/// Returns JSON: [{glyph, code, label}, ...]
pub fn suggest(query: &str, limit: usize, language: &str) -> String {
    let q = query.trim().to_lowercase();
    if q.is_empty() {
        return "[]".to_owned();
    }
    let english = !language.to_lowercase().starts_with("vi");
    let prefix = format!(":{q}");
    let english_set: HashSet<&str> = ENGLISH_WORDS.iter().copied().collect();
    let _ = &english_set;

    let mut hits: Vec<(u8, String, String, String)> = Vec::new();
    for (_cat, glyph, code, keywords) in EMOJIS {
        let label = localized_keywords(keywords, english);
        let lower = label.to_lowercase();
        let rank = if !code.is_empty() && code.to_lowercase().starts_with(&prefix) {
            0u8
        } else if lower.starts_with(&q) {
            1
        } else if lower.contains(&q) {
            2
        } else {
            continue;
        };
        hits.push((rank, (*glyph).to_owned(), (*code).to_owned(), label));
    }
    hits.sort_by(|a, b| a.0.cmp(&b.0).then_with(|| a.3.len().cmp(&b.3.len())));
    hits.truncate(limit);

    let mut out = String::from("[");
    for (i, (_rank, glyph, code, label)) in hits.iter().enumerate() {
        if i > 0 {
            out.push(',');
        }
        out.push_str(&format!(
            "{{\"glyph\":{},\"code\":{},\"label\":{}}}",
            json_string(glyph),
            json_string(code),
            json_string(label)
        ));
    }
    out.push(']');
    out
}

fn json_string(value: &str) -> String {
    let escaped = value.replace('\\', "\\\\").replace('"', "\\\"");
    format!("\"{escaped}\"")
}
