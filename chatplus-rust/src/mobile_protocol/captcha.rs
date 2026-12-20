//! Slide-captcha solver for Zalo login precheck (error_code 2060).
//! Byte-exact port of `ZolaLogin.swift:2539-2720`. No new crypto deps — `png`
//! decodes the two data-URL images and the offset scorer mirrors Swift's
//! gradient heuristic.

use crate::mobile_protocol::http::{native_user_agent, url_encode, HttpClient};
use base64::Engine;
use serde_json::{json, Value};
use std::io::Cursor;

const DEFAULT_CAPTCHA_HOST: &str = "https://zmcaptcha.zaloapp.com";
const ACCEPT: &str = "application/json, text/javascript, */*; q=0.01";
const XHR: &str = "XMLHttpRequest";

/// Decode a `data:<mime>;base64,<payload>` URL to raw bytes.
fn decode_data_url(s: &str) -> Result<Vec<u8>, String> {
    let payload = s.split(',').nth(1).ok_or_else(|| "bad data URL".to_string())?;
    base64::engine::general_purpose::STANDARD
        .decode(payload.trim())
        .map_err(|e| format!("bad data URL base64: {e}"))
}

struct Rgba {
    w: usize,
    h: usize,
    data: Vec<u8>,
}

fn decode_png(bytes: &[u8]) -> Result<Rgba, String> {
    let decoder = png::Decoder::new(Cursor::new(bytes));
    let mut reader = decoder
        .read_info()
        .map_err(|e| format!("png read_info: {e}"))?;
    let mut buf = vec![0u8; reader.output_buffer_size()];
    let info = reader
        .next_frame(&mut buf)
        .map_err(|e| format!("png next_frame: {e}"))?;
    let samples = match info.color_type {
        png::ColorType::Rgba => 4,
        png::ColorType::Rgb => 3,
        png::ColorType::GrayscaleAlpha => 2,
        png::ColorType::Grayscale => 1,
        png::ColorType::Indexed => return Err("indexed PNG not supported".into()),
    };
    let w = info.width as usize;
    let h = info.height as usize;
    // Normalize to RGBA8; the captcha images from Zalo are 8-bit RGBA, but
    // handle other sample counts defensively.
    let mut rgba = Vec::with_capacity(w * h * 4);
    for px in buf[..info.buffer_size()].chunks(samples) {
        let (r, g, b, a) = match samples {
            4 => (px[0], px[1], px[2], px[3]),
            3 => (px[0], px[1], px[2], 255),
            2 => (px[0], px[0], px[0], px[1]),
            _ => (px[0], px[0], px[0], 255),
        };
        rgba.extend_from_slice(&[r, g, b, a]);
    }
    Ok(Rgba { w, h, data: rgba })
}

impl Rgba {
    fn pixel(&self, x: usize, y: usize) -> [u8; 4] {
        let i = (y * self.w + x) * 4;
        [self.data[i], self.data[i + 1], self.data[i + 2], self.data[i + 3]]
    }
}

