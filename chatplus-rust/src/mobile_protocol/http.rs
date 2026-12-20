//! HTTP transport for the TRUE Zalo Mobile protocol (native iOS 261002802).
//!
//! Ported from `ZolaTransport.swift` (`ZolaRequestBuilder`) and
//! `ZolaCrypto.swift:450-485,571-601`, per `MOBILE-PROTOCOL-SPEC.md` §3 and §1.4.
//!
//! * **Mode 1** — plaintext signed GET: common params + caller params + `sig`,
//!   RFC3986 form encoding, `vng.com.vn.zalo.useragent` UA and a `Cookie` header.
//! * **Mode 2** — `zcid`-encrypted POST: inner JSON → uppercase-hex
//!   AES-256-CBC(paramKey(zcid), IV=0, PKCS#7) → outer form
//!   `api_key/data/encryptParams=1/sig`, native UA, session headers.
//! * Responses: optional gzip/zlib inflate, hex `data` decrypted with the same
//!   param key (object **or** array), and `isNoised=1` group data decrypted with
//!   `ascii(md5("<uid><gid?><publicKey>"))`.
//!
//! No new crates are used: `ureq 3` (already configured with rustls) plus the
//! parity helpers in [`super::crypto`].
//!
//! NOTE on inner JSON ordering: Swift's `buildEncryptedRequest` serializes with
//! `[.sortedKeys, .withoutEscapingSlashes]`, while login's `postForm` uses only
//! `[.withoutEscapingSlashes]` (NSDictionary iteration order, explicitly not
//! deterministic). Both decrypt to the same JSON object on the server and the
//! signature covers only the *outer* form, so this module always uses
//! serde_json's deterministic sorted-key `Map` for both paths.

use std::collections::BTreeMap;

use base64::Engine;
use serde_json::Value;

use super::constants::*;
use super::crypto::{
    aes_cbc_decrypt_iv, aes_cbc_encrypt_iv, hex_upper, make_signature, md5_hex, param_key,
};
use super::login::MobileSession;

/// RFC3986 unreserved set: `A-Za-z0-9-._~` (`ZolaTransport.swift:53-63`).
pub fn url_encode(value: &str) -> String {
    let mut out = String::with_capacity(value.len());
    for &b in value.as_bytes() {
        match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'.' | b'_' | b'~' => {
                out.push(b as char)
            }
            _ => out.push_str(&format!("%{b:02X}")),
        }
    }
    out
}

/// Sorted `k=v` form body; keys and values are percent-encoded (`formEncode`).
pub fn form_encode(params: &BTreeMap<String, String>) -> String {
    params
        .iter()
        .map(|(k, v)| format!("{}={}", url_encode(k), url_encode(v)))
        .collect::<Vec<_>>()
        .join("&")
}

/// Decode uppercase or lowercase hex (`ZolaCrypto.unhex` accepts both).
pub fn hex_decode(s: &str) -> Option<Vec<u8>> {
    if s.len() % 2 != 0 {
        return None;
    }
    (0..s.len())
        .step_by(2)
        .map(|i| u8::from_str_radix(&s[i..i + 2], 16).ok())
        .collect()
}

/// Interpret a JSON number **or string** as an integer (`ZolaJSON.int/int64`).
pub fn value_i64(v: Option<&Value>) -> Option<i64> {
    match v {
        Some(Value::Number(n)) => n.as_i64().or_else(|| n.as_u64().map(|u| u as i64)),
        Some(Value::String(s)) => s.trim().parse::<i64>().ok(),
        _ => None,
    }
}

/// Interpret a JSON value as a trimmed string (`ZolaJSON.string`).
pub fn value_string(v: Option<&Value>) -> Option<String> {
    match v {
        Some(Value::String(s)) => Some(s.trim().to_string()),
        Some(Value::Number(n)) => Some(n.to_string()),
        _ => None,
    }
}

