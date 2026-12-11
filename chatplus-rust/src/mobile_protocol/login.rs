//! TRUE Zalo Mobile login state machine (native iOS 261002802).
//!
//! Ported from `ZolaKit-Swift/Sources/ZolaKit/ZolaLogin.swift` (device identity,
//! ZDK `2001.*` minting, precheck, password and OTP login, session hydration)
//! and `ZolaClient.swift:3996-4133` (keySet refresh), per
//! `MOBILE-PROTOCOL-SPEC.md` §2.
//!
//! Flow:
//! ```text
//! generate_identity → zdk_device_id → verify_client_info
//!    ├─ active_password_login (activePasswordWithQuestion, fallback activeAccountByPassword)
//!    └─ get_activation_code → active_account (activeAccountByActivationCode → verifyAccount)
//!          → do_login (session hydration) → MobileSession { session_key, uid, … }
//! ```
//!
//! Every authenticated call goes through [`super::http::post_encrypted_with_options`]
//! (the same Mode 2 envelope builder as normal REST calls). Login uses the
//! UX-HTTP header variant, mirroring Swift `postForm`.
//!
//! Gaps versus the Swift reference, documented rather than invented:
//! * `log_disk.free_MB/total_MB` is reported as `0`: real disk stats need an
//!   OS-specific API, and the server treats it as telemetry only.
//! * Slide-captcha solving (`zmcaptcha.zaloapp.com`) and the H5 secure
//!   verification bridge are **not** implemented; the corresponding error codes
//!   (`2060`, `2048`) are surfaced as rejection/challenge states instead.
//! * Nested encrypted login-response fields (`identifier` → `simpleInfo`,
//!   `zotp`) are left as returned; Swift additionally tries a zcid-prefix
//!   AES-128-CBC/ECB unwrap for them. Our envelope parser already decrypts the
//!   long hex `data` field itself, which is the common case.
//! * Keychain persistence and APNs tokens are out of scope (see spec §6).

use std::collections::BTreeMap;

use base64::Engine;
use serde_json::{json, Value};
use uuid::Uuid;

use super::constants::*;
use super::crypto::{
    aes_cbc_decrypt_iv, encrypt_phone_bound_value_default, generate_zcid, make_signature,
    param_key,
};
use super::http::{
    self, now_ms, value_i64, value_string, EnvelopeOptions, HttpClient,
};

/// Per-install device identity (`ZolaStoredDeviceRecord` / `ZolaDeviceIdentity`).
/// All fields are client-generated or SDK-published synthetic values.
#[derive(Clone, Debug)]
pub struct DeviceIdentity {
    pub idfa: String,
    pub vendor_id: String,
    pub zcid: String,
    pub zcid_timestamp_ms: i64,
    pub hardware_model: String,
    /// iOS-shaped platform string `<shortModel>_@<osVersion>_@NJ`.
    pub platform: String,
    pub device_name: String,
    pub width: u32,
    pub height: u32,
    pub scale: String,
    /// Locale/telephony-derived fields sent in login payloads.
    pub time_zone: String,
    pub iso_country_code: String,
    pub operator: String,
    /// `2001.*` device identifier (minted by [`zdk_device_id`]).
    pub device_identifier: String,
    pub zdk_sdk_id: String,
    pub device_identifier_expires_at_ms: i64,
}

impl DeviceIdentity {
    /// Deterministic synthetic profile from `ZolaLogin.swift:221-232` /
    /// `ZolaConstants.swift:95-97`, with the golden zcid fixture.
    pub fn synthetic(ts_ms: i64) -> Self {
        Self {
            idfa: DEFAULT_IDFA.to_string(),
            vendor_id: DEFAULT_IDFA.to_string(),
            zcid: DEFAULT_ZCID.to_string(),
            zcid_timestamp_ms: ts_ms,
            hardware_model: DEFAULT_HARDWARE_MODEL.to_string(),
            platform: platform_string(DEFAULT_SHORT_MODEL, DEFAULT_IOS_VERSION, false),
            device_name: DEFAULT_DEVICE_NAME.to_string(),
            width: DEFAULT_WIDTH,
            height: DEFAULT_HEIGHT,
            scale: DEFAULT_SCALE.to_string(),
            time_zone: "+07:00".to_string(),
            iso_country_code: "VN".to_string(),
            operator: String::new(),
            device_identifier: DEFAULT_DEVICE_IDENTIFIER.to_string(),
            zdk_sdk_id: String::new(),
            device_identifier_expires_at_ms: 0,
        }
    }

    /// Build an identity for a fresh idfa at a given timestamp.
    pub fn new(idfa: &str, ts_ms: i64) -> Self {
        let (zcid, _) = generate_identity(idfa, ts_ms);
        Self {
            idfa: idfa.to_string(),
            vendor_id: idfa.to_string(),
            zcid,
            zcid_timestamp_ms: ts_ms,
            hardware_model: DEFAULT_HARDWARE_MODEL.to_string(),
            platform: platform_string(DEFAULT_SHORT_MODEL, DEFAULT_IOS_VERSION, false),
            device_name: DEFAULT_DEVICE_NAME.to_string(),
            width: DEFAULT_WIDTH,
            height: DEFAULT_HEIGHT,
            scale: DEFAULT_SCALE.to_string(),
            time_zone: "+07:00".to_string(),
            iso_country_code: "VN".to_string(),
            operator: String::new(),
            device_identifier: String::new(),
            zdk_sdk_id: String::new(),
            device_identifier_expires_at_ms: 0,
        }
    }
}

/// `<model>_@<os>_@NJ` (`ZolaCrypto.swift:364-374`).
pub fn platform_string(short_model: &str, os_version: &str, jailbroken: bool) -> String {
    let model = short_model.replace(',', "_").trim().to_string();
    let os = os_version.replace(',', ".").trim().to_string();
    let model = if model.is_empty() {
        DEFAULT_SHORT_MODEL
    } else {
        &model
    };
    let os = if os.is_empty() { DEFAULT_IOS_VERSION } else { &os };
    format!("{model}_@{os}_@{}", if jailbroken { "JB" } else { "NJ" })
}

/// Generate `(zcid, paramKey)` from an idfa and timestamp (§2.1 / §3.2).
pub fn generate_identity(idfa: &str, ts_ms: i64) -> (String, Vec<u8>) {
    let zcid = generate_zcid(
        idfa,
        &platform_string(DEFAULT_SHORT_MODEL, DEFAULT_IOS_VERSION, false),
        ts_ms,
        DEFAULT_IDENTITY_CIPHER_KEY,
    );
    let key = param_key(&zcid);
    (zcid, key)
}

/// Recover `(imei/idfa, platform)` embedded in a zcid (`extractZCIDIdentity`).
/// Falls back to the synthetic profile when the blob cannot be decrypted.
pub fn extract_zcid_identity(zcid: &str) -> (String, String) {
    let fallback_platform = platform_string(DEFAULT_SHORT_MODEL, DEFAULT_IOS_VERSION, false);
    let stripped = zcid.strip_prefix("1_").unwrap_or(zcid);
    let Some(ct) = http::hex_decode(stripped) else {
        return (DEFAULT_IDFA.to_string(), fallback_platform);
    };
    let pt = aes_cbc_decrypt_iv(DEFAULT_IDENTITY_CIPHER_KEY.as_bytes(), &[0u8; 16], &ct)
        .or_else(|| {
            // Legacy 0x0A padding: decrypt without PKCS#7 then strip bytes ≤ 0x20.
            aes_cbc_decrypt_iv_no_pad(DEFAULT_IDENTITY_CIPHER_KEY.as_bytes(), &ct)
        });
    let Some(mut pt) = pt else {
        return (DEFAULT_IDFA.to_string(), fallback_platform);
    };
    while pt.last().is_some_and(|b| *b <= 0x20) {
        pt.pop();
    }
    let Ok(text) = String::from_utf8(pt) else {
        return (DEFAULT_IDFA.to_string(), fallback_platform);
    };
    let parts: Vec<&str> = text.split(',').collect();
    if parts.len() < 2 || parts[0].is_empty() || parts[1].is_empty() {
        return (DEFAULT_IDFA.to_string(), fallback_platform);
    }
    (parts[0].to_string(), parts[1].to_string())
}

/// AES-CBC decrypt *without* removing padding (used for legacy 0x0A-padded zcids).
fn aes_cbc_decrypt_iv_no_pad(key: &[u8], ct: &[u8]) -> Option<Vec<u8>> {
    use aes::cipher::{BlockDecryptMut, KeyIvInit};
    use cbc::cipher::block_padding::NoPadding;
    type Dec = cbc::Decryptor<aes::Aes256>;
    if ct.is_empty() || ct.len() % 16 != 0 {
        return None;
    }
    let mut buf = ct.to_vec();
    let n = Dec::new(key.into(), (&[0u8; 16]).into())
        .decrypt_padded_mut::<NoPadding>(&mut buf)
        .ok()?
        .len();
    buf.truncate(n);
    Some(buf)
}

/// Accepted input: `09…`, `84…`, `+84…`; output `+84<nine digits>`
/// (`ZolaLogin.swift:2485-2496`).
pub fn normalize_phone(raw: &str) -> Result<String, String> {
    let compact: String = raw
        .chars()
        .filter(|c| !matches!(c, ' ' | '(' | ')' | '-'))
        .collect();
    let nat = if let Some(rest) = compact.strip_prefix("+84") {
        rest
    } else if let Some(rest) = compact.strip_prefix("84") {
        rest
    } else if let Some(rest) = compact.strip_prefix('0') {
        rest
    } else {
        &compact
    };
    if nat.len() == 9 && nat.chars().all(|c| c.is_ascii_digit()) {
        Ok(format!("+84{nat}"))
    } else {
        Err("invalid Vietnamese mobile number (expected 09…/84…/+84…)".to_string())
    }
}

/// Four random bytes in an 8-byte zero buffer, base64-encoded
/// (`ZolaLogin.swift:1358-1360`). Uses the existing `uuid` v4 RNG.
pub fn random_ckeyset() -> String {
    let id = Uuid::new_v4();
    let mut bytes = [0u8; 8];
    bytes[..4].copy_from_slice(&id.as_bytes()[..4]);
    base64::engine::general_purpose::STANDARD.encode(bytes)
}

/// `log_disk` telemetry (`ZolaLogin.swift:1219-1226`). Disk sizes are not
/// available portably in this crate, so native reports `0`; see module docs.
fn log_disk() -> Value {
    json!({"free_MB": 0, "total_MB": 0})
}