/// Solve the slide offset: pick the `left` whose border pixels best match the
/// background's colour gradients (ZolaLogin.swift:2590-2635).
pub fn solve_slide_captcha_left_offset(bg_png: &[u8], slice_png: &[u8], top: i64) -> Option<usize> {
    let bg = decode_png(bg_png).ok()?;
    let sl = decode_png(slice_png).ok()?;
    if bg.w <= sl.w + 20 || sl.w < 16 || sl.h < 16 {
        return None;
    }
    let top = top.max(0) as usize;

    // Border points of the slice: alpha>128 with a neighbour alpha<64.
    // Swift iterates 1..(h-1) / 1..(w-1) — skip the outer 1px ring so edge
    // pixels (whose missing neighbours are treated as transparent) aren't
    // counted as border points.
    let mut border: Vec<(usize, usize)> = Vec::new();
    if sl.h < 3 || sl.w < 3 {
        return None;
    }
    for y in 1..sl.h - 1 {
        for x in 1..sl.w - 1 {
            let a = sl.pixel(x, y)[3];
            if a <= 128 {
                continue;
            }
            let a_l = sl.pixel(x - 1, y)[3];
            let a_r = sl.pixel(x + 1, y)[3];
            let a_u = sl.pixel(x, y - 1)[3];
            let a_d = sl.pixel(x, y + 1)[3];
            if a_l < 64 || a_r < 64 || a_u < 64 || a_d < 64 {
                border.push((x, y));
            }
        }
    }
    if border.is_empty() {
        return None;
    }

    let diff = |a: [u8; 4], b: [u8; 4]| -> i32 {
        (a[0] as i32 - b[0] as i32).abs()
            + (a[1] as i32 - b[1] as i32).abs()
            + (a[2] as i32 - b[2] as i32).abs()
    };

    let max_left = bg.w.saturating_sub(sl.w + 5);
    if max_left < 15 {
        return None;
    }
    let mut best: Option<(i32, usize)> = None;
    for left in 15..=max_left {
        let mut score: i32 = 0;
        for &(x, y) in &border {
            let bx = left + x;
            let by = top + y;
            if bx < 2 || by < 2 || bx >= bg.w - 2 || by >= bg.h - 2 {
                continue;
            }
            let cur = bg.pixel(bx, by);
            score += diff(cur, bg.pixel(bx - 2, by));
            score += diff(cur, bg.pixel(bx, by - 2));
        }
        if score > 0 && best.map(|b| score > b.0).unwrap_or(true) {
            best = Some((score, left));
        }
    }
    best.map(|b| b.1)
}

/// Extract the captcha `session` from the precheck response or the secure URL
/// query string (`ZolaLogin.swift:2539-2553`).
pub fn extract_captcha_session(env: &Value, secure_url: &str) -> String {
    let data = env.get("data").unwrap_or(&Value::Null);
    for key in ["sessionToken", "session_token", "sessionId", "session_id"] {
        if let Some(s) = data.get(key).and_then(Value::as_str) {
            let t = s.trim();
            if !t.is_empty() {
                return t.to_string();
            }
        }
    }
    if let Some(pos) = secure_url.find("session=") {
        let rest = &secure_url[pos + 8..];
        let val: String = rest
            .split(|c| c == '&' || c == '#')
            .next()
            .unwrap_or_default()
            .to_string();
        if !val.is_empty() {
            return form_decode(&val);
        }
    }
    String::new()
}

/// A slide-captcha puzzle fetched from Zalo, ready to show to a human.
#[derive(Clone, Debug)]
pub struct CaptchaChallenge {
    pub session: String,
    pub secure_url: String,
    pub host: String,
    pub enc_session: String,
    pub bg: String,
    pub slice: String,
    pub top: i64,
    pub set_cookie: String,
    pub bg_width: i64,
}

impl CaptchaChallenge {
    /// Slider range Swift uses: 15...(bgWidth - sliceWidth - 5). We don't know
    /// the slice width here, so expose a safe upper bound and clamp on submit.
    pub fn max_left(&self) -> i64 {
        (self.bg_width - 20).max(15)
    }

    pub fn to_json(&self) -> Value {
        json!({
            "session": self.session,
            "bg": self.bg,
            "slice": self.slice,
            "top": self.top,
            "maxLeft": self.max_left(),
            "bgWidth": self.bg_width,
        })
    }
}

fn png_width(bytes: &[u8]) -> Option<usize> {
    png::Decoder::new(Cursor::new(bytes))
        .read_info()
        .ok()
        .map(|r| r.info().width as usize)
}

