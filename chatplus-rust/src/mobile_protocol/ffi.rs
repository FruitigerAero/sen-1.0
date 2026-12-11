//! JSON dispatcher for the TRUE Zalo Mobile protocol (native iOS `client_type = 2`).
//!
//! Mirrors the shape of `crate::net::call` but drives [`super::login`],
//! [`super::http`], [`super::messages`] and [`super::socket`] instead of the
//! legacy PC protocol. All state lives in one process-global mutex; network
//! calls happen only after the guard is dropped, with a fresh guard used to
//! publish the resulting session.
//!
//! Request/response schema is locked by the Kotlin/JNI side: every request has
//! `op`, every reply is `{"ok":true,"value":…}` or `{"ok":false,"error":"…"}`.

use std::sync::{Mutex, MutexGuard, OnceLock};

use serde_json::{json, Value};

use super::captcha::{fetch_captcha_challenge, submit_captcha, CaptchaChallenge};
use super::constants::{
    CLIENT_VERSION_IOS, CONTENT_TYPE_OCTET_STREAM, DEFAULT_FAILOVER_HOST, DEFAULT_FEMC_HOST,
    DEFAULT_MFETCH_HOST, HEADER_ACCEPT, HEADER_CONTENT_TYPE, HEADER_USER_AGENT, HTTP_KEY_DATA,
};
use super::crypto::{hex_upper, param_key};
use super::history::{femc_payload, normalize_message, preload_payload};
use super::http::{hex_decode, native_user_agent, now_ms, post_encrypted, url_encode, value_i64, HttpClient};
use super::login::{
    active_account, active_password_login, email_otp_active, email_otp_start, email_otp_verify,
    finish_login, login_with_activation_code, request_activation_code, request_forgot_password_code,
    set_password, verify_account, verify_client_info, ActivationChallenge, DeviceIdentity,
    LoginOutcome, MobileSession, SecureVerification, SocketServer, VerificationMethod,
};
use super::verify_v3::{get_question, session_from_verification, submit_answers};
use super::messages::{build_text_body, send_failover_token, TextOptions};
use super::{frames, login, socket};

static MOBILE_STATE: OnceLock<Mutex<MobileState>> = OnceLock::new();

/// Process-wide mobile client state. `OnceLock` keeps the FFI entry point
/// allocation-free; the mutex is only ever held for short state swaps.
#[derive(Default)]
pub struct MobileState {
    pub identity: Option<DeviceIdentity>,
    pub session: Option<MobileSession>,
    pub pending_captcha: Option<PendingCaptcha>,
    pub pending_verify: Option<PendingVerify>,
    /// Phone-first login: precheck session token awaiting the password step.
    pub pending_login: Option<PendingLogin>,
}

/// A precheck result waiting for the password step (phone-first flow).
#[derive(Clone)]
pub struct PendingLogin {
    phone: String,
    session_token: String,
    dev_id: String,
}

/// A login paused while a human solves the slide captcha.
#[derive(Clone)]
pub struct PendingCaptcha {
    phone: String,
    password: String,
    dev_id: String,
    challenge: CaptchaChallenge,
}

/// A login paused at the H5 "pick 3 friends" security question (error 2048).
#[derive(Clone)]
pub struct PendingVerify {
    phone: String,
    password: String,
    dev_id: String,
    verification: SecureVerification,
}

fn verification_required(
    phone: &str,
    password: &str,
    dev_id: &str,
    verification: SecureVerification,
) -> String {
    lock_state().pending_verify = Some(PendingVerify {
        phone: phone.to_string(),
        password: password.to_string(),
        dev_id: dev_id.to_string(),
        verification: verification.clone(),
    });
    json!({
        "ok": false,
        "error": "security verification required",
        "verification": {
            "secureUrl": verification.secure_url,
            "sessionToken": verification.session_token,
        }
    })
    .to_string()
}

fn state() -> &'static Mutex<MobileState> {
    MOBILE_STATE.get_or_init(|| Mutex::new(MobileState::default()))
}

fn lock_state() -> MutexGuard<'static, MobileState> {
    // A panic in another op must not permanently poison the dispatcher.
    state().lock().unwrap_or_else(|e| e.into_inner())
}

fn ok(value: Value) -> String {
    json!({ "ok": true, "value": value }).to_string()
}

fn err(message: impl AsRef<str>) -> String {
    json!({ "ok": false, "error": message.as_ref() }).to_string()
}

fn get_str<'a>(value: &'a Value, key: &str) -> Result<&'a str, String> {
    value
        .get(key)
        .and_then(Value::as_str)
        .filter(|s| !s.is_empty())
        .ok_or_else(|| format!("missing field: {key}"))
}

fn get_i64(value: &Value, key: &str) -> Result<i64, String> {
    value_i64(value.get(key)).ok_or_else(|| format!("missing or invalid field: {key}"))
}

fn truncate(text: &str, max: usize) -> String {
    text.chars().take(max).collect()
}

fn state_value(state: &MobileState) -> Value {
    match &state.session {
        Some(session) => json!({
            "loggedIn": true,
            "uid": session.uid,
            "displayName": session.display_name,
            "phone": session.phone,
            "socketServers": session.socket_servers.len(),
        }),
        None => json!({
            "loggedIn": false,
            "uid": 0,
            "displayName": "",
            "phone": "",
            "socketServers": 0,
        }),
    }
}

/// Return a clone of the synthetic identity, creating it on first use. The
/// caller must not hold the state guard while performing network I/O.
fn ensure_identity(state: &mut MobileState) -> DeviceIdentity {
    if state.identity.is_none() {
        // A fresh random idfa -> fresh zcid per install. The golden ZolaKit
        // fixture is public and may be blacklisted (server error 2026).
        let idfa = uuid::Uuid::new_v4().to_string().to_uppercase();
        state.identity = Some(DeviceIdentity::new(&idfa, now_ms()));
    }
    state.identity.as_ref().expect("identity present").clone()
}

