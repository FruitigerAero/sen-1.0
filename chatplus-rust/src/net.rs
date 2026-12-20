//! Android-facing protocol client.
//!
//! This module reimplements the small, well-understood subset of Sen PC's
//! ZaloSession/ZaloApiClient protocol that is needed for a daily driver:
//! QR login, cookie/session restore, the AES-wrapped JSON API and the
//! long-polling update channel. No endpoints or secrets are compiled in —
//! everything comes from the runtime api.json via `crate::config`.
//!
//! Kotlin talks to it through a single JSON-in/JSON-out C ABI function
//! (`cp_net_call`), so the wire format stays stable while ops are added.

use crate::config::ApiConfig;
use crate::crypto;
use base64::Engine;
use serde_json::{json, Value};
use std::collections::HashMap;
use std::io::Read;
use std::sync::{Mutex, OnceLock};
use std::time::Duration;

const K_API_TYPE: i64 = 30;
const K_API_VERSION: i64 = 695;
const K_DEFAULT_UA: &str = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 \
(KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36";
const K_ACCEPT_LANGUAGE: &str = "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7";

#[derive(Clone, Debug)]
struct Cookie {
    name: String,
    value: String,
    domain: String,
}

#[derive(Default)]
struct SessionState {
    imei: String,
    user_agent: String,
    language: String,
    cookies: Vec<Cookie>,
    secret_key: String,
    uid: String,
    login_info: Value,
    qr_version: String,
    qr_code: String,
    qr_image: String,
    qr_token: String,
    preferred_host: HashMap<String, usize>,
    snapshot_cursor: Option<String>,
    snapshot_cursor_other: Option<String>,
}

struct Client {
    cfg: ApiConfig,
    agent: ureq::Agent,
    session: SessionState,
}

static CLIENT: OnceLock<Mutex<Option<Client>>> = OnceLock::new();

fn client() -> &'static Mutex<Option<Client>> {
    CLIENT.get_or_init(|| Mutex::new(None))
}

fn cfg_value(cfg: &ApiConfig, key: &str) -> String {
    cfg.value(key)
}

fn compact(value: &Value) -> String {
    serde_json::to_string(value).unwrap_or_else(|_| "{}".into())
}

fn parse_maybe_json(text: &str) -> Value {
    let trimmed = text.trim();
    if (trimmed.starts_with('{') && trimmed.ends_with('}'))
        || (trimmed.starts_with('[') && trimmed.ends_with(']'))
    {
        serde_json::from_str(trimmed).unwrap_or_else(|_| Value::String(text.to_owned()))
    } else {
        Value::String(text.to_owned())
    }
}

fn pctEncode(text: &str) -> String {
    let mut out = String::new();
    for &b in text.as_bytes() {
        if b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.' | b'~') {
            out.push(b as char);
        } else {
            out.push_str(&format!("%{b:02X}"));
        }
    }
    out
}

fn form_body(pairs: &[(String, String)]) -> String {
    pairs
        .iter()
        .map(|(k, v)| format!("{}={}", pctEncode(k), pctEncode(v)))
        .collect::<Vec<_>>()
        .join("&")
}

impl Client {
    fn new(cfg: ApiConfig) -> Self {
        let agent = ureq::Agent::new_with_config(
            ureq::Agent::config_builder()
                .timeout_global(Some(Duration::from_secs(60)))
                .max_redirects(0)
                .build(),
        );
        Self {
            cfg,
            agent,
            session: SessionState::default(),
        }
    }

    fn url(&self, key: &str) -> String {
        cfg_value(&self.cfg, key)
    }

    fn cookie_header(&self, url: &str) -> String {
        let host = url.split("://").nth(1).unwrap_or(url).split('/').next().unwrap_or("");
        self.session
            .cookies
            .iter()
            .filter(|c| {
                c.domain.is_empty()
                    || host.eq_ignore_ascii_case(&c.domain)
                    || host.ends_with(&format!(".{}", c.domain.trim_start_matches('.')))
            })
            .map(|c| format!("{}={}", c.name, c.value))
            .collect::<Vec<_>>()
            .join("; ")
    }

    fn store_set_cookies(&mut self, headers: &ureq::http::HeaderMap, url: &str) {
        let host = url.split("://").nth(1).unwrap_or(url).split('/').next().unwrap_or("");
        for (name, value) in headers.iter() {
            if name.as_str().eq_ignore_ascii_case("set-cookie") {
                let raw = value.to_str().unwrap_or("");
                let first = raw.split(';').next().unwrap_or("").trim();
                if let Some((k, v)) = first.split_once('=') {
                    if k.eq_ignore_ascii_case("expires") || k.eq_ignore_ascii_case("max-age") {
                        continue;
                    }
                    let domain = raw
                        .split(';')
                        .find_map(|p| {
                            let p = p.trim();
                            p.strip_prefix("Domain=")
                                .or_else(|| p.strip_prefix("domain="))
                        })
                        .unwrap_or(host)
                        .trim()
                        .to_owned();
                    self.session.cookies.retain(|c| c.name != k);
                    self.session.cookies.push(Cookie {
                        name: k.to_owned(),
                        value: v.to_owned(),
                        domain,
                    });
                }
            }
        }
    }

    fn request(
        &mut self,
        method: &str,
        url: &str,
        headers: &[(String, String)],
        body: Option<&str>,
        timeout: Option<Duration>,
    ) -> Result<(u16, String, ureq::http::HeaderMap), String> {
        let agent = match timeout {
            Some(t) => ureq::Agent::new_with_config(
                ureq::Agent::config_builder()
                    .timeout_global(Some(t))
                    .max_redirects(0)
                    .build(),
            ),
            None => self.agent.clone(),
        };
        let cookie = self.cookie_header(url);
        let mut resp = if let Some(body) = body {
            let mut req = agent.post(url);
            for (k, v) in headers {
                req = req.header(k.as_str(), v.as_str());
            }
            if !cookie.is_empty() {
                req = req.header("Cookie", cookie);
            }
            req.send(body).map_err(|e| e.to_string())?
        } else {
            let mut req = if method.eq_ignore_ascii_case("HEAD") {
                agent.head(url)
            } else {
                agent.get(url)
            };
            for (k, v) in headers {
                req = req.header(k.as_str(), v.as_str());
            }
            if !cookie.is_empty() {
                req = req.header("Cookie", cookie);
            }
            req.call().map_err(|e| e.to_string())?
        };
        let status = resp.status().as_u16();
        let text = resp
            .body_mut()
            .with_config()
            .limit(10 * 1024 * 1024)
            .read_to_string()
            .map_err(|e| e.to_string())?;
        let hdrs = resp.headers().clone();
        self.store_set_cookies(&hdrs, url);
        Ok((status, text, hdrs))
    }

