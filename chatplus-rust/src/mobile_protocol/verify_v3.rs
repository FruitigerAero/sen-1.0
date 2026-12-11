//! H5 security verification (`accounts.zalo.me/verify/v3`), driven through the
//! same plain-HTTP endpoints the React page uses (`Ti`/`Ci` in
//! `verify/static/v3/js/main-3.0.0.js`). No WebView needed: we render the
//! "pick 3 friends" question ourselves in Compose.
//!
//! The page posts form-encoded bodies to relative URLs on `accounts.zalo.me`.

use serde_json::{json, Value};

use super::captcha::form_decode;
use super::http::{native_user_agent, url_encode, value_string, HttpClient};
use super::login::SecureVerification;

const VERIFY_ORIGIN: &str = "https://accounts.zalo.me";
const PATH_GET_QUESTION: &str = "/verify/v3/api/seq/get-question";
const PATH_ANSWER: &str = "/verify/v3/api/seq/answer";

fn post_form_json(client: &HttpClient, path: &str, body: &str) -> Result<Value, String> {
    let ua = native_user_agent("", None);
    // The Zalo page refers to the step it is POSTing (see `Ti`/`Ci` in main-3.0.0.js).
    let referer = format!("{VERIFY_ORIGIN}{}", if path == PATH_ANSWER { "/verify/v3/seq/answer" } else { "/verify/v3/seq" });
    let headers = [
        ("Accept", "*/*"),
        ("User-Agent", ua.as_str()),
        ("X-Requested-With", "XMLHttpRequest"),
        ("Content-Type", "application/x-www-form-urlencoded; charset=UTF-8"),
        ("Origin", VERIFY_ORIGIN),
        ("Referer", referer.as_str()),
    ];
    let (status, bytes) = client.post_form(&format!("{VERIFY_ORIGIN}{path}"), body, &headers)?;
    let text = String::from_utf8_lossy(&bytes);
    let env: Value = serde_json::from_str(&text)
        .map_err(|e| format!("verify {path} (HTTP {status}) invalid JSON: {e}; body={}", truncate(&text, 200)))?;
    Ok(env)
}

fn truncate(text: &str, max: usize) -> String {
    text.chars().take(max).collect()
}

/// `session` is the `session=` query value from `secure_url` (same value as the
/// 2048 response's `sessionToken`).
pub fn session_from_verification(verification: &SecureVerification) -> String {
    let url = &verification.secure_url;
    if let Some(query) = url.split_once('?').map(|(_, q)| q) {
        for pair in query.split('&') {
            if let Some((key, value)) = pair.split_once('=') {
                if key == "session" && !value.is_empty() {
                    return form_decode(value);
                }
            }
        }
    }
    verification.session_token.clone()
}

/// `POST /verify/v3/api/seq/get-question` → `{choices:[{value,title,thumb}],question_type}`.
/// Error `-1002` (with `data.enabled_qr`) means the QR path is required; `-1001`
/// carries a ready `data.access_token`.
pub fn get_question(client: &HttpClient, session: &str) -> Result<Value, String> {
    let body = format!("session={}", url_encode(session));
    let env = post_form_json(client, PATH_GET_QUESTION, &body)?;
    let code = super::http::value_i64(env.get("error_code")).unwrap_or(-9999);
    if code >= 0 {
        return Ok(env.get("data").cloned().unwrap_or(json!({})));
    }
    Err(format!(
        "verify get-question error {code}: {}",
        truncate(&env.to_string(), 200)
    ))
}

/// The page passes `{session, question_type, answers: [ids]}` to
/// `new URLSearchParams(body)` (main-3.0.0.js `Ti`), so the array becomes ONE
/// comma-joined `answers=` value. Repeating `answers=` gets error -1003.
fn answer_body(session: &str, question_type: &str, answers: &[String]) -> String {
    format!(
        "session={}&question_type={}&answers={}",
        url_encode(session),
        url_encode(question_type),
        url_encode(&answers.join(","))
    )
}

/// `POST /verify/v3/api/seq/answer` → `{access_token}`.
pub fn submit_answers(
    client: &HttpClient,
    session: &str,
    question_type: &str,
    answers: &[String],
) -> Result<String, String> {
    let body = answer_body(session, question_type, answers);
    let env = post_form_json(client, PATH_ANSWER, &body)?;
    let code = super::http::value_i64(env.get("error_code")).unwrap_or(-9999);
    if code >= 0 {
        let data = env.get("data").unwrap_or(&Value::Null);
        let token = value_string(data.get("access_token")).unwrap_or_default();
        if !token.is_empty() {
            return Ok(token);
        }
    }
    Err(format!(
        "verify answer error {code}: {}",
        truncate(&env.to_string(), 200)
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn answer_body_matches_urlsearchparams() {
        let answers = vec!["123".to_string(), "456".to_string(), "789".to_string()];
        assert_eq!(
            answer_body("s+1", "2", &answers),
            "session=s%2B1&question_type=2&answers=123%2C456%2C789"
        );
    }

    #[test]
    fn session_extracted_from_secure_url() {
        let v = SecureVerification {
            secure_url: "https://accounts.zalo.me/verify/v3/seq?session=abc%2B123&lang=vn".into(),
            session_token: "fallback".into(),
            pwd_token: String::new(),
        };
        assert_eq!(session_from_verification(&v), "abc+123");
    }
}
