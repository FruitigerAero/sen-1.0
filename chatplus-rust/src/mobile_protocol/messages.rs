//! Message-body codec for the TRUE Zalo Mobile protocol (iOS `client_type = 2`).
//!
//! Byte-exact port of `ZolaCrypto.swift` TLV builders (`buildTextMsgBodyData`,
//! `buildQuotePropertyData`, `buildMentionPropertyData`). The resulting body is
//! fed into `frames::pack_failover_frame` (1-1) or a socket ChatElement (group).

use super::crypto::{aes_cbc_encrypt_iv, failover_token};
use super::constants::{DEFAULT_API_KEY, SUBCMD_MCRYPT, SUBCMD_PLAIN};

/// Legacy 1-1 send command (used only when no props and no quote).
const CMD_SEND_LEGACY_101: i16 = 101;

fn p16(v: u16) -> Vec<u8> { v.to_le_bytes().to_vec() }
fn p32(v: i32) -> Vec<u8> { v.to_le_bytes().to_vec() }
fn p64(v: i64) -> Vec<u8> { v.to_le_bytes().to_vec() }
fn p8(v: i8) -> Vec<u8> { vec![v as u8] }

/// A quoted message (tag 2 payload).
#[derive(Clone, Debug, Default)]
pub struct Quote {
    pub owner_id: i32,
    pub cli_msg_id: i64,
    pub global_msg_id: i64,
    pub ts_ms: i64,
    pub srv_type: i16,
    pub origin: Vec<u8>,
    pub attach_json: Vec<u8>,
    pub ttl: i64,
}

impl Quote {
    /// Swift `buildQuotePropertyData`: returns the payload WITHOUT the tag byte.
    pub fn to_tlv_payload(&self) -> Vec<u8> {
        let mut out = Vec::new();
        out.extend(p32(self.owner_id));
        out.extend(p64(self.cli_msg_id));
        out.extend(p64(self.global_msg_id));
        out.extend(p64(self.ts_ms));
        out.extend(p16(self.srv_type as u16));
        let origin = &self.origin[..self.origin.len().min(16384)];
        out.extend(p16(origin.len() as u16));
        out.extend_from_slice(origin);
        let attach = &self.attach_json[..self.attach_json.len().min(16384)];
        out.extend(p16(attach.len() as u16));
        out.extend_from_slice(attach);
        out.extend(p64(self.ttl));
        out
    }
}

/// A single mention (type 0 = user uid; other types carry no uid).
#[derive(Clone, Debug)]
pub struct Mention {
    pub kind: i8,
    pub pos: i16,
    pub len: i16,
    pub uid: i32,
}

impl Mention {
    pub fn user(uid: i32, pos: i16, len: i16) -> Self {
        Mention { kind: 0, pos, len, uid }
    }
}

/// Swift `buildMentionPropertyData`: tag 11 payload.
pub fn build_mention_payload(mentions: &[Mention]) -> Vec<u8> {
    let mut out = p16(mentions.len() as u16);
    for m in mentions {
        out.extend(p8(m.kind));
        out.extend(p16(m.pos as u16));
        out.extend(p16(m.len as u16));
        if m.kind == 0 {
            out.extend(p32(m.uid));
        }
    }
    out
}

/// Options controlling iOS property injection and encryption for a text body.
#[derive(Clone, Debug, Default)]
pub struct TextOptions {
    pub quote: Option<Quote>,
    pub mentions: Vec<Mention>,
    /// 16-byte raw CrypKey. When set, payload is AES-CBC encrypted (subCmd 41).
    pub crypt_key: Option<[u8; 16]>,
    pub iv: Option<[u8; 16]>,
    pub ttl_ms: i64,
    pub contain_type: i16,
    pub include_ios_props: bool,
    pub tracking_id: String,
    pub client_id_ms: i64,
    pub legacy_cmd_101: bool,
}

