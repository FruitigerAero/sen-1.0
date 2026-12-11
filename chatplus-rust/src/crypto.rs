// Crypto helpers migrated from the Qt backend. Pure functions, no secrets.
use aes_gcm::aead::{Aead, Payload};
use aes_gcm::aead::consts::{U12, U16};
use aes_gcm::{AesGcm, KeyInit, Nonce};
use base64::Engine;
use cbc::cipher::{BlockDecryptMut, BlockEncryptMut, KeyIvInit, block_padding::Pkcs7};
use cbc::{Decryptor, Encryptor};
use md5::{Digest, Md5};
use std::io::Read;

type Aes128CbcEnc = Encryptor<aes::Aes128>;
type Aes192CbcEnc = Encryptor<aes::Aes192>;
type Aes256CbcEnc = Encryptor<aes::Aes256>;
type Aes128CbcDec = Decryptor<aes::Aes128>;
type Aes192CbcDec = Decryptor<aes::Aes192>;
type Aes256CbcDec = Decryptor<aes::Aes256>;

pub(crate) fn hex_decode(text: &str) -> Option<Vec<u8>> {
    let bytes = text.as_bytes();
    if bytes.len() % 2 != 0 {
        return None;
    }
    bytes
        .chunks_exact(2)
        .map(|pair| {
            let hi = (pair[0] as char).to_digit(16)?;
            let lo = (pair[1] as char).to_digit(16)?;
            Some((hi * 16 + lo) as u8)
        })
        .collect()
}

fn hex_encode(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn md5_hex(data: &[u8]) -> String {
    let mut hasher = Md5::new();
    hasher.update(data);
    hex_encode(&hasher.finalize())
}

pub fn md5_hex_of_hex(hex: &str) -> String {
    match hex_decode(hex) {
        Some(bytes) => md5_hex(&bytes),
        None => String::new(),
    }
}

pub fn sign_key(type_name: &str, values: &[String]) -> String {
    let mut material = String::from("zsecure");
    material.push_str(type_name);
    for value in values {
        material.push_str(value);
    }
    md5_hex(material.as_bytes())
}

fn lenient_base64(text: &str) -> Vec<u8> {
    let decoded = if text.contains('%') {
        percent_decode(text)
    } else {
        text.to_owned()
    };
    let clean: String = decoded
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || *c == '+' || *c == '/' || *c == '=')
        .collect();
    base64::engine::general_purpose::STANDARD.decode(clean).unwrap_or_default()
}