/// A live session. Secret fields are redacted in `Debug` output.
#[derive(Clone)]
pub struct MobileSession {
    pub zcid: String,
    pub param_key: Vec<u8>,
    pub session_key: String,
    pub uid: i64,
    /// idfa recovered from the zcid payload.
    pub imei: String,
    pub platform: String,
    pub scale: String,
    pub phone: String,
    pub device_identifier: String,
    pub api_key: String,
    pub api_secret: String,
    pub access_token: String,
    /// Decoded 16-byte `CrypKey`.
    pub crypt_key: Vec<u8>,
    pub key_set_id: Option<String>,
    pub key_set_value: Option<String>,
    pub aes_public_id: Option<i64>,
    pub aes_private_id: Option<i64>,
    pub socket_servers: Vec<SocketServer>,
    pub service_hosts: BTreeMap<String, String>,
    pub display_name: String,
    pub avatar_url: String,
    pub send_to_me_id: i64,
    /// Reused by every HTTP call; clone shares the ureq connection pool.
    pub client: HttpClient,
}

impl std::fmt::Debug for MobileSession {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("MobileSession")
            .field("zcid", &"<redacted>")
            .field("uid", &self.uid)
            .field("session_key", &"<redacted>")
            .field("access_token", &"<redacted>")
            .field("crypt_key", &"<redacted>")
            .field("key_set_value", &"<redacted>")
            .field("device_identifier", &self.device_identifier)
            .finish_non_exhaustive()
    }
}

impl MobileSession {
    /// Minimal session from a zcid and its derived param key.
    pub fn new(zcid: String, param_key: Vec<u8>) -> Self {
        let (imei, platform) = extract_zcid_identity(&zcid);
        Self {
            zcid,
            param_key,
            session_key: String::new(),
            uid: 0,
            imei,
            platform,
            scale: DEFAULT_SCALE.to_string(),
            phone: String::new(),
            device_identifier: String::new(),
            api_key: DEFAULT_API_KEY.to_string(),
            api_secret: DEFAULT_API_SECRET.to_string(),
            access_token: String::new(),
            crypt_key: Vec::new(),
            key_set_id: None,
            key_set_value: None,
            aes_public_id: None,
            aes_private_id: None,
            socket_servers: Vec::new(),
            service_hosts: BTreeMap::new(),
            display_name: String::new(),
            avatar_url: String::new(),
            send_to_me_id: 0,
            client: HttpClient::new(),
        }
    }

    pub fn from_identity(identity: &DeviceIdentity, phone: &str) -> Self {
        let mut session = Self::new(identity.zcid.clone(), param_key(&identity.zcid));
        session.imei = identity.idfa.clone();
        session.platform = identity.platform.clone();
        session.scale = identity.scale.clone();
        session.phone = phone.to_string();
        session.device_identifier = identity.device_identifier.clone();
        session
    }

    pub fn with_client(mut self, client: HttpClient) -> Self {
        self.client = client;
        self
    }

    /// Persist `session_key`, `uid` and all key material from a successful login.
    pub fn apply_login_result(&mut self, result: &LoginResult) {
        if result.uid != 0 {
            self.uid = result.uid;
        }
        if !result.session_key.is_empty() {
            self.session_key = result.session_key.clone();
        }
        if !result.access_token.is_empty() {
            self.access_token = result.access_token.clone();
        }
        if !result.crypt_key.is_empty() {
            self.crypt_key = result.crypt_key.clone();
        }
        if result.key_set_id.is_some() {
            self.key_set_id = result.key_set_id.clone();
        }
        if result.key_set_value.is_some() {
            self.key_set_value = result.key_set_value.clone();
        }
        if result.aes_public_id.is_some() {
            self.aes_public_id = result.aes_public_id;
        }
        if result.aes_private_id.is_some() {
            self.aes_private_id = result.aes_private_id;
        }
        if !result.socket_servers.is_empty() {
            self.socket_servers = result.socket_servers.clone();
        }
        if !result.service_hosts.is_empty() {
            self.service_hosts = result.service_hosts.clone();
        }
        if !result.display_name.is_empty() {
            self.display_name = result.display_name.clone();
        }
        if !result.avatar_url.is_empty() {
            self.avatar_url = result.avatar_url.clone();
        }
        if result.send_to_me_id != 0 {
            self.send_to_me_id = result.send_to_me_id;
        }
    }
}

#[derive(Clone, Debug, Default)]
pub struct SocketServer {
    pub host_name: String,
    pub host_port: i64,
    pub key: String,
    pub pub_key: String,
    pub tag_name: String,
    pub aes_key: String,
}

impl SocketServer {
    fn from_value(v: &Value) -> Self {
        Self {
            host_name: value_string(v.get("hostName").or_else(|| v.get("host")))
                .unwrap_or_default(),
            host_port: value_i64(v.get("hostPort").or_else(|| v.get("port"))).unwrap_or(443),
            key: value_string(v.get("key")).unwrap_or_default(),
            pub_key: value_string(v.get("pubKey").or_else(|| v.get("pub_key")))
                .unwrap_or_default(),
            tag_name: value_string(v.get("tagName")).unwrap_or_default(),
            aes_key: value_string(v.get("aesKey")).unwrap_or_default(),
        }
    }
}

/// Successful auth result (`ZolaLoginResult`, §2.7).
#[derive(Clone, Debug, Default)]
pub struct LoginResult {
    pub uid: i64,
    pub session_key: String,
    pub access_token: String,
    pub crypt_key: Vec<u8>,
    pub display_name: String,
    pub avatar_url: String,
    pub send_to_me_id: i64,
    pub service_hosts: BTreeMap<String, String>,
    pub socket_servers: Vec<SocketServer>,
    pub key_set_id: Option<String>,
    pub key_set_value: Option<String>,
    pub aes_public_id: Option<i64>,
    pub aes_private_id: Option<i64>,
}

/// Outcome of any auth endpoint.
#[derive(Clone, Debug)]
pub enum LoginOutcome {
    Success(LoginResult),
    Challenge(ActivationChallenge),
    /// `error_code = 2048`: Zalo requires the H5 security check. The H5 page at
    /// `secure_url` is driven by our own Compose UI; its `access_token` is then
    /// fed to `verify_account` (Swift `completeSecureVerification`, type 1).
    SecureVerification(SecureVerification),
    Rejected {
        error_code: Option<i64>,
        error_message: String,
    },
}

/// H5 verification gate (`ZolaSecureVerification`, ZolaLogin.swift:759-790).
#[derive(Clone, Debug, Default)]
pub struct SecureVerification {
    pub secure_url: String,
    pub session_token: String,
    pub pwd_token: String,
}

impl SecureVerification {
    pub fn from_env(env: &Value) -> Self {
        let data = env.get("data").unwrap_or(&Value::Null);
        Self {
            secure_url: first_string_in(&[data, env], &["secureUrl", "secure_url"]),
            session_token: first_string_in(&[data, env], &["sessionToken", "session_token"]),
            pwd_token: first_string_in(&[data, env], &["pwd_token", "pwdToken"]),
        }
    }
}

impl LoginOutcome {
    pub fn error_code(&self) -> Option<i64> {
        match self {
            LoginOutcome::Success(_) => Some(0),
            LoginOutcome::Challenge(c) => c.error_code,
            LoginOutcome::SecureVerification(_) => Some(2048),
            LoginOutcome::Rejected { error_code, .. } => *error_code,
        }
    }
}

/// OTP / device challenge (`ZolaLoginChallenge`).
#[derive(Clone, Debug, Default)]
pub struct ActivationChallenge {
    pub activation_token: String,
    pub verification_token: String,
    pub pwd_token: String,
    pub activation_type: i64,
    pub otp_length: usize,
    pub sms_gateway: String,
    pub sms_content_hint: String,
    pub sms_format: String,
    pub timeout_seconds: Option<i64>,
    pub title: String,
    pub method: VerificationMethod,
    pub is_forgot_password: bool,
    pub error_code: Option<i64>,
    pub error_message: String,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum VerificationMethod {
    #[default]
    CallOrSms,
    RecentDevice,
}

impl VerificationMethod {
    /// `ZolaVerificationMethod.zotpOption` (§2.5).
    pub fn zotp_option(self) -> i32 {
        match self {
            VerificationMethod::CallOrSms => 0,
            VerificationMethod::RecentDevice => 1,
        }
    }
}

/// Precheck result (`PrecheckResult`, §2.3).
#[derive(Clone, Debug, Default)]
pub struct PrecheckResult {
    pub session_token: String,
    pub device_identifier: String,
    pub error_code: Option<i64>,
    pub error_message: String,
    pub secure_url: String,
    pub pwd_token: String,
    /// Raw captcha session from `data.sessionToken` (needed to solve 2060).
    pub captcha_session: String,
}

/// ZDK mint result (`ZDKDeviceId`, §2.1).
#[derive(Clone, Debug, Default)]
pub struct ZdkDeviceId {
    pub device_id: String,
    pub sdk_id: String,
    pub expires_at_ms: i64,
}

/// Refreshed socket keyset (`ZolaKeySet`, §2.8).
#[derive(Clone, Debug, Default)]
pub struct KeySet {
    pub key_set_id: String,
    pub key_set_value: String,
    pub aes_public_id: Option<i64>,
    pub aes_private_id: Option<i64>,
}

fn first_string_in(containers: &[&Value], keys: &[&str]) -> String {
    for container in containers {
        for key in keys {
            if let Some(s) = value_string(container.get(*key)) {
                if !s.is_empty() {
                    return s;
                }
            }
        }
    }
    String::new()
}

fn first_i64_in(containers: &[&Value], keys: &[&str]) -> Option<i64> {
    containers
        .iter()
        .flat_map(|c| keys.iter().filter_map(move |k| value_i64(c.get(*k))))
        .find(|v| *v != 0)
}

// ---------------------------------------------------------------------------
// ZDK `2001.*` device identifier (two-step centralized flow)
// ---------------------------------------------------------------------------

/// ZDK form encoding: alphanumerics plus `-._` (`ZolaLogin.swift:2506-2510`).
/// Note this is slightly narrower than the `~`-including RFC3986 set used by
/// `ZolaRequestBuilder` / `build_signed_get`.
fn zdk_form_encode(value: &str) -> String {
    let mut out = String::with_capacity(value.len());
    for &b in value.as_bytes() {
        match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'.' | b'_' => out.push(b as char),
            _ => out.push_str(&format!("%{b:02X}")),
        }
    }
    out
}