/// Dispatch one JSON request. Invalid input is always reported as JSON rather
/// than panicking across the FFI boundary.
pub fn call(input: &str) -> String {
    let request: Value = match serde_json::from_str(input) {
        Ok(value) => value,
        Err(e) => return err(format!("invalid JSON request: {e}")),
    };
    let op = match request.get("op").and_then(Value::as_str) {
        Some(op) => op,
        None => return err("missing field: op"),
    };

    match op {
        "init" => {
            let mut state = lock_state();
            let mut identity = ensure_identity(&mut state);
            // Optional host-supplied device profile (real Android device name,
            // locale/telephony country, timezone, operator). The iOS-shaped
            // platform/model identity stays intact for protocol consistency.
            if let Some(name) = request.get("deviceName").and_then(Value::as_str) {
                if !name.trim().is_empty() {
                    identity.device_name = name.trim().to_string();
                }
            }
            if let Some(tz) = request.get("timeZone").and_then(Value::as_str) {
                if !tz.trim().is_empty() {
                    identity.time_zone = tz.trim().to_string();
                }
            }
            if let Some(cc) = request.get("countryCode").and_then(Value::as_str) {
                if !cc.trim().is_empty() {
                    identity.iso_country_code = cc.trim().to_string();
                }
            }
            if let Some(op) = request.get("operator").and_then(Value::as_str) {
                identity.operator = op.trim().to_string();
            }
            state.identity = Some(identity.clone());
            ok(json!({
                "imei": identity.idfa,
                "zcid": identity.zcid,
                "deviceName": identity.device_name,
                "timeZone": identity.time_zone,
                "countryCode": identity.iso_country_code,
                "operator": identity.operator,
            }))
        }

        "state" => ok(state_value(&lock_state())),

        "restoreSession" => {
            let session_json = match get_str(&request, "sessionJson") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let session = match session_from_json(session_json) {
                Ok(session) => session,
                Err(e) => return err(e),
            };
            let mut state = lock_state();
            state.session = Some(session);
            ok(state_value(&state))
        }

        "exportSession" => match lock_state().session.clone() {
            Some(session) => ok(Value::String(session_to_json(&session))),
            None => err("no session to export"),
        },

        // Phone-first flow (real Zalo): step 1 only validates the phone and
        // clears the captcha, storing the precheck token for the password step.
        "startLogin" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            let dev_id = identity.device_identifier.clone();
            let client = HttpClient::new();
            let pre = match verify_client_info(&client, &identity, phone, 0, "", &dev_id) {
                Ok(pre) => pre,
                Err(e) => return err(e),
            };
            if pre.error_code == Some(2060) {
                let session = if pre.captcha_session.is_empty() {
                    super::captcha::extract_captcha_session(&json!({}), &pre.secure_url)
                } else {
                    pre.captcha_session.clone()
                };
                return match fetch_captcha_challenge(&client, &session, &pre.secure_url) {
                    Ok(challenge) => {
                        let value = challenge.to_json();
                        lock_state().pending_captcha = Some(PendingCaptcha {
                            phone: phone.to_string(),
                            password: String::new(),
                            dev_id,
                            challenge,
                        });
                        json!({"ok":false,"error":"captcha required","captcha":value}).to_string()
                    }
                    Err(e) => err(format!("captcha challenge failed: {e}")),
                };
            }
            if matches!(pre.error_code, Some(2036 | 2048)) || pre.session_token.is_empty() {
                return err(format!(
                    "precheck did not issue a session token (error_code={:?}, {})",
                    pre.error_code, pre.error_message
                ));
            }
            let mut state = lock_state();
            state.pending_login = Some(PendingLogin {
                phone: phone.to_string(),
                session_token: pre.session_token.clone(),
                dev_id: pre.device_identifier.clone(),
            });
            ok(json!({"ready": true, "sessionToken": pre.session_token}))
        }

        "loginPassword" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let password = match get_str(&request, "password") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            // Phone-first flow: reuse the precheck token produced by startLogin
            // (or submitCaptcha) instead of re-running precheck + captcha.
            let stored = lock_state().pending_login.clone();
            if let Some(stored) = stored.filter(|p| p.phone == phone) {
                let identity = ensure_identity(&mut lock_state());
                let client = HttpClient::new();
                let outcome = match active_password_login(
                    &client, &identity, phone, password,
                    &stored.session_token, &stored.dev_id, 0,
                ) {
                    Ok(outcome) => outcome,
                    Err(e) => return err(e),
                };
                if let LoginOutcome::SecureVerification(verification) = outcome {
                    return verification_required(phone, password, &stored.dev_id, verification);
                }
                return match finish_login(&client, &identity, phone, outcome) {
                    Ok(session) => {
                        let mut state = lock_state();
                        state.pending_login = None;
                        state.session = Some(session);
                        ok(state_value(&state))
                    }
                    Err(e) => err(e),
                };
            }
            let device_identifier = request
                .get("deviceIdentifier")
                .and_then(Value::as_str)
                .unwrap_or_default();
            let identity = ensure_identity(&mut lock_state());
            let dev_id = if device_identifier.is_empty() {
                identity.device_identifier.clone()
            } else {
                device_identifier.to_string()
            };
            let client = HttpClient::new();
            let pre = match verify_client_info(&client, &identity, phone, 0, "", &dev_id) {
                Ok(pre) => pre,
                Err(e) => return err(e),
            };
            if pre.error_code == Some(2060) {
                let session = if pre.captcha_session.is_empty() {
                    super::captcha::extract_captcha_session(&json!({}), &pre.secure_url)
                } else {
                    pre.captcha_session.clone()
                };
                return match fetch_captcha_challenge(&client, &session, &pre.secure_url) {
                    Ok(challenge) => {
                        let value = challenge.to_json();
                        lock_state().pending_captcha = Some(PendingCaptcha {
                            phone: phone.to_string(),
                            password: password.to_string(),
                            dev_id,
                            challenge,
                        });
                        json!({"ok":false,"error":"captcha required","captcha":value}).to_string()
                    }
                    Err(e) => err(format!("captcha challenge failed: {e}")),
                };
            }
            if matches!(pre.error_code, Some(2036 | 2048)) || pre.session_token.is_empty() {
                return err(format!(
                    "precheck did not issue a session token (error_code={:?}, {})",
                    pre.error_code, pre.error_message
                ));
            }
            let outcome = match active_password_login(
                &client,
                &identity,
                phone,
                password,
                &pre.session_token,
                &pre.device_identifier,
                0,
            ) {
                Ok(outcome) => outcome,
                Err(e) => return err(e),
            };
            if let LoginOutcome::SecureVerification(verification) = outcome {
                return verification_required(phone, password, &pre.device_identifier, verification);
            }
            match finish_login(&client, &identity, phone, outcome) {
                Ok(session) => {
                    let mut state = lock_state();
                    state.pending_captcha = None;
                    state.session = Some(session);
                    ok(state_value(&state))
                }
                Err(e) => err(e),
            }
        }

        "submitCaptcha" => {
            let left = match get_i64(&request, "left") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let pending = match lock_state().pending_captcha.clone() {
                Some(pending) => pending,
                None => return err("no captcha challenge pending"),
            };
            let identity = ensure_identity(&mut lock_state());
            let client = HttpClient::new();
            let token = match submit_captcha(&client, &pending.challenge, left) {
                Ok(token) => token,
                Err(e) => return err(e),
            };
            let pre = match verify_client_info(
                &client,
                &identity,
                &pending.phone,
                0,
                &token,
                &pending.dev_id,
            ) {
                Ok(pre) => pre,
                Err(e) => return err(e),
            };
            if matches!(pre.error_code, Some(2036 | 2048 | 2060)) || pre.session_token.is_empty() {
                return err(format!(
                    "captcha retry did not issue a session token (error_code={:?}, {})",
                    pre.error_code, pre.error_message
                ));
            }
            // Phone-first flow: no password yet — stop at the stored precheck
            // token and let the password step do active_password_login.
            if pending.password.is_empty() {
                let mut state = lock_state();
                state.pending_captcha = None;
                state.pending_login = Some(PendingLogin {
                    phone: pending.phone.clone(),
                    session_token: pre.session_token.clone(),
                    dev_id: pre.device_identifier.clone(),
                });
                return ok(json!({"ready": true, "sessionToken": pre.session_token}));
            }
            let outcome = match active_password_login(
                &client,
                &identity,
                &pending.phone,
                &pending.password,
                &pre.session_token,
                &pre.device_identifier,
                0,
            ) {
                Ok(outcome) => outcome,
                Err(e) => return err(e),
            };
            if let LoginOutcome::SecureVerification(verification) = outcome {
                return verification_required(
                    &pending.phone,
                    &pending.password,
                    &pending.dev_id,
                    verification,
                );
            }
            match finish_login(&client, &identity, &pending.phone, outcome) {
                Ok(session) => {
                    let mut state = lock_state();
                    state.pending_captcha = None;
                    state.session = Some(session);
                    ok(state_value(&state))
                }
                Err(e) => err(e),
            }
        }

        "verifyStart" => {
            let pending = match lock_state().pending_verify.clone() {
                Some(pending) => pending,
                None => return err("no security verification pending"),
            };
            let session = session_from_verification(&pending.verification);
            let client = HttpClient::new();
            match get_question(&client, &session) {
                Ok(data) => ok(data),
                Err(e) => err(e),
            }
        }

        "verifySubmit" => {
            let answers = match request.get("answers").and_then(Value::as_array) {
                Some(values) => values
                    .iter()
                    .filter_map(Value::as_str)
                    .map(str::to_string)
                    .collect::<Vec<_>>(),
                None => return err("missing field: answers"),
            };
            let question_type = match get_i64(&request, "questionType") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let pending = match lock_state().pending_verify.clone() {
                Some(pending) => pending,
                None => return err("no security verification pending"),
            };
            let identity = ensure_identity(&mut lock_state());
            let client = HttpClient::new();
            let session = session_from_verification(&pending.verification);
            let qt = question_type.to_string();
            let token = match submit_answers(&client, &session, &qt, &answers) {
                Ok(token) => token,
                Err(e) => return err(e),
            };
            let outcome = match verify_account(
                &client,
                &identity,
                &pending.phone,
                &pending.password,
                &token,
                &pending.verification.pwd_token,
                "",
                1,
                0,
            ) {
                Ok(outcome) => outcome,
                Err(e) => return err(e),
            };
            match finish_login(&client, &identity, &pending.phone, outcome) {
                Ok(session) => {
                    let mut state = lock_state();
                    state.pending_verify = None;
                    state.pending_captcha = None;
                    state.session = Some(session);
                    ok(state_value(&state))
                }
                Err(e) => err(e),
            }
        }

        "requestCode" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            // Both "sms" and "call" use ZolaKit's `.callOrSms` (zotp_opt = 0);
            // `.recentDevice` is a different flow, not an SMS/Call choice.
            let method = match get_str(&request, "method") {
                Ok("sms") | Ok("call") => VerificationMethod::CallOrSms,
                Ok(_) => return err("method must be \"sms\" or \"call\""),
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            match request_activation_code(&HttpClient::new(), &identity, phone, method) {
                Ok(challenge) => ok(json!({ "challenge": challenge_to_json(&challenge) })),
                Err(e) => err(e),
            }
        }

        "forgotStart" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            match request_forgot_password_code(&HttpClient::new(), &identity, phone) {
                Ok(challenge) => ok(json!({ "challenge": challenge_to_json(&challenge) })),
                Err(e) => err(e),
            }
        }

        "forgotSubmit" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let code = match get_str(&request, "code") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let new_password = match get_str(&request, "newPassword") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let challenge_json = match get_str(&request, "challenge") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let mut challenge = match challenge_from_json(challenge_json) {
                Ok(challenge) => challenge,
                Err(e) => return err(e),
            };
            challenge.is_forgot_password = true;
            let identity = ensure_identity(&mut lock_state());
            let client = HttpClient::new();
            let outcome = match active_account(&client, &identity, phone, "", code, &challenge, 0) {
                Ok(outcome) => outcome,
                Err(e) => return err(e),
            };
            let session = match finish_login(&client, &identity, phone, outcome) {
                Ok(session) => session,
                Err(e) => return err(e),
            };
            // Best-effort: the setPassword route is Android-only evidence.
            if let Err(e) = set_password(&client, &session, phone, new_password) {
                return err(format!("logged in but could not set new password: {e}"));
            }
            let mut state = lock_state();
            state.session = Some(session);
            ok(state_value(&state))
        }

        // Email OTP login (real Zalo "Đăng nhập bằng mã xác thực" flow).
        "emailOtpStart" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            match email_otp_start(&HttpClient::new(), &identity, phone) {
                Ok(token) => ok(json!({ "sessionToken": token })),
                Err(e) => err(e),
            }
        }

        "emailOtpVerify" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let session_token = match get_str(&request, "sessionToken") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let code = match get_str(&request, "code") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            match email_otp_verify(&HttpClient::new(), &identity, phone, session_token, code) {
                Ok(()) => ok(json!(true)),
                Err(e) => err(e),
            }
        }

        "emailOtpActive" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let session_token = match get_str(&request, "sessionToken") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            let client = HttpClient::new();
            let outcome = match email_otp_active(&client, &identity, phone, session_token) {
                Ok(outcome) => outcome,
                Err(e) => return err(e),
            };
            if let LoginOutcome::SecureVerification(verification) = outcome {
                return verification_required(phone, "", "", verification);
            }
            match finish_login(&client, &identity, phone, outcome) {
                Ok(session) => {
                    let mut state = lock_state();
                    state.session = Some(session);
                    ok(state_value(&state))
                }
                Err(e) => err(e),
            }
        }

        "loginCode" => {
            let phone = match get_str(&request, "phone") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let password = match get_str(&request, "password") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let code = match get_str(&request, "code") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let challenge_json = match get_str(&request, "challenge") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let challenge = match challenge_from_json(challenge_json) {
                Ok(challenge) => challenge,
                Err(e) => return err(e),
            };
            let identity = ensure_identity(&mut lock_state());
            match login_with_activation_code(
                &HttpClient::new(),
                &identity,
                phone,
                password,
                code,
                &challenge,
            ) {
                Ok(session) => {
                    let mut state = lock_state();
                    state.session = Some(session);
                    ok(state_value(&state))
                }
                Err(e) => err(e),
            }
        }

        "logout" => {
            lock_state().session = None;
            ok(json!(true))
        }

        "sendText" => {
            let thread_id = match get_i64(&request, "threadId") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let is_group = request.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let text = match get_str(&request, "text") {
                Ok(value) => value,
                Err(e) => return err(e),
            };
            let session = match lock_state().session.clone() {
                Some(session) => session,
                None => return err("not logged in"),
            };
            send_text(&session, thread_id, is_group, text)
        }

        "getConversations" => match lock_state().session.clone() {
            Some(session) => fetch_conversations(&session),
            None => err("not logged in"),
        },

        "getMessages" => {
            let session = match lock_state().session.clone() {
                Some(session) => session,
                None => return err("not logged in"),
            };
            let thread_id = match get_i64(&request, "threadId") {
                Ok(v) => v,
                Err(e) => return err(e),
            };
            let is_group = request.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            fetch_messages(&session, thread_id, is_group)
        }

        "getProfile" => match &lock_state().session {
            Some(session) => ok(json!({
                "uid": session.uid,
                "displayName": session.display_name,
                "avatarUrl": session.avatar_url,
                "phone": session.phone,
            })),
            None => err("not logged in"),
        },

        _ => err(format!("unknown op: {op}")),
    }
}

