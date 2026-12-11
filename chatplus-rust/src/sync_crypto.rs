// Phone-sync V2 cryptography migrated from sync_v2_crypto.cpp.
// X25519 + HKDF-SHA256 + ChaCha20-Poly1305, with Zalo's record-id mask.

use chacha20poly1305::aead::{Aead, Payload};
use chacha20poly1305::{ChaCha20Poly1305, KeyInit};
use hkdf::Hkdf;
use sha2::{Digest, Sha256};
use x25519_dalek::{PublicKey, StaticSecret};

const SALT_SIZE: usize = 32;
const NONCE_SIZE: usize = 12;
const TAG_SIZE: usize = 16;
const KEY_SIZE: usize = 32;
const SESSION_ID_SIZE: usize = 32;
const SSK_SIZE: usize = 125;
const MESSAGE_INFO: &[u8] = b"ZaloSyncMsgSecure";
const TRUSTED_AAD: &[u8] = b"ZaloTrustedSync";
const SYNC_KEY_INFO: &[u8] = b"ZaloSyncKey";
const VERSION_BYTE: u8 = 0x01;

pub const STATUS_OK: i32 = 0;
pub const STATUS_BAD_INPUT: i32 = 1;
pub const STATUS_AUTH_FAILED: i32 = 2;
pub const STATUS_UNSUPPORTED: i32 = 3;

fn hex(data: &[u8]) -> String {
    data.iter().map(|b| format!("{b:02x}")).collect()
}

pub fn generate_key_pair() -> (Vec<u8>, Vec<u8>) {
    let secret = StaticSecret::random();
    let public = PublicKey::from(&secret).to_bytes();
    let mut pub33 = Vec::with_capacity(33);
    pub33.push(0x05);
    pub33.extend_from_slice(&public);
    (pub33, secret.to_bytes().to_vec())
}

pub fn calculate_agreement(priv32: &[u8], pub32_or33: &[u8]) -> Option<[u8; 32]> {
    let pub32 = if pub32_or33.len() == 33 && pub32_or33[0] == 0x05 {
        &pub32_or33[1..]
    } else {
        pub32_or33
    };
    if priv32.len() != 32 || pub32.len() != 32 {
        return None;
    }
    let mut priv_arr = [0u8; 32];
    let mut pub_arr = [0u8; 32];
    priv_arr.copy_from_slice(priv32);
    pub_arr.copy_from_slice(pub32);
    let secret = StaticSecret::from(priv_arr);
    let public = PublicKey::from(pub_arr);
    Some(secret.diffie_hellman(&public).to_bytes())
}

fn hkdf_sha256(ikm: &[u8], salt: &[u8], info: &[u8]) -> Option<[u8; 32]> {
    let hk = Hkdf::<Sha256>::new(Some(salt), ikm);
    let mut out = [0u8; KEY_SIZE];
    hk.expand(info, &mut out).ok()?;
    Some(out)
}

fn chacha_decrypt(key: &[u8], nonce: &[u8], body: &[u8], tag: &[u8], aad: &[u8]) -> (i32, Vec<u8>) {
    if nonce.len() != NONCE_SIZE || tag.len() != TAG_SIZE {
        return (STATUS_BAD_INPUT, Vec::new());
    }
    let Some(cipher) = <ChaCha20Poly1305 as KeyInit>::new_from_slice(key).ok() else {
        return (STATUS_BAD_INPUT, Vec::new());
    };
    let mut sealed = body.to_vec();
    sealed.extend_from_slice(tag);
    let mut nonce_arr = [0u8; NONCE_SIZE];
    nonce_arr.copy_from_slice(nonce);
    match cipher.decrypt(&nonce_arr.into(), Payload { msg: &sealed, aad }) {
        Ok(plain) => (STATUS_OK, plain),
        Err(_) => (STATUS_AUTH_FAILED, Vec::new()),
    }
}

fn rotl32(v: u32, n: u32) -> u32 {
    let s = n & 31;
    if s == 0 { v } else { v.rotate_left(s) }
}

fn rotr32(v: u32, n: u32) -> u32 {
    let s = n & 31;
    if s == 0 { v } else { v.rotate_right(s) }
}