/// Step 1 form: `POST /sdk/mobile/ios` (`ZolaLogin.swift:994-1002`).
pub fn make_zdk_register_form(identity: &DeviceIdentity, osv: &str) -> String {
    let device = json!({"dId": identity.vendor_id, "mod": identity.hardware_model});
    let pairs = [
        ("pl", "ios".to_string()),
        ("appId", ZDK_APP_ID.to_string()),
        ("sdkv", ZDK_SDK_VERSION.to_string()),
        ("osv", osv.to_string()),
        ("model", identity.hardware_model.clone()),
        ("screenSize", format!("{}x{}", identity.width, identity.height)),
        ("device", serde_json::to_string(&device).unwrap_or_default()),
    ];
    pairs
        .iter()
        .map(|(k, v)| format!("{k}={}", zdk_form_encode(v)))
        .collect::<Vec<_>>()
        .join("&")
}

/// Step 2 form and signature: `POST /id/mobile/ios` (`ZolaLogin.swift:1032-1074`).
/// Returns `(body, sig)`; the signature covers `{pl,appId,device,data,viewer,ts,sdkId}`.
pub fn make_zdk_id_form(
    identity: &DeviceIdentity,
    sdk_id: &str,
    existing_sid: &str,
    ts_ms: i64,
    tz: &str,
    osv: &str,
) -> (String, String) {
    let is_pad = identity.hardware_model.to_lowercase().starts_with("ipad");
    let data = json!({
        "adId": identity.idfa,
        "av": ZDK_APP_VERSION,
        "bId": ZDK_BUNDLE_ID,
        "dId": identity.vendor_id,
        "dIdType": "advertiserId",
        "dev_type": if is_pad { "tablet" } else { "mobile" },
        "dpi": identity.scale,
        "lang": "vi",
        "lat": 0,
        "lng": 0,
        "mnft": "Apple",
        "mod": identity.hardware_model,
        "osv": osv,
        "sId": existing_sid,
        "ss": format!("{}x{}", identity.width, identity.height),
        "tz": tz,
    });
    let device = json!({"dId": identity.vendor_id, "mod": identity.hardware_model});
    let device_json = serde_json::to_string(&device).unwrap_or_default();
    let data_json = serde_json::to_string(&data).unwrap_or_default();
    let ts = ts_ms.to_string();
    let mut sig_params = BTreeMap::new();
    sig_params.insert("pl".to_string(), "ios".to_string());
    sig_params.insert("appId".to_string(), ZDK_APP_ID.to_string());
    sig_params.insert("device".to_string(), device_json.clone());
    sig_params.insert("data".to_string(), data_json.clone());
    sig_params.insert("viewer".to_string(), String::new());
    sig_params.insert("ts".to_string(), ts.clone());
    sig_params.insert("sdkId".to_string(), sdk_id.to_string());
    let sig = make_signature(&sig_params, ZDK_SECRET_KEY);
    let body = [
        ("pl", "ios".to_string()),
        ("appId", ZDK_APP_ID.to_string()),
        ("device", device_json),
        ("data", data_json),
        ("viewer", String::new()),
        ("ts", ts),
        ("sig", sig.clone()),
        ("sdkId", sdk_id.to_string()),
    ]
    .iter()
    .map(|(k, v)| format!("{k}={}", zdk_form_encode(v)))
    .collect::<Vec<_>>()
    .join("&");
    (body, sig)
}

fn zdk_post(client: &HttpClient, path: &str, body: &str, ua: &str) -> Result<Value, String> {
    let url = format!("{DEFAULT_ZDK_BASE_URL}{path}");
    let headers = [
        (HEADER_CONTENT_TYPE, CONTENT_TYPE_FORM_CHARSET),
        (HEADER_ACCEPT, "*/*"),
        (HEADER_USER_AGENT, ua),
    ];
    let (_status, raw) = client.post_form(&url, body, &headers)?;
    let inflated = crate::crypto::zlib_inflate(&raw).unwrap_or(raw);
    serde_json::from_slice(&inflated).map_err(|e| format!("ZDK response is not JSON: {e}"))
}

/// Mint a `2001.*` device id with no cache (`ZolaLogin.swift:936-1115`).
pub fn zdk_device_id(identity: &DeviceIdentity, client: &HttpClient) -> Result<String, String> {
    let result = zdk_device_id_with(identity, client, "", "", now_ms(), "+7")?;
    Ok(result.device_id)
}

/// `ensureDeviceIdentifier` expiry rule: a cached id is stale at `expiry - 60 s`
/// (`ZolaLogin.swift:943-963`). Callers should check this before reusing one.
pub fn zdk_id_expired(identity: &DeviceIdentity, now_ms_value: i64) -> bool {
    let exp = identity.device_identifier_expires_at_ms;
    exp > 0 && exp <= now_ms_value.saturating_add(ZDK_EXPIRY_GRACE_MS)
}

/// Full two-step ZDK flow with cached sdkId / previous device id.
pub fn zdk_device_id_with(
    identity: &DeviceIdentity,
    client: &HttpClient,
    cached_sdk_id: &str,
    existing_device_id: &str,
    now_ms_value: i64,
    tz: &str,
) -> Result<ZdkDeviceId, String> {
    let osv = identity
        .platform
        .split("_@")
        .nth(1)
        .filter(|s| !s.is_empty())
        .unwrap_or(DEFAULT_IOS_VERSION);
    let mut sdk_id = cached_sdk_id.trim().to_string();
    let mut existing_sid = existing_device_id.trim().to_string();
    let ua = http::native_user_agent(&identity.zcid, Some(&identity.scale));

    if sdk_id.is_empty() {
        let body = make_zdk_register_form(identity, osv);
        let env = zdk_post(client, PATH_ZDK_REGISTER, &body, &ua)?;
        sdk_id = first_string_in(&[&env, env.get("data").unwrap_or(&Value::Null)], &[
            "sdkId", "sdk_id",
        ]);
        if sdk_id.is_empty() {
            return Err("ZDK /sdk/mobile/ios returned no sdkId".to_string());
        }
    }

    let mint_once = |sdk: &str, sid: &str| -> Result<ZdkDeviceId, String> {
        let (body, _sig) = make_zdk_id_form(identity, sdk, sid, now_ms_value, tz, osv);
        let env = zdk_post(client, PATH_ZDK_MINT, &body, &ua)?;
        let data = env.get("data").unwrap_or(&env);
        let device_id = first_string_in(&[data, &env], &["deviceId", "device_id"]);
        if device_id.is_empty() {
            return Err("ZDK /id/mobile/ios returned no deviceId".to_string());
        }
        let raw_exp = first_i64_in(&[data, &env], &["expire", "expires"]).unwrap_or(0);
        let expires_at_ms = if raw_exp > 0 {
            if raw_exp < 10_000_000_000 {
                raw_exp * 1000
            } else {
                raw_exp
            }
        } else {
            0
        };
        Ok(ZdkDeviceId {
            device_id,
            sdk_id: sdk.to_string(),
            expires_at_ms,
        })
    };

    match mint_once(&sdk_id, &existing_sid) {
        Ok(result) => Ok(result),
        Err(first_err) => {
            // Swift only discards a cached sdkId when /id/mobile/ios actually
            // rejected it; re-register once and retry.
            if cached_sdk_id.trim().is_empty() {
                return Err(first_err);
            }
            let body = make_zdk_register_form(identity, osv);
            let env = zdk_post(client, PATH_ZDK_REGISTER, &body, &ua)?;
            sdk_id = first_string_in(&[&env, env.get("data").unwrap_or(&Value::Null)], &[
                "sdkId", "sdk_id",
            ]);
            if sdk_id.is_empty() {
                return Err(first_err);
            }
            existing_sid.clear();
            mint_once(&sdk_id, &existing_sid)
        }
    }
}

// ---------------------------------------------------------------------------
// Precheck / step 1
// ---------------------------------------------------------------------------

/// Exact inner payload for `/api/register/verifyClientInfo`
/// (`ZolaLogin.swift:1237-1271`).
pub fn make_precheck_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    source_switch: i64,
    captcha_value: &str,
    captcha_token: &str,
    device_identifier: &str,
) -> Value {
    json!({
        "type": CLIENT_TYPE_IOS,
        "client_type": CLIENT_TYPE_IOS,
        "client_version": CLIENT_VERSION_IOS,
        "distributor": "iAPP",
        "width": identity.width,
        "height": identity.height,
        "heap": 314,
        "time_zone": identity.time_zone,
        "language": "vi",
        "user_language": "vi",
        "iso_country_code": identity.iso_country_code,
        "local_time": format!("{now}.000000"),
        "network": 1,
        "operator": identity.operator,
        "imei": identity.idfa,
        "advertising_id": identity.idfa,
        "jailbroken": "0",
        "model": identity.platform,
        "device_name": identity.device_name,
        "zcid": identity.zcid,
        "device_identifier": device_identifier,
        "phone_num": phone,
        "captcha_value": captcha_value,
        "captcha_token": captcha_token,
        "source_action": if source_switch > 0 { 1 } else { 0 },
        "source_switch": source_switch,
        "src_type": 1,
        "fresh_install": 1,
        "api_key": DEFAULT_API_KEY,
        "v": API_VERSION_V3,
        "error_code_fallback": "1",
        "call_id": now.to_string(),
        "encryptParams": true,
    })
}

fn login_options() -> EnvelopeOptions {
    EnvelopeOptions {
        login_headers: true,
        ..EnvelopeOptions::default()
    }
}

fn post_login(client: &HttpClient, identity: &DeviceIdentity, phone: &str, path: &str, inner: &Value) -> Result<Value, String> {
    let session = MobileSession::from_identity(identity, phone).with_client(client.clone());
    http::post_encrypted_with_options(&session, path, inner, login_options())
}

/// Extract a `zk…` single-use session token from the response. Swift also
/// regex-scans the raw response text; here we scan the serialized JSON with a
/// simple delimiter scan (no regex crate is available offline).
pub fn extract_session_token(env: &Value) -> String {
    let code = value_i64(env.get("error_code")).unwrap_or(0);
    if code == 2060 || code == 2048 {
        return String::new();
    }
    let data = env.get("data").unwrap_or(&Value::Null);
    let zotp = data.get("zotp").unwrap_or(&Value::Null);
    first_string_in(
        &[data, zotp, env],
        &[
            "session_token",
            "sessionToken",
            "request_session_key",
            "requestSessionKey",
            "token",
        ],
    )
    .split(|c: char| c == '"' || c == ',' || c.is_whitespace())
    .find(|s| s.starts_with("zk") && s.contains('.'))
    .unwrap_or_default()
    .to_string()
}