/// Derive the native iOS UA from the platform string embedded in our zcid
/// (`ZolaCrypto.swift:434-448`). Used by encrypted API POSTs; login itself uses
/// [`USER_AGENT_UX_HTTP`].
pub fn native_user_agent(zcid: &str, scale: Option<&str>) -> String {
    let stripped = zcid.strip_prefix("1_").unwrap_or(zcid);
    let mut platform = DEFAULT_SHORT_MODEL.to_string();
    if stripped.len() >= 32 {
        if let Some(ct) = hex_decode(stripped) {
            if let Some(pt) = aes_cbc_decrypt_iv(
                DEFAULT_IDENTITY_CIPHER_KEY.as_bytes(),
                &[0u8; 16],
                &ct,
            ) {
                let mut s = pt;
                while s.last().is_some_and(|b| *b <= 0x20) {
                    s.pop();
                }
                if let Ok(text) = String::from_utf8(s) {
                    let parts: Vec<&str> = text.split(',').collect();
                    if parts.len() >= 2 && !parts[1].is_empty() {
                        platform = parts[1].to_string();
                    }
                }
            }
        }
    }
    let segments: Vec<&str> = platform.split("_@").collect();
    let short_model = segments.first().copied().unwrap_or(DEFAULT_SHORT_MODEL);
    let os_version = segments
        .get(1)
        .filter(|s| !s.is_empty())
        .copied()
        .unwrap_or(DEFAULT_IOS_VERSION);
    let is_pad = short_model.to_lowercase().starts_with("ipad");
    let family = if is_pad { "iPad" } else { "iPhone" };
    let two_x = [
        "ipxr", "ip11", "ipse", "ipse2", "ipse3", "ip6", "ip6s", "ip7", "ip8",
    ];
    let default_scale = if is_pad || two_x.contains(&short_model.to_lowercase().as_str()) {
        "2.00"
    } else {
        "3.00"
    };
    let resolved_scale = scale
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or(default_scale);
    format!("Zalo/261002 ({family}; iOS {os_version}; Scale/{resolved_scale})")
}

/// Small `ureq 3` wrapper. Shared between login and REST calls; the Agent owns
/// the connection pool and does no redirects / no cookie jar (Swift uses an
/// ephemeral `URLSession` with cookies disabled).
#[derive(Clone, Debug)]
pub struct HttpClient {
    agent: ureq::Agent,
}

impl Default for HttpClient {
    fn default() -> Self {
        Self::new()
    }
}

impl HttpClient {
    pub fn new() -> Self {
        let config = ureq::Agent::config_builder()
            .max_redirects(0)
            .build();
        Self {
            agent: ureq::Agent::new_with_config(config),
        }
    }

    pub fn with_agent(agent: ureq::Agent) -> Self {
        Self { agent }
    }

    pub fn agent(&self) -> &ureq::Agent {
        &self.agent
    }

    /// POST a pre-built form body; returns `(http_status, raw_body_bytes)`.
    pub fn post_form(
        &self,
        url: &str,
        body: &str,
        headers: &[(&str, &str)],
    ) -> Result<(u16, Vec<u8>), String> {
        let mut req = self.agent.post(url);
        for (name, value) in headers {
            req = req.header(*name, *value);
        }
        let mut response = req.send(body).map_err(|e| format!("POST {url}: {e}"))?;
        let status = response.status().as_u16();
        let bytes = response
            .body_mut()
            .with_config()
            .limit(10 * 1024 * 1024)
            .read_to_vec()
            .map_err(|e| format!("POST {url} body: {e}"))?;
        Ok((status, bytes))
    }

    /// GET a URL; returns `(http_status, raw_body_bytes)`.
    pub fn get(
        &self,
        url: &str,
        headers: &[(&str, &str)],
    ) -> Result<(u16, Vec<u8>), String> {
        let mut req = self.agent.get(url);
        for (name, value) in headers {
            req = req.header(*name, *value);
        }
        let mut response = req.call().map_err(|e| format!("GET {url}: {e}"))?;
        let status = response.status().as_u16();
        let bytes = response
            .body_mut()
            .with_config()
            .limit(10 * 1024 * 1024)
            .read_to_vec()
            .map_err(|e| format!("GET {url} body: {e}"))?;
        Ok((status, bytes))
    }
}

/// Options that differ between login (`postForm`) and normal REST calls.
#[derive(Clone, Copy, Debug)]
pub struct EnvelopeOptions {
    /// Login POSTs use the UX HTTP UA and no session headers.
    pub login_headers: bool,
    /// Optional caller-supplied `isNoised` public key (overrides the envelope).
    pub noised_public_key: Option<i64>,
    /// Optional caller-supplied `isNoised` group id (overrides the envelope).
    pub noised_gid: Option<i64>,
    /// Attempt to decrypt a hex `data` field (default: true, per §3.4).
    pub decrypt_data: bool,
}