/// Fetch the puzzle only. The caller presents it to the user and later calls
/// submit_captcha with the human-chosen offset.
pub fn fetch_captcha_challenge(
    client: &HttpClient,
    session: &str,
    secure_url: &str,
) -> Result<CaptchaChallenge, String> {
    if session.is_empty() {
        return Err("no captcha session".into());
    }
    let host = base_host(secure_url);
    let enc = url_encode(session);
    let ua = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36";
    let mut headers = vec![
        ("Accept", "*/*"),
        ("X-Requested-With", XHR),
        ("User-Agent", ua),
    ];
    if !secure_url.is_empty() {
        headers.push(("Referer", secure_url));
    }
    let gen_url = format!("{host}/api/slide-captcha-gen?session={enc}&lang=vi");
    let mut greq = client.agent().get(&gen_url);
    for (name, value) in &headers {
        greq = greq.header(*name, *value);
    }
    let mut gresp = greq.call().map_err(|e| format!("captcha gen request: {e}"))?;
    let set_cookie = gresp
        .headers()
        .get("set-cookie")
        .and_then(|v| v.to_str().ok())
        .and_then(|s| s.split(';').next())
        .unwrap_or("")
        .to_string();
    let gen_bytes = gresp
        .body_mut()
        .with_config()
        .limit(10 * 1024 * 1024)
        .read_to_vec()
        .map_err(|e| format!("captcha gen body: {e}"))?;
    let gen: Value = serde_json::from_slice(&gen_bytes)
        .map_err(|e| format!("captcha gen json: {e}"))?;
    if gen.get("error_code").and_then(Value::as_i64).unwrap_or(-1) != 0 {
        return Err(format!("captcha gen error: {gen}"));
    }
    let data = gen.get("data").unwrap_or(&Value::Null);
    let bg = data.get("bg").and_then(Value::as_str).unwrap_or_default().to_string();
    let slice = data.get("slice").and_then(Value::as_str).unwrap_or_default().to_string();
    let bg_bytes = decode_data_url(&bg).map_err(|e| format!("captcha bg: {e}"))?;
    let bg_width = png_width(&bg_bytes).ok_or_else(|| "captcha bg png: bad image".to_string())? as i64;
    Ok(CaptchaChallenge {
        session: session.to_string(),
        secure_url: secure_url.to_string(),
        host,
        enc_session: enc,
        bg,
        slice,
        top: data.get("top").and_then(Value::as_i64).unwrap_or(0),
        set_cookie,
        bg_width,
    })
}

/// Submit a human-chosen slide offset and return the zcc_2_2 token.
pub fn submit_captcha(
    client: &HttpClient,
    challenge: &CaptchaChallenge,
    left: i64,
) -> Result<String, String> {
    if !(0..challenge.bg_width).contains(&left) {
        return Err(format!("captcha left out of range: {left}"));
    }
    // Match the real browser page (captured via headless Chromium CDP):
    // Accept "*/*", normal UA, XHR + Referer, no Cookie. startTime/stopTime are
    // the drag start/end instants — only milliseconds apart, NOT gen time.
    let ua = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36";
    let mut headers = vec![
        ("Accept", "*/*"),
        ("X-Requested-With", XHR),
        ("User-Agent", ua),
        ("Content-Type", "application/x-www-form-urlencoded; charset=UTF-8"),
    ];
    if !challenge.secure_url.is_empty() {
        headers.push(("Referer", challenge.secure_url.as_str()));
    }
    let stop = crate::mobile_protocol::http::now_ms();
    let start = stop;
    let body = format!("left={left}&startTime={start}&stopTime={stop}");
    let url = format!(
        "{}/api/slide-captcha-verify?session={}&lang=vi",
        challenge.host, challenge.enc_session
    );
    let (_, bytes) = client
        .post_form(&url, &body, &headers)
        .map_err(|e| format!("captcha verify request: {e}"))?;
    let verified: Value = serde_json::from_slice(&bytes)
        .map_err(|e| format!("captcha verify json: {e}"))?;
    let code = verified.get("error_code").and_then(Value::as_i64).unwrap_or(-1);
    if code != 0 {
        return Err(format!(
            "captcha verify error: {verified} (left={left}, top={}, bgW={}, start={start}, stop={stop}, cookie={})",
            challenge.top, challenge.bg_width, !challenge.set_cookie.is_empty()
        ));
    }
    let token = verified
        .get("data")
        .and_then(|d| {
            d.get("captchaToken")
                .or_else(|| d.get("captcha_token"))
                .or_else(|| verified.get("captcha_token"))
        })
        .and_then(Value::as_str)
        .unwrap_or_default()
        .trim()
        .to_string();
    if token.is_empty() {
        return Err(format!("captcha verify gave no token: {verified}"));
    }
    Ok(token)
}