fn percent_decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut out = Vec::new();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let Ok(b) = u8::from_str_radix(&text[i + 1..i + 3], 16) {
                out.push(b);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

pub fn aes_cbc_encrypt(key: &[u8], plain: &[u8]) -> Vec<u8> {
    let iv = [0u8; 16];
    let mut buf = plain.to_vec();
    buf.resize(plain.len() + 16, 0);
    let len = match key.len() {
        16 => Aes128CbcEnc::new(key.into(), &iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()).ok().map(|s| s.len()),
        24 => Aes192CbcEnc::new(key.into(), &iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()).ok().map(|s| s.len()),
        32 => Aes256CbcEnc::new(key.into(), &iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()).ok().map(|s| s.len()),
        _ => None,
    };
    match len {
        Some(n) => { buf.truncate(n); buf }
        None => Vec::new(),
    }
}

pub fn aes_cbc_decrypt(key: &[u8], cipher: &[u8]) -> Option<Vec<u8>> {
    if cipher.is_empty() {
        return None;
    }
    let iv = [0u8; 16];
    let mut buf = cipher.to_vec();
    let result = match key.len() {
        16 => Aes128CbcDec::new(key.into(), &iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf).ok().map(|s| s.len()),
        24 => Aes192CbcDec::new(key.into(), &iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf).ok().map(|s| s.len()),
        32 => Aes256CbcDec::new(key.into(), &iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf).ok().map(|s| s.len()),
        _ => return None,
    };
    match result {
        Some(n) => { buf.truncate(n); Some(buf) }
        None => None,
    }
}

pub fn aes_gcm_decrypt(key: &[u8], iv: &[u8], aad: &[u8], cipher_with_tag: &[u8]) -> Option<Vec<u8>> {
    if iv.is_empty() || cipher_with_tag.len() < 16 {
        return None;
    }
    // Zalo event envelopes use a 16-byte IV (OpenSSL sets the IV length
    // dynamically); ordinary GCM uses 12. Support both nonce sizes.
    macro_rules! gcm {
        ($cipher:ty, $size:ty) => {{
            let nonce = Nonce::<$size>::from_slice(iv);
            <$cipher as KeyInit>::new_from_slice(key)
                .ok()?
                .decrypt(nonce, Payload { msg: cipher_with_tag, aad })
                .ok()
        }};
    }
    match iv.len() {
        12 => match key.len() {
            16 => gcm!(AesGcm<aes::Aes128, U12>, U12),
            24 => gcm!(AesGcm<aes::Aes192, U12>, U12),
            32 => gcm!(AesGcm<aes::Aes256, U12>, U12),
            _ => None,
        },
        16 => match key.len() {
            16 => gcm!(AesGcm<aes::Aes128, U16>, U16),
            24 => gcm!(AesGcm<aes::Aes192, U16>, U16),
            32 => gcm!(AesGcm<aes::Aes256, U16>, U16),
            _ => None,
        },
        _ => None,
    }
}

pub fn zlib_inflate(compressed: &[u8]) -> Option<Vec<u8>> {
    if compressed.is_empty() {
        return None;
    }
    const MAX: u64 = 32 * 1024 * 1024;
    let mut out = Vec::new();
    // C++ uses inflateInit2(15+32), which accepts zlib and gzip streams.
    if compressed.len() >= 2 && compressed[0] == 0x1f && compressed[1] == 0x8b {
        let mut decoder = flate2::read::GzDecoder::new(compressed);
        decoder.by_ref().take(MAX + 1).read_to_end(&mut out).ok()?;
    } else {
        let mut decoder = flate2::read::ZlibDecoder::new(compressed);
        decoder.by_ref().take(MAX + 1).read_to_end(&mut out).ok()?;
    }
    if out.len() as u64 > MAX {
        return None;
    }
    Some(out)
}

pub fn encode_aes(secret_key_b64: &str, plain: &[u8]) -> String {
    let key = lenient_base64(secret_key_b64);
    base64::engine::general_purpose::STANDARD.encode(aes_cbc_encrypt(&key, plain))
}

pub fn decode_aes(secret_key_b64: &str, data_b64: &str) -> Option<Vec<u8>> {
    let key = lenient_base64(secret_key_b64);
    aes_cbc_decrypt(&key, &lenient_base64(data_b64))
}

pub fn decode_resp_aes(utf8_key: &[u8], data_b64: &str) -> Option<Vec<u8>> {
    aes_cbc_decrypt(utf8_key, &lenient_base64(data_b64))
}


pub fn params_encryptor(api_type: i64, imei: &str, first_launch: i64, zcid_ext: &str, key_hex: &str) -> (String, String) {
    let msg = format!("{api_type},{imei},{first_launch}");
    // Zalo's zcid key is the 32 ASCII bytes of the configured string
    // (AES-256), NOT the hex-decoded 16 bytes.
    let key = key_hex.as_bytes().to_vec();
    let zcid = hex_encode(&aes_cbc_encrypt(&key, msg.as_bytes())).to_uppercase();
    let ext_md5 = md5_hex(zcid_ext.as_bytes()).to_uppercase();
    let split = |s: &str| -> (String, String) {
        let chars: Vec<char> = s.chars().collect();
        let even: String = chars.iter().step_by(2).collect();
        let odd: String = chars.iter().skip(1).step_by(2).collect();
        (even, odd)
    };
    let (ext_even, _ext_odd) = split(&ext_md5);
    let (zcid_even, zcid_odd) = split(&zcid);
    let zcid_odd_rev: String = zcid_odd.chars().rev().collect();
    let take = |s: &str, n: usize| -> String { s.chars().take(n).collect() };
    let encrypt_key = format!("{}{}{}", take(&ext_even, 8), take(&zcid_even, 12), take(&zcid_odd_rev, 12));
    (zcid, encrypt_key)
}

pub fn generate_imei(user_agent: &str) -> String {
    format!("{}-{}", uuid::Uuid::new_v4(), md5_hex(user_agent.as_bytes()))
}

pub fn decode_event_data(data: &str, encrypt_type: i32, cipher_key_b64: &str) -> Option<Vec<u8>> {
    if encrypt_type == 0 {
        return Some(data.as_bytes().to_vec());
    }
    if encrypt_type < 0 || encrypt_type > 3 {
        return None;
    }
    let decoded = if encrypt_type == 1 {
        lenient_base64(data)
    } else {
        lenient_base64(data)
    };
    let plain = if encrypt_type != 1 {
        if cipher_key_b64.is_empty() || decoded.len() < 48 {
            return None;
        }
        let key = lenient_base64(cipher_key_b64);
        aes_gcm_decrypt(&key, &decoded[0..16], &decoded[16..32], &decoded[32..])?
    } else {
        decoded
    };
    if encrypt_type == 3 {
        Some(plain)
    } else {
        zlib_inflate(&plain)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use aes_gcm::KeyInit;
    use flate2::write::ZlibEncoder;
    use flate2::Compression;

    #[test]
    fn aes_cbc_roundtrip() {
        let key = [7u8; 16];
        let plain = b"hello rust crypto";
        let cipher = aes_cbc_encrypt(&key, plain);
        assert_eq!(aes_cbc_decrypt(&key, &cipher).unwrap(), plain.to_vec());
    }

    #[test]
    fn zlib_roundtrip() {
        let mut encoder = ZlibEncoder::new(Vec::new(), Compression::default());
        use std::io::Write;
        encoder.write_all(b"payload").unwrap();
        let compressed = encoder.finish().unwrap();
        assert_eq!(zlib_inflate(&compressed).unwrap(), b"payload".to_vec());
    }

    #[test]
    fn event_roundtrip() {
        let key = [3u8; 16];
        let iv = [9u8; 16];
        let aad = [1u8; 16];
        let mut encoder = ZlibEncoder::new(Vec::new(), Compression::default());
        use std::io::Write;
        encoder.write_all(b"secret event").unwrap();
        let compressed = encoder.finish().unwrap();
        let cipher = <AesGcm<aes::Aes128, U16> as KeyInit>::new_from_slice(&key).unwrap()
            .encrypt(Nonce::from_slice(&iv), Payload { msg: &compressed, aad: &aad }).unwrap();
        let mut frame = Vec::new();
        frame.extend_from_slice(&iv);
        frame.extend_from_slice(&aad);
        frame.extend_from_slice(&cipher);
        let b64 = base64::engine::general_purpose::STANDARD.encode(frame);
        let out = decode_event_data(&b64, 2,
            &base64::engine::general_purpose::STANDARD.encode(key)).unwrap();
        assert_eq!(out, b"secret event".to_vec());
    }
}

#[cfg(test)]
mod gcm_tests {
    use super::*;
    use aes_gcm::aead::consts::{U12, U16};

    fn vector(size: usize) {
        let key = [0x42u8; 32];
        let iv = vec![0x11u8; size];
        let aad = b"zalo-aad";
        let msg = b"secret event payload";
        let sealed = if size == 12 {
            let c = AesGcm::<aes::Aes256, U12>::new_from_slice(&key).unwrap();
            c.encrypt(Nonce::<U12>::from_slice(&iv), Payload { msg, aad }).unwrap()
        } else {
            let c = AesGcm::<aes::Aes256, U16>::new_from_slice(&key).unwrap();
            c.encrypt(Nonce::<U16>::from_slice(&iv), Payload { msg, aad }).unwrap()
        };
        let plain = aes_gcm_decrypt(&key, &iv, aad, &sealed).expect("gcm decrypt");
        assert_eq!(plain, msg);
    }

    #[test]
    fn gcm_12_byte_iv() { vector(12); }

    #[test]
    fn gcm_16_byte_iv_zalo_events() { vector(16); }
}