impl Default for EnvelopeOptions {
    fn default() -> Self {
        Self {
            login_headers: false,
            noised_public_key: None,
            noised_gid: None,
            decrypt_data: true,
        }
    }
}

/// Resolve a "path" argument: absolute URLs pass through, otherwise the
/// register host is prefixed (`ZolaLogin.swift:2398`, `ZolaClient.swift:4086`).
pub fn resolve_url(path: &str) -> String {
    if path.starts_with("https://") || path.starts_with("http://") {
        path.to_string()
    } else {
        format!("{DEFAULT_REGISTER_HOST}{path}")
    }
}

/// Build the Mode 2 outer form and its sorted parameters, without sending.
///
/// Returns `(form_body, outer_params_including_sig)` so tests can inspect the
/// exact deterministic envelope and recompute the signature.
pub fn build_encrypted_form(
    session: &MobileSession,
    inner: &Value,
) -> Result<(String, BTreeMap<String, String>), String> {
    if session.param_key.len() != 32 {
        return Err(format!(
            "paramKey must be 32 bytes, got {}",
            session.param_key.len()
        ));
    }
    // serde_json::Map is a BTreeMap by default -> sorted keys, and `/` is not
    // escaped, matching JSONSerialization `.sortedKeys, .withoutEscapingSlashes`.
    let inner_json = serde_json::to_string(inner).map_err(|e| e.to_string())?;
    let ciphertext = aes_cbc_encrypt_iv(&session.param_key, &[0u8; 16], inner_json.as_bytes());
    if ciphertext.is_empty() {
        return Err("AES-256-CBC encryption of inner JSON failed".to_string());
    }
    let mut outer = BTreeMap::new();
    outer.insert("api_key".to_string(), session.api_key.clone());
    outer.insert("data".to_string(), hex_upper(&ciphertext));
    outer.insert("encryptParams".to_string(), "1".to_string());
    let sig = make_signature(&outer, &session.api_secret);
    outer.insert("sig".to_string(), sig);
    Ok((form_encode(&outer), outer))
}

/// Decrypt a Mode 2 response `data` hex blob: unhex → AES-CBC(paramKey, IV=0)
/// → optional gzip/zlib inflate → JSON object or array (`decryptZCIDAny`).
pub fn decrypt_encrypted_data(hex_blob: &str, session: &MobileSession) -> Result<Value, String> {
    let ct = hex_decode(hex_blob)
        .ok_or_else(|| "response data is not valid hex".to_string())?;
    let pt = aes_cbc_decrypt_iv(&session.param_key, &[0u8; 16], &ct)
        .ok_or_else(|| "response data AES-CBC decrypt failed".to_string())?;
    let plain = crate::crypto::zlib_inflate(&pt).unwrap_or(pt);
    serde_json::from_slice(&plain).map_err(|e| format!("decrypted response is not JSON: {e}"))
}

/// `noisedGroupAESKey` (`ZolaCrypto.swift:571-574`) — 16 ASCII MD5 hex bytes,
/// AES-128-CBC with zero IV over a base64 payload.
pub fn noised_group_aes_key(uid: i64, public_key: i64, gid: Option<i64>) -> String {
    match gid {
        Some(gid) => md5_hex(format!("{uid}{gid}{public_key}").as_bytes()),
        None => md5_hex(format!("{uid}{public_key}").as_bytes()),
    }
}

/// Decrypt an `isNoised=1` group payload (`decryptNoisedGroupData`).
pub fn decrypt_noised(
    b64: &str,
    uid: i64,
    public_key: i64,
    gid: Option<i64>,
) -> Result<Value, String> {
    let ct = base64::engine::general_purpose::STANDARD
        .decode(b64)
        .map_err(|e| format!("invalid base64 in noised payload: {e}"))?;
    let key = noised_group_aes_key(uid, public_key, gid);
    let pt = aes_cbc_decrypt_iv(key.as_bytes(), &[0u8; 16], &ct)
        .ok_or_else(|| "noised payload AES-CBC decrypt failed".to_string())?;
    serde_json::from_slice(&pt).map_err(|e| format!("noised payload is not JSON: {e}"))
}

