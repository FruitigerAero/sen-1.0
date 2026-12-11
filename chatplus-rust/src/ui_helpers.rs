// Pure UI helpers migrated from the C++ front-end: rich-text style keys,
// Material expressive avatar shape names, and small enum names.

const COLORS: [&str; 4] = ["c_db342e", "c_f27806", "c_f7b503", "c_15a85f"];

pub fn parse_indent_level(s: &str) -> i32 {
    let Some(rest) = s.strip_prefix("ind_") else { return 0 };
    let Ok(n) = rest.parse::<i32>() else { return 0 };
    if n <= 0 {
        return 0;
    }
    let level = if n >= 10 { (n + 5) / 10 } else { n };
    level.clamp(1, 5)
}

pub fn is_known_style(s: &str) -> bool {
    const SIMPLE: [&str; 8] = ["b", "i", "u", "s", "f_13", "f_18", "lst_1", "lst_2"];
    SIMPLE.contains(&s) || COLORS.contains(&s) || parse_indent_level(s) > 0
}

pub fn color_styles() -> Vec<String> {
    COLORS.iter().map(|s| (*s).to_owned()).collect()
}

pub fn normalize_shape(variant: &str) -> String {
    let v = variant.trim().to_lowercase();
    const KNOWN: [&str; 6] = ["squircle", "cookie", "clover", "flower", "diamond", "pill"];
    if KNOWN.contains(&v.as_str()) {
        v
    } else {
        "circle".to_owned()
    }
}

pub fn crypto_status_name(status: i32) -> String {
    match status {
        0 => "ok",
        1 => "bad_input",
        2 => "auth_failed",
        3 => "unsupported",
        _ => "unknown",
    }
    .to_owned()
}

pub fn package_kind_key(kind: i32) -> String {
    match kind {
        1 => "appimage",
        2 => "deb",
        3 => "rpm",
        4 => "nix",
        _ => "unknown",
    }
    .to_owned()
}


pub fn client_message_type(msg_type: &str) -> i32 {
    match msg_type {
        "webchat" => 1,
        "chat.voice" => 31,
        "chat.photo" => 32,
        "chat.sticker" => 36,
        "chat.doodle" => 37,
        "chat.recommended" | "chat.link" => 38,
        "chat.video.msg" => 44,
        "share.file" => 46,
        "chat.gif" => 49,
        "chat.location.new" => 43,
        _ => 1,
    }
}

/// Build the compact `textProperties` JSON for Zalo rich-text styles.
/// Input: JSON array of {start, len, st}; invalid entries are dropped.
pub fn text_properties_json(styles: &serde_json::Value) -> String {
    let Some(items) = styles.as_array() else { return String::new() };
    let mut valid = Vec::new();
    for item in items {
        let start = item.get("start").and_then(serde_json::Value::as_i64).unwrap_or(-1);
        let len = item.get("len").and_then(serde_json::Value::as_i64).unwrap_or(0);
        let st = item.get("st").and_then(serde_json::Value::as_str).unwrap_or("");
        if start < 0 || len <= 0 || st.is_empty() {
            continue;
        }
        valid.push(serde_json::json!({ "start": start, "len": len, "st": st }));
    }
    if valid.is_empty() {
        return String::new();
    }
    serde_json::json!({ "styles": valid, "ver": 0 }).to_string()
}


pub fn intern_message_type(t: &str) -> String {
    // Mirrors the C++ fallback in MessageModel::internMessageType: every
    // known type interns to itself, unknown types pass through, empty is text.
    if t.is_empty() { "text".to_owned() } else { t.to_owned() }
}

pub fn intern_status(s: &str) -> String {
    if s.is_empty() { return String::new(); }
    const KNOWN: [&str; 5] = ["sent", "delivered", "seen", "sending", "failed"];
    if KNOWN.contains(&s) { s.to_owned() } else { s.to_owned() }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn intern_message_type_returns_each_known_type_unchanged() {
        for known in [
            "text", "image", "file", "sticker", "voice", "video", "location", "ecard",
            "system", "link", "bankcard", "call", "card", "poll",
        ] {
            assert_eq!(intern_message_type(known), known);
        }
        assert_eq!(intern_message_type("custom.x"), "custom.x");
        assert_eq!(intern_message_type(""), "text");
    }
}