fn quarter(s: &mut [u32; 16], a: usize, b: usize, c: usize, d: usize) {
    s[a] = s[a].wrapping_add(s[b]); s[d] = rotl32(s[d] ^ s[a], 16);
    s[c] = s[c].wrapping_add(s[d]); s[b] = rotl32(s[b] ^ s[c], 12);
    s[a] = s[a].wrapping_add(s[b]); s[d] = rotl32(s[d] ^ s[a], 8);
    s[c] = s[c].wrapping_add(s[d]); s[b] = rotl32(s[b] ^ s[c], 7);
}

/// The 16-byte record-id mask: ChaCha20 block keyed by an xorshift128 stream.
fn record_id_mask(record_id: u64) -> ([u8; 8], [u8; 8]) {
    let mut state = record_id;
    let mut key_words = [0u32; 8];
    for word in &mut key_words {
        state = state.wrapping_mul(0x5851f42d4c957f2d).wrapping_add(0xa17654e46fbe17f3);
        let xorshifted = ((state >> 18) ^ state) >> 27;
        let rot = (state >> 59) as u32;
        *word = rotr32(xorshifted as u32, rot);
    }
    let st: [u32; 16] = [
        0x61707865, 0x3320646e, 0x79622d32, 0x6b206574,
        key_words[0], key_words[1], key_words[2], key_words[3],
        key_words[4], key_words[5], key_words[6], key_words[7],
        0, 0, 0, 0,
    ];
    let mut w = st;
    for _ in 0..10 {
        quarter(&mut w, 0, 4, 8, 12);
        quarter(&mut w, 1, 5, 9, 13);
        quarter(&mut w, 2, 6, 10, 14);
        quarter(&mut w, 3, 7, 11, 15);
        quarter(&mut w, 0, 5, 10, 15);
        quarter(&mut w, 1, 6, 11, 12);
        quarter(&mut w, 2, 7, 8, 13);
        quarter(&mut w, 3, 4, 9, 14);
    }
    let mut block = [0u8; 64];
    for i in 0..16 {
        let word = w[i].wrapping_add(st[i]);
        block[i * 4..i * 4 + 4].copy_from_slice(&word.to_le_bytes());
    }
    let mut first = [0u8; 8];
    let mut second = [0u8; 8];
    first.copy_from_slice(&block[..8]);
    second.copy_from_slice(&block[8..16]);
    (first, second)
}

pub fn open_message(session_id: &[u8], key: &[u8], record_id: u64, sealed: &[u8]) -> (i32, Vec<u8>) {
    if session_id.len() != SESSION_ID_SIZE || key.len() != KEY_SIZE
        || sealed.len() < SALT_SIZE + NONCE_SIZE + TAG_SIZE
    {
        return (STATUS_BAD_INPUT, Vec::new());
    }
    let salt = &sealed[..SALT_SIZE];
    let nonce = &sealed[SALT_SIZE..SALT_SIZE + NONCE_SIZE];
    let body_len = sealed.len() - SALT_SIZE - NONCE_SIZE - TAG_SIZE;
    let body = &sealed[SALT_SIZE + NONCE_SIZE..SALT_SIZE + NONCE_SIZE + body_len];
    let tag = &sealed[sealed.len() - TAG_SIZE..];
    let Some(k) = hkdf_sha256(key, salt, MESSAGE_INFO) else {
        return (STATUS_BAD_INPUT, Vec::new());
    };
    let mut aad = Vec::with_capacity(SESSION_ID_SIZE + 8 + 1 + SALT_SIZE);
    aad.extend_from_slice(session_id);
    aad.extend_from_slice(&record_id.to_le_bytes());
    aad.push(VERSION_BYTE);
    aad.extend_from_slice(salt);
    chacha_decrypt(&k, nonce, body, tag, &aad)
}

#[derive(Clone)]
struct Field {
    number: i32,
    wire_type: i32,
    varint: u64,
    bytes: Vec<u8>,
}

fn read_varint(data: &[u8], pos: &mut usize) -> Option<u64> {
    let mut result = 0u64;
    for shift in (0..64).step_by(7) {
        let byte = *data.get(*pos)?;
        *pos += 1;
        result |= ((byte & 0x7f) as u64) << shift;
        if byte & 0x80 == 0 { return Some(result); }
    }
    None
}