/// Group sends use the authenticated raw TCP socket; 1-1 sends use the binary
/// HTTP failover POST. Neither path ever reports success without a real reply.
/// Recent messages over the femc REST endpoint, normalised for the app.
fn fetch_messages(session: &MobileSession, thread_id: i64, is_group: bool) -> String {
    let payload = femc_payload(0, 0);
    let url = format!("{DEFAULT_FEMC_HOST}/api/cm/femc");
    let env = match post_encrypted(session, &url, &payload) {
        Ok(env) => env,
        Err(e) => return err(format!("femc request failed: {e}")),
    };
    let raw_msgs = env
        .get("data")
        .and_then(|d| d.get("msg"))
        .and_then(Value::as_array)
        .cloned()
        .unwrap_or_default();
    let groups = if is_group { vec![thread_id] } else { vec![] };
    let mut messages = Vec::new();
    for raw in &raw_msgs {
        let msg = normalize_message(
            raw,
            session.uid,
            session.send_to_me_id,
            &groups,
            &session.crypt_key,
            false,
        );
        // Only return messages for the requested thread.
        let msg_thread = msg
            .get("threadId")
            .and_then(Value::as_str)
            .and_then(|s| s.parse::<i64>().ok())
            .unwrap_or(0);
        if msg_thread == thread_id {
            messages.push(msg);
        }
    }
    messages.sort_by_key(|m| {
        m.get("ts")
            .and_then(Value::as_i64)
            .unwrap_or(0)
    });
    ok(json!({ "messages": messages, "hasMore": false }))
}