    fn id_headers(&self, referer: &str, navigate: bool) -> Vec<(String, String)> {
        vec![
            ("User-Agent".into(), self.session.user_agent.clone()),
            (
                "Accept".into(),
                if navigate {
                    "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8".into()
                } else {
                    "*/*".into()
                },
            ),
            ("Accept-Language".into(), K_ACCEPT_LANGUAGE.into()),
            (
                "sec-ch-ua".into(),
                "\"Chromium\";v=\"130\", \"Google Chrome\";v=\"130\", \"Not?A_Brand\";v=\"99\"".into(),
            ),
            ("sec-ch-ua-mobile".into(), "?0".into()),
            ("sec-ch-ua-platform".into(), "\"Windows\"".into()),
            (
                "sec-fetch-dest".into(),
                if navigate { "document" } else { "empty" }.into(),
            ),
            (
                "sec-fetch-mode".into(),
                if navigate { "navigate" } else { "cors" }.into(),
            ),
            ("sec-fetch-site".into(), "same-origin".into()),
            ("Referer".into(), referer.to_owned()),
        ]
    }

    fn api_headers(&self, post: bool, nretry: bool) -> Vec<(String, String)> {
        let mut h = vec![
            ("User-Agent".into(), self.session.user_agent.clone()),
            ("Accept".into(), "application/json, text/plain, */*".into()),
            ("Accept-Language".into(), K_ACCEPT_LANGUAGE.into()),
            ("Origin".into(), self.url("host.chat.bare")),
            ("Referer".into(), self.url("host.chat")),
        ];
        if post {
            h.push((
                "Content-Type".into(),
                "application/x-www-form-urlencoded".into(),
            ));
        }
        if nretry {
            h.push(("nretry".into(), "0".into()));
        }
        h
    }

    fn sign_key(&self, kind: &str, params: &[(String, String)]) -> String {
        // C++ uses QMap, which iterates keys in sorted order.
        let mut sorted: Vec<&(String, String)> = params.iter().collect();
        sorted.sort_by(|a, b| a.0.cmp(&b.0));
        let values: Vec<String> = sorted.iter().map(|p| p.1.clone()).collect();
        crypto::sign_key(kind, &values)
    }

    fn login_info(&mut self) -> Result<Value, String> {
        if self.session.imei.is_empty() {
            self.session.imei = crypto::generate_imei(&self.session.user_agent);
        }
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis() as i64;
        let zcid_ext = hex_random(16);
        let zcid_key = self.url("crypto.zcidKey");
        let (zcid, enc_key) =
            crypto::params_encryptor(K_API_TYPE, &self.session.imei, now, &zcid_ext, &zcid_key);
        let data = json!({
            "computer_name": "Web",
            "imei": self.session.imei,
            "language": if self.session.language.is_empty() { "vi" } else { &self.session.language },
            "ts": now,
        });
        let encrypted = crypto::encode_aes(&enc_key, compact(&data).as_bytes());
        let mut params = vec![
            ("zcid".to_owned(), zcid),
            ("zcid_ext".to_owned(), zcid_ext),
            ("enc_ver".to_owned(), "v2".into()),
            ("params".to_owned(), encrypted),
            ("type".to_owned(), K_API_TYPE.to_string()),
            ("client_version".to_owned(), K_API_VERSION.to_string()),
        ];
        let sign = self.sign_key("getlogininfo", &params);
        params.push(("signkey".into(), sign));
        params.push(("nretry".into(), "0".into()));
        let url = self.url("url.wpa.loginInfo");
        let query = form_body(&params);
        let full = format!("{}?{}", url, query);
        let (status, body, _) = self.request("GET", &full, &self.api_headers(false, false), None, None)?;
        if status != 200 {
            return Err(format!("login_http_{status}"));
        }
        let outer: Value = serde_json::from_str(&body).map_err(|_| "bad_login_json".to_owned())?;
        let plain = crypto::decode_aes(&enc_key, outer.get("data").and_then(Value::as_str).unwrap_or(""))
            .ok_or_else(|| "login_decode_failed".to_owned())?;
        let inner: Value = serde_json::from_slice(&plain).map_err(|_| "bad_login_inner".to_owned())?;
        let code = inner.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
        if code != 0 {
            return Err(format!(
                "login_error_{code}:{}",
                inner.get("error_message").and_then(Value::as_str).unwrap_or("")
            ));
        }
        let info = inner.get("data").cloned().unwrap_or(Value::Null);
        let secret = info.get("zpw_enk").and_then(Value::as_str).unwrap_or("").to_owned();
        if secret.is_empty() {
            return Err("no_zpw_enk".into());
        }
        self.session.secret_key = secret;
        self.session.uid = info
            .get("uid")
            .map(|v| match v {
                Value::String(s) => s.clone(),
                other => other.to_string(),
            })
            .unwrap_or_default();
        self.session.login_info = info.clone();
        Ok(info)
    }