/// Step 1: `POST /api/register/verifyClientInfo` (§2.3).
pub fn verify_client_info(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    source_switch: i64,
    captcha_token: &str,
    device_identifier: &str,
) -> Result<PrecheckResult, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = if device_identifier.is_empty() {
        identity.device_identifier.clone()
    } else {
        device_identifier.to_string()
    };
    let inner = make_precheck_inner(
        identity,
        &phone,
        now_ms(),
        source_switch,
        "",
        captcha_token,
        &dev_id,
    );
    let env = post_login(client, identity, &phone, PATH_VERIFY_CLIENT_INFO, &inner)?;
    let data = env.get("data").unwrap_or(&Value::Null);
    let code = value_i64(env.get("error_code"));
    let mut dev_id = dev_id;
    // Swift also regex-scans the entire raw response for `2001.*`; we check the
    // two structured fields the server uses (no regex crate is available).
    if let Some(server_dev) = first_string_in(&[data, &env], &["device_identifier", "deviceId"])
        .split(|c: char| c == '"' || c == ',' || c.is_whitespace())
        .find(|s| s.starts_with("2001."))
    {
        dev_id = server_dev.to_string();
    }
    Ok(PrecheckResult {
        session_token: extract_session_token(&env),
        device_identifier: dev_id,
        error_code: code,
        error_message: first_string_in(&[&env], &["error_message", "errMessage"]),
        secure_url: first_string_in(&[data, &env], &["secureUrl", "secure_url"]),
        pwd_token: first_string_in(&[data, &env], &["pwd_token", "pwdToken"]),
        captcha_session: first_string_in(&[data, &env], &["sessionToken", "session_token"]),
    })
}

// ---------------------------------------------------------------------------
// Step 2 — password login
// ---------------------------------------------------------------------------

/// Exact base inner payload of `/api/register/activePasswordWithQuestion`
/// (`ZolaLogin.swift:1363-1404`), without the `question_*` fields.
pub fn make_password_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    source_switch: i64,
    session_token: &str,
    device_identifier: &str,
    encrypted_password: &str,
) -> Value {
    json!({
        "source_switch": source_switch,
        "session_token": session_token,
        "client_version": CLIENT_VERSION_IOS,
        "client_type": CLIENT_TYPE_IOS,
        "local_time": format!("{now}.000000"),
        "inc_p": "1",
        "advertising_id": identity.idfa,
        "distributor": "iAPP",
        "zcid": identity.zcid,
        "call_id": now.to_string(),
        "network": 1,
        "operator": identity.operator,
        "type": CLIENT_TYPE_IOS,
        "activation_type": "1",
        "ckeyset": random_ckeyset(),
        "jailbroken": "0",
        "encryptParams": true,
        "source_action": if source_switch > 0 { 1 } else { 0 },
        "device_identifier": device_identifier,
        "height": identity.height,
        "log_disk": log_disk(),
        "model": identity.platform,
        "checkActiveCode": 1,
        "captcha_value": "",
        "captcha_token": "",
        "user_language": "vi",
        "iso_country_code": identity.iso_country_code,
        "time_zone": identity.time_zone,
        "protover": 1,
        "phone_num": phone,
        "api_key": DEFAULT_API_KEY,
        "fresh_install": 1,
        "v": API_VERSION_V3,
        "error_code_fallback": "1",
        "language": "vi",
        "heap": 314,
        "imei": identity.idfa,
        "password": encrypted_password,
        "width": identity.width,
        "device_name": identity.device_name,
    })
}

/// Password login with fallback to `/api/register/activeAccountByPassword`
/// when the primary endpoint returns `2003` or no error code
/// (`ZolaLogin.swift:1347-1441`).
pub fn active_password_login(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    password: &str,
    session_token: &str,
    device_identifier: &str,
    source_switch: i64,
) -> Result<LoginOutcome, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = if device_identifier.is_empty() {
        identity.device_identifier.clone()
    } else {
        device_identifier.to_string()
    };
    let enc_password = encrypt_phone_bound_value_default(password, &phone);
    let mut inner = make_password_inner(
        identity,
        &phone,
        now_ms(),
        source_switch,
        session_token,
        &dev_id,
        &enc_password,
    );
    inner["question_type"] = json!("");
    inner["answer_type"] = json!("");
    inner["answer_value"] = json!("");
    let env = post_login(client, identity, &phone, PATH_ACTIVE_PASSWORD, &inner)?;
    let outcome = parse_login_response(&env);
    let code = outcome.error_code();
    if !matches!(code, Some(2003) | None) {
        return Ok(outcome);
    }
    // Fresh single-use token for the legacy fallback endpoint.
    let pre = verify_client_info(client, identity, &phone, source_switch, "", &dev_id)?;
    if !pre.secure_url.is_empty() || pre.session_token.is_empty() {
        return Ok(outcome);
    }
    inner["session_token"] = json!(pre.session_token);
    inner["device_identifier"] = json!(pre.device_identifier);
    inner["activation_type"] = json!("1");
    let env = post_login(
        client,
        identity,
        &phone,
        PATH_ACTIVE_ACCOUNT_BY_PASSWORD,
        &inner,
    )?;
    Ok(parse_login_response(&env))
}

// ---------------------------------------------------------------------------
// Step 3 — OTP / activation-code path
// ---------------------------------------------------------------------------

/// Inner payload for `/api/register/getActivationCode` (`ZolaLogin.swift:1647-1658`).
pub fn make_activation_code_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    source_switch: i64,
    session_token: &str,
    device_identifier: &str,
    method: VerificationMethod,
    is_forgot_password: bool,
) -> Value {
    let mut inner = make_precheck_inner(
        identity,
        phone,
        now,
        source_switch,
        "",
        "",
        device_identifier,
    );
    let obj = inner.as_object_mut().expect("precheck payload is an object");
    obj.remove("captcha_value");
    obj.remove("captcha_token");
    obj.insert("session_token".to_string(), json!(session_token));
    obj.insert("forget_password".to_string(), json!(if is_forgot_password { "1" } else { "0" }));
    obj.insert("renew_account".to_string(), json!("0"));
    obj.insert("zotp_opt".to_string(), json!(method.zotp_option()));
    // `src_type=3` marks the forgot-password path in the real Android client
    // (GetPasswordView.smali:684). Plain OTP login keeps the precheck default 1.
    if is_forgot_password {
        obj.insert("src_type".to_string(), json!("3"));
    }
    inner
}

/// Parse a challenge from any login response (`ZolaLoginChallenge`, §2.5).
pub fn parse_challenge(env: &Value, method: VerificationMethod) -> ActivationChallenge {
    let data = env.get("data").unwrap_or(&Value::Null);
    let zotp = data.get("zotp").unwrap_or(&Value::Null);
    let containers: [&Value; 2] = [data, zotp];
    ActivationChallenge {
        activation_token: first_string_in(&containers, &["activationToken", "activation_token"]),
        verification_token: first_string_in(
            &containers,
            &["verificationToken", "verify_token"],
        ),
        pwd_token: first_string_in(&containers, &["pwd_token", "pwdToken"]),
        activation_type: first_i64_in(
            &containers,
            &["activation_type", "activationType"],
        )
        .unwrap_or(if method == VerificationMethod::RecentDevice { 6 } else { 1 }),
        otp_length: first_i64_in(&containers, &["activationNumber", "activation_number"])
            .filter(|n| *n > 0)
            .unwrap_or(6) as usize,
        sms_gateway: first_string_in(&containers, &["sms_gateway", "smsGateway"]),
        sms_content_hint: first_string_in(&containers, &["sms_content_hint", "smsContentHint"]),
        sms_format: first_string_in(&containers, &["sms_format", "smsFormat"]),
        timeout_seconds: first_i64_in(&containers, &["timeout"]),
        title: first_string_in(&containers, &["title"]),
        method,
        is_forgot_password: false,
        error_code: value_i64(env.get("error_code")),
        error_message: first_string_in(&[env], &["error_message", "errMessage"]),
    }
}

/// Step 3A: request an OTP (`getActivationCode`), with one `2003` retry after
/// minting a fresh precheck token (`ZolaLogin.swift:1443-1714`).
pub fn get_activation_code_with_forgot(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    session_token: &str,
    method: VerificationMethod,
    source_switch: i64,
    is_forgot_password: bool,
) -> Result<ActivationChallenge, String> {
    let phone = normalize_phone(raw_phone)?;
    let mut current_token = session_token.to_string();
    let dev_id = identity.device_identifier.clone();
    let build = |token: &str, now: i64, dev: &str| {
        make_activation_code_inner(
            identity, &phone, now, source_switch, token, dev, method, is_forgot_password,
        )
    };
    let mut env = post_login(
        client,
        identity,
        &phone,
        PATH_GET_ACTIVATION_CODE,
        &build(&current_token, now_ms(), &dev_id),
    )?;
    if value_i64(env.get("error_code")) == Some(2003) {
        let pre = verify_client_info(client, identity, &phone, source_switch, "", &dev_id)?;
        if !pre.session_token.is_empty() && pre.session_token != current_token {
            current_token = pre.session_token.clone();
            env = post_login(
                client,
                identity,
                &phone,
                PATH_GET_ACTIVATION_CODE,
                &build(&current_token, now_ms(), &pre.device_identifier),
            )?;
        }
    }
    let mut challenge = parse_challenge(&env, method);
    challenge.is_forgot_password = is_forgot_password;
    Ok(challenge)
}

/// Thin wrapper for the normal (non-forgot) OTP request.
pub fn get_activation_code(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    session_token: &str,
    method: VerificationMethod,
    source_switch: i64,
) -> Result<ActivationChallenge, String> {
    get_activation_code_with_forgot(
        client, identity, raw_phone, session_token, method, source_switch, false,
    )
}

/// Inner payload for `/api/register/activeAccountByActivationCode`
/// (`ZolaLogin.swift:1769-1786`).
pub fn make_active_account_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    source_switch: i64,
    device_identifier: &str,
    code: &str,
    challenge: &ActivationChallenge,
) -> Value {
    let mut inner = make_precheck_inner(
        identity, phone, now, source_switch, "", "", device_identifier,
    );
    let obj = inner.as_object_mut().expect("precheck payload is an object");
    obj.remove("captcha_value");
    obj.remove("captcha_token");
    obj.insert("activation_value".to_string(), json!(code));
    obj.insert(
        "activation_type".to_string(),
        json!(challenge.activation_type),
    );
    obj.insert("activation_token".to_string(), json!(challenge.activation_token));
    obj.insert(
        "forget_password".to_string(),
        json!(if challenge.is_forgot_password { "1" } else { "0" }),
    );
    obj.insert("renew_account".to_string(), json!("0"));
    obj.insert("displayname".to_string(), json!(""));
    obj.insert("ckeyset".to_string(), json!(random_ckeyset()));
    obj.insert("protover".to_string(), json!(1));
    obj.insert("log_disk".to_string(), log_disk());
    obj.insert("fresh_install".to_string(), json!(1));
    inner
}

