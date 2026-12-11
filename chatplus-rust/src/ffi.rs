use crate::config::ApiConfig;
use serde_json::json;
use std::ffi::{CStr, CString};
use std::os::raw::c_char;
use std::sync::OnceLock;

static CONFIG: OnceLock<ApiConfig> = OnceLock::new();

fn config() -> Option<&'static ApiConfig> {
    CONFIG.get()
}

unsafe fn read_str(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    CStr::from_ptr(ptr).to_string_lossy().into_owned()
}

fn into_ptr(value: String) -> *mut c_char {
    CString::new(value)
        .unwrap_or_else(|_| CString::new("").unwrap())
        .into_raw()
}

/// Load config directly from JSON bytes (no filesystem path needed).
#[no_mangle]
pub extern "C" fn cp_config_load_json(default_json: *const c_char, override_json: *const c_char) -> i32 {
    let default_json = unsafe { read_str(default_json) };
    let override_json = unsafe { read_str(override_json) };
    match ApiConfig::from_json(&default_json, Some(&override_json)) {
        Ok(cfg) => {
            let _ = CONFIG.set(cfg);
            0
        }
        Err(_) => -1,
    }
}

/// Load the API config. Returns 0 on success, -1 on failure.
#[no_mangle]
pub extern "C" fn cp_config_load(default_path: *const c_char, override_path: *const c_char) -> i32 {
    let default_path = unsafe { read_str(default_path) };
    let override_path = unsafe { read_str(override_path) };
    match ApiConfig::load(&default_path, Some(&override_path)) {
        Ok(cfg) => {
            let _ = CONFIG.set(cfg);
            0
        }
        Err(_) => -1,
    }
}

#[no_mangle]
pub extern "C" fn cp_config_route(key: *const c_char) -> *mut c_char {
    let key = unsafe { read_str(key) };
    let value = config().map(|c| c.route(&key)).unwrap_or_default();
    into_ptr(value)
}

#[no_mangle]
pub extern "C" fn cp_config_value(key: *const c_char) -> *mut c_char {
    let key = unsafe { read_str(key) };
    let value = config().map(|c| c.value(&key)).unwrap_or_default();
    into_ptr(value)
}

/// Search folding: {"text":"..."} -> {"value":"..."}
#[no_mangle]
pub extern "C" fn cp_text_fold(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let text = value.get("text").and_then(serde_json::Value::as_str).unwrap_or("");
    into_ptr(serde_json::json!({ "value": crate::text_fold::fold_for_search(text) }).to_string())
}

/// Material 3 scheme: {"seed":"#RRGGBB","dark":bool} -> {role:"#RRGGBB"}
#[no_mangle]
pub extern "C" fn cp_material_scheme(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let seed = value.get("seed").and_then(serde_json::Value::as_str).unwrap_or("#6750A4");
    let dark = value.get("dark").and_then(serde_json::Value::as_bool).unwrap_or(false);
    let rgb = seed
        .strip_prefix('#')
        .and_then(|s| s.get(..6))
        .and_then(crate::crypto::hex_decode)
        .filter(|bytes| bytes.len() == 3)
        .map(|bytes| (bytes[0] as f64 / 255.0, bytes[1] as f64 / 255.0, bytes[2] as f64 / 255.0))
        .unwrap_or((0x67 as f64 / 255.0, 0x50 as f64 / 255.0, 0xA4 as f64 / 255.0));
    into_ptr(serde_json::to_string(&crate::material::build_scheme(rgb, dark)).unwrap_or_else(|_| "{}".to_owned()))
}