fn parse_proto(data: &[u8]) -> Option<Vec<Field>> {
    let mut fields = Vec::new();
    let mut pos = 0usize;
    while pos < data.len() {
        let tag = read_varint(data, &mut pos)?;
        let mut f = Field {
            number: (tag >> 3) as i32,
            wire_type: (tag & 7) as i32,
            varint: 0,
            bytes: Vec::new(),
        };
        if f.number <= 0 { return None; }
        match f.wire_type {
            0 => f.varint = read_varint(data, &mut pos)?,
            1 => {
                if data.len() - pos < 8 { return None; }
                f.bytes = data[pos..pos + 8].to_vec();
                pos += 8;
            }
            2 => {
                let len = read_varint(data, &mut pos)? as usize;
                if data.len() - pos < len { return None; }
                f.bytes = data[pos..pos + len].to_vec();
                pos += len;
            }
            5 => {
                if data.len() - pos < 4 { return None; }
                f.bytes = data[pos..pos + 4].to_vec();
                pos += 4;
            }
            _ => return None,
        }
        fields.push(f);
    }
    Some(fields)
}

pub struct MetadataResult {
    pub status: i32,
    pub plaintext: Vec<u8>,
    pub session_id: Vec<u8>,
    pub key: Vec<u8>,
    pub record_id: u64,
}