/// Chat list from the preload REST endpoint (last message per conversation).
fn fetch_conversations(session: &MobileSession) -> String {
    let payload = preload_payload(&[], &[]);
    let url = format!("{DEFAULT_MFETCH_HOST}/api/preload");
    let env = match post_encrypted(session, &url, &payload) {
        Ok(env) => env,
        Err(e) => return err(format!("preload request failed: {e}")),
    };
    let data = env.get("data").cloned().unwrap_or(json!({}));
    // Known group ids come from infoJoinGroup.
    let mut groups = Vec::new();
    if let Some(items) = data.get("infoJoinGroup").and_then(Value::as_array) {
        for g in items {
            if let Some(id) = g.get("gid").and_then(Value::as_str).and_then(|s| s.parse::<i64>().ok()) {
                groups.push(id);
            }
        }
    }
    let mut raw_msgs: Vec<Value> = Vec::new();
    for key in ["lastMsgs", "lastSeenMsgs"] {
        if let Some(arr) = data.get(key).and_then(Value::as_array) {
            raw_msgs.extend(arr.iter().cloned());
        }
    }
    // Deduplicate by thread, keeping the newest message per conversation.
    let mut convs: Vec<Value> = Vec::new();
    let mut seen: Vec<String> = Vec::new();
    for raw in &raw_msgs {
        let msg = normalize_message(
            raw,
            session.uid,
            session.send_to_me_id,
            &groups,
            &session.crypt_key,
            false,
        );
        let tid = msg
            .get("threadId")
            .and_then(Value::as_str)
            .unwrap_or("")
            .to_string();
        if tid.is_empty() || seen.contains(&tid) {
            continue;
        }
        seen.push(tid.clone());
        let is_group = msg.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
        let ts = msg.get("ts").and_then(Value::as_i64).unwrap_or(0);
        let preview = msg
            .get("text")
            .and_then(Value::as_str)
            .unwrap_or("")
            .to_string();
        let title = if is_group {
            format!("Group {tid}")
        } else {
            msg.get("senderName")
                .and_then(Value::as_str)
                .unwrap_or(&tid)
                .to_string()
        };
        convs.push(json!({
            "id": tid,
            "title": title,
            "preview": preview,
            "time": ts,
            "isGroup": is_group,
            "unread": 0,
            "unreadCount": 0,
            "pinned": false,
            "muted": false,
            "online": false,
            "draft": false,
            "focused": !is_group,
            "avatarUrl": msg.get("imageUrl").and_then(Value::as_str).unwrap_or(""),
            "memberCount": 0,
            "tag": null,
        }));
    }
    convs.sort_by_key(|c| std::cmp::Reverse(c.get("time").and_then(Value::as_i64).unwrap_or(0)));
    ok(json!(convs))
}