/// Generic crypto dispatcher. Input JSON has an "op" field; output is JSON
/// with a "hex" or "b64" field on success.
#[no_mangle]
pub extern "C" fn cp_crypto_call(json: *const c_char) -> *mut c_char {
    use crate::crypto as c;
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let get = |k: &str| value.get(k).and_then(serde_json::Value::as_str).unwrap_or("").to_owned();
    // Qt serialises ints as JSON numbers; strings are accepted too for compat.
    let get_num = |k: &str| -> i64 {
        match value.get(k) {
            Some(serde_json::Value::String(s)) => s.parse().unwrap_or(0),
            Some(serde_json::Value::Number(n)) => n.as_i64().unwrap_or(0),
            _ => 0,
        }
    };
    let hex = |bytes: Vec<u8>| -> String {
        serde_json::json!({ "hex": bytes.iter().map(|b| format!("{b:02x}")).collect::<String>() }).to_string()
    };
    let fail = "{}".to_owned();
    let result = match get("op").as_str() {
        "encode_aes" => serde_json::json!({ "b64": c::encode_aes(&get("key"), &from_hex(&get("plainHex"))) }).to_string(),
        "decode_aes" => c::decode_aes(&get("key"), &get("data")).map(&hex).unwrap_or(fail.clone()),
        "decode_resp" => c::decode_resp_aes(&from_hex(&get("keyHex")), &get("data")).map(&hex).unwrap_or(fail.clone()),
        "aes_cbc_encrypt" => hex(c::aes_cbc_encrypt(&from_hex(&get("keyHex")), &from_hex(&get("plainHex")))),
        "aes_cbc_decrypt" => c::aes_cbc_decrypt(&from_hex(&get("keyHex")), &from_hex(&get("cipherHex"))).map(&hex).unwrap_or(fail.clone()),
        "aes_gcm_decrypt" => c::aes_gcm_decrypt(
            &from_hex(&get("keyHex")), &from_hex(&get("ivHex")), &from_hex(&get("aadHex")),
            &from_hex(&get("cipherHex"))).map(&hex).unwrap_or(fail.clone()),
        "inflate" => c::zlib_inflate(&from_hex(&get("compressedHex"))).map(&hex).unwrap_or(fail.clone()),
        "params_encryptor" => {
            let (zcid, encrypt_key) = c::params_encryptor(
                get_num("apiType"), &get("imei"),
                get_num("firstLaunch"), &get("zcidExt"), &get("keyHex"));
            serde_json::json!({ "zcid": zcid, "encryptKey": encrypt_key }).to_string()
        }
        "generate_imei" => serde_json::json!({ "value": c::generate_imei(&get("userAgent")) }).to_string(),
        "decode_event" => c::decode_event_data(&get("data"), get_num("encryptType") as i32,
                                               &get("cipherKey")).map(&hex).unwrap_or(fail.clone()),
        _ => fail.clone(),
    };
    into_ptr(result)
}

fn from_hex(text: &str) -> Vec<u8> {
    crate::crypto::hex_decode(text).unwrap_or_default()
}

/// MD5 hex of a hex-encoded byte string.
#[no_mangle]
pub extern "C" fn cp_crypto_md5_hex(hex: *const c_char) -> *mut c_char {
    let hex = unsafe { read_str(hex) };
    into_ptr(crate::crypto::md5_hex_of_hex(&hex))
}

/// signKey JSON: {"type":"...","values":[...]} -> md5 hex.
#[no_mangle]
pub extern "C" fn cp_crypto_sign_key(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let type_name = value.get("type").and_then(serde_json::Value::as_str).unwrap_or("");
    let values: Vec<String> = value
        .get("values")
        .and_then(serde_json::Value::as_array)
        .map(|a| a.iter().filter_map(|v| v.as_str().map(str::to_owned)).collect())
        .unwrap_or_default();
    into_ptr(crate::crypto::sign_key(type_name, &values))
}

/// Build ffmpeg arguments for a configured video transform.
/// Input JSON: {input, output, height, tempo, pitch, copyVideo}
/// Output: JSON array of argument strings.
#[no_mangle]
pub extern "C" fn cp_media_transform_args(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let args = serde_json::from_str::<serde_json::Value>(&text)
        .ok()
        .and_then(|v| {
            Some(crate::media::transform_arguments(
                v.get("input").and_then(serde_json::Value::as_str).unwrap_or(""),
                v.get("output").and_then(serde_json::Value::as_str).unwrap_or(""),
                v.get("height").and_then(serde_json::Value::as_i64).unwrap_or(0) as i32,
                v.get("tempo").and_then(serde_json::Value::as_f64).unwrap_or(1.0),
                v.get("pitch").and_then(serde_json::Value::as_f64).unwrap_or(1.0),
                v.get("copyVideo").and_then(serde_json::Value::as_bool).unwrap_or(false),
            ))
        })
        .unwrap_or_default();
    into_ptr(serde_json::to_string(&args).unwrap_or_else(|_| "[]".to_owned()))
}