fn find_noise_keys(env: &Value) -> (Option<i64>, Option<i64>) {
    let mut public_key = None;
    let mut gid = None;
    for container in [Some(env), env.get("data")].into_iter().flatten() {
        if public_key.is_none() {
            public_key = ["publicKey", "pubKey", "public_key"]
                .iter()
                .find_map(|k| value_i64(container.get(*k)));
        }
        if gid.is_none() {
            gid = ["gid", "grid", "groupId", "group_id"]
                .iter()
                .find_map(|k| value_i64(container.get(*k)));
        }
    }
    (public_key, gid)
}

/// Parse an HTTP response envelope: inflate, circuit-break on expiry, decrypt
/// hex `data` or `isNoised=1` data, and otherwise pass through plain JSON.
pub fn parse_envelope(
    raw: &[u8],
    session: &MobileSession,
    options: EnvelopeOptions,
) -> Result<Value, String> {
    let inflated = crate::crypto::zlib_inflate(raw).unwrap_or_else(|| raw.to_vec());
    let mut env: Value = serde_json::from_slice(&inflated)
        .map_err(|e| format!("non-JSON response envelope: {e}"))?;
    if !env.is_object() {
        return Err("response envelope is not a JSON object".to_string());
    }

    let code = value_i64(env.get("error_code"))
        .or_else(|| value_i64(env.get("e")))
        .unwrap_or(0);
    // §0: 102 / -96 mean the session is dead; re-login is the only remedy.
    if code == ERROR_SESSION_EXPIRED as i64 || code == ERROR_FEMC_INVALID_SESSION as i64 {
        return Err(format!("session expired (error_code={code}); re-login required"));
    }

    if value_i64(env.get("isNoised")) == Some(1) {
        let b64 = value_string(env.get("data"))
            .filter(|s| !s.is_empty())
            .ok_or_else(|| "isNoised=1 response missing base64 data".to_string())?;
        let (env_pub, env_gid) = find_noise_keys(&env);
        let public_key = options.noised_public_key.or(env_pub).ok_or_else(|| {
            "isNoised=1 response missing publicKey (pass EnvelopeOptions::noised_public_key)"
                .to_string()
        })?;
        let gid = options.noised_gid.or(env_gid);
        env["data"] = decrypt_noised(&b64, session.uid, public_key, gid)?;
    } else if options.decrypt_data {
        if let Some(hex_blob) = env.get("data").and_then(Value::as_str) {
            if hex_blob.len() > 32 && hex_decode(hex_blob).is_some() {
                env["data"] = decrypt_encrypted_data(hex_blob, session)?;
            } else if hex_blob.starts_with('{') || hex_blob.starts_with('[') {
                if let Ok(obj) = serde_json::from_str::<Value>(hex_blob) {
                    env["data"] = obj;
                }
            } else if let Ok(bytes) = base64::engine::general_purpose::STANDARD.decode(hex_blob) {
                let plain = crate::crypto::zlib_inflate(&bytes).unwrap_or(bytes);
                if let Ok(obj) = serde_json::from_slice::<Value>(&plain) {
                    env["data"] = obj;
                }
            }
        }
    }
    Ok(env)
}

/// Mode 2 encrypted POST (`post_encrypted` in the task brief).
///
/// `path` may be an absolute URL or a register-host path. `inner_json` is any
/// JSON object (`serde_json::json!({...})`). The shared envelope builder is used
/// by the login state machine as well; see [`EnvelopeOptions`].
pub fn post_encrypted(
    session: &MobileSession,
    path: &str,
    inner_json: &Value,
) -> Result<Value, String> {
    post_encrypted_with_options(session, path, inner_json, EnvelopeOptions::default())
}

