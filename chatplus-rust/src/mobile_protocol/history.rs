//! Chat history fetch envelopes + raw-message normalization for the TRUE
//! Zalo Mobile protocol. Ported from ZolaTransport.swift:169
//! (`buildChatRestInner`) and ZolaModels.swift:2405
//! (`ZolaMessage.fromRawItem`).
//!
//! Pure logic only — network calls stay in `ffi.rs` via `http::post_encrypted`.

use crate::mobile_protocol::constants::{
    CLIENT_TYPE_IOS, CLIENT_VERSION_IOS, DEFAULT_API_KEY,
};
use crate::mobile_protocol::crypto::aes_cbc_decrypt_iv;
use base64::Engine;
use serde_json::{json, Map, Value};

/// The 15-field `data` envelope every REST history call wraps
/// (`buildChatRestInner`, ZolaTransport.swift:169).
pub fn build_chat_rest_inner(session_key: &str, data: &Value) -> Value {
    let data_str = serde_json::to_string(data).unwrap_or_else(|_| "{}".into());
    json!({
        "api_key": DEFAULT_API_KEY,
        "call_id": now_ms(),
        "v": "3.0",
        "error_code_fallback": "1",
        "client_type": CLIENT_TYPE_IOS,
        "clientType": CLIENT_TYPE_IOS,
        "client_version": CLIENT_VERSION_IOS,
        "clientVersion": CLIENT_VERSION_IOS,
        "clientLanguage": 0,
        "trackingData": "",
        "trackingSource": 0,
        "session_key": session_key,
        "data": data_str,
    })
}

/// femc request payload. tracks the oldest-received cursors for paging.
pub fn femc_payload(last_client_msg_id: i64, last_global_msg_id: i64) -> Value {
    json!({
        "lastClientMsgId": last_client_msg_id,
        "lastGlobalMsgId": last_global_msg_id,
    })
}

/// preload request payload for last messages of known conversations.
pub fn preload_payload(
    groups: &[(i64, i64, i64)], // (gid, glbMsgId, tsJoinGroup)
    singles: &[(i64, i64)],     // (uid, glbMsgId)
) -> Value {
    let mut group_arr = Vec::with_capacity(groups.len());
    for &(gid, glb, ts) in groups {
        group_arr.push(json!({
            "gid": gid.to_string(),
            "glbMsgId": glb.max(1),
            "tsJoinGroup": ts.max(1),
        }));
    }
    let mut single_arr = Vec::with_capacity(singles.len());
    for &(uid, glb) in singles {
        single_arr.push(json!({"uid": uid.to_string(), "glbMsgId": glb.max(1)}));
    }
    json!({"group": group_arr, "single": single_arr, "loadType": 0})
}

fn i64v(v: Option<&Value>) -> i64 {
    match v {
        Some(Value::Number(n)) => n.as_i64().or_else(|| n.as_u64().map(|x| x as i64)).unwrap_or(0),
        Some(Value::String(s)) => s.parse::<i64>().unwrap_or(0),
        _ => 0,
    }
}

fn strv(v: Option<&Value>) -> String {
    match v {
        Some(Value::String(s)) => s.clone(),
        Some(Value::Number(n)) => n.to_string(),
        _ => String::new(),
    }
}

/// Decrypt an mcrypt-encrypted message body (`0x01 | iv16 | u16LE ctLen | ct`)
/// using the 16-byte CrypKey. Returns None if the envelope is malformed.
pub fn decrypt_mcrypt_text(blob: &[u8], crypt_key: &[u8]) -> Option<String> {
    if blob.len() < 19 || blob[0] != 1 {
        return None;
    }
    let iv = &blob[1..17];
    let ct_len = u16::from_le_bytes([blob[17], blob[18]]) as usize;
    if 19 + ct_len > blob.len() {
        return None;
    }
    let plain = aes_cbc_decrypt_iv(crypt_key, iv, &blob[19..19 + ct_len])?;
    String::from_utf8(plain).ok()
}