fn send_text(session: &MobileSession, thread_id: i64, is_group: bool, text: &str) -> String {
    let key_set_id = match session.key_set_id.as_deref().filter(|s| !s.is_empty()) {
        Some(id) => id.to_string(),
        None => return err("missing keySetId: session is not fully hydrated"),
    };
    let current_key = match session.key_set_value.as_deref().and_then(hex_decode) {
        Some(key) if key.len() == 32 => key,
        _ => return err("missing or invalid keySetValue: session is not fully hydrated"),
    };
    let src_id = session.uid as i32;
    let des_id = thread_id as i32;
    let gmi = now_ms();

    let mut options = TextOptions {
        client_id_ms: gmi,
        ..TextOptions::default()
    };
    if !is_group && session.crypt_key.len() == 16 {
        let mut key = [0u8; 16];
        key.copy_from_slice(&session.crypt_key);
        options.crypt_key = Some(key);
    }
    let body = build_text_body(text, is_group, &options);

    let outcome: Result<(i16, String), String> = if is_group {
        let runtime = match tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
        {
            Ok(runtime) => runtime,
            Err(e) => return err(format!("tokio runtime: {e}")),
        };
        runtime.block_on(async {
            let server = session
                .socket_servers
                .iter()
                .find(|s| !s.host_name.is_empty() && !s.pub_key.is_empty())
                .ok_or_else(|| "no socket server with a public key".to_string())?;
            let endpoint = socket::SocketEndpoint {
                host: server.host_name.clone(),
                port: server.host_port as u16,
                pub_key_b64: server.pub_key.clone(),
            };
            // Dropping the socket at the end of this block closes the TCP stream.
            let mut socket = socket::MobileSocket::connect(
                &endpoint,
                src_id,
                &session.session_key,
                &session.platform,
                &session.imei,
                CLIENT_VERSION_IOS as u32,
                &key_set_id,
                &current_key,
            )
            .await?;
            let reply = socket
                .send_and_wait(
                    &body.body,
                    2,
                    body.inner_cmd,
                    body.sub_cmd as i8,
                    des_id,
                    4,
                    gmi,
                    &[201, 204, 205, 207],
                )
                .await?;
            if reply.ret_code != 0 {
                return Err(format!("group send failed (retCode {})", reply.ret_code));
            }
            Ok((reply.cmd, String::from_utf8_lossy(&reply.body).into_owned()))
        })
    } else {
        let frame = match frames::pack_failover_frame(
            src_id,
            des_id,
            gmi,
            body.sub_cmd as i8,
            &body.body,
            &session.session_key,
            false,
            HTTP_KEY_DATA,
        ) {
            Ok(frame) => frame,
            Err(e) => return err(e),
        };
        let token = send_failover_token(src_id, frame.data_length);
        let query = format!(
            "token={}&client_type=2&client_version={}&api_key={}&session_key={}&v=2.0&call_id={}",
            url_encode(&token),
            CLIENT_VERSION_IOS,
            url_encode(&session.api_key),
            url_encode(&session.session_key),
            gmi,
        );
        let url = format!("{DEFAULT_FAILOVER_HOST}/api/message?{query}");
        let user_agent = native_user_agent(&session.zcid, Some(&session.scale));
        let response = {
            let mut request = session.client.agent().post(&url);
            request = request
                .header(HEADER_CONTENT_TYPE, CONTENT_TYPE_OCTET_STREAM)
                .header(HEADER_USER_AGENT, user_agent.as_str())
                .header(HEADER_ACCEPT, "*/*");
            let response = match request.send(&frame.frame_bytes) {
                Ok(response) => response,
                Err(e) => return err(format!("failover POST: {e}")),
            };
            match response.into_body().read_to_vec() {
                Ok(bytes) => bytes,
                Err(e) => return err(format!("failover response body: {e}")),
            }
        };
        match evaluate_failover_ack(&response, gmi) {
            Ok(_) => Ok((
                frame.cmd,
                String::from_utf8_lossy(&response).into_owned(),
            )),
            Err(e) => Err(e),
        }
    };

    match outcome {
        Ok((cmd, response)) => ok(json!({
            "cmd": cmd,
            "globalMsgId": gmi,
            "response": truncate(&response, 2000),
        })),
        Err(e) => err(e),
    }
}