/// Full-featured variant of [`post_encrypted`] used internally by login.
pub fn post_encrypted_with_options(
    session: &MobileSession,
    path: &str,
    inner_json: &Value,
    options: EnvelopeOptions,
) -> Result<Value, String> {
    let url = resolve_url(path);
    let (body, _outer) = build_encrypted_form(session, inner_json)?;
    let zcid_clean = session.zcid.strip_prefix("1_").unwrap_or(&session.zcid);
    let headers: Vec<(&str, String)> = if options.login_headers {
        // `ZolaLogin.swift:2401-2409`
        vec![
            (HEADER_CONTENT_TYPE, CONTENT_TYPE_FORM_CHARSET.to_string()),
            (HEADER_USER_AGENT, USER_AGENT_UX_HTTP.to_string()),
            (HEADER_ZCID, zcid_clean.to_string()),
            (HEADER_V, HEADER_VALUE_V2.to_string()),
            (HEADER_RETRY, HEADER_VALUE_RETRY_ZERO.to_string()),
            ("accept-encoding", "identity".to_string()),
        ]
    } else {
        // `ZolaTransport.swift:152-165`
        vec![
            (HEADER_ACCEPT, "*/*".to_string()),
            (
                HEADER_USER_AGENT,
                native_user_agent(&session.zcid, Some(&session.scale)),
            ),
            (HEADER_ZCID, zcid_clean.to_string()),
            (HEADER_SESSION_KEY, session.session_key.clone()),
            (
                HEADER_COOKIE,
                format!("session_key={}", session.session_key),
            ),
            (HEADER_V, HEADER_VALUE_V2.to_string()),
            (HEADER_RETRY, HEADER_VALUE_RETRY_ZERO.to_string()),
            (HEADER_CONTENT_TYPE, CONTENT_TYPE_FORM.to_string()),
        ]
    };
    let header_refs: Vec<(&str, &str)> = headers
        .iter()
        .map(|(k, v)| (*k, v.as_str()))
        .collect();
    let (_status, raw) = session.client.post_form(&url, &body, &header_refs)?;
    parse_envelope(&raw, session, options)
}

/// Build a Mode 1 signed GET URL + cookie, without sending (testable).
///
/// Returns `(full_url, signature)`; common params are injected and caller
/// params win on key collision (`ZolaTransport.swift:76-110`).
pub fn build_signed_get(
    base_url: &str,
    params: &BTreeMap<String, String>,
    session: &MobileSession,
    call_id_ms: i64,
) -> (String, String) {
    let mut merged: BTreeMap<String, String> = BTreeMap::new();
    merged.insert("client_type".to_string(), CLIENT_TYPE_IOS.to_string());
    merged.insert("client_version".to_string(), CLIENT_VERSION_IOS.to_string());
    merged.insert("api_key".to_string(), session.api_key.clone());
    merged.insert("session_key".to_string(), session.session_key.clone());
    merged.insert("v".to_string(), API_VERSION_V3.to_string());
    merged.insert("error_code_fallback".to_string(), "1".to_string());
    merged.insert("call_id".to_string(), call_id_ms.to_string());
    for (k, v) in params {
        merged.insert(k.clone(), v.clone());
    }
    let sig = make_signature(&merged, &session.api_secret);
    merged.insert("sig".to_string(), sig.clone());
    let sep = if base_url.ends_with('?') {
        ""
    } else if base_url.contains('?') {
        "&"
    } else {
        "?"
    };
    (format!("{base_url}{sep}{}", form_encode(&merged)), sig)
}

/// Mode 1 plaintext signed GET (`get_signed` in the task brief).
pub fn get_signed(
    session: &MobileSession,
    path: &str,
    params: &BTreeMap<String, String>,
) -> Result<Value, String> {
    let base = resolve_url(path);
    let (url, sig) = build_signed_get(&base, params, session, now_ms());
    let cookie = format!(
        "session_key={}; api_key={}; sig={}",
        session.session_key, session.api_key, sig
    );
    let headers = [
        (HEADER_ACCEPT, "*/*"),
        (HEADER_USER_AGENT, USER_AGENT_UX_HTTP),
        (HEADER_COOKIE, cookie.as_str()),
    ];
    let (_status, raw) = session.client.get(&url, &headers)?;
    parse_envelope(&raw, session, EnvelopeOptions::default())
}

/// Unix time in milliseconds (all `call_id` / `local_time` fields use ms).
pub fn now_ms() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_millis() as i64
}