pub fn open_metadata(envelope: &[u8], ik_pub: &[u8], ik_priv: &[u8], ek_priv: &[u8]) -> MetadataResult {
    let empty = MetadataResult {
        status: STATUS_BAD_INPUT, plaintext: Vec::new(), session_id: Vec::new(),
        key: Vec::new(), record_id: 0,
    };
    let Some(fields) = parse_proto(envelope) else { return empty };
    let mut session_id = Vec::new();
    let mut ssk = Vec::new();
    let mut sender_ik_pub = Vec::new();
    let mut enc_data = Vec::new();
    let mut version = 0u64;
    let mut record_id = 0u64;
    let mut has_version = false;
    let mut has_record_id = false;
    for f in &fields {
        match (f.wire_type, f.number) {
            (2, 1) => session_id = f.bytes.clone(),
            (2, 2) => ssk = f.bytes.clone(),
            (2, 4) => sender_ik_pub = f.bytes.clone(),
            (2, 5) => enc_data = f.bytes.clone(),
            (0, 6) => { version = f.varint; has_version = true; }
            (0, 7) => { record_id = f.varint; has_record_id = true; }
            _ => {}
        }
    }
    let r_ik32 = if ik_pub.len() == 33 && ik_pub[0] == 0x05 { &ik_pub[1..] } else { ik_pub };
    let s_ik32 = if sender_ik_pub.len() == 33 && sender_ik_pub[0] == 0x05 {
        &sender_ik_pub[1..]
    } else {
        &sender_ik_pub
    };
    if !has_version || version != 1 || !has_record_id || session_id.len() != SESSION_ID_SIZE
        || ssk.len() != SSK_SIZE || sender_ik_pub.len() != 33
        || enc_data.len() < NONCE_SIZE + TAG_SIZE
        || r_ik32.len() != 32 || s_ik32.len() != 32 || ik_priv.len() != 32 || ek_priv.len() != 32
    {
        return empty;
    }
    let Some(mut ek_priv_arr) = <[u8; 32]>::try_from(ek_priv).ok() else { return empty };
    let ek_secret = StaticSecret::from(ek_priv_arr);
    let r_ek_pub = PublicKey::from(&ek_secret).to_bytes();
    ek_priv_arr.fill(0);

    let ssk_salt = &ssk[..32];
    let epub32 = &ssk[33..65];
    let ssk_nonce = &ssk[65..65 + NONCE_SIZE];
    let ssk_body = &ssk[77..SSK_SIZE - 77 - TAG_SIZE];
    let ssk_tag = &ssk[SSK_SIZE - TAG_SIZE..];

    let (Some(dh1), Some(dh2), Some(dh3)) = (
        calculate_agreement(ek_priv, s_ik32),
        calculate_agreement(ik_priv, s_ik32),
        calculate_agreement(ek_priv, epub32),
    ) else { return empty };

    let mut concat = Vec::with_capacity(96);
    concat.extend_from_slice(&dh1);
    concat.extend_from_slice(&dh2);
    concat.extend_from_slice(&dh3);
    let ikm1 = Sha256::digest(&concat);

    let (mask_first, mask_second) = record_id_mask(record_id);
    let mut info1 = Vec::with_capacity(1 + 32 + 32 + 32 + 32 + 8);
    info1.push(VERSION_BYTE);
    info1.extend_from_slice(s_ik32);
    info1.extend_from_slice(r_ik32);
    info1.extend_from_slice(&r_ek_pub);
    info1.extend_from_slice(epub32);
    info1.extend_from_slice(&mask_first);
    let Some(key1) = hkdf_sha256(&ikm1, &[0u8; 32], &info1) else { return empty };

    let mut aad1 = Vec::new();
    aad1.push(VERSION_BYTE);
    aad1.extend_from_slice(TRUSTED_AAD);
    let (s1, ssk_plain) = chacha_decrypt(&key1, ssk_nonce, ssk_body, ssk_tag, &aad1);
    if s1 != STATUS_OK {
        return MetadataResult { status: s1, ..empty };
    }

    let Some(session_key) = hkdf_sha256(&ssk_plain, ssk_salt, SYNC_KEY_INFO) else { return empty };
    let mut aad2 = Vec::with_capacity(SESSION_ID_SIZE + 8 + 1);
    aad2.extend_from_slice(&session_id);
    aad2.extend_from_slice(&mask_second);
    aad2.push(VERSION_BYTE);

    let msg_nonce = &enc_data[..NONCE_SIZE];
    let msg_body = &enc_data[NONCE_SIZE..enc_data.len() - TAG_SIZE];
    let msg_tag = &enc_data[enc_data.len() - TAG_SIZE..];
    let (s2, plaintext) = chacha_decrypt(&session_key, msg_nonce, msg_body, msg_tag, &aad2);
    if s2 != STATUS_OK {
        return MetadataResult { status: s2, ..empty };
    }
    MetadataResult {
        status: STATUS_OK,
        plaintext,
        session_id,
        key: session_key.to_vec(),
        record_id,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use chacha20poly1305::ChaCha20Poly1305;

    fn seal(key: &[u8], nonce: &[u8], body: &[u8], aad: &[u8]) -> (Vec<u8>, Vec<u8>) {
        let cipher = ChaCha20Poly1305::new_from_slice(key).unwrap();
        let mut n = [0u8; NONCE_SIZE];
        n.copy_from_slice(nonce);
        let sealed = cipher.encrypt(&n.into(), Payload { msg: body, aad }).unwrap();
        let split = sealed.len() - TAG_SIZE;
        (sealed[..split].to_vec(), sealed[split..].to_vec())
    }

    #[test]
    fn rfc7748_agreement() {
        fn unhex(s: &str) -> Vec<u8> {
            (0..s.len()).step_by(2).filter_map(|i| u8::from_str_radix(&s[i..i + 2], 16).ok()).collect()
        }
        let secret = calculate_agreement(
            &unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a"),
            &unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f")).unwrap();
        assert_eq!(hex(&secret), "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    }

    #[test]
    fn open_message_roundtrip() {
        let session_id = [0x11u8; SESSION_ID_SIZE];
        let record_key = [0x22u8; KEY_SIZE];
        let salt = [0x33u8; SALT_SIZE];
        let nonce = [0x44u8; NONCE_SIZE];
        let record_id: u64 = 9_007_199_254_740_993;
        let key = hkdf_sha256(&record_key, &salt, MESSAGE_INFO).unwrap();
        let mut aad = Vec::new();
        aad.extend_from_slice(&session_id);
        aad.extend_from_slice(&record_id.to_le_bytes());
        aad.push(VERSION_BYTE);
        aad.extend_from_slice(&salt);
        let (body, tag) = seal(&key, &nonce, b"hello sync", &aad);
        let mut sealed = Vec::new();
        sealed.extend_from_slice(&salt);
        sealed.extend_from_slice(&nonce);
        sealed.extend_from_slice(&body);
        sealed.extend_from_slice(&tag);
        let (status, plain) = open_message(&session_id, &record_key, record_id, &sealed);
        assert_eq!(status, STATUS_OK);
        assert_eq!(plain, b"hello sync");
    }

    #[test]
    fn record_id_mask_is_16_bytes() {
        let (a, b) = record_id_mask(12345);
        assert_eq!(a.len(), 8);
        assert_eq!(b.len(), 8);
    }
}