/// Emoji autocomplete from a JSON object {query, limit, language}.
#[no_mangle]
pub extern "C" fn cp_emoji_suggest_json(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let query = value.get("query").and_then(serde_json::Value::as_str).unwrap_or("");
    let language = value.get("language").and_then(serde_json::Value::as_str).unwrap_or("");
    let limit = value.get("limit").and_then(serde_json::Value::as_i64).unwrap_or(8).max(0) as usize;
    into_ptr(crate::emoji::suggest(query, limit, language))
}

/// Emoji autocomplete: JSON string [{glyph,code,label}, ...].
#[no_mangle]
pub extern "C" fn cp_emoji_suggest(
    query: *const c_char,
    limit: i32,
    language: *const c_char,
) -> *mut c_char {
    let query = unsafe { read_str(query) };
    let language = unsafe { read_str(language) };
    let limit = limit.max(0) as usize;
    into_ptr(crate::emoji::suggest(&query, limit, &language))
}

/// Pure UI helpers: {"op":"style_indent"|"style_known"|"style_colors"|
/// "shape_normalize"|"crypto_status"|"package_kind", "value":"..."}
#[no_mangle]
pub extern "C" fn cp_ui_helper(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let op = value.get("op").and_then(serde_json::Value::as_str).unwrap_or("");
    let arg = value.get("value").and_then(serde_json::Value::as_str).unwrap_or("");
    let out = match op {
        "style_indent" => json!({ "value": crate::ui_helpers::parse_indent_level(arg) }),
        "style_known" => json!({ "value": crate::ui_helpers::is_known_style(arg) }),
        "style_colors" => json!({ "value": crate::ui_helpers::color_styles() }),
        "shape_normalize" => json!({ "value": crate::ui_helpers::normalize_shape(arg) }),
        "crypto_status" => {
            json!({ "value": crate::ui_helpers::crypto_status_name(
                value.get("value").and_then(serde_json::Value::as_i64).unwrap_or(-1) as i32) })
        }
        "package_kind" => {
            json!({ "value": crate::ui_helpers::package_kind_key(
                value.get("value").and_then(serde_json::Value::as_i64).unwrap_or(-1) as i32) })
        }
        _ => json!({ "value": null }),
    };
    into_ptr(out.to_string())
}

/// Updater helpers: arch tags, GitHub asset selection and SHA256SUMS parsing.
#[no_mangle]
pub extern "C" fn cp_updater_helper(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let op = value.get("op").and_then(serde_json::Value::as_str).unwrap_or("");
    let arg = value.get("value").and_then(serde_json::Value::as_str).unwrap_or("");
    let out = match op {
        "appimage_arch" => json!({ "value": updater::arch_tag(arg, true) }),
        "deb_arch" => json!({ "value": updater::arch_tag(arg, false) }),
        "select_assets" => {
            let kind = value.get("kind").and_then(serde_json::Value::as_i64).unwrap_or(0) as i32;
            let assets = value.get("assets").cloned().unwrap_or(serde_json::Value::Null);
            let (package, sums) = updater::select_assets(kind, arg, &assets);
            json!({ "package": package, "sums": sums })
        }
        "sha256_for_file" => {
            let sums = value.get("sums").and_then(serde_json::Value::as_str).unwrap_or("");
            json!({ "value": updater::sha256_for_file(sums, arg) })
        }
        _ => json!({ "value": null }),
    };
    into_ptr(out.to_string())
}

mod updater {
    use serde_json::{json, Value};