/// Inner payload for `/api/register/verifyAccount` (`ZolaLogin.swift:1913-1938`).
pub fn make_verify_account_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    source_switch: i64,
    device_identifier: &str,
    verification_token: &str,
    pwd_token: &str,
    code: &str,
    password: &str,
    activation_type: i64,
    session_token: &str,
) -> Value {
    let mut inner = make_precheck_inner(
        identity, phone, now, source_switch, "", "", device_identifier,
    );
    let obj = inner.as_object_mut().expect("precheck payload is an object");
    obj.remove("captcha_value");
    obj.remove("captcha_token");
    obj.insert("activation_type".to_string(), json!(activation_type.to_string()));
    obj.insert("ckeyset".to_string(), json!(random_ckeyset()));
    obj.insert("protover".to_string(), json!(1));
    obj.insert("inc_p".to_string(), json!("1"));
    obj.insert("checkActiveCode".to_string(), json!(1));
    obj.insert("log_disk".to_string(), log_disk());
    obj.insert("verificationToken".to_string(), json!(verification_token));
    obj.insert("pwd_token".to_string(), json!(pwd_token));
    if !code.is_empty() {
        obj.insert("code".to_string(), json!(code));
    }
    if !password.is_empty() {
        obj.insert(
            "password".to_string(),
            json!(encrypt_phone_bound_value_default(password, phone)),
        );
    }
    if verification_token.is_empty() && !session_token.is_empty() {
        obj.insert("session_token".to_string(), json!(session_token));
    }
    inner
}

/// Step 3: submit the OTP. Follows Swift's `activeAccountByActivationCode` →
/// `verifyAccount` (or password-login) follow-up (`ZolaLogin.swift:1739-1893`).
pub fn active_account(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    password: &str,
    code: &str,
    challenge: &ActivationChallenge,
    source_switch: i64,
) -> Result<LoginOutcome, String> {
    let phone = normalize_phone(raw_phone)?;
    let code = code.trim();
    if code.is_empty() {
        return Err("empty verification code".to_string());
    }
    let dev_id = identity.device_identifier.clone();
    if challenge.activation_token.is_empty() {
        if challenge.verification_token.is_empty() {
            return Ok(LoginOutcome::Rejected {
                error_code: Some(2003),
                error_message: "no usable verification token; request a new code".to_string(),
            });
        }
        return verify_account(
            client,
            identity,
            &phone,
            password,
            &challenge.verification_token,
            &challenge.pwd_token,
            code,
            challenge.activation_type,
            source_switch,
        );
    }

    let inner = make_active_account_inner(
        identity, &phone, now_ms(), source_switch, &dev_id, code, challenge,
    );
    let env = post_login(
        client,
        identity,
        &phone,
        PATH_ACTIVE_ACCOUNT_BY_ACTIVATION_CODE,
        &inner,
    )?;
    let outcome = parse_login_response(&env);
    match &outcome {
        LoginOutcome::Success(_) => return Ok(outcome),
        // A challenge with a real error code is terminal; a `2002`/`2003`
        // rejection is too. A challenge with `error_code = 0` is the
        // "code accepted, now verifyAccount" intermediate state in Swift.
        LoginOutcome::Challenge(c) if c.error_code.is_some_and(|ec| ec != 0) => {
            return Ok(outcome);
        }
        LoginOutcome::Rejected {
            error_code: Some(ec),
            ..
        } if *ec != 0 => return Ok(outcome),
        _ => {}
    }
    let data = env.get("data").unwrap_or(&Value::Null);
    let zotp = data.get("zotp").unwrap_or(&Value::Null);
    let containers: [&Value; 2] = [data, zotp];
    let follow_verif = first_string_in(&containers, &["verificationToken", "verify_token"]);
    let follow_session = first_string_in(&containers, &["session_token", "sessionToken"])
        .split(|c: char| c == '"' || c == ',' || c.is_whitespace())
        .find(|s| s.starts_with("zk") && s.contains('.'))
        .unwrap_or_default()
        .to_string();
    let new_pwd = first_string_in(&containers, &["pwd_token", "pwdToken"]);
    if !follow_verif.is_empty() {
        return verify_account(
            client,
            identity,
            &phone,
            password,
            &follow_verif,
            if new_pwd.is_empty() {
                &challenge.pwd_token
            } else {
                &new_pwd
            },
            code,
            challenge.activation_type,
            source_switch,
        );
    }
    if !follow_session.is_empty() && follow_session != challenge.activation_token {
        return active_password_login(
            client,
            identity,
            &phone,
            password,
            &follow_session,
            &dev_id,
            source_switch,
        );
    }
    Ok(LoginOutcome::Rejected {
        error_code: Some(2003),
        error_message: "activation accepted but no verification token was issued".to_string(),
    })
}

/// Direct `/api/register/verifyAccount` (`ZolaLogin.swift:1896-1951`).
pub fn verify_account(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    password: &str,
    verification_token: &str,
    pwd_token: &str,
    code: &str,
    activation_type: i64,
    source_switch: i64,
) -> Result<LoginOutcome, String> {
    let phone = normalize_phone(raw_phone)?;
    let inner = make_verify_account_inner(
        identity,
        &phone,
        now_ms(),
        source_switch,
        &identity.device_identifier,
        verification_token,
        pwd_token,
        code,
        password,
        activation_type,
        "",
    );
    let env = post_login(client, identity, &phone, PATH_VERIFY_ACCOUNT, &inner)?;
    Ok(parse_login_response(&env))
}

// ---------------------------------------------------------------------------
// Step 4 — session hydration & keySet refresh
// ---------------------------------------------------------------------------

/// Swift `needsDoLogin`: missing CrypKey, missing/invalid keySet or no servers.
pub fn needs_do_login(result: &LoginResult) -> bool {
    result.crypt_key.is_empty()
        || !matches!(&result.key_set_value, Some(v) if !v.is_empty())
        || result.socket_servers.is_empty()
}

/// Inner payload for `/api/login/doLogin` (`ZolaLogin.swift:2059-2071`).
pub fn make_do_login_inner(
    identity: &DeviceIdentity,
    phone: &str,
    now: i64,
    device_identifier: &str,
    encrypted_token: &str,
    session_token: &str,
) -> Value {
    let mut inner = make_precheck_inner(identity, phone, now, 0, "", "", device_identifier);
    let obj = inner.as_object_mut().expect("precheck payload is an object");
    obj.insert("ckeyset".to_string(), json!(random_ckeyset()));
    obj.insert("protover".to_string(), json!(1));
    obj.insert("inc_p".to_string(), json!("1"));
    obj.insert("log_disk".to_string(), log_disk());
    obj.insert("token".to_string(), json!(encrypted_token));
    if !session_token.is_empty() {
        // NOTE: Swift deliberately passes `nil` here for password login because
        // the precheck session_token was already consumed; callers must honor it.
        obj.insert("session_token".to_string(), json!(session_token));
    }
    inner
}

/// Merge an enriched login result into the original, field by field
/// (`ZolaLogin.swift:2083-2100`).
pub fn merge_login_results(initial: &LoginResult, updated: &LoginResult) -> LoginResult {
    LoginResult {
        uid: if updated.uid != 0 { updated.uid } else { initial.uid },
        session_key: if updated.session_key.is_empty() {
            initial.session_key.clone()
        } else {
            updated.session_key.clone()
        },
        access_token: if updated.access_token.is_empty() {
            initial.access_token.clone()
        } else {
            updated.access_token.clone()
        },
        crypt_key: if updated.crypt_key.is_empty() {
            initial.crypt_key.clone()
        } else {
            updated.crypt_key.clone()
        },
        display_name: if updated.display_name.is_empty() {
            initial.display_name.clone()
        } else {
            updated.display_name.clone()
        },
        avatar_url: if updated.avatar_url.is_empty() {
            initial.avatar_url.clone()
        } else {
            updated.avatar_url.clone()
        },
        send_to_me_id: if updated.send_to_me_id != 0 {
            updated.send_to_me_id
        } else {
            initial.send_to_me_id
        },
        service_hosts: if updated.service_hosts.is_empty() {
            initial.service_hosts.clone()
        } else {
            updated.service_hosts.clone()
        },
        socket_servers: if updated.socket_servers.is_empty() {
            initial.socket_servers.clone()
        } else {
            updated.socket_servers.clone()
        },
        key_set_id: updated.key_set_id.clone().or_else(|| initial.key_set_id.clone()),
        key_set_value: updated.key_set_value.clone().or_else(|| initial.key_set_value.clone()),
        aes_public_id: updated.aes_public_id.or(initial.aes_public_id),
        aes_private_id: updated.aes_private_id.or(initial.aes_private_id),
    }
}

/// `POST /api/login/doLogin`, retried once on transport failure, then stored
/// into `session` (`ZolaLogin.swift:2018-2103`, §2.6).
pub fn do_login(
    client: &HttpClient,
    session: &mut MobileSession,
    identity: &DeviceIdentity,
    raw_phone: &str,
    access_token: &str,
    session_token: &str,
    device_identifier: &str,
) -> Result<LoginResult, String> {
    let phone = normalize_phone(raw_phone)?;
    if access_token.is_empty() {
        return Err("doLogin requires an access token".to_string());
    }
    let enc_token = encrypt_phone_bound_value_default(access_token, &phone);
    let inner = make_do_login_inner(
        identity,
        &phone,
        now_ms(),
        if device_identifier.is_empty() {
            &identity.device_identifier
        } else {
            device_identifier
        },
        &enc_token,
        session_token,
    );
    let mut env = post_login(client, identity, &phone, PATH_DO_LOGIN, &inner);
    if env.is_err() {
        env = post_login(client, identity, &phone, PATH_DO_LOGIN, &inner);
    }
    let env = env?;
    let parsed = parse_login_response(&env);
    let updated = match parsed {
        LoginOutcome::Success(result) => merge_login_results(&session_to_result(session), &result),
        other => {
            return Err(format!("doLogin did not succeed: {other:?}"));
        }
    };
    session.apply_login_result(&updated);
    Ok(updated)
}

fn session_to_result(session: &MobileSession) -> LoginResult {
    LoginResult {
        uid: session.uid,
        session_key: session.session_key.clone(),
        access_token: session.access_token.clone(),
        crypt_key: session.crypt_key.clone(),
        display_name: session.display_name.clone(),
        avatar_url: session.avatar_url.clone(),
        send_to_me_id: session.send_to_me_id,
        service_hosts: session.service_hosts.clone(),
        socket_servers: session.socket_servers.clone(),
        key_set_id: session.key_set_id.clone(),
        key_set_value: session.key_set_value.clone(),
        aes_public_id: session.aes_public_id,
        aes_private_id: session.aes_private_id,
    }
}