    fn qr_start(&mut self) -> Result<Value, String> {
        let referer_pc = self.url("url.id.referer.pc");
        let referer_chat = self.url("url.id.referer.chat");
        let page_url = &referer_chat;
        let (_, html, _) = self.request(
            "GET",
            page_url,
            &self.id_headers(&self.url("host.chat"), true),
            None,
            None,
        )?;
        let version = extract_version(&html, "main-").ok_or_else(|| "version_not_found".to_owned())?;
        self.session.qr_version = version.clone();
        let continue_pc = self.url("url.zalo.pc");
        for (url, pairs) in [
            (
                self.url("url.id.loginInfo"),
                vec![
                    ("continue".to_owned(), continue_pc.clone()),
                    ("v".to_owned(), version.clone()),
                ],
            ),
            (
                self.url("url.id.verifyClient"),
                vec![
                    ("type".to_owned(), "device".into()),
                    ("continue".to_owned(), continue_pc.clone()),
                    ("v".to_owned(), version.clone()),
                ],
            ),
        ] {
            let body = form_body(&pairs);
            let mut headers = self.id_headers(&referer_pc, false);
            headers.push((
                "Content-Type".into(),
                "application/x-www-form-urlencoded".into(),
            ));
            self.request("POST", &url, &headers, Some(&body), None)?;
        }
        let pairs = vec![
            ("continue".to_owned(), continue_pc.clone()),
            ("v".to_owned(), version.clone()),
        ];
        let body = form_body(&pairs);
        let mut headers = self.id_headers(&referer_pc, false);
        headers.push((
            "Content-Type".into(),
            "application/x-www-form-urlencoded".into(),
        ));
        let (_, text, _) = self.request(
            "POST",
            &self.url("url.id.qr.generate"),
            &headers,
            Some(&body),
            None,
        )?;
        let root: Value = serde_json::from_str(&text).map_err(|_| "bad_qr_json".to_owned())?;
        let code = root.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
        if code != 0 {
            return Err(format!(
                "qr_generate_{code}:{}",
                root.get("error_message").and_then(Value::as_str).unwrap_or("")
            ));
        }
        let data = root.get("data").cloned().unwrap_or(Value::Null);
        let image = data.get("image").and_then(Value::as_str).unwrap_or("").to_owned();
        let token = data.get("token").and_then(Value::as_str).unwrap_or("").to_owned();
        let qr_code = data.get("code").and_then(Value::as_str).unwrap_or("").to_owned();
        self.session.qr_code = qr_code.clone();
        self.session.qr_token = token.clone();
        let image = if image.starts_with("data:") {
            image
        } else {
            format!("data:image/png;base64,{image}")
        };
        self.session.qr_image = image.clone();
        Ok(json!({ "image": image, "token": token, "code": qr_code, "version": version }))
    }

    fn qr_poll(&mut self, confirm: bool) -> Result<Value, String> {
        if self.session.qr_code.is_empty() {
            return Err("no_qr_code".into());
        }
        let mut pairs = vec![
            ("code".to_owned(), self.session.qr_code.clone()),
            ("continue".to_owned(), self.url("host.chat")),
            ("v".to_owned(), self.session.qr_version.clone()),
        ];
        if confirm {
            pairs.push(("gToken".into(), String::new()));
            pairs.push(("gAction".into(), "CONFIRM_QR".into()));
        }
        let body = form_body(&pairs);
        let mut headers = self.id_headers(&self.url("url.id.referer.chat"), false);
        headers.push((
            "Content-Type".into(),
            "application/x-www-form-urlencoded".into(),
        ));
        let url = if confirm {
            self.url("url.id.qr.waitingConfirm")
        } else {
            self.url("url.id.qr.waitingScan")
        };
        let (status, text, _) = self.request(
            "POST",
            &url,
            &headers,
            Some(&body),
            Some(Duration::from_secs(180)),
        )?;
        if status == 429 {
            return Ok(json!({ "pending": true, "error_code": 8 }));
        }
        let root: Value = serde_json::from_str(&text).unwrap_or(Value::Null);
        let ec = root.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
        if ec == 8 {
            return Ok(json!({ "pending": true, "error_code": 8 }));
        }
        if ec != 0 {
            return Ok(json!({ "error_code": ec, "error_message": root.get("error_message").cloned().unwrap_or(Value::Null) }));
        }
        let data = root.get("data").cloned().unwrap_or(Value::Null);
        let mut out = json!({ "ok": true, "error_code": 0 });
        if !confirm {
            out["display_name"] = data.get("display_name").cloned().unwrap_or(Value::Null);
            out["avatar"] = data.get("avatar").cloned().unwrap_or(Value::Null);
        }
        Ok(out)
    }

    fn qr_check(&mut self) -> Result<Value, String> {
        let url = self.url("url.id.checkSession");
        let (status, _, _) = self.request(
            "GET",
            &url,
            &self.id_headers(&self.url("url.id.referer.chat"), true),
            None,
            None,
        )?;
        if status >= 400 {
            return Err(format!("check_session_{status}"));
        }
        let cookies: Vec<Value> = self
            .session
            .cookies
            .iter()
            .map(|c| json!({ "name": c.name, "value": c.value, "domain": c.domain }))
            .collect();
        Ok(json!({ "ok": true, "cookies": cookies }))
    }

    fn hosts(&self, service: &str) -> Vec<String> {
        let map = self
            .session
            .login_info
            .get("zpw_service_map_v3")
            .and_then(Value::as_object);
        let mut out = Vec::new();
        if let Some(map) = map {
            let key = match service {
                "presence" => "profile",
                "friend_board" | "friendboard" | "alias" => {
                    if map.get("friend").is_some() { "friend" } else { "profile" }
                }
                "boards" => {
                    if map.get("board").is_some() { "board" } else { "board" }
                }
                "group_poll" => "group",
                other => other,
            };
            if service == "presence" {
                for host in self.url("presence.hosts").split('|') {
                    if !host.is_empty() && !out.contains(&host.to_owned()) {
                        out.push(host.to_owned());
                    }
                }
            }
            if let Some(arr) = map.get(key).and_then(Value::as_array) {
                for v in arr {
                    let h = v.as_str().unwrap_or("").to_owned();
                    if !h.is_empty() && !out.contains(&h) {
                        out.push(h);
                    }
                }
            }
        }
        if service == "boards" && out.is_empty() {
            out.push(self.url("host.board"));
        }
        if service == "group_cloud_message" {
            out.push(self.url("host.ttgroup"));
        }
        out
    }