pub(crate) fn form_decode(s: &str) -> String {
    let bytes = s.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            b'%' if i + 2 < bytes.len() => {
                let hex = |c: u8| -> Option<u8> {
                    match c {
                        b'0'..=b'9' => Some(c - b'0'),
                        b'a'..=b'f' => Some(c - b'a' + 10),
                        b'A'..=b'F' => Some(c - b'A' + 10),
                        _ => None,
                    }
                };
                if let (Some(hi), Some(lo)) = (hex(bytes[i + 1]), hex(bytes[i + 2])) {
                    out.push((hi << 4) | lo);
                    i += 3;
                    continue;
                }
                out.push(bytes[i]);
                i += 1;
            }
            b'+' => {
                out.push(b' ');
                i += 1;
            }
            c => {
                out.push(c);
                i += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

fn base_host(secure_url: &str) -> String {
    if let Some(rest) = secure_url.strip_prefix("https://").or_else(|| secure_url.strip_prefix("http://")) {
        let host = rest.split('/').next().unwrap_or_default();
        if !host.is_empty() {
            return format!("https://{host}");
        }
    }
    DEFAULT_CAPTCHA_HOST.to_string()
}

/// Fetch + solve + verify the slide captcha. Returns a `zcc_2_2…` token.
pub fn resolve_slide_captcha(
    client: &HttpClient,
    session: &str,
    secure_url: &str,
) -> Result<String, String> {
    if session.is_empty() {
        return Err("no captcha session".into());
    }
    // Delegate to the browser-exact gen/verify helpers used by the manual
    // flow. The old inline shaping (native UA, Accept `*/*` spelled differently,
    // 580..840ms window, Set-Cookie) is what made Zalo return 3022 forever.
    let mut last_err = String::new();
    for _ in 0..3 {
        let challenge = match fetch_captcha_challenge(client, session, secure_url) {
            Ok(c) => c,
            Err(e) => { last_err = e; continue; }
        };
        let bg = match decode_data_url(&challenge.bg) {
            Ok(b) => b,
            Err(e) => { last_err = e; continue; }
        };
        let sl = match decode_data_url(&challenge.slice) {
            Ok(b) => b,
            Err(e) => { last_err = e; continue; }
        };
        let left = match solve_slide_captcha_left_offset(&bg, &sl, challenge.top) {
            Some(l) => l,
            None => { last_err = "could not solve slide offset".into(); continue; }
        };
        match submit_captcha(client, &challenge, left as i64) {
            Ok(token) => return Ok(token),
            Err(e) => last_err = e,
        }
    }
    Err(format!("slide captcha failed: {last_err}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decode_data_url_roundtrip() {
        let raw = b"hello captcha";
        let enc = base64::engine::general_purpose::STANDARD.encode(raw);
        let url = format!("data:image/png;base64,{enc}");
        assert_eq!(decode_data_url(&url).unwrap(), raw);
        assert!(decode_data_url("not-a-data-url").is_err());
    }

    #[test]
    fn extract_session_from_response_and_url() {
        let env = json!({"data": {"sessionToken": "  abc123  "}});
        assert_eq!(extract_captcha_session(&env, ""), "abc123");
        let env = json!({"data": {}});
        assert_eq!(
            extract_captcha_session(&env, "https://x.test/p?foo=1&session=a%20b&bar=2"),
            "a b"
        );
    }

    #[test]
    fn captcha_challenge_json_shape() {
        let c = CaptchaChallenge {
            session: "abc".into(), secure_url: String::new(),
            host: DEFAULT_CAPTCHA_HOST.into(), enc_session: "abc".into(),
            bg: "data:image/png;base64,AA".into(), slice: "data:image/png;base64,AA".into(),
            top: 42, set_cookie: String::new(), bg_width: 300,
        };
        let j = c.to_json();
        assert_eq!(j["top"], 42);
        assert_eq!(j["maxLeft"], 280);
        assert_eq!(j["bgWidth"], 300);
    }

    #[test]
    fn base_host_fallback() {
        assert_eq!(base_host(""), DEFAULT_CAPTCHA_HOST);
        assert_eq!(
            base_host("https://zcaptcha.zaloapp.com/p?session=x"),
            "https://zcaptcha.zaloapp.com"
        );
    }
}