/// Inner payload for `POST /api/helper/getKeySet?`
/// (`ZolaClient.swift:4058-4084`, §2.8).
pub fn make_key_set_inner(
    session: &MobileSession,
    phone: &str,
    now: i64,
    encrypted_token: &str,
    device_identifier: &str,
) -> Value {
    json!({
        "type": CLIENT_TYPE_IOS,
        "client_type": CLIENT_TYPE_IOS,
        "client_version": CLIENT_VERSION_IOS,
        "distributor": "iAPP",
        "time_zone": "+07:00",
        "language": "vi",
        "user_language": "vi",
        "iso_country_code": "VN",
        "local_time": format!("{now}.000000"),
        "network": 1,
        "operator": "",
        "imei": session.imei,
        "advertising_id": session.imei,
        "jailbroken": "0",
        "model": session.platform,
        "zcid": session.zcid,
        "phone_num": phone,
        "token": encrypted_token,
        "ckeyset": random_ckeyset(),
        "protover": "1",
        "api_key": session.api_key,
        "v": API_VERSION_V3,
        "error_code_fallback": "1",
        "call_id": now.to_string(),
        "encryptParams": true,
        "device_identifier": device_identifier,
    })
}

/// Refresh socket key material; on `error_code = 102` the access token is
/// cleared without latching chat-session expiry (`ZolaClient.swift:4096-4132`).
pub fn get_key_set(
    client: &HttpClient,
    session: &mut MobileSession,
    raw_phone: &str,
    access_token: &str,
    device_identifier: &str,
) -> Result<KeySet, String> {
    let phone = normalize_phone(raw_phone)?;
    if access_token.is_empty() {
        return Err("getKeySet requires an access token".to_string());
    }
    let enc_token = encrypt_phone_bound_value_default(access_token, &phone);
    let req_session = session.clone().with_client(client.clone());
    let inner = make_key_set_inner(
        &req_session,
        &phone,
        now_ms(),
        &enc_token,
        if device_identifier.is_empty() {
            &session.device_identifier
        } else {
            device_identifier
        },
    );
    let env = http::post_encrypted(&req_session, PATH_GET_KEY_SET, &inner);
    let env = match env {
        Ok(env) => env,
        Err(e) => {
            // A 102 is encoded in the envelope, not in the transport error;
            // clear the token defensively if the error mentions it.
            if e.contains("error_code=102") {
                session.access_token.clear();
            }
            return Err(e);
        }
    };
    if value_i64(env.get("error_code")).unwrap_or(0) == ERROR_SESSION_EXPIRED as i64 {
        session.access_token.clear();
        return Err("getKeySet: access token expired (102)".to_string());
    }
    let code = value_i64(env.get("error_code"))
        .or_else(|| value_i64(env.get("e")))
        .unwrap_or(0);
    if code != 0 {
        return Err(format!(
            "getKeySet failed: error_code={code}, {}",
            first_string_in(&[&env], &["error_message", "errMessage"])
        ));
    }
    let data = env.get("data").unwrap_or(&Value::Null);
    let ks = data.get("keySet").unwrap_or(data);
    let ks_id = first_string_in(&[ks, data], &["keySetId", "key_set_id"]);
    let ks_value = first_string_in(&[ks, data], &["keySetValue", "key_set_value"]);
    let decoded = base64::engine::general_purpose::STANDARD
        .decode(&ks_value)
        .map_err(|_| "getKeySet response missing valid 32-byte keySetValue".to_string())?;
    if ks_id.is_empty() || ks_id.len() > 255 || ks_id == "0" || decoded.len() != 32 {
        return Err("getKeySet response missing valid 32-byte keySetId/keySetValue".to_string());
    }
    let aes_pub = first_i64_in(&[ks, data], &["aesPublicId"]);
    let aes_priv = first_i64_in(&[ks, data], &["aesPrivateId"]);
    let result = KeySet {
        key_set_id: ks_id.clone(),
        key_set_value: ks_value.clone(),
        aes_public_id: aes_pub.filter(|v| *v >= 1),
        aes_private_id: aes_priv.filter(|v| *v >= 1),
    };
    session.key_set_id = Some(ks_id);
    session.key_set_value = Some(ks_value);
    if result.aes_public_id.is_some() {
        session.aes_public_id = result.aes_public_id;
    }
    if result.aes_private_id.is_some() {
        session.aes_private_id = result.aes_private_id;
    }
    Ok(result)
}

// ---------------------------------------------------------------------------
// Response parsing & high-level convenience flows
// ---------------------------------------------------------------------------

/// Parse a login/auth response (`ZolaLogin.swift:2131-2225`, §2.7).
pub fn parse_login_response(env: &Value) -> LoginOutcome {
    let code = value_i64(env.get("error_code"));
    let data = env.get("data");
    let sk = data
        .and_then(|d| value_string(d.get("session_key")))
        .unwrap_or_default();
    let has_uid = data
        .and_then(|d| d.get("user_id"))
        .is_some_and(|v| !v.is_null());
    if (code.is_none() || code == Some(0)) && !sk.is_empty() && has_uid {
        let data = data.expect("data object present");
        let ck_raw = first_string_in(
            &[data],
            &["CrypKey", "crypt_key", "cryptKey", "crypt_key_b64"],
        );
        // Swift: base64-decode if that yields exactly 16 bytes, otherwise use
        // 16 raw UTF-8 bytes, otherwise leave the CrypKey empty.
        let crypt_key = base64::engine::general_purpose::STANDARD
            .decode(&ck_raw)
            .ok()
            .filter(|b| b.len() == 16)
            .or_else(|| (ck_raw.len() == 16).then(|| ck_raw.as_bytes().to_vec()))
            .unwrap_or_default();
        let profile = data.get("profile").unwrap_or(&Value::Null);
        let simple = data.get("simpleInfo").unwrap_or(&Value::Null);
        let containers: [&Value; 3] = [profile, simple, data];
        let display_name = first_string_in(
            &containers,
            &[
                "dpn",
                "display_name",
                "displayName",
                "dname",
                "user_name",
            ],
        );
        let avatar_url = first_string_in(
            &containers,
            &["avt", "avatar", "avatar_url"],
        );
        let send_to_me_id = first_i64_in(
            &[data, profile],
            &["send2me_id", "send_to_me_id", "sendToMeId"],
        )
        .unwrap_or(0);
        let mut service_hosts = BTreeMap::new();
        for map_key in ["zpw_service_map_v3", "zpw_service_map_new", "zpw_service_map"] {
            if let Some(map) = data.get(map_key).and_then(Value::as_object) {
                for (k, v) in map {
                    if let Some(s) = value_string(Some(v)) {
                        service_hosts.insert(k.clone(), s);
                    }
                }
                break;
            }
        }
        let key_set = data.get("keySet").unwrap_or(data);
        let key_set_id = first_string_in(&[key_set, data], &["keySetId"]);
        let key_set_value = first_string_in(&[key_set, data], &["keySetValue"]);
        let aes_pub = first_i64_in(&[key_set, data], &["aesPublicId", "aes_public_id"])
            .filter(|v| *v >= 1);
        let aes_priv = first_i64_in(&[key_set, data], &["aesPrivateId", "aes_private_id"])
            .filter(|v| *v >= 1);
        let mut socket_servers = Vec::new();
        if let Some(arr) = data
            .get("socketServers")
            .or_else(|| data.get("socket_servers"))
            .and_then(Value::as_array)
        {
            for item in arr {
                let server = SocketServer::from_value(item);
                if !server.host_name.is_empty() {
                    socket_servers.push(server);
                }
            }
        }
        return LoginOutcome::Success(LoginResult {
            uid: value_i64(data.get("user_id")).unwrap_or(0),
            session_key: sk,
            access_token: first_string_in(&[data], &["token"]),
            crypt_key,
            display_name,
            avatar_url,
            send_to_me_id,
            service_hosts,
            socket_servers,
            key_set_id: (!key_set_id.is_empty() && key_set_id != "0").then_some(key_set_id),
            key_set_value: (!key_set_value.is_empty()).then_some(key_set_value),
            aes_public_id: aes_pub,
            aes_private_id: aes_priv,
        });
    }

    let data = data.unwrap_or(&Value::Null);
    if code == Some(2048) {
        return LoginOutcome::SecureVerification(SecureVerification::from_env(env));
    }
    let zotp = data.get("zotp").unwrap_or(&Value::Null);
    let containers: [&Value; 2] = [data, zotp];
    if ["verificationToken", "verify_token", "otp", "pwd_token", "activation_token", "activationToken"]
        .iter()
        .any(|k| containers.iter().any(|c| c.get(*k).is_some()))
    {
        return LoginOutcome::Challenge(parse_challenge(env, VerificationMethod::CallOrSms));
    }
    LoginOutcome::Rejected {
        error_code: code,
        error_message: first_string_in(&[env], &["error_message", "errMessage"]),
    }
}

/// Mint a genuine `2001.*` device identifier before precheck, mirroring Swift
/// `ensureDeviceIdentifier()` (`ZolaLogin.swift:934-1020`). A fixed placeholder
/// id makes Zalo reject precheck with 2026 "Invalid client".
fn effective_device_identifier(client: &HttpClient, identity: &DeviceIdentity, supplied: &str) -> String {
    if !supplied.is_empty() {
        return supplied.to_string();
    }
    match zdk_device_id(identity, client) {
        Ok(id) if id.starts_with("2001.") => id,
        _ => identity.device_identifier.clone(),
    }
}

/// Precheck with automatic slide-captcha solve on error 2060
/// (`ZolaLogin.swift:1285-1310`). The first response carries a captcha session
/// in `data.sessionToken` or the `secureUrl` query; we solve it and retry.
fn precheck_with_captcha(
    client: &HttpClient,
    identity: &DeviceIdentity,
    phone: &str,
    dev_id: &str,
) -> Result<PrecheckResult, String> {
    let mut pre = verify_client_info(client, identity, phone, 0, "", dev_id)?;
    if pre.error_code == Some(2060) {
        let session = if pre.captcha_session.is_empty() {
            crate::mobile_protocol::captcha::extract_captcha_session(
                &serde_json::Value::Null,
                &pre.secure_url,
            )
        } else {
            pre.captcha_session.clone()
        };
        if !session.is_empty() {
            match crate::mobile_protocol::captcha::resolve_slide_captcha(client, &session, &pre.secure_url) {
                Ok(token) => {
                    pre = verify_client_info(client, identity, phone, 0, &token, dev_id)?;
                }
                Err(e) => return Err(format!("captcha solve failed: {e}")),
            }
        }
    }
    Ok(pre)
}