    fn api_call(
        &mut self,
        service: &str,
        path: &str,
        post: bool,
        params: &Value,
        extra: &[(String, String)],
        nretry: bool,
    ) -> Result<Value, String> {
        if self.session.secret_key.is_empty() {
            return Err("not_logged_in".into());
        }
        let hosts = self.hosts(service);
        if hosts.is_empty() {
            return Err(format!("no_host_for_{service}"));
        }
        let first = *self.session.preferred_host.get(service).unwrap_or(&0);
        let compact_params = compact(params);
        let encrypted = crypto::encode_aes(&self.session.secret_key, compact_params.as_bytes());
        let params_in_query = !post || extra.iter().any(|(k, v)| k == "__params_in_query" && v == "1");
        for attempt in 0..hosts.len().max(2) {
            let idx = (first + attempt) % hosts.len();
            let base = &hosts[idx];
            let mut query: Vec<(String, String)> = extra
                .iter()
                .filter(|(k, _)| !k.starts_with("__"))
                .cloned()
                .collect();
            if params_in_query && (post || !params.as_object().map(|o| o.is_empty()).unwrap_or(true)) {
                query.push(("params".into(), encrypted.clone()));
            }
            let full = if query.is_empty() {
                format!("{}{}", base.trim_end_matches('/'), path)
            } else {
                format!("{}{}?{}", base.trim_end_matches('/'), path, form_body(&query))
            };
            let body = if !params_in_query {
                Some(form_body(&[("params".into(), encrypted.clone())]))
            } else {
                None
            };
            let (status, text, _) = self.request(
                if post { "POST" } else { "GET" },
                &full,
                &self.api_headers(post, nretry),
                body.as_deref(),
                None,
            )?;
            let transient = status == 404 || status == 429 || status >= 500;
            if transient && attempt + 1 < hosts.len().max(2) {
                continue;
            }
            if status != 200 {
                return Err(format!("api_http_{status}"));
            }
            self.session.preferred_host.insert(service.to_owned(), idx);
            let outer: Value = serde_json::from_str(&text).unwrap_or(Value::Null);
            let outer_code = outer.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
            if outer_code != 0 {
                return Err(format!(
                    "api_error_{outer_code}:{}",
                    outer.get("error_message").and_then(Value::as_str).unwrap_or("")
                ));
            }
            let raw = outer.get("data").cloned().unwrap_or(Value::Null);
            if let Some(encoded) = raw.as_str() {
                let plain = crypto::decode_aes(&self.session.secret_key, encoded)
                    .ok_or_else(|| "decrypt_failed".to_owned())?;
                let inner: Value = serde_json::from_slice(&plain)
                    .map_err(|_| "bad_inner_json".to_owned())?;
                let code = inner.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
                if code != 0 {
                    return Err(format!(
                        "inner_error_{code}:{}",
                        inner.get("error_message").and_then(Value::as_str).unwrap_or("")
                    ));
                }
                return Ok(parse_maybe_json(
                    inner.get("data").and_then(Value::as_str).unwrap_or("{}"),
                ));
            }
            return Ok(raw);
        }
        Err("all_hosts_failed".into())
    }

    // ----- high-level data ops (normalized JSON for the Kotlin layer) -----

    /// Build the conversation list the same way Sen PC does: friends + groups
    /// + pinned flags + the last-message snapshot, then normalize everything.
    fn get_conversations(&mut self, max_threads: usize) -> Result<Value, String> {
        let imei = self.session.imei.clone();
        let friends_route = self.cfg.route("social.friend.getfriends");
        let groups_route = self.cfg.route("group.getlg.v4");
        let pinned_route = self.cfg.route("pinconvers.list");
        let snapshot_route = self.cfg.route("preloadconvers.get-last-msgs");

        let friends = self.api_call(
            "profile", &friends_route, false,
            &json!({"incInvalid":1, "page":1, "count":20000, "avatar_size":120, "actiontime":0, "imei":imei}),
            &[], false,
        ).unwrap_or(json!({}));
        let groups = self.api_call("group_poll", &groups_route, false, &json!({}), &[], false)
            .unwrap_or(json!({}));
        let pinned = self.api_call("conversation", &pinned_route, false, &json!({"imei":imei}), &[], false)
            .unwrap_or(json!({}));

        let mut by_id: HashMap<String, Value> = HashMap::new();
        let friend_items = array_field(&friends, &["friends", "data", "items"]);
        for u in friend_items {
            let id = id_str(&u.get("userId").cloned().or_else(|| u.get("uid").cloned()).unwrap_or(Value::Null));
            if id.is_empty() { continue; }
            let name = pick_string(&u, &["displayName", "dName", "name", "zn", "fullName"]);
            by_id.insert(id.clone(), normalized_conversation(&id, &name, false, &str_field(&u, "avatar"), 0));
        }
        let group_map = groups.get("gridVerMap").cloned().unwrap_or(groups.get("data").cloned().unwrap_or(Value::Null));
        if let Some(map) = group_map.as_object() {
            for id in map.keys() {
                if id.is_empty() { continue; }
                by_id.insert(id.clone(), normalized_conversation(id, id, true, "", 0));
            }
        }
        let mut pinned_ids: Vec<String> = Vec::new();
        for v in array_field(&pinned, &["conversations", "data", "items"]) {
            if let Some(s) = v.as_str() {
                if s.len() > 1 {
                    pinned_ids.push(s[1..].to_owned());
                }
            }
        }
        for id in &pinned_ids {
            if let Some(c) = by_id.get_mut(id) {
                c["pinned"] = json!(true);
            }
        }

        // Last-message snapshot. Only up to 25 threads, with the mandatory
        // `_0` (direct) / `_1` (group) suffix.
        let mut ids: Vec<String> = by_id.keys().cloned().collect();
        ids.sort();
        ids.truncate(max_threads.min(25));
        let mut map = serde_json::Map::new();
        for id in &ids {
            let group = by_id.get(id).and_then(|c| c.get("isGroup")).and_then(Value::as_bool).unwrap_or(false);
            map.insert(format!("{}_{}", id, if group { 1 } else { 0 }), json!("1"));
        }
        if !map.is_empty() {
            let mut params = json!({"threadIdLocalMsgId": Value::Object(map), "imei": self.session.imei});
            if let Some(cursor) = self.session.snapshot_cursor.clone() { params["lastActionId"] = json!(cursor); }
            if let Some(cursor) = self.session.snapshot_cursor_other.clone() { params["lastActionIdOther"] = json!(cursor); }
            if let Ok(snap) = self.api_call("conversation", &snapshot_route, false, &params, &[], false) {
                let root = if snap.get("data").map(|v| v.is_object()).unwrap_or(false) { snap.get("data").cloned().unwrap_or(snap) } else { snap };
                for (key, value) in [("lastActionId", 0), ("lastActionIdOther", 1)] {
                    let text = str_field(&root, key);
                    if !text.is_empty() {
                        if key == "lastActionId" { self.session.snapshot_cursor = Some(text); }
                        else { self.session.snapshot_cursor_other = Some(text); }
                    }
                    let _ = value;
                }
                for (is_group, key) in [(false, "msgs"), (false, "pageMsgs"), (true, "groupMsgs")] {
                    for raw in array_field(&root, &[key]) {
                        let msg = normalize_message(&raw, is_group, &self.session.uid);
                        let thread = str_field(&msg, "threadId");
                        if thread.is_empty() { continue; }
                        if !by_id.contains_key(&thread) {
                            by_id.insert(thread.clone(), normalized_conversation(&thread, &thread, is_group, "", 0));
                        }
                        if let Some(c) = by_id.get_mut(&thread) {
                            let ts = num_field(&msg, "ts");
                            if ts >= num_field(c, "time") {
                                c["preview"] = msg.get("text").cloned().unwrap_or(json!(""));
                                c["time"] = json!(ts);
                                c["unreadCount"] = json!(0);
                            }
                        }
                    }
                }
            }
        }
        let mut out: Vec<Value> = by_id.into_values().collect();
        out.sort_by(|a, b| num_field(b, "time").cmp(&num_field(a, "time")));
        Ok(json!(out))
    }