/// Derive a param key for a zcid without constructing a full session.
pub fn param_key_for(zcid: &str) -> Vec<u8> {
    param_key(zcid)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::mobile_protocol::login::{generate_identity, MobileSession};
    use serde_json::json;

    fn session() -> MobileSession {
        let (zcid, key) = generate_identity(DEFAULT_IDFA, 1_700_000_000_000);
        MobileSession::new(zcid, key)
    }

    #[test]
    fn encrypted_form_is_deterministic_and_sig_recomputes() {
        let s = session();
        let inner = json!({"z": 3, "a": "1/2", "phone_num": "+84987654321"});
        let (body, outer) = build_encrypted_form(&s, &inner).unwrap();
        assert_eq!(body, form_encode(&outer));
        assert_eq!(outer["encryptParams"], "1");
        assert_eq!(outer["api_key"], DEFAULT_API_KEY);
        assert_eq!(outer["sig"].len(), 32);

        let mut unsigned = outer.clone();
        unsigned.remove("sig");
        assert_eq!(
            outer["sig"],
            make_signature(&unsigned, DEFAULT_API_SECRET)
        );

        // Same input -> same body (PKCS#7 and AES-CBC are deterministic).
        assert_eq!(body, build_encrypted_form(&s, &inner).unwrap().0);

        // Round-trip: decrypting the data field yields the original JSON object.
        let dec = decrypt_encrypted_data(&outer["data"], &s).unwrap();
        assert_eq!(dec, inner);
        assert_eq!(
            serde_json::to_string(&dec).unwrap(),
            serde_json::to_string(&inner).unwrap()
        );
        // JSONSerialization `.sortedKeys` -> "a","phone_num","z".
        let serialized = serde_json::to_string(&inner).unwrap();
        assert!(serialized.starts_with("{\"a\":"));
    }

    #[test]
    fn response_envelope_decrypts_hex_data_and_inflates() {
        let s = session();
        let payload = json!({"msg": [{"id": 1}]});
        let plain = serde_json::to_vec(&payload).unwrap();
        let compressed = super::super::crypto::gzip_compress(&plain);
        let ct = aes_cbc_encrypt_iv(&s.param_key, &[0u8; 16], &compressed);
        let env = json!({"error_code": 0, "data": hex_upper(&ct)}).to_string();
        let parsed = parse_envelope(env.as_bytes(), &s, EnvelopeOptions::default()).unwrap();
        assert_eq!(parsed["data"], payload);
    }

    #[test]
    fn response_envelope_handles_is_noised() {
        let s = session();
        let pub_key: i64 = 9_876_543_210;
        let plain = json!({"grid": 42, "msg": "nya~"}).to_string();
        let key = noised_group_aes_key(s.uid, pub_key, Some(42));
        let ct = aes_cbc_encrypt_iv(key.as_bytes(), &[0u8; 16], plain.as_bytes());
        let b64 = base64::engine::general_purpose::STANDARD.encode(ct);
        let env = json!({
            "error_code": 0, "isNoised": 1,
            "publicKey": pub_key, "gid": 42, "data": b64,
        })
        .to_string();
        let parsed = parse_envelope(env.as_bytes(), &s, EnvelopeOptions::default()).unwrap();
        assert_eq!(parsed["data"]["msg"], "nya~");
    }

    #[test]
    fn signed_get_merges_common_params_and_rfc3986_encodes() {
        let mut s = session();
        s.session_key = "p-5E.100000101.a1.TEST".to_string();
        let mut params = BTreeMap::new();
        params.insert("q".to_string(), "a b/c~d".to_string());
        let (url, sig) = build_signed_get("https://friend.api.zaloapp.com/api/x", &params, &s, 123);
        assert!(url.contains("client_type=2"));
        assert!(url.contains("client_version=261002802"));
        assert!(url.contains("api_key=3bb9d514148ca6dd16ba88d6bff387bf"));
        assert!(url.contains("q=a%20b%2Fc~d"));
        assert!(url.contains(&format!("sig={sig}")));
        let mut unsigned = BTreeMap::new();
        unsigned.insert("client_type".to_string(), "2".to_string());
        unsigned.insert("client_version".to_string(), "261002802".to_string());
        unsigned.insert("api_key".to_string(), s.api_key.clone());
        unsigned.insert("session_key".to_string(), s.session_key.clone());
        unsigned.insert("v".to_string(), API_VERSION_V3.to_string());
        unsigned.insert("error_code_fallback".to_string(), "1".to_string());
        unsigned.insert("call_id".to_string(), "123".to_string());
        unsigned.insert("q".to_string(), "a b/c~d".to_string());
        assert_eq!(sig, make_signature(&unsigned, &s.api_secret));
    }

    #[test]
    fn native_user_agent_matches_swift_default_profile() {
        let ua = native_user_agent(DEFAULT_ZCID, None);
        assert_eq!(ua, USER_AGENT_NATIVE);
    }

    #[test]
    fn hex_decode_accepts_both_cases() {
        assert_eq!(hex_decode("fF00"), Some(vec![0xff, 0x00]));
        assert_eq!(hex_decode("abc"), None);
    }
}