/// Find the nested message object inside a raw history item. Swift picks
/// `text.data ?? raw` then reads fields from there, falling back to the outer
/// object for fields not present inner.
fn inner_obj<'a>(raw: &'a Value) -> &'a Value {
    if let Some(t) = raw.get("text") {
        if let Some(d) = t.get("data") {
            if d.is_object() {
                return d;
            }
            if let Some(s) = d.as_str() {
                if let Ok(parsed) = serde_json::from_str::<Value>(s) {
                    // can't return borrowed parsed; fall back to raw
                    let _ = parsed;
                }
            }
        }
    }
    raw
}

/// Normalize a raw history message to the shape the Kotlin mappers consume.
/// `known_group_ids` lets us classify group threads; `default_is_group` is
/// true for `mfetch` preload items (only already-known groups count).
pub fn normalize_message(
    raw: &Value,
    self_uid: i64,
    send_to_me_id: i64,
    known_group_ids: &[i64],
    crypt_key: &[u8],
    default_is_group: bool,
) -> Value {
    let inner = inner_obj(raw);
    let pick = |keys: &[&str]| -> Option<&Value> {
        for k in keys {
            if let Some(v) = inner.get(k) {
                return Some(v);
            }
            if let Some(v) = raw.get(k) {
                return Some(v);
            }
        }
        None
    };

    let msg_type = strv(pick(&["msgType", "mt", "type"]));
    let msg_type = if msg_type.is_empty() { "webchat".into() } else { msg_type };

    let mut text = strv(pick(&["msg", "content", "text"]));
    if text.is_empty() {
        if let Some(Value::Object(map)) = pick(&["content"]) {
            if let Some(t) = map.get("msg").or_else(|| map.get("text")) {
                text = strv(Some(t));
            }
        }
    }

    // mcrypt flag: blob may be base64 bytes or an array of bytes.
    if let Some(mc) = pick(&["mcrypt"]) {
        let is_encrypted = mc.as_i64() == Some(1) || mc.as_str() == Some("1");
        if is_encrypted {
            let blob: Option<Vec<u8>> = if let Some(s) = mc.as_str() {
                base64::engine::general_purpose::STANDARD.decode(s).ok()
            } else if let Some(arr) = mc.as_array() {
                Some(arr.iter().filter_map(|b| b.as_u64().map(|x| x as u8)).collect())
            } else {
                pick(&["iv"]).and_then(|_| None)
            };
            if let Some(blob) = blob {
                if let Some(decrypted) = decrypt_mcrypt_text(&blob, crypt_key) {
                    text = decrypted;
                }
            }
        }
    }

    let glb_id = i64v(pick(&["id", "msgId", "globalMsgId", "gmi"]));
    let cli_id = i64v(pick(&["cliMsgId", "cmi"]));
    let uid_from = i64v(pick(&["fromU", "uidFrom", "src", "si"]));
    let id_to = i64v(pick(&["to", "idTo", "des", "gId", "groupId", "di"]));
    let ts = {
        let t = i64v(pick(&["ts", "timestamp"]));
        if t > 0 { t } else { i64v(raw.get("ts")) }
    };
    let sender_name = strv(pick(&["fromD", "dName", "senderName"]));
    let is_self = uid_from == self_uid;
    let is_group = known_group_ids.contains(&id_to) || default_is_group;
    let is_cloud = id_to == send_to_me_id
        || uid_from == send_to_me_id
        || (is_self && (id_to == 0 || id_to == self_uid));
    let thread_id = if is_group {
        id_to
    } else if is_cloud {
        send_to_me_id
    } else if is_self {
        id_to
    } else {
        uid_from
    };

    let kind = match msg_type.as_str() {
        "chat.photo" => "image",
        "chat.voice" => "voice",
        "chat.sticker" => "sticker",
        "chat.doodle" => "doodle",
        "chat.link" => "link",
        "chat.file" => "file",
        "chat.gif" => "gif",
        _ => "text",
    };

    let image_url = strv(pick(&["imageUrl", "href", "thumbUrl", "normalUrl"]));

    let mut out = Map::new();
    out.insert("id".into(), json!(glb_id.to_string()));
    out.insert("cliMsgId".into(), json!(cli_id.to_string()));
    out.insert("threadId".into(), json!(thread_id.to_string()));
    out.insert("isGroup".into(), json!(is_group));
    out.insert("sender".into(), json!(uid_from.to_string()));
    out.insert("senderName".into(), json!(sender_name));
    out.insert("mine".into(), json!(is_self));
    out.insert("ts".into(), json!(ts));
    out.insert("msgType".into(), json!(msg_type));
    out.insert("kind".into(), json!(kind));
    out.insert("text".into(), json!(text));
    out.insert("imageUrl".into(), json!(image_url));
    out.insert("reactions".into(), json!(Value::Array(vec![])));
    out.insert("seen".into(), json!(false));
    out.insert("content".into(), json!(strv(pick(&["content"]))));
    out.insert("raw".into(), serde_json::to_string(raw).map(Value::String).unwrap_or(Value::Null));
    Value::Object(out)
}