    fn get_messages(
        &mut self, thread_id: &str, is_group: bool, before: &str, count: i64, my_cloud: bool,
    ) -> Result<Value, String> {
        if thread_id.is_empty() { return Err("empty_thread".into()); }
        let use_old = before.starts_with("9223372036854775808");
        let route = self.cfg.route(if use_old { "cm.getoldv2" } else { "cm.getrecentv2" });
        let cursor = if before.is_empty() || before == "0" {
            if use_old { "9223372036854775808".to_owned() } else { "0".to_owned() }
        } else { before.to_owned() };
        let src = if !use_old && (before.is_empty() || before == "0") { 1 } else { 3 };
        let mut params = json!({
            "groupId": thread_id, "globalMsgId": cursor, "count": count,
            "msgIds": [], "imei": self.session.imei, "src": src,
        });
        if my_cloud { params["isOA"] = json!(1); }
        let data = match self.api_call("group_cloud_message", &route, false, &params, &[], false) {
            Ok(v) => v,
            Err(e) if e.contains("-69") => return Ok(json!({"messages": [], "hasMore": false})),
            Err(e) => {
                let history = self.cfg.route("group.history");
                self.api_call("group", &history, false,
                    &json!({"grid": thread_id, "count": count}), &[], false)?
            }
        };
        let root = if data.get("data").map(|v| v.is_object()).unwrap_or(false) { data.get("data").cloned().unwrap_or(data.clone()) } else { data.clone() };
        let mut raws: Vec<Value> = Vec::new();
        for key in ["groupMsgs", "msgs", "messages", "data"] {
            for v in array_field(&root, &[key]) { raws.push(v); }
        }
        let mut messages: Vec<Value> = raws.iter()
            .map(|raw| normalize_message(raw, is_group, &self.session.uid))
            .collect();
        messages.sort_by(|a, b| num_field(a, "ts").cmp(&num_field(b, "ts")));
        let last = messages.last().and_then(|m| m.get("id")).and_then(Value::as_str).unwrap_or("").to_owned();
        Ok(json!({
            "messages": messages,
            "hasMore": root.get("hasMore").and_then(Value::as_bool).unwrap_or(false),
            "isOld": root.get("isOld").and_then(Value::as_bool).unwrap_or(use_old),
            "lastMsgId": last,
        }))
    }

    fn send_text(&mut self, thread_id: &str, is_group: bool, text: &str) -> Result<Value, String> {
        if text.trim().is_empty() { return Err("empty_message".into()); }
        let client_id = now_ms();
        let (service, route, mut params) = if is_group {
            ("group", self.cfg.route("group.sendmsg"),
             json!({"message": text, "clientId": client_id, "ttl": 0, "visibility": 0, "grid": thread_id}))
        } else {
            ("chat", self.cfg.route("message.sms"),
             json!({"message": text, "clientId": client_id, "ttl": 0, "imei": self.session.imei, "toid": thread_id}))
        };
        let _ = &mut params;
        let result = self.api_call(service, &route, true, &params, &[], true)?;
        Ok(json!({"clientId": client_id, "result": result}))
    }

    fn seen(&mut self, thread_id: &str, is_group: bool, msgs: &[Value]) -> Result<Value, String> {
        let prefix = if is_group { "group" } else { "message" };
        let route = self.cfg.route(&format!("{prefix}.seenv2"));
        let mut entries = Vec::new();
        for m in msgs {
            entries.push(json!({
                "cmi": str_field(m, "cliMsgId"), "gmi": str_field(m, "id"),
                "si": str_field(m, "sender"), "di": str_field(m, "threadId"),
                "mt": num_field(m, "msgType"), "st": 0, "at": 0, "cmd": 0,
                "ts": num_field(m, "ts"),
            }));
        }
        let mut data = json!({"data": entries});
        if is_group { data["grid"] = json!(thread_id); } else { data["senderId"] = json!(thread_id); }
        self.api_call(prefix, &route, true, &json!({"msgInfos": compact(&data)}), &[], true)
    }

