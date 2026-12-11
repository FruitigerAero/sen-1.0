// Vietnamese-aware search folding, migrated from text_fold.h.
use unicode_normalization::UnicodeNormalization;

fn is_nonspacing_mark(c: char) -> bool {
    let u = c as u32;
    (0x0300..=0x036F).contains(&u)
        || (0x1AB0..=0x1AFF).contains(&u)
        || (0x1DC0..=0x1DFF).contains(&u)
        || (0x20D0..=0x20FF).contains(&u)
        || (0xFE20..=0xFE2F).contains(&u)
}

pub fn fold_for_search(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for c in text.nfd() {
        if is_nonspacing_mark(c) {
            continue;
        }
        if c == '\u{0111}' || c == '\u{0110}' {
            out.push('d');
        } else {
            for lowered in c.to_lowercase() {
                out.push(lowered);
            }
        }
    }
    out
}

pub fn fold_terms(query: &str) -> Vec<String> {
    fold_for_search(query)
        .split_whitespace()
        .filter(|s| !s.is_empty())
        .map(str::to_owned)
        .collect()
}