    pub fn arch_tag(cpu_arch: &str, appimage: bool) -> String {
        let a = cpu_arch.trim().to_lowercase();
        if a == "arm64" || a == "aarch64" {
            if appimage { "aarch64".to_owned() } else { "arm64".to_owned() }
        } else if a == "x86_64" || a == "amd64" {
            if appimage { "x86_64".to_owned() } else { "amd64".to_owned() }
        } else {
            a
        }
    }

    pub fn select_assets(kind: i32, cpu_arch: &str, assets: &Value) -> (Value, Value) {
        let arch = arch_tag(cpu_arch, true);
        let deb = arch_tag(cpu_arch, false);
        let mut package = json!({ "name": "", "url": "", "size": 0 });
        let mut sums = package.clone();
        let Some(items) = assets.as_array() else { return (package, sums) };
        for item in items {
            let name = item.get("name").and_then(Value::as_str).unwrap_or("").trim().to_owned();
            let url = item.get("browser_download_url").and_then(Value::as_str).unwrap_or("").trim().to_owned();
            let size = item.get("size").and_then(Value::as_i64).unwrap_or(0);
            if name.is_empty() || url.is_empty() { continue; }
            let asset = json!({ "name": name, "url": url, "size": size });
            if name == "SHA256SUMS" {
                sums = asset;
                continue;
            }
            if package["url"].as_str().unwrap_or("").is_empty() {
                let matches = match kind {
                    1 => name.ends_with(&format!("-{arch}.AppImage")) && !name.ends_with(".zsync"),
                    2 => name.ends_with(&format!("_{deb}.deb")),
                    3 => name.ends_with(&format!(".{arch}.rpm")),
                    _ => false,
                };
                if matches { package = asset; }
            }
        }
        (package, sums)
    }

    pub fn sha256_for_file(content: &str, file_name: &str) -> String {
        if file_name.is_empty() { return String::new(); }
        for line in content.lines() {
            let line = line.trim();
            if line.len() < 66 { continue; }
            let Some(hash) = line.get(..64) else { continue; };
            if !hash.bytes().all(|b| b.is_ascii_hexdigit()) { continue; }
            let rest = line.get(64..).unwrap_or("").trim_start_matches(|c: char| c.is_whitespace() || c == '*').trim();
            let base = rest.rsplit('/').next().unwrap_or(rest);
            if base == file_name { return hash.to_lowercase(); }
        }
        String::new()
    }
}

/// Sync V2 crypto. All byte fields are hex strings.
#[no_mangle]
pub extern "C" fn cp_sync_crypto(json: *const c_char) -> *mut c_char {
    use crate::sync_crypto as sc;
    fn unhex(text: &str) -> Vec<u8> {
        crate::crypto::hex_decode(text).unwrap_or_default()
    }
    fn as_hex(bytes: &[u8]) -> String {
        bytes.iter().map(|b| format!("{b:02x}")).collect()
    }
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let get = |k: &str| value.get(k).and_then(serde_json::Value::as_str).unwrap_or("");
    let out = match get("op") {
        "keypair" => {
            let (public, private) = sc::generate_key_pair();
            json!({ "pubHex": as_hex(&public), "privHex": as_hex(&private) })
        }
        "agree" => {
            let secret = sc::calculate_agreement(&unhex(get("privHex")), &unhex(get("pubHex")));
            json!({ "value": secret.map(|s| as_hex(&s)).unwrap_or_default() })
        }
        "open_message" => {
            let (status, plain) = sc::open_message(
                &unhex(get("sessionHex")), &unhex(get("keyHex")),
                value.get("recordId").and_then(serde_json::Value::as_str)
                    .and_then(|s| s.parse().ok()).unwrap_or(0),
                &unhex(get("sealedHex")));
            json!({ "status": status, "plainHex": as_hex(&plain) })
        }
        "open_metadata" => {
            let r = sc::open_metadata(&unhex(get("envelopeHex")), &unhex(get("ikPubHex")),
                                      &unhex(get("ikPrivHex")), &unhex(get("ekPrivHex")));
            json!({
                "status": r.status, "plainHex": as_hex(&r.plaintext),
                "sessionHex": as_hex(&r.session_id), "keyHex": as_hex(&r.key),
                "recordId": r.record_id.to_string(),
            })
        }
        _ => json!({ "status": sc::STATUS_BAD_INPUT }),
    };
    into_ptr(out.to_string())
}