    fn reaction(&mut self, thread_id: &str, is_group: bool, msg: &Value, icon: &str, rtype: i64) -> Result<Value, String> {
        let prefix = if is_group { "group" } else { "message" };
        let route = self.cfg.route(&format!("{prefix}.reaction"));
        let inner = json!({
            "rMsg": [{"gMsgID": str_field(msg, "id"), "cMsgID": str_field(msg, "cliMsgId"), "msgType": num_field(msg, "msgType")}],
            "rIcon": icon, "rType": rtype, "source": 6,
        });
        let mut params = json!({
            "react_list": [{"message": compact(&inner), "clientId": now_ms()}],
        });
        if is_group { params["grid"] = json!(thread_id); } else { params["toid"] = json!(thread_id); params["imei"] = json!(self.session.imei); }
        self.api_call("reaction", &route, true, &params, &[], true)
    }

    fn undo(&mut self, thread_id: &str, is_group: bool, msg: &Value) -> Result<Value, String> {
        let prefix = if is_group { "group" } else { "message" };
        let route = self.cfg.route(if is_group { "group.undomsg" } else { "message.undo" });
        let mut params = json!({
            "msgId": str_field(msg, "id"), "clientId": now_ms(),
            "cliMsgIdUndo": str_field(msg, "cliMsgId"), "visibility": 0,
        });
        if is_group { params["grid"] = json!(thread_id); } else { params["toid"] = json!(thread_id); params["imei"] = json!(self.session.imei); }
        self.api_call(prefix, &route, true, &params, &[], true)
    }

    fn delete_msg(&mut self, thread_id: &str, is_group: bool, msg: &Value, only_me: bool) -> Result<Value, String> {
        let prefix = if is_group { "group" } else { "message" };
        let route = self.cfg.route(&format!("{prefix}.deletemsg"));
        let owner = {
            let from = str_field(msg, "sender");
            if from.is_empty() || from == "0" { self.session.uid.clone() } else { from }
        };
        let item = json!({
            "cliMsgId": str_field(msg, "cliMsgId"), "globalMsgId": str_field(msg, "id"),
            "ownerId": owner, "destId": str_field(msg, "threadId"),
        });
        let mut params = json!({"cliMsgId": now_ms(), "msgs": [item], "onlyMe": if only_me { 1 } else { 0 }});
        if is_group { params["grid"] = json!(thread_id); } else { params["toid"] = json!(thread_id); params["imei"] = json!(self.session.imei); }
        self.api_call(prefix, &route, true, &params, &[], true)
    }

    fn set_unread(&mut self, thread_id: &str, is_group: bool, unread: bool) -> Result<Value, String> {
        let route = self.cfg.route(if unread { "conv.addUnreadMark" } else { "conv.removeUnreadMark" });
        let inner = if is_group {
            json!({"convsGroup": [thread_id], "imei": self.session.imei})
        } else {
            json!({"convsUser": [thread_id], "imei": self.session.imei})
        };
        self.api_call("conversation", &route, true, &json!({"param": compact(&inner)}), &[], true)
    }

    fn get_contacts(&mut self, category: &str) -> Result<Value, String> {
        let imei = self.session.imei.clone();
        let route = self.cfg.route("social.friend.getfriends");
        let friends = self.api_call("profile", &route, false,
            &json!({"incInvalid":1, "page":1, "count":20000, "avatar_size":120, "actiontime":0, "imei":imei}), &[], false)
            .unwrap_or(json!({}));
        let mut out = Vec::new();
        for u in array_field(&friends, &["friends", "data", "items"]) {
            let id = id_str(&u.get("userId").cloned().or_else(|| u.get("uid").cloned()).unwrap_or(Value::Null));
            if id.is_empty() { continue; }
            let name = pick_string(&u, &["displayName", "dName", "name", "zn", "fullName"]);
            out.push(json!({
                "id": id, "name": name, "initials": initials(&name),
                "avatarUrl": str_field(&u, "avatar"), "online": false,
                "category": "friends", "count": 0,
            }));
        }
        if category == "groups" || category == "all" {
            let groups_route = self.cfg.route("group.getlg.v4");
            if let Ok(groups) = self.api_call("group_poll", &groups_route, false, &json!({}), &[], false) {
                let map = groups.get("gridVerMap").cloned().unwrap_or(groups);
                if let Some(obj) = map.as_object() {
                    for id in obj.keys() {
                        out.push(json!({
                            "id": id, "name": id, "initials": initials(id), "avatarUrl": "",
                            "online": false, "category": "groups", "count": 0,
                        }));
                    }
                }
            }
        }
        Ok(json!(out))
    }

    fn get_cloud(&mut self) -> Result<Value, String> {
        let cloud_id = self.session.login_info.get("send2me_id").and_then(Value::as_str)
            .or_else(|| self.session.login_info.get("send2meId").and_then(Value::as_str))
            .unwrap_or("").to_owned();
        let result = self.get_messages(&cloud_id, false, "", 100, true)?;
        let mut items = Vec::new();
        for msg in result.get("messages").and_then(Value::as_array).cloned().unwrap_or_default() {
            let content = msg.get("content").cloned().unwrap_or(Value::Null);
            let text = pick_string(&content, &["title", "fileName", "name", "msg"]);
            if text.is_empty() { continue; }
            let href = pick_string(&content, &["href", "normalUrl", "hdUrl", "url"]);
            let kind = if href.ends_with(".pdf") || href.contains("docx") { "document" }
                else if href.ends_with(".jpg") || href.ends_with(".png") || href.ends_with(".jpeg") { "media" }
                else { "link" };
            items.push(json!({
                "id": str_field(&msg, "id"), "title": text,
                "meta": str_field(&msg, "senderName"), "size": "", "kind": kind, "url": href,
            }));
        }
        Ok(json!(items))
    }