pub fn now_ms() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_millis() as i64)
        .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn chat_rest_inner_shape() {
        let inner = build_chat_rest_inner("sess-key", &json!({"lastClientMsgId": 10}));
        assert_eq!(inner["v"], "3.0");
        assert_eq!(inner["client_type"], CLIENT_TYPE_IOS);
        assert_eq!(inner["client_version"], CLIENT_VERSION_IOS);
        assert_eq!(inner["session_key"], "sess-key");
        assert_eq!(inner["data"], r#"{"lastClientMsgId":10}"#);
    }

    #[test]
    fn preload_payload_clamps_cursors() {
        let p = preload_payload(&[(1, 0, -5)], &[(2, 7)]);
        assert_eq!(p["group"][0]["glbMsgId"], 1);
        assert_eq!(p["group"][0]["tsJoinGroup"], 1);
        assert_eq!(p["single"][0]["glbMsgId"], 7);
    }

    #[test]
    fn normalize_direct_message() {
        let raw = json!({
            "id": 999, "cliMsgId": 888, "fromU": 42, "to": 7,
            "ts": 1700000000000i64, "msg": "hello", "msgType": "webchat", "dName": "Alice"
        });
        let m = normalize_message(&raw, 7, 204278670, &[], &[], false);
        assert_eq!(m["id"], "999");
        assert_eq!(m["threadId"], "42"); // peer of self (7)
        assert_eq!(m["mine"], false);
        assert_eq!(m["text"], "hello");
        assert_eq!(m["kind"], "text");
        assert_eq!(m["senderName"], "Alice");
    }

    #[test]
    fn normalize_own_cloud_message() {
        let raw = json!({
            "id": 5, "fromU": 7, "to": 0, "ts": 1700000000001i64, "msg": "note to self"
        });
        let m = normalize_message(&raw, 7, 204278670, &[], &[], false);
        assert_eq!(m["threadId"], "204278670");
        assert_eq!(m["mine"], true);
    }

    #[test]
    fn normalize_group_message() {
        let raw = json!({
            "id": 12, "fromU": 42, "gId": 555, "ts": 1700000000002i64, "msg": "group hi"
        });
        let m = normalize_message(&raw, 7, 204278670, &[555], &[], false);
        assert_eq!(m["isGroup"], true);
        assert_eq!(m["threadId"], "555");
    }

    #[test]
    fn mcrypt_roundtrip() {
        let key = [0x11u8; 16];
        let iv = [0x22u8; 16];
        let plain = b"secret text";
        let ct = crate::mobile_protocol::crypto::aes_cbc_encrypt_iv(&key, &iv, plain);
        let mut blob = vec![1u8];
        blob.extend_from_slice(&iv);
        blob.extend_from_slice(&(ct.len() as u16).to_le_bytes());
        blob.extend_from_slice(&ct);
        assert_eq!(decrypt_mcrypt_text(&blob, &key).unwrap(), "secret text");
        assert!(decrypt_mcrypt_text(&[0u8; 4], &key).is_none());
    }
}