/// Swift `getPropertiesData` writes tag 11 FIRST, then tags 2/7/8/10/5 in order.
fn build_properties(opts: &TextOptions) -> Vec<u8> {
    let mut out = Vec::new();
    if !opts.mentions.is_empty() {
        out.push(11);
        let p = build_mention_payload(&opts.mentions);
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    if let Some(q) = &opts.quote {
        out.push(2);
        let p = q.to_tlv_payload();
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    if opts.include_ios_props {
        out.push(7);
        let p = {
            let mut b = Vec::new();
            b.extend(p8(0));
            b.extend(p64(-1));
            b.extend(p32(1));
            let json = br#"{"emoji":{"content":0},"shouldParseLinkOrContact":1}"#;
            b.extend(p32(json.len() as i32));
            b.extend_from_slice(json);
            b
        };
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    if opts.ttl_ms > 0 {
        out.push(8);
        let p = p64(opts.ttl_ms);
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    if opts.contain_type != 0 {
        out.push(10);
        let p = p16(opts.contain_type as u16);
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    if opts.include_ios_props {
        out.push(5);
        let p = {
            let mut b = Vec::new();
            b.extend(p32(3));
            let json = format!(
                "{{\"id\":\"{}\",\"ts\":{},\"logSrcType\":5,\"fwLvl\":0}}",
                opts.tracking_id, opts.client_id_ms
            );
            b.extend(p32(json.len() as i32));
            b.extend_from_slice(json.as_bytes());
            b
        };
        out.extend(p16(p.len() as u16));
        out.extend(p);
    }
    out
}

/// Result of `build_text_body`: `(body, inner_cmd, sub_cmd)`.
/// `inner_cmd` is the ChatElement/HTTP command (101/113 group 201/207).
#[derive(Clone, Debug)]
pub struct TextBody {
    pub body: Vec<u8>,
    pub inner_cmd: i16,
    pub sub_cmd: i16,
}

/// Swift `buildTextMsgBodyData`. `is_group` selects the 201/207 command family.
pub fn build_text_body(text: &str, is_group: bool, opts: &TextOptions) -> TextBody {
    let mut sub_cmd: i16 = SUBCMD_PLAIN as i16;
    let mut payload = text.as_bytes().to_vec();

    if let Some(key) = &opts.crypt_key {
        let iv = opts.iv.unwrap_or_else(|| {
            // Deterministic fallback when no IV is supplied; callers should pass
            // random IVs in production (Swift uses SecRandomCopyBytes).
            let mut b = [0u8; 16];
            for (i, byte) in b.iter_mut().enumerate() {
                *byte = ((opts.client_id_ms as u8).wrapping_add(i as u8)).wrapping_mul(31);
            }
            b
        });
        let ct = aes_cbc_encrypt_iv(key, &iv, &payload);
        let mut mc = vec![1u8];
        mc.extend_from_slice(&iv);
        mc.extend(p16(ct.len().min(u16::MAX as usize) as u16));
        mc.extend_from_slice(&ct[..ct.len().min(65535)]);
        payload = mc;
        sub_cmd = SUBCMD_MCRYPT as i16;
    }

    let props = build_properties(opts);
    let prop_count = {
        let mut n = 0u8;
        if !opts.mentions.is_empty() { n += 1; }
        if opts.quote.is_some() { n += 1; }
        if opts.include_ios_props { n += 2; } // tags 7 and 5
        if opts.ttl_ms > 0 { n += 1; }
        if opts.contain_type != 0 { n += 1; }
        n
    };

    let needs_envelope = prop_count > 0;
    let body = if needs_envelope {
        let mut b = p16(sub_cmd as u16);
        b.push(prop_count);
        b.extend(props);
        b.extend(payload);
        b
    } else {
        payload
    };

    let inner_cmd = if is_group {
        if needs_envelope { 207 } else { 201 }
    } else if opts.legacy_cmd_101 && opts.quote.is_none() && prop_count == 0 {
        CMD_SEND_LEGACY_101 // 101
    } else {
        113
    };

    TextBody { body, inner_cmd, sub_cmd }
}

/// Failover POST query: token uses the frame's DATA length (not whole frame).
pub fn send_failover_token(src_id: i32, data_length: usize) -> String {
    failover_token(src_id, data_length, DEFAULT_API_KEY)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn plain_text_no_props_uses_113() {
        let tb = build_text_body("hello", false, &TextOptions::default());
        assert_eq!(tb.body, b"hello");
        assert_eq!(tb.inner_cmd, 113);
        assert_eq!(tb.sub_cmd, 1);
    }

    #[test]
    fn plain_group_no_props_uses_201() {
        let tb = build_text_body("hello", true, &TextOptions::default());
        assert_eq!(tb.body, b"hello");
        assert_eq!(tb.inner_cmd, 201);
    }

    #[test]
    fn legacy_101_only_when_no_props() {
        let opts = TextOptions { legacy_cmd_101: true, ..Default::default() };
        let tb = build_text_body("hi", false, &opts);
        assert_eq!(tb.inner_cmd, 101);
        let opts2 = TextOptions {
            legacy_cmd_101: true, ttl_ms: 1000, ..Default::default()
        };
        let tb2 = build_text_body("hi", false, &opts2);
        assert_eq!(tb2.inner_cmd, 113);
    }

    #[test]
    fn group_with_props_uses_207_and_envelope() {
        let opts = TextOptions { ttl_ms: 5000, ..Default::default() };
        let tb = build_text_body("yo", true, &opts);
        assert_eq!(tb.inner_cmd, 207);
        assert_eq!(&tb.body[0..2], &1i16.to_le_bytes()); // subCmd
        assert_eq!(tb.body[2], 1); // propCount (tag 8)
        assert!(tb.body[3..].contains(&8u8));
        assert!(tb.body.ends_with(b"yo"));
    }

    #[test]
    fn mentions_tag_written_first() {
        let opts = TextOptions {
            mentions: vec![Mention::user(12345, 0, 3)],
            ..Default::default()
        };
        let tb = build_text_body("hey @x", false, &opts);
        assert_eq!(tb.body[2], 1);
        assert_eq!(tb.body[3], 11); // tag 11 first
        assert_eq!(tb.inner_cmd, 113);
    }

    #[test]
    fn mcrypt_envelope_shape() {
        let key = [0x11u8; 16];
        let opts = TextOptions {
            crypt_key: Some(key), iv: Some([0x22u8; 16]), ..Default::default()
        };
        let tb = build_text_body("secret", false, &opts);
        assert_eq!(tb.sub_cmd, SUBCMD_MCRYPT as i16);
        assert_eq!(tb.body[0], 1);
        assert_eq!(&tb.body[1..17], &[0x22u8; 16]);
        let ct_len = u16::from_le_bytes([tb.body[17], tb.body[18]]) as usize;
        assert!(ct_len > 0);
        assert_eq!(tb.body.len(), 19 + ct_len);
    }

    #[test]
    fn quote_tlv_layout() {
        let q = Quote {
            owner_id: 7, cli_msg_id: 10, global_msg_id: 20, ts_ms: 30,
            srv_type: 1, origin: b"orig".to_vec(), attach_json: b"{}".to_vec(), ttl: 0,
        };
        let p = q.to_tlv_payload();
        assert_eq!(&p[0..4], &7i32.to_le_bytes());
        assert_eq!(&p[4..12], &10i64.to_le_bytes());
        assert!(p.windows(4).any(|w| w == b"orig"));
    }
}