    fn get_profile(&mut self) -> Result<Value, String> {
        let route = self.cfg.route("social.profile.me-v2");
        let data = self.api_call("profile", &route, false,
            &json!({"imei": self.session.imei}), &[], false)?;
        let root = if data.get("data").map(|v| v.is_object()).unwrap_or(false) { data.get("data").cloned().unwrap_or(data.clone()) } else { data };
        Ok(json!({
            "uid": self.session.uid,
            "name": pick_string(&root, &["displayName", "dName", "name", "zn"]),
            "avatarUrl": pick_string(&root, &["avatar", "avt"]),
            "phone": str_field(&root, "phoneNumber"),
        }))
    }
}

fn now_ms() -> i64 {
    use std::time::{SystemTime, UNIX_EPOCH};
    SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_millis() as i64
}

fn str_field(v: &Value, key: &str) -> String {
    match v.get(key) {
        Some(Value::String(s)) => s.clone(),
        Some(Value::Number(n)) => n.to_string(),
        _ => String::new(),
    }
}

fn num_field(v: &Value, key: &str) -> i64 {
    match v.get(key) {
        Some(Value::Number(n)) => n.as_i64().unwrap_or(0),
        Some(Value::String(s)) => s.parse().unwrap_or(0),
        _ => 0,
    }
}

fn pick_string(v: &Value, keys: &[&str]) -> String {
    for key in keys {
        let s = str_field(v, key);
        if !s.is_empty() { return s; }
    }
    String::new()
}

fn id_str(v: &Value) -> String {
    match v {
        Value::String(s) => s.clone(),
        Value::Number(n) => n.to_string(),
        Value::Object(o) => o.get("uid").or_else(|| o.get("userId"))
            .map(id_str).unwrap_or_default(),
        _ => String::new(),
    }
}

fn array_field(v: &Value, keys: &[&str]) -> Vec<Value> {
    for key in keys {
        if let Some(arr) = v.get(key).and_then(Value::as_array) { return arr.clone(); }
    }
    if let Some(arr) = v.as_array() { return arr.clone(); }
    Vec::new()
}

fn initials(name: &str) -> String {
    let mut out = String::new();
    for word in name.split_whitespace().take(2) {
        if let Some(c) = word.chars().next() { out.push(c.to_ascii_uppercase()); }
    }
    if out.is_empty() { "?".into() } else { out }
}

fn normalized_conversation(id: &str, title: &str, is_group: bool, avatar: &str, members: i64) -> Value {
    let name = if title.is_empty() { id } else { title };
    json!({
        "id": id, "title": name, "preview": "", "time": 0,
        "pinned": false, "muted": false, "tag": null,
        "unread": false, "unreadCount": 0, "online": false, "draft": false,
        "focused": true, "isGroup": is_group, "avatarUrl": avatar,
        "memberCount": members,
    })
}

fn normalize_message(raw: &Value, is_group: bool, my_uid: &str) -> Value {
    let sender = id_str(&raw.get("uidFrom").unwrap_or(&Value::Null));
    let dest = id_str(&raw.get("idTo").unwrap_or(&Value::Null));
    let mine = sender == "0" || (!my_uid.is_empty() && sender == my_uid);
    let thread = if is_group { dest } else if mine { dest } else { sender.clone() };
    let content = raw.get("content").cloned().unwrap_or(Value::Null);
    let msg_type = num_field(raw, "msgType");
    let (kind, text, image_url) = message_content(&content, msg_type);
    let reactions = array_field(raw, &["reactList", "reacts"])
        .iter().map(|r| str_field(r, "rIcon")).filter(|s| !s.is_empty()).collect::<Vec<_>>();
    json!({
        "id": pick_string(raw, &["msgId", "globalMsgId", "gmi"]),
        "cliMsgId": pick_string(raw, &["cliMsgId", "cmi"]),
        "threadId": thread, "isGroup": is_group, "sender": sender,
        "senderName": pick_string(raw, &["dName", "senderName"]),
        "mine": mine, "ts": num_field(raw, "ts"),
        "msgType": msg_type, "kind": kind, "text": text, "imageUrl": image_url,
        "reactions": reactions, "seen": raw.get("seen").and_then(Value::as_bool).unwrap_or(false),
        "content": content, "raw": raw.clone(),
    })
}

fn message_content(content: &Value, msg_type: i64) -> (String, String, Option<String>) {
    if let Some(text) = content.as_str() {
        let trimmed = text.trim();
        if trimmed.starts_with('{') || trimmed.starts_with('[') {
            return message_content(&parse_maybe_json(trimmed), msg_type);
        }
        return ("text".into(), text.to_owned(), None);
    }
    if let Some(obj) = content.as_object() {
        let href = pick_string(content, &["href", "normalUrl", "hdUrl", "url", "normal"]);
        if !href.is_empty() {
            let kind = if msg_type == 3 || obj.contains_key("photo") || href.contains("photo") { "image" }
                else if href.ends_with(".mp4") { "video" } else { "file" };
            return (kind.into(), pick_string(content, &["title", "fileName", "caption"]), Some(href));
        }
        if obj.contains_key("stickerId") || str_field(content, "type").contains("sticker") {
            return ("sticker".into(), "[Sticker]".into(), None);
        }
        let text = pick_string(content, &["msg", "text", "title", "description", "content"]);
        return ("text".into(), text, None);
    }
    ("text".into(), String::new(), None)
}

fn hex_random(len: usize) -> String {
    use std::time::{SystemTime, UNIX_EPOCH};
    let mut seed = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_nanos() as u64;
    let mut out = String::new();
    for _ in 0..len {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        out.push(b"0123456789abcdef"[(seed & 15) as usize] as char);
    }
    out
}

fn extract_version(html: &str, needle: &str) -> Option<String> {
    let at = html.find(needle)? + needle.len();
    let tail = &html[at..];
    let end = tail
        .find(|c: char| !(c.is_ascii_digit() || c == '.'))
        .unwrap_or(tail.len());
    let v = &tail[..end];
    if v.is_empty() { None } else { Some(v.to_owned()) }
}