/// Offline-store pure helpers:
/// {"op":"session_key","value":"<cookie>"} -> {"value":"<hex>"}
/// {"op":"fts","value":"..."} -> {"value":"..."}
/// {"op":"expiry","ts":n,"raw":{...}} -> {"value":n}
/// {"op":"animated","msgType":"...","value":"<href>"} -> {"value":bool}
#[no_mangle]
pub extern "C" fn cp_offline_helper(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let op = value.get("op").and_then(serde_json::Value::as_str).unwrap_or("");
    let arg = value.get("value").and_then(serde_json::Value::as_str).unwrap_or("");
    let out = match op {
        "session_key" => json!({ "value": crate::offline_helpers::derive_session_key(arg)
            .iter().map(|b| format!("{b:02x}")).collect::<String>() }),
        "fts" => json!({ "value": crate::offline_helpers::fts_query(arg) }),
        "expiry" => json!({ "value": crate::offline_helpers::expiry_of(
            value.get("raw").unwrap_or(&serde_json::Value::Null),
            value.get("ts").and_then(serde_json::Value::as_i64).unwrap_or(0)) }),
        "animated" => json!({ "value": crate::offline_helpers::is_animated_image_href(
            value.get("msgType").and_then(serde_json::Value::as_str).unwrap_or(""), arg) }),
        _ => json!({ "value": null }),
    };
    into_ptr(out.to_string())
}

/// Protocol helpers: {"op":"client_type","value":"..."} or
/// {"op":"text_props","styles":[...]}
#[no_mangle]
pub extern "C" fn cp_protocol_helper(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let op = value.get("op").and_then(serde_json::Value::as_str).unwrap_or("");
    let arg = value.get("value").and_then(serde_json::Value::as_str).unwrap_or("");
    let out = match op {
        "client_type" => json!({ "value": crate::ui_helpers::client_message_type(
            value.get("value").and_then(serde_json::Value::as_str).unwrap_or("")) }),
        "text_props" => json!({ "value": crate::ui_helpers::text_properties_json(
            value.get("styles").unwrap_or(&serde_json::Value::Null)) }),
        "intern_type" => json!({ "value": crate::ui_helpers::intern_message_type(arg) }),
        "intern_status" => json!({ "value": crate::ui_helpers::intern_status(arg) }),
        _ => json!({ "value": null }),
    };
    into_ptr(out.to_string())
}

/// Error descriptions: {"code":int,"raw":"...","english":bool}
#[no_mangle]
pub extern "C" fn cp_error_render(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let out = crate::errors::render(
        value.get("code").and_then(serde_json::Value::as_i64).unwrap_or(0) as i32,
        value.get("raw").and_then(serde_json::Value::as_str).unwrap_or(""),
        value.get("english").and_then(serde_json::Value::as_bool).unwrap_or(false),
    );
    into_ptr(json!({ "value": out }).to_string())
}

/// Phone-sync error: {"code":int,"english":bool} -> {name, message}
#[no_mangle]
pub extern "C" fn cp_error_phone(json: *const c_char) -> *mut c_char {
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let code = value.get("code").and_then(serde_json::Value::as_i64).unwrap_or(0) as i32;
    let english = value.get("english").and_then(serde_json::Value::as_bool).unwrap_or(false);
    let _ = english;
    into_ptr(json!({
        "name": crate::errors::phone_name(code),
        "vi": crate::errors::phone_message(code, false),
        "en": crate::errors::phone_message(code, true),
        "message": crate::errors::phone_message(code, english),
    }).to_string())
}