/// A failover POST is a success only if the ACK carries a positive `gmi` for
/// our client message id (`cmi`), per MOBILE-PROTOCOL-SPEC.md §3.5.
fn evaluate_failover_ack(raw: &[u8], cmi: i64) -> Result<i64, String> {
    let inflated = crate::crypto::zlib_inflate(raw).unwrap_or_else(|| raw.to_vec());
    let text = String::from_utf8_lossy(&inflated);
    let value: Value = serde_json::from_str(text.trim())
        .map_err(|_| format!("failover response is not a JSON ACK: {}", truncate(text.trim(), 200)))?;
    if let Some(code) = value_i64(value.get("error_code")).filter(|code| *code != 0) {
        return Err(format!("failover send rejected (error_code={code})"));
    }
    find_ack_gmi(&value, cmi)
        .ok_or_else(|| "failover ACK has no positive gmi for our message".to_string())
}

fn find_ack_gmi(value: &Value, cmi: i64) -> Option<i64> {
    match value {
        Value::Object(map) => {
            let gmi = ["gmi", "gMsgID", "globalMsgId"]
                .iter()
                .find_map(|key| value_i64(map.get(*key)))
                .filter(|gmi| *gmi > 0);
            let cmi_matches = map
                .get("cmi")
                .and_then(|v| value_i64(Some(v)))
                .map(|v| v == cmi)
                .unwrap_or(true);
            if let (Some(gmi), true) = (gmi, cmi_matches) {
                return Some(gmi);
            }
            map.values().find_map(|value| find_ack_gmi(value, cmi))
        }
        Value::Array(items) => items.iter().find_map(|value| find_ack_gmi(value, cmi)),
        _ => None,
    }
}

/// Every essential session field Kotlin persists in SharedPreferences.
/// `param_key` is deliberately omitted — it is recomputed from `zcid` on load.
fn session_to_json(session: &MobileSession) -> String {
    let socket_servers: Vec<Value> = session
        .socket_servers
        .iter()
        .map(|server| {
            json!({
                "host_name": server.host_name,
                "host_port": server.host_port,
                "key": server.key,
                "pub_key": server.pub_key,
                "tag_name": server.tag_name,
                "aes_key": server.aes_key,
            })
        })
        .collect();
    json!({
        "zcid": session.zcid,
        "session_key": session.session_key,
        "uid": session.uid,
        "imei": session.imei,
        "platform": session.platform,
        "scale": session.scale,
        "phone": session.phone,
        "device_identifier": session.device_identifier,
        "api_key": session.api_key,
        "api_secret": session.api_secret,
        "access_token": session.access_token,
        "crypt_key": hex_upper(&session.crypt_key),
        "key_set_id": session.key_set_id,
        "key_set_value": session.key_set_value,
        "aes_public_id": session.aes_public_id,
        "aes_private_id": session.aes_private_id,
        "socket_servers": socket_servers,
        "service_hosts": session.service_hosts,
        "display_name": session.display_name,
        "avatar_url": session.avatar_url,
        "send_to_me_id": session.send_to_me_id,
    })
    .to_string()
}

fn session_from_json(input: &str) -> Result<MobileSession, String> {
    let value: Value = serde_json::from_str(input)
        .map_err(|e| format!("invalid session JSON: {e}"))?;
    let str_field = |key: &str| -> String {
        value.get(key).and_then(Value::as_str).unwrap_or_default().to_string()
    };
    let opt_str = |key: &str| -> Option<String> {
        value
            .get(key)
            .and_then(Value::as_str)
            .filter(|v| !v.is_empty())
            .map(str::to_string)
    };
    let int_field = |key: &str| -> i64 {
        value.get(key).and_then(|v| value_i64(Some(v))).unwrap_or(0)
    };
    let opt_i64 = |key: &str| -> Option<i64> {
        value.get(key).and_then(|v| value_i64(Some(v))).filter(|v| *v > 0)
    };

    let zcid = str_field("zcid");
    let stripped = zcid.strip_prefix("1_").unwrap_or(&zcid);
    if stripped.len() < 32 {
        return Err("invalid session JSON: zcid is missing or too short".to_string());
    }
    let mut session = MobileSession::new(zcid.clone(), param_key(&zcid));
    session.imei = str_field("imei");
    session.platform = str_field("platform");
    session.scale = str_field("scale");
    session.session_key = str_field("session_key");
    session.uid = int_field("uid");
    session.phone = str_field("phone");
    session.device_identifier = str_field("device_identifier");
    if let Some(api_key) = opt_str("api_key") {
        session.api_key = api_key;
    }
    if let Some(api_secret) = opt_str("api_secret") {
        session.api_secret = api_secret;
    }
    session.access_token = str_field("access_token");
    session.crypt_key = hex_decode(&str_field("crypt_key")).unwrap_or_default();
    session.key_set_id = opt_str("key_set_id");
    session.key_set_value = opt_str("key_set_value");
    session.aes_public_id = opt_i64("aes_public_id");
    session.aes_private_id = opt_i64("aes_private_id");
    session.display_name = str_field("display_name");
    session.avatar_url = str_field("avatar_url");
    session.send_to_me_id = int_field("send_to_me_id");

    if let Some(servers) = value.get("socket_servers").and_then(Value::as_array) {
        session.socket_servers = servers
            .iter()
            .map(|item| SocketServer {
                host_name: item.get("host_name").and_then(Value::as_str).unwrap_or_default().to_string(),
                host_port: item.get("host_port").and_then(|v| value_i64(Some(v))).unwrap_or(443),
                key: item.get("key").and_then(Value::as_str).unwrap_or_default().to_string(),
                pub_key: item.get("pub_key").and_then(Value::as_str).unwrap_or_default().to_string(),
                tag_name: item.get("tag_name").and_then(Value::as_str).unwrap_or_default().to_string(),
                aes_key: item.get("aes_key").and_then(Value::as_str).unwrap_or_default().to_string(),
            })
            .collect();
    }
    if let Some(hosts) = value.get("service_hosts").and_then(Value::as_object) {
        for (name, host) in hosts {
            if let Some(host) = host.as_str() {
                session.service_hosts.insert(name.clone(), host.to_string());
            }
        }
    }
    Ok(session)
}