fn ok(value: Value) -> String {
    json!({ "ok": true, "value": value }).to_string()
}

fn err(message: &str) -> String {
    json!({ "ok": false, "error": message }).to_string()
}

/// Universal JSON dispatcher used by the Android JNI bridge.
pub fn call(input: &str) -> String {
    let req: Value = match serde_json::from_str(input) {
        Ok(v) => v,
        Err(_) => return err("bad_json"),
    };
    let op = req.get("op").and_then(Value::as_str).unwrap_or("");
    let guard = client();
    let mut locked = match guard.lock() {
        Ok(l) => l,
        Err(_) => return err("lock_failed"),
    };
    match op {
        "init" => {
            let cfg_json = req.get("config").and_then(Value::as_str).unwrap_or("{}");
            let cfg = match ApiConfig::from_json(cfg_json, None) {
                Ok(c) => c,
                Err(e) => return err(&format!("config_{e}")),
            };
            let mut c = Client::new(cfg);
            c.session.imei = req.get("imei").and_then(Value::as_str).unwrap_or("").to_owned();
            c.session.user_agent = req.get("userAgent").and_then(Value::as_str).unwrap_or(K_DEFAULT_UA).to_owned();
            c.session.language = req.get("language").and_then(Value::as_str).unwrap_or("vi").to_owned();
            if let Some(cookies) = req.get("cookies").and_then(Value::as_array) {
                for v in cookies {
                    let name = v.get("name").and_then(Value::as_str).unwrap_or("");
                    let value = v.get("value").and_then(Value::as_str).unwrap_or("");
                    if !name.is_empty() {
                        c.session.cookies.push(Cookie {
                            name: name.into(),
                            value: value.into(),
                            domain: v.get("domain").and_then(Value::as_str).unwrap_or(".chat.zalo.me").into(),
                        });
                    }
                }
            }
            *locked = Some(c);
            ok(json!({ "initialized": true }))
        }
        "state" => {
            let c = match locked.as_ref() { Some(c) => c, None => return ok(json!({ "loggedIn": false })) };
            ok(json!({
                "loggedIn": !c.session.secret_key.is_empty(),
                "uid": c.session.uid,
                "imei": c.session.imei,
                "cookies": c.session.cookies.len(),
            }))
        }
        "login" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.login_info() {
                Ok(info) => ok(json!({ "uid": c.session.uid, "info": info })),
                Err(e) => err(&e),
            }
        }
        "qrStart" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.qr_start() { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "qrScan" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.qr_poll(false) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "qrConfirm" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.qr_poll(true) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "qrCheck" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.qr_check() { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "api" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let service = req.get("service").and_then(Value::as_str).unwrap_or("chat");
            let route = req.get("route").and_then(Value::as_str).unwrap_or("");
            let path = if route.starts_with('/') { route.to_owned() } else { c.cfg.route(route) };
            let method = req.get("method").and_then(Value::as_str).unwrap_or("GET");
            let params = req.get("params").cloned().unwrap_or(json!({}));
            let extra: Vec<(String, String)> = req
                .get("query")
                .and_then(Value::as_object)
                .map(|m| {
                    m.iter()
                        .map(|(k, v)| {
                            (k.clone(), match v {
                                Value::String(s) => s.clone(),
                                other => other.to_string(),
                            })
                        })
                        .collect()
                })
                .unwrap_or_default();
            let nretry = req.get("nretry").and_then(Value::as_bool).unwrap_or(false)
                || matches!(params.get("nretry"), Some(Value::Bool(true)));
            match c.api_call(service, &path, method.eq_ignore_ascii_case("POST"), &params, &extra, nretry) {
                Ok(v) => ok(v),
                Err(e) => err(&e),
            }
        }
        "getConversations" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let max = req.get("limit").and_then(Value::as_u64).unwrap_or(25) as usize;
            match c.get_conversations(max) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "getMessages" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let before = str_field(&req, "before");
            let count = req.get("count").and_then(Value::as_i64).unwrap_or(50);
            let cloud = req.get("myCloud").and_then(Value::as_bool).unwrap_or(false);
            match c.get_messages(&thread, group, &before, count, cloud) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "sendText" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let text = str_field(&req, "text");
            match c.send_text(&thread, group, &text) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "markSeen" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let msgs = req.get("messages").and_then(Value::as_array).cloned().unwrap_or_default();
            match c.seen(&thread, group, &msgs) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "react" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let msg = req.get("message").cloned().unwrap_or(Value::Null);
            let icon = str_field(&req, "icon");
            let rtype = req.get("rType").and_then(Value::as_i64).unwrap_or(1);
            match c.reaction(&thread, group, &msg, &icon, rtype) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "recall" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let msg = req.get("message").cloned().unwrap_or(Value::Null);
            match c.undo(&thread, group, &msg) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "deleteMessage" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let msg = req.get("message").cloned().unwrap_or(Value::Null);
            let only_me = req.get("onlyMe").and_then(Value::as_bool).unwrap_or(true);
            match c.delete_msg(&thread, group, &msg, only_me) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "setUnread" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let thread = str_field(&req, "threadId");
            let group = req.get("isGroup").and_then(Value::as_bool).unwrap_or(false);
            let unread = req.get("unread").and_then(Value::as_bool).unwrap_or(true);
            match c.set_unread(&thread, group, unread) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "getContacts" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            let category = str_field(&req, "category");
            match c.get_contacts(&category) { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "getCloud" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.get_cloud() { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "getProfile" => {
            let c = match locked.as_mut() { Some(c) => c, None => return err("not_initialized") };
            match c.get_profile() { Ok(v) => ok(v), Err(e) => err(&e) }
        }
        "logout" => {
            if let Some(c) = locked.as_mut() {
                c.session = SessionState::default();
            }
            ok(json!({ "loggedOut": true }))
        }
        _ => err(&format!("unknown_op_{op}")),
    }
}