/// Phone-sync V2 frames: {"op":"split"|"chunk"|"conversation","data":"<base64>"}
#[no_mangle]
pub extern "C" fn cp_sync_frames(json: *const c_char) -> *mut c_char {
    use base64::Engine;
    let text = unsafe { read_str(json) };
    let value = serde_json::from_str::<serde_json::Value>(&text).unwrap_or(serde_json::Value::Null);
    let op = value.get("op").and_then(serde_json::Value::as_str).unwrap_or("");
    let encoded = value.get("data").and_then(serde_json::Value::as_str).unwrap_or("");
    let data = base64::engine::general_purpose::STANDARD.decode(encoded).unwrap_or_default();
    let result = match op {
        "split" => crate::sync_frames::split_frames(&data)
            .map(|frames| json!(frames.into_iter()
                .map(|f| base64::engine::general_purpose::STANDARD.encode(f))
                .collect::<Vec<_>>())),
        "chunk" => crate::sync_frames::parse_chunk(&data),
        "conversation" => crate::sync_frames::parse_conversation_chunk(&data),
        _ => None,
    };
    match result {
        Some(v) => into_ptr(json!({ "ok": true, "value": v }).to_string()),
        None => into_ptr(json!({ "ok": false }).to_string()),
    }
}

/// Universal JSON dispatcher for the Android protocol client.
/// Input/output are both JSON strings; see `net.rs` for supported ops.
#[no_mangle]
pub extern "C" fn cp_net_call(json: *const c_char) -> *mut c_char {
    let input = unsafe { read_str(json) };
    into_ptr(crate::net::call(&input))
}

/// Universal JSON dispatcher for the TRUE Zalo Mobile protocol client.
/// Input/output are both JSON strings; see `mobile_protocol::ffi` for supported ops.
#[no_mangle]
pub extern "C" fn cp_mobile_call(json: *const c_char) -> *mut c_char {
    let input = unsafe { read_str(json) };
    into_ptr(crate::mobile_protocol::ffi::call(&input))
}

/// Free a string returned by this library.
#[no_mangle]
pub unsafe extern "C" fn cp_free_string(ptr: *mut c_char) {
    if !ptr.is_null() {
        drop(CString::from_raw(ptr));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn from_hex_odd_length_is_empty() {
        assert!(from_hex("abc").is_empty());
        assert!(from_hex("a").is_empty());
    }

    #[test]
    fn from_hex_non_ascii_is_empty() {
        assert!(from_hex("éé").is_empty());
        // 3-byte char + ascii: byte length is even, string slicing would panic here.
        assert!(from_hex("€a€a").is_empty());
    }

    #[test]
    fn from_hex_valid() {
        assert_eq!(from_hex("00ff10"), vec![0, 255, 16]);
    }

    fn scheme_for(seed: &str) -> String {
        let json = serde_json::json!({ "seed": seed, "dark": false }).to_string();
        let input = CString::new(json).unwrap();
        let ptr = cp_material_scheme(input.as_ptr());
        let out = unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned();
        unsafe { cp_free_string(ptr) };
        out
    }

    #[test]
    fn material_scheme_empty_seed_falls_back_to_default() {
        assert_eq!(scheme_for(""), scheme_for("#6750A4"));
    }

    #[test]
    fn material_scheme_non_ascii_seed_falls_back_to_default() {
        assert_eq!(scheme_for("#ééé"), scheme_for("#6750A4"));
        assert_eq!(scheme_for("éééééé"), scheme_for("#6750A4"));
    }

    #[test]
    fn material_scheme_short_seed_falls_back_to_default() {
        assert_eq!(scheme_for("#12"), scheme_for("#6750A4"));
    }

    #[test]
    fn sync_crypto_odd_hex_does_not_panic() {
        let json = serde_json::json!({ "op": "agree", "privHex": "abc", "pubHex": "00" }).to_string();
        let input = CString::new(json).unwrap();
        let ptr = cp_sync_crypto(input.as_ptr());
        let out = unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned();
        unsafe { cp_free_string(ptr) };
        let value: serde_json::Value = serde_json::from_str(&out).unwrap();
        assert_eq!(value["value"].as_str(), Some(""));
    }

    #[test]
    fn sha256_for_file_non_ascii_line_does_not_panic() {
        let content = format!("{}  file.deb", "é".repeat(40));
        assert_eq!(updater::sha256_for_file(&content, "file.deb"), "");
    }
}