/// Full password flow: precheck → password login → hydration.
pub fn login_with_password(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    password: &str,
    device_identifier: &str,
) -> Result<MobileSession, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, device_identifier);
    let pre = precheck_with_captcha(client, identity, &phone, &dev_id)?;
    if matches!(pre.error_code, Some(2036 | 2048 | 2060)) || pre.session_token.is_empty() {
        return Err(format!(
            "precheck did not issue a session token (error_code={:?}, {})",
            pre.error_code, pre.error_message
        ));
    }
    let outcome = active_password_login(
        client,
        identity,
        &phone,
        password,
        &pre.session_token,
        &pre.device_identifier,
        0,
    )?;
    finish_login(client, identity, &phone, outcome)
}

/// Full OTP request flow: fresh precheck → `getActivationCode`.
pub fn request_activation_code(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    method: VerificationMethod,
) -> Result<ActivationChallenge, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, "");
    let pre = precheck_with_captcha(client, identity, &phone, &dev_id)?;
    if pre.session_token.is_empty() {
        return Err(format!(
            "precheck did not issue a session token (error_code={:?}, {})",
            pre.error_code, pre.error_message
        ));
    }
    get_activation_code(client, identity, &phone, &pre.session_token, method, 0)
}

/// Forgot-password OTP request: fresh precheck → `getActivationCode` with
/// `forget_password=1` and `src_type=3` (real Android `GetPasswordView` flow).
pub fn request_forgot_password_code(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
) -> Result<ActivationChallenge, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, "");
    let pre = precheck_with_captcha(client, identity, &phone, &dev_id)?;
    if pre.session_token.is_empty() {
        return Err(format!(
            "precheck did not issue a session token (error_code={:?}, {})",
            pre.error_code, pre.error_message
        ));
    }
    get_activation_code_with_forgot(
        client, identity, &phone, &pre.session_token,
        VerificationMethod::CallOrSms, 0, true,
    )
}

/// Forgot-password final step: set the new (phone-bound encrypted) password.
/// Inferred from the Android-only `/api/login/setPassword` route — not present
/// in the iOS SDK, so this is the one unverified part of the recovery flow.
pub fn set_password(
    client: &HttpClient,
    session: &MobileSession,
    raw_phone: &str,
    new_password: &str,
) -> Result<(), String> {
    let phone = normalize_phone(raw_phone)?;
    let encrypted = crate::mobile_protocol::crypto::encrypt_phone_bound_value_default(new_password, &phone);
    let inner = json!({
        "phone_num": phone,
        "new_password": encrypted,
        "error_code_fallback": "1",
        "login_type": 0,
        "login_type_id": 0,
    });
    let env = http::post_encrypted_with_options(
        session,
        PATH_SET_PASSWORD,
        &inner,
        http::EnvelopeOptions { login_headers: false, decrypt_data: false, ..Default::default() },
    )?;
    let code = value_i64(env.get("error_code")).unwrap_or(0);
    if code != 0 {
        return Err(format!("setPassword failed (error_code={code}, {})",
            first_string_in(&[&env], &["error_message", "errMessage"])));
    }
    let _ = client; // kept for symmetry with the other login helpers
    Ok(())
}

// ---------------------------------------------------------------------------
// Email OTP login (the code in the user's "Đăng nhập bằng mã xác thực" email).
// All calls POST register.zaloapp.com via post_login (Mode2 zcid-encrypted).
// otp_method=2 == email. This path LOGS IN; it never sets a password.
// ---------------------------------------------------------------------------

fn make_otp_inner(identity: &DeviceIdentity, phone: &str, session_token: &str, dev_id: &str) -> Value {
    let mut inner = make_precheck_inner(identity, phone, now_ms(), 0, "", "", dev_id);
    let obj = inner.as_object_mut().expect("precheck payload is an object");
    obj.insert("session_token".to_string(), json!(session_token));
    obj.insert("src_type".to_string(), json!(2)); // new verification-method link flow
    inner
}

/// Step 1: select the email OTP method for this phone (`/api/v2/login/otp?`),
/// then request the code (`/api/v1/login/otp?`). Returns the fresh session token.
pub fn email_otp_start(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
) -> Result<String, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, "");
    let pre = precheck_with_captcha(client, identity, &phone, &dev_id)?;
    if pre.session_token.is_empty() {
        return Err(format!(
            "precheck did not issue a session token (error_code={:?}, {})",
            pre.error_code, pre.error_message
        ));
    }
    let token = pre.session_token;
    // Select email method (otp_method=2), then request delivery.
    let mut select = make_otp_inner(identity, &phone, &token, &pre.device_identifier);
    select.as_object_mut().unwrap().insert("otp_method".to_string(), json!(2));
    let env = post_login(client, identity, &phone, PATH_LOGIN_OTP_V2, &select)?;
    if value_i64(env.get("error_code")).unwrap_or(0) != 0 {
        let msg = first_string_in(&[&env], &["error_message", "errMessage"]);
        return Err(format!("otp method select failed: {}", &msg[..msg.len().min(160)]));
    }
    let mut request = make_otp_inner(identity, &phone, &token, &pre.device_identifier);
    request.as_object_mut().unwrap().insert("calllog_permission".to_string(), json!(0));
    let env = post_login(client, identity, &phone, PATH_LOGIN_OTP, &request)?;
    let code = value_i64(env.get("error_code")).unwrap_or(0);
    if code != 0 && code != -115 && code != 2003 {
        return Err(format!("otp request failed (error_code={code}, {})",
            first_string_in(&[&env], &["error_message", "errMessage"])));
    }
    Ok(token)
}

/// Step 2: submit the 6-digit email code (`/api/v1/login/otp/verify?`).
pub fn email_otp_verify(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    session_token: &str,
    code: &str,
) -> Result<(), String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, "");
    let mut inner = make_otp_inner(identity, &phone, session_token, &dev_id);
    let obj = inner.as_object_mut().unwrap();
    obj.insert("activation_value".to_string(), json!(code.trim()));
    obj.insert("otp_method".to_string(), json!(2));
    let env = post_login(client, identity, &phone, PATH_LOGIN_OTP_VERIFY, &inner)?;
    let ec = value_i64(env.get("error_code")).unwrap_or(0);
    if ec != 0 {
        return Err(format!("otp verify failed (error_code={ec}, {})",
            first_string_in(&[&env], &["error_message", "errMessage"])));
    }
    Ok(())
}

/// Step 3: activate the verified OTP into a real session (`/api/v1/login/otp/active?`).
pub fn email_otp_active(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    session_token: &str,
) -> Result<LoginOutcome, String> {
    let phone = normalize_phone(raw_phone)?;
    let dev_id = effective_device_identifier(client, identity, "");
    let mut inner = make_otp_inner(identity, &phone, session_token, &dev_id);
    let obj = inner.as_object_mut().unwrap();
    let uuid = uuid::Uuid::new_v4();
    let ckeyset_bytes = &uuid.as_bytes()[..8];
    obj.insert("protover".to_string(), json!("1"));
    obj.insert("ckeyset".to_string(), json!(base64::Engine::encode(&base64::engine::general_purpose::STANDARD, ckeyset_bytes)));
    obj.insert("log_disk".to_string(), json!(""));
    let env = post_login(client, identity, &phone, PATH_LOGIN_OTP_ACTIVE, &inner)?;
    Ok(parse_login_response(&env))
}

/// Full OTP submit flow: `activeAccountByActivationCode` → hydration.
pub fn login_with_activation_code(
    client: &HttpClient,
    identity: &DeviceIdentity,
    raw_phone: &str,
    password: &str,
    code: &str,
    challenge: &ActivationChallenge,
) -> Result<MobileSession, String> {
    let phone = normalize_phone(raw_phone)?;
    let outcome = active_account(client, identity, &phone, password, code, challenge, 0)?;
    finish_login(client, identity, &phone, outcome)
}