fn challenge_to_json(challenge: &ActivationChallenge) -> String {
    let method = match challenge.method {
        VerificationMethod::CallOrSms => "callOrSms",
        VerificationMethod::RecentDevice => "recentDevice",
    };
    json!({
        "activation_token": challenge.activation_token,
        "verification_token": challenge.verification_token,
        "pwd_token": challenge.pwd_token,
        "activation_type": challenge.activation_type,
        "otp_length": challenge.otp_length,
        "sms_gateway": challenge.sms_gateway,
        "sms_content_hint": challenge.sms_content_hint,
        "sms_format": challenge.sms_format,
        "timeout_seconds": challenge.timeout_seconds,
        "title": challenge.title,
        "method": method,
        "is_forgot_password": challenge.is_forgot_password,
        "error_code": challenge.error_code,
        "error_message": challenge.error_message,
    })
    .to_string()
}

fn challenge_from_json(input: &str) -> Result<ActivationChallenge, String> {
    let value: Value = serde_json::from_str(input)
        .map_err(|e| format!("invalid challenge JSON: {e}"))?;
    let str_field = |key: &str| -> String {
        value.get(key).and_then(Value::as_str).unwrap_or_default().to_string()
    };
    let int_field = |key: &str| -> i64 {
        value.get(key).and_then(|v| value_i64(Some(v))).unwrap_or(0)
    };
    let method = match str_field("method").as_str() {
        "recentDevice" => VerificationMethod::RecentDevice,
        _ => VerificationMethod::CallOrSms,
    };
    Ok(ActivationChallenge {
        activation_token: str_field("activation_token"),
        verification_token: str_field("verification_token"),
        pwd_token: str_field("pwd_token"),
        activation_type: int_field("activation_type"),
        otp_length: int_field("otp_length").max(0) as usize,
        sms_gateway: str_field("sms_gateway"),
        sms_content_hint: str_field("sms_content_hint"),
        sms_format: str_field("sms_format"),
        timeout_seconds: value.get("timeout_seconds").and_then(|v| value_i64(Some(v))),
        title: str_field("title"),
        method,
        is_forgot_password: value.get("is_forgot_password").and_then(Value::as_bool).unwrap_or(false),
        error_code: value.get("error_code").and_then(|v| value_i64(Some(v))),
        error_message: str_field("error_message"),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use base64::Engine;

    // The dispatcher state is global; tests touching it must not run in parallel.
    static TEST_LOCK: Mutex<()> = Mutex::new(());

    fn reset() {
        *lock_state() = MobileState::default();
    }

    fn fake_session() -> MobileSession {
        let identity = DeviceIdentity::synthetic(1_700_000_000_000);
        let mut session = MobileSession::from_identity(&identity, "+84901234567");
        session.uid = 100_000_101;
        session.session_key = "p-5E.100000101.a1.TEST".to_string();
        session.display_name = "Unit Tester".to_string();
        session.avatar_url = "https://avatar.test/x.jpg".to_string();
        session.access_token = "tok_test".to_string();
        session.crypt_key = vec![0x11; 16];
        session.key_set_id = Some("ks-1".to_string());
        session.key_set_value = Some(base64::engine::general_purpose::STANDARD.encode([0x22u8; 32]));
        session.send_to_me_id = 204_278_670;
        session.socket_servers.push(SocketServer {
            host_name: "127.0.0.1".to_string(),
            host_port: 443,
            pub_key: "pub".to_string(),
            ..SocketServer::default()
        });
        session
            .service_hosts
            .insert("friend".to_string(), "friend.api.zaloapp.com".to_string());
        session
    }

    fn reply(input: &str) -> Value {
        let text = call(input);
        serde_json::from_str(&text).unwrap_or_else(|e| panic!("bad reply {text}: {e}"))
    }

    #[test]
    fn init_state_and_logout_ops() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();

        let init = reply(r#"{"op":"init"}"#);
        assert_eq!(init["ok"], true);
        assert_eq!(init["value"]["zcid"].as_str().unwrap().starts_with("1_"), true);
        assert!(!init["value"]["imei"].as_str().unwrap().is_empty());

        let empty = reply(r#"{"op":"state"}"#);
        assert_eq!(empty["ok"], true);
        assert_eq!(empty["value"]["loggedIn"], false);
        assert_eq!(empty["value"]["socketServers"], 0);

        lock_state().session = Some(fake_session());
        let logged_in = reply(r#"{"op":"state"}"#);
        assert_eq!(logged_in["value"]["loggedIn"], true);
        assert_eq!(logged_in["value"]["uid"], 100_000_101);
        assert_eq!(logged_in["value"]["displayName"], "Unit Tester");
        assert_eq!(logged_in["value"]["socketServers"], 1);

        let logout = reply(r#"{"op":"logout"}"#);
        assert_eq!(logout["ok"], true);
        assert_eq!(logout["value"], true);
        assert_eq!(reply(r#"{"op":"state"}"#)["value"]["loggedIn"], false);
    }

    #[test]
    fn init_applies_device_profile_override() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();

        let reply = reply(r#"{"op":"init","deviceName":"Pixel 9","timeZone":"+01:00","countryCode":"GB","operator":"Vodafone"}"#);
        assert_eq!(reply["ok"], true);
        assert_eq!(reply["value"]["deviceName"], "Pixel 9");
        assert_eq!(reply["value"]["timeZone"], "+01:00");
        assert_eq!(reply["value"]["countryCode"], "GB");
        assert_eq!(reply["value"]["operator"], "Vodafone");
        // Profile fields reach the login payload builders.
        let identity = lock_state().identity.clone().unwrap();
        let pre = login::make_precheck_inner(&identity, "1234567890", 1, 0, "", "", "");
        assert_eq!(pre["device_name"], "Pixel 9");
        assert_eq!(pre["time_zone"], "+01:00");
        assert_eq!(pre["iso_country_code"], "GB");
        assert_eq!(pre["operator"], "Vodafone");
    }

    #[test]
    fn init_keeps_an_existing_identity() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();
        call(r#"{"op":"init"}"#);
        lock_state().identity.as_mut().unwrap().idfa = "KEEPME".to_string();
        call(r#"{"op":"init"}"#);
        assert_eq!(lock_state().identity.as_ref().unwrap().idfa, "KEEPME");
    }

    #[test]
    fn export_restore_session_roundtrip() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();
        lock_state().session = Some(fake_session());

        let exported = reply(r#"{"op":"exportSession"}"#);
        assert_eq!(exported["ok"], true);
        let json = exported["value"].as_str().unwrap().to_string();
        let saved: Value = serde_json::from_str(&json).unwrap();
        assert_eq!(saved["uid"], 100_000_101);
        assert_eq!(saved["crypt_key"], "11111111111111111111111111111111");
        assert_eq!(saved["socket_servers"][0]["host_name"], "127.0.0.1");
        assert_eq!(saved["service_hosts"]["friend"], "friend.api.zaloapp.com");

        lock_state().session = None;
        let request = format!(
            "{{\"op\":\"restoreSession\",\"sessionJson\":{}}}",
            serde_json::to_string(&json).unwrap()
        );
        let restored = reply(&request);
        assert_eq!(restored["ok"], true);
        assert_eq!(restored["value"]["uid"], 100_000_101);
        let exported_again = reply(r#"{"op":"exportSession"}"#);
        assert_eq!(exported_again["value"], exported["value"]);
    }

    #[test]
    fn restore_session_rejects_invalid_json() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();
        let bad = reply(r#"{"op":"restoreSession","sessionJson":"{}"}"#);
        assert_eq!(bad["ok"], false);
        assert!(bad["error"].as_str().unwrap().contains("zcid"));
        let missing = reply(r#"{"op":"restoreSession"}"#);
        assert_eq!(missing["ok"], false);
        assert!(missing["error"].as_str().unwrap().contains("sessionJson"));
    }

    #[test]
    fn unknown_op_and_missing_fields_are_errors() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();
        for input in [
            r#"{}"#,
            r#"{"op":"bogus"}"#,
            r#"{"op":"loginPassword"}"#,
            r#"{"op":"startLogin"}"#,
            r#"{"op":"submitCaptcha"}"#,
            r#"{"op":"requestCode","phone":"0901234567"}"#,
            r#"{"op":"loginCode","phone":"0901234567"}"#,
            r#"{"op":"sendText"}"#,
            r#"{"op":"sendText","threadId":"1","isGroup":false,"text":"hi"}"#,
            r#"{"op":"getProfile"}"#,
            "not json",
        ] {
            let result = reply(input);
            assert_eq!(result["ok"], false, "expected an error for {input}: {result}");
            assert!(result["error"].is_string(), "missing error for {input}");
        }
    }

    #[test]
    fn history_ops_require_login_and_profile() {
        let _guard = TEST_LOCK.lock().unwrap();
        reset();
        for op in ["getConversations", "getMessages"] {
            let result = reply(&format!(r#"{{"op":"{op}"}}"#));
            assert_eq!(result["ok"], false);
            assert_eq!(result["error"], "not logged in");
        }
        lock_state().session = Some(fake_session());
        let profile = reply(r#"{"op":"getProfile"}"#);
        assert_eq!(profile["value"]["uid"], 100_000_101);
        assert_eq!(profile["value"]["displayName"], "Unit Tester");
        assert_eq!(profile["value"]["phone"], "+84901234567");
    }

    #[test]
    fn challenge_json_roundtrip_is_lossless() {
        let challenge = ActivationChallenge {
            activation_token: "act-token".to_string(),
            verification_token: "verify-token".to_string(),
            pwd_token: "pwd-token".to_string(),
            activation_type: 6,
            otp_length: 6,
            sms_gateway: "gateway".to_string(),
            sms_content_hint: "hint".to_string(),
            sms_format: "fmt".to_string(),
            timeout_seconds: Some(120),
            title: "title".to_string(),
            method: VerificationMethod::RecentDevice,
            is_forgot_password: true,
            error_code: Some(0),
            error_message: "ok".to_string(),
        };
        let restored = challenge_from_json(&challenge_to_json(&challenge)).unwrap();
        assert_eq!(restored.activation_token, challenge.activation_token);
        assert_eq!(restored.verification_token, challenge.verification_token);
        assert_eq!(restored.pwd_token, challenge.pwd_token);
        assert_eq!(restored.activation_type, challenge.activation_type);
        assert_eq!(restored.otp_length, challenge.otp_length);
        assert_eq!(restored.sms_gateway, challenge.sms_gateway);
        assert_eq!(restored.sms_content_hint, challenge.sms_content_hint);
        assert_eq!(restored.sms_format, challenge.sms_format);
        assert_eq!(restored.timeout_seconds, challenge.timeout_seconds);
        assert_eq!(restored.title, challenge.title);
        assert_eq!(restored.method, challenge.method);
        assert_eq!(restored.is_forgot_password, challenge.is_forgot_password);
        assert_eq!(restored.error_code, challenge.error_code);
        assert_eq!(restored.error_message, challenge.error_message);
    }

    #[test]
    fn failover_ack_requires_positive_gmi_for_our_message() {
        let good = br#"{"error_code":0,"data":{"deliver":{"data":[{"cmi":123,"gmi":456}]}}}"#;
        assert_eq!(evaluate_failover_ack(good, 123).unwrap(), 456);
        assert!(evaluate_failover_ack(good, 999).is_err());
        let zero = br#"{"error_code":0,"data":{"gmi":0}}"#;
        assert!(evaluate_failover_ack(zero, 123).is_err());
        let rejected = br#"{"error_code":2003,"error_message":"expired"}"#;
        assert!(evaluate_failover_ack(rejected, 123).is_err());
        assert!(evaluate_failover_ack(b"not json", 123).is_err());
    }
}
