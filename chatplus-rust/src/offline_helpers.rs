// Pure helpers from the offline store, migrated to Rust.
// Database/filesystem work stays in C++ (Qt SQL).

use sha2::{Digest, Sha256};

pub fn derive_session_key(cookie: &str) -> Vec<u8> {
    if cookie.is_empty() {
        return Vec::new();
    }
    Sha256::digest(cookie.as_bytes()).to_vec()
}

/// FTS5 match expression for a folded query: `"term"* "term"*`.
pub fn fts_query(input: &str) -> String {
    let folded = crate::text_fold::fold_for_search(input);
    let mut terms = Vec::new();
    let mut word = String::new();
    for c in folded.chars() {
        if c.is_alphanumeric() {
            word.push(c);
        } else if !word.is_empty() {
            terms.push(format!("\"{word}\"*"));
            word.clear();
        }
    }
    if !word.is_empty() {
        terms.push(format!("\"{word}\"*"));
    }
    terms.join(" ")
}

pub fn expiry_of(raw: &serde_json::Value, ts: i64) -> i64 {
    const BROADCAST: [&str; 4] = ["chat.webcontent", "chat.webcontent.v2", "chat.list.action", "chat.ecard"];
    if ts <= 0 {
        return 0;
    }
    let msg_type = raw.get("msgType").and_then(serde_json::Value::as_str).unwrap_or("");
    if BROADCAST.contains(&msg_type) {
        return 0;
    }
    let ttl = raw.get("ttl")
        .and_then(|v| v.as_i64().or_else(|| v.as_str().and_then(|s| s.parse().ok())))
        .unwrap_or(0);
    if ttl > 0 { ts + ttl } else { 0 }
}

/// Cheap equivalent of QUrl(...).path()/host() checks used for animated images.
pub fn is_animated_image_href(msg_type: &str, href: &str) -> bool {
    if href.is_empty() {
        return false;
    }
    if msg_type == "chat.gif" {
        return true;
    }
    let rest = href.split_once("://").map(|(_, r)| r).unwrap_or(href);
    let authority_end = rest.find(['/', '?', '#']).unwrap_or(rest.len());
    let host = rest[..authority_end].split('@').last().unwrap_or("").to_lowercase();
    let path = if authority_end < rest.len() {
        let after = &rest[authority_end..];
        let end = after.find(['?', '#']).unwrap_or(after.len());
        after[..end].to_lowercase()
    } else {
        String::new()
    };
    path.ends_with(".gif") || path.ends_with("_gif") || host.contains("zgif") || host.contains("zalo-gif")
}