pub fn finish_login(
    client: &HttpClient,
    identity: &DeviceIdentity,
    phone: &str,
    outcome: LoginOutcome,
) -> Result<MobileSession, String> {
    let result = match outcome {
        LoginOutcome::Success(result) => result,
        LoginOutcome::Challenge(challenge) => {
            return Err(format!("verification required: {:?}", challenge.error_code));
        }
        LoginOutcome::SecureVerification(verification) => {
            return Err(format!(
                "security verification required: {}",
                verification.secure_url
            ));
        }
        LoginOutcome::Rejected {
            error_code,
            error_message,
        } => {
            return Err(format!(
                "login rejected (error_code={error_code:?}): {error_message}"
            ));
        }
    };
    let mut session = MobileSession::from_identity(identity, phone).with_client(client.clone());
    let token = result.access_token.clone();
    session.apply_login_result(&result);
    let device_identifier = session.device_identifier.clone();
    if needs_do_login(&result) && !token.is_empty() {
        do_login(
            client,
            &mut session,
            identity,
            phone,
            &token,
            "", // consumed precheck token must never be reused (§2.6)
            &device_identifier,
        )?;
    }
    Ok(session)
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    const EXPECTED_PARAM_KEY: &str = "16B9C19B6758721BD4323B46A373160A";

    #[test]
    fn generate_identity_matches_swift_golden_vector() {
        let (zcid, key) = generate_identity(DEFAULT_IDFA, 1_700_000_000_000);
        assert_eq!(zcid, DEFAULT_ZCID);
        assert_eq!(String::from_utf8(key).unwrap(), EXPECTED_PARAM_KEY);
    }

    #[test]
    fn platform_string_and_zcid_identity_roundtrip() {
        let platform = platform_string(DEFAULT_SHORT_MODEL, DEFAULT_IOS_VERSION, false);
        assert_eq!(platform, "iP16Pro_@26.3.1_@NJ");
        let (imei, extracted) = extract_zcid_identity(DEFAULT_ZCID);
        assert_eq!(imei, DEFAULT_IDFA);
        assert_eq!(extracted, platform);
    }

    #[test]
    fn normalize_phone_matches_swift_fixture() {
        for raw in ["0901234567", "84901234567", "+84 901 234 567", "(09)0123-4567"] {
            assert_eq!(normalize_phone(raw).unwrap(), "+84901234567");
        }
        assert!(normalize_phone("123").is_err());
    }

    #[test]
    fn precheck_inner_matches_swift_assertions() {
        let identity = DeviceIdentity::synthetic(1_700_000_000_000);
        let inner = make_precheck_inner(
            &identity, "+84987654321", 1_700_000_000_000, 0, "", "", &identity.device_identifier,
        );
        assert_eq!(inner["type"], CLIENT_TYPE_IOS);
        assert_eq!(inner["client_type"], CLIENT_TYPE_IOS);
        assert_eq!(inner["client_version"], CLIENT_VERSION_IOS);
        assert_eq!(inner["distributor"], "iAPP");
        assert_eq!(inner["jailbroken"], "0");
        assert_eq!(inner["device_name"], "iPhone 16 Pro");
        assert_eq!(inner["time_zone"], "+07:00");
        assert_eq!(inner["language"], "vi");
        assert_eq!(inner["captcha_value"], "");
        assert_eq!(inner["captcha_token"], "");
        assert_eq!(inner["source_action"], 0);
        assert_eq!(inner["source_switch"], 0);
        assert_eq!(inner["phone_num"], "+84987654321");
        assert_eq!(inner["local_time"], "1700000000000.000000");
        assert_eq!(inner["call_id"], "1700000000000");
        assert_eq!(inner["encryptParams"], true);
    }

    #[test]
    fn password_is_phone_bound_with_sdk_prefix() {
        // Vector from crypto.rs: md5(prefix + "+84909123456")[5..21] key.
        let enc = encrypt_phone_bound_value_default("zk_unit_access_token_secret", "+84909123456");
        assert_eq!(
            enc,
            "6FBC21DE73F76992FC30127D3066E88246686B7C1BD24AF2C7BBAF0D20A74CA9"
        );
    }

    #[test]
    fn parse_login_response_extracts_crypt_key_display_name_and_send_to_me_id() {
        // Fixture from ZolaKitTests.swift:701-732 (synthetic values).
        let env = json!({
            "error_code": 0,
            "error_message": "Successful.",
            "data": {
                "user_id": 100_000_101,
                "token": "tok_test_123",
                "session_key": "p-5E.100000101.a1.LOGIN_SK_TEST",
                "CrypKey": base64::engine::general_purpose::STANDARD
                    .encode(b"0123456789abcdef"),
                "send2me_id": 204_278_670,
                "profile": {"dpn": "Văn An", "avt": "https://ava.zalo.me/hl.jpg"},
            },
        });
        let LoginOutcome::Success(result) = parse_login_response(&env) else {
            panic!("expected success");
        };
        assert_eq!(result.uid, 100_000_101);
        assert_eq!(result.crypt_key, b"0123456789abcdef");
        assert_eq!(result.display_name, "Văn An");
        assert_eq!(result.avatar_url, "https://ava.zalo.me/hl.jpg");
        assert_eq!(result.send_to_me_id, 204_278_670);
        assert_eq!(result.session_key, "p-5E.100000101.a1.LOGIN_SK_TEST");
        assert_eq!(result.access_token, "tok_test_123");
    }

    #[test]
    fn parse_login_response_extracts_key_set_and_socket_servers() {
        // Fixture from ZolaKitTests.swift:1269-1303 (synthetic values).
        let env = json!({
            "error_code": 0,
            "data": {
                "user_id": 100_000_101,
                "session_key": "p-5E.100000101.a1.KS_LOGIN_TEST",
                "CrypKey": base64::engine::general_purpose::STANDARD
                    .encode(b"0123456789abcdef"),
                "keySet": {
                    "keySetId": "aB3d9K2mPq8xYz1w",
                    "keySetValue": "UNIT_KEYSET_VALUE_SECRET",
                    "aesPublicId": 9_876_543_210i64,
                    "aesPrivateId": 1_234_567_890,
                },
                "socketServers": [
                    {"hostName": "49.213.95.89", "hostPort": 443, "key": "5",
                     "pubKey": "srv_pub_b64", "tagName": "chat"},
                    {"hostName": "2001:df0:13:1::105", "hostPort": "443",
                     "pubKey": "srv_pub_b64_v6"},
                    {"hostName": "", "hostPort": 443},
                ],
            },
        });
        let LoginOutcome::Success(result) = parse_login_response(&env) else {
            panic!("expected success");
        };
        assert_eq!(result.key_set_id.as_deref(), Some("aB3d9K2mPq8xYz1w"));
        assert_eq!(result.key_set_value.as_deref(), Some("UNIT_KEYSET_VALUE_SECRET"));
        assert_eq!(result.aes_public_id, Some(9_876_543_210));
        assert_eq!(result.aes_private_id, Some(1_234_567_890));
        assert_eq!(result.socket_servers.len(), 2);
        assert_eq!(result.socket_servers[0].host_name, "49.213.95.89");
        assert_eq!(result.socket_servers[0].key, "5");
        assert_eq!(result.socket_servers[1].host_name, "2001:df0:13:1::105");
    }

    #[test]
    fn activation_inner_drops_captcha_and_carries_otp_fields() {
        let identity = DeviceIdentity::synthetic(1_700_000_000_000);
        let challenge = ActivationChallenge {
            activation_token: "zk2fav2.act_session_key_2".to_string(),
            activation_type: 1,
            otp_length: 6,
            ..ActivationChallenge::default()
        };
        let inner = make_active_account_inner(
            &identity,
            "+84987654321",
            1_700_000_000_000,
            0,
            &identity.device_identifier,
            "123456",
            &challenge,
        );
        assert!(inner.get("captcha_value").is_none());
        assert!(inner.get("captcha_token").is_none());
        assert_eq!(inner["activation_value"], "123456");
        assert_eq!(inner["activation_token"], "zk2fav2.act_session_key_2");
        assert_eq!(inner["activation_type"], 1);
        assert_eq!(inner["renew_account"], "0");
        assert_eq!(inner["displayname"], "");
        assert_eq!(inner["protover"], 1);
        assert_eq!(inner["fresh_install"], 1);
        assert!(inner["ckeyset"].as_str().unwrap().len() >= 12);

        let request = make_activation_code_inner(
            &identity,
            "+84987654321",
            1_700_000_000_000,
            0,
            "zk000.precheck_1",
            &identity.device_identifier,
            VerificationMethod::RecentDevice,
            true,
        );
        assert_eq!(request["zotp_opt"], 1);
        assert_eq!(request["forget_password"], "1");
        assert_eq!(request["renew_account"], "0");
        assert_eq!(request["src_type"], "3");
        assert_eq!(request["session_token"], "zk000.precheck_1");
        assert!(request.get("captcha_token").is_none());
    }

    #[test]
    fn forgot_password_encrypts_new_password_phone_bound() {
        let enc = crate::mobile_protocol::crypto::encrypt_phone_bound_value_default(
            "NewPass123", "+84987654321",
        );
        // iOS path: phone-bound AES-128 key, zero IV, PKCS#7, UPPERCASE hex.
        assert!(enc.chars().all(|c| c.is_ascii_uppercase() || c.is_ascii_digit()));
        assert_eq!(enc.len() % 2, 0);
        assert!(enc.len() >= 32);
    }

    #[test]
    fn zdk_forms_match_swift_signature_contract() {
        let mut identity = DeviceIdentity::synthetic(1_700_000_000_000);
        identity.vendor_id = "5A0C1E2D-7B3F-4C11-9D2E-0123456789AB".to_string();
        let register = make_zdk_register_form(&identity, "26.1");
        assert!(register.contains("pl=ios"));
        assert!(register.contains("appId=0"));
        assert!(register.contains("sdkv=4.3.0730"));
        assert!(register.contains("model=iPhone17%2C1"));
        assert!(register.contains("screenSize=402x874"));

        let (body, sig) = make_zdk_id_form(
            &identity, "sdk_unit_9911", "2001.expired_old_id", 1_793_550_010_000, "+7", "26.1",
        );
        // Recompute the signature from the exact JSON strings the Swift flow signs.
        let device_json = serde_json::to_string(&json!({
            "dId": identity.vendor_id, "mod": identity.hardware_model,
        }))
        .unwrap();
        let data_json = serde_json::to_string(&json!({
            "adId": identity.idfa,
            "av": ZDK_APP_VERSION,
            "bId": ZDK_BUNDLE_ID,
            "dId": identity.vendor_id,
            "dIdType": "advertiserId",
            "dev_type": "mobile",
            "dpi": identity.scale,
            "lang": "vi",
            "lat": 0,
            "lng": 0,
            "mnft": "Apple",
            "mod": identity.hardware_model,
            "osv": "26.1",
            "sId": "2001.expired_old_id",
            "ss": "402x874",
            "tz": "+7",
        }))
        .unwrap();
        let mut unsigned = BTreeMap::new();
        unsigned.insert("pl".to_string(), "ios".to_string());
        unsigned.insert("appId".to_string(), ZDK_APP_ID.to_string());
        unsigned.insert("device".to_string(), device_json);
        unsigned.insert("data".to_string(), data_json);
        unsigned.insert("viewer".to_string(), String::new());
        unsigned.insert("ts".to_string(), "1793550010000".to_string());
        unsigned.insert("sdkId".to_string(), "sdk_unit_9911".to_string());
        assert_eq!(sig, make_signature(&unsigned, ZDK_SECRET_KEY));
        assert!(body.contains(&format!("sig={sig}")));
        assert!(body.contains("dev_type%22%3A%22mobile"));
    }

    #[test]
    fn do_login_and_key_set_inner_payloads_carry_phone_bound_token() {
        let identity = DeviceIdentity::synthetic(1_700_000_000_000);
        let enc = encrypt_phone_bound_value_default("acc_123", "+84987654321");
        let inner = make_do_login_inner(
            &identity,
            "+84987654321",
            1_700_000_000_000,
            &identity.device_identifier,
            &enc,
            "",
        );
        assert_eq!(inner["token"], enc);
        assert!(inner.get("session_token").is_none());
        assert_eq!(inner["inc_p"], "1");
        assert_eq!(inner["protover"], 1);

        let mut session = MobileSession::from_identity(&identity, "+84987654321");
        session.imei = identity.idfa.clone();
        session.platform = identity.platform.clone();
        let ks = make_key_set_inner(
            &session,
            "+84987654321",
            1_700_000_000_000,
            &enc,
            &identity.device_identifier,
        );
        assert_eq!(ks["token"], enc);
        assert_eq!(ks["protover"], "1");
        assert_eq!(ks["v"], API_VERSION_V3);
        assert_eq!(ks["imei"], identity.idfa);
    }

    #[test]
    fn session_apply_login_result_stores_session_key_and_uid() {
        let identity = DeviceIdentity::synthetic(1_700_000_000_000);
        let mut session = MobileSession::from_identity(&identity, "+84987654321");
        let result = LoginResult {
            uid: 100_000_101,
            session_key: "p-5E.100000101.a1.FINAL".to_string(),
            access_token: "tok".to_string(),
            crypt_key: b"0123456789abcdef".to_vec(),
            ..LoginResult::default()
        };
        session.apply_login_result(&result);
        assert_eq!(session.uid, 100_000_101);
        assert_eq!(session.session_key, "p-5E.100000101.a1.FINAL");
        assert_eq!(session.crypt_key.len(), 16);
        assert!(!format!("{session:?}").contains("p-5E.100000101.a1.FINAL"));
    }

}
