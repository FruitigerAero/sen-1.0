//! TRUE Zalo Mobile (native iOS 261002802) crypto parity helpers.
//!
//! Every function here is a direct port of `ZolaKit-Swift/Sources/ZolaKit/ZolaCrypto.swift`
//! (and `ZolaLogin.swift` for the phone-bound value), using the constants in
//! `ZolaConstants.swift`. This is **not** the older Zalo Web / `zca-js` crypto in
//! `crate::crypto`; do not mix the two formats.
//!
//! Reference map:
//! * `make_signature`       -> `ZolaCrypto.swift:450-459` (§3.1)
//! * `param_key`            -> `ZolaCrypto.swift:348-362` (§3.2)
//! * `generate_zcid`        -> `ZolaCrypto.swift:381-393` (§2.1)
//! * `aes_cbc_*_iv`         -> `ZolaCrypto.swift:207-253` (CCCrypt, PKCS#7)
//! * `xor_cyclic`           -> `ZolaCrypto.swift:605-614` (§3.5)
//! * `failover_token`       -> `ZolaCrypto.swift:631-638` (§3.5)
//! * `aes_gcm_seal_12`      -> `ZolaCrypto.swift:2190-2468` (`EncryptProtocolVer2`)
//! * `x25519_shared`        -> `ZolaCrypto.swift:2287-2289` (raw X25519, NO HKDF)
//! * `encrypt_phone_bound_value` -> `ZolaLogin.swift:2465-2477` (§2.2)
//! * `gzip_compress`        -> `ZolaTransport.swift:403-474` (§3.6)

use aes_gcm::aead::consts::U12;
use aes_gcm::aead::{Aead, Payload};
use aes_gcm::{AesGcm, KeyInit, Nonce};
use base64::Engine;
use cbc::cipher::block_padding::Pkcs7;
use cbc::cipher::{BlockDecryptMut, BlockEncryptMut, KeyIvInit};
use cbc::{Decryptor, Encryptor};
use flate2::write::GzEncoder;
use flate2::Compression;
use md5::{Digest, Md5};
use std::collections::BTreeMap;
use std::io::Write;
use x25519_dalek::{PublicKey, StaticSecret};

type Aes128CbcEnc = Encryptor<aes::Aes128>;
type Aes192CbcEnc = Encryptor<aes::Aes192>;
type Aes256CbcEnc = Encryptor<aes::Aes256>;
type Aes128CbcDec = Decryptor<aes::Aes128>;
type Aes192CbcDec = Decryptor<aes::Aes192>;
type Aes256CbcDec = Decryptor<aes::Aes256>;

// aes-gcm 0.10 only ships aliases for Aes128/Aes256, so spell out the 192-bit one.
type Gcm128 = AesGcm<aes::Aes128, U12>;
type Gcm192 = AesGcm<aes::Aes192, U12>;
type Gcm256 = AesGcm<aes::Aes256, U12>;

// `ZolaConstants.swift:11-17,19-20`
pub const DEFAULT_API_KEY: &str = "3bb9d514148ca6dd16ba88d6bff387bf";
pub const DEFAULT_API_SECRET: &str = "ab7df2c3573d7f5d3727126670aad414";
pub const DEFAULT_IDENTITY_CIPHER_KEY: &str = "IXX3RM3GABH3NS0AED3VV04N9ABCDA1D";
pub const HTTP_KEY_DATA: &[u8] = b"SUB3RM4NXUY3NS0NTH3MH04N9M1NHT1N";
pub const SOCKET_KEY_DATA: &[u8] = b"P1BL2G5I7NJD2H3JAUD554G7645PH54F";
pub const NONE_FRIEND_KEY_DATA: &[u8] = b"ABA3RM4YXUY3NS0ETH3HG04N9B1RHH1U";
pub const HTTP_FAILOVER_VERSION: i8 = 2;
pub const CHECKSUM_MAGIC: u32 = 0x6CE7_DAA0;

// `ZolaLogin.swift:2465-2469`
pub const DEFAULT_PHONE_BOUND_PREFIX: &str = "2c55197a0a52c30a16def06d5681b7b3";

/// Lowercase hex, matching `ZolaCrypto.md5Hex` / `ZolaConstants` usage.
pub fn md5_hex(data: &[u8]) -> String {
    let mut hasher = Md5::new();
    hasher.update(data);
    hasher.finalize().iter().map(|b| format!("{b:02x}")).collect()
}

/// Uppercase hex, matching `ZolaCrypto.hex(data, uppercase: true)`.
pub fn hex_upper(data: &[u8]) -> String {
    data.iter().map(|b| format!("{b:02X}")).collect()
}

/// `ZolaCrypto.makeSignature` — case-insensitive sorted keys, `sig` excluded,
/// raw (non-percent-encoded) values, lowercase MD5 hex of `k=v...` + secret.
pub fn make_signature(params: &BTreeMap<String, String>, api_secret: &str) -> String {
    let mut keys: Vec<&String> = params.keys().filter(|k| k.as_str() != "sig").collect();
    // `slice::sort_by` is stable, like Swift's `sorted(by:)`; ties (keys that
    // differ only by case) keep BTreeMap's deterministic lexicographic order.
    keys.sort_by(|a, b| a.to_lowercase().cmp(&b.to_lowercase()));

    let mut concat = String::new();
    for key in keys {
        concat.push_str(key);
        concat.push('=');
        concat.push_str(&params[key]);
    }
    concat.push_str(api_secret);
    md5_hex(concat.as_bytes())
}

/// `ZolaCrypto.paramKey` — strip a leading `1_`, take 16 chars at even indices
/// forward plus 16 chars at odd indices in reverse index order, as ASCII bytes.
///
/// A zcid is ASCII hex, so byte offsets and Swift `Character` offsets coincide.
/// Panics on a zcid with fewer than 32 chars, as the Swift version throws.
pub fn param_key(zcid: &str) -> Vec<u8> {
    let stripped = zcid.strip_prefix("1_").unwrap_or(zcid);
    let chars = stripped.as_bytes();
    assert!(chars.len() >= 32, "zcid too short ({})", chars.len());

    let mut key = Vec::with_capacity(32);
    for i in (0..chars.len()).step_by(2).take(16) {
        key.push(chars[i]);
    }
    for i in (0..chars.len()).rev().filter(|i| *i % 2 == 1).take(16) {
        key.push(chars[i]);
    }
    debug_assert_eq!(key.len(), 32);
    key
}

/// AES-CBC with PKCS#7 padding and an arbitrary 16-byte IV (Swift `aesCBC`).
/// Supports AES-128/192/256; returns an empty vector on invalid input.
pub fn aes_cbc_encrypt_iv(key: &[u8], iv: &[u8], plain: &[u8]) -> Vec<u8> {
    if iv.len() != 16 {
        return Vec::new();
    }
    let mut buf = plain.to_vec();
    buf.resize(plain.len() + 16, 0);
    let written = match key.len() {
        16 => Aes128CbcEnc::new(key.into(), iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()),
        24 => Aes192CbcEnc::new(key.into(), iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()),
        32 => Aes256CbcEnc::new(key.into(), iv.into()).encrypt_padded_mut::<Pkcs7>(&mut buf, plain.len()),
        _ => return Vec::new(),
    };
    match written {
        Ok(slice) => {
            let n = slice.len();
            buf.truncate(n);
            buf
        }
        Err(_) => Vec::new(),
    }
}

/// AES-CBC decrypt with PKCS#7 padding and an arbitrary 16-byte IV.
/// `None` on invalid key/IV/ciphertext or bad padding.
pub fn aes_cbc_decrypt_iv(key: &[u8], iv: &[u8], cipher: &[u8]) -> Option<Vec<u8>> {
    if iv.len() != 16 || cipher.is_empty() || cipher.len() % 16 != 0 {
        return None;
    }
    let mut buf = cipher.to_vec();
    let written = match key.len() {
        16 => Aes128CbcDec::new(key.into(), iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf),
        24 => Aes192CbcDec::new(key.into(), iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf),
        32 => Aes256CbcDec::new(key.into(), iv.into()).decrypt_padded_mut::<Pkcs7>(&mut buf),
        _ => return None,
    };
    let n = written.ok()?.len();
    buf.truncate(n);
    Some(buf)
}

/// `ZolaCrypto.generateZCID` — `1_` + UPPERCASE_HEX(AES-256-CBC(zero IV,
/// PKCS#7) of `<idfa>,<platform>,<ts_ms>`). Commas are stripped from idfa and
/// replaced with `_` in platform (as in `platformString`).
pub fn generate_zcid(
    idfa: &str,
    platform: &str,
    ts_ms: i64,
    identity_key_ascii: &str,
) -> String {
    let clean_idfa = idfa.replace(',', "");
    let clean_idfa = clean_idfa.trim();
    let clean_platform = platform.replace(',', "_");
    let clean_platform = clean_platform.trim();
    let plain = format!("{clean_idfa},{clean_platform},{ts_ms}");
    let ct = aes_cbc_encrypt_iv(
        identity_key_ascii.as_bytes(),
        &[0u8; 16],
        plain.as_bytes(),
    );
    format!("1_{}", hex_upper(&ct))
}

/// `ZolaCrypto.xorCyclic` — symmetric byte-wise XOR against a repeating key.
pub fn xor_cyclic(data: &[u8], key: &[u8]) -> Vec<u8> {
    if key.is_empty() {
        return data.to_vec();
    }
    data.iter()
        .enumerate()
        .map(|(i, b)| b ^ key[i % key.len()])
        .collect()
}

/// `ZolaCrypto.makeFailoverToken` — base64(xor(ASCII(`<srcId>;<frameLen>`),
/// ASCII(apiKey))). Callers pass the data length for sends or the whole frame
/// byte count for offline pulls (§3.5).
pub fn failover_token(src_id: i32, frame_len: usize, api_key: &str) -> String {
    let plain = format!("{src_id};{frame_len}");
    base64::engine::general_purpose::STANDARD.encode(xor_cyclic(plain.as_bytes(), api_key.as_bytes()))
}

/// AES-GCM seal with a 12-byte nonce; returns `(ciphertext, tag16)` separately
/// (Swift `AES.GCM.seal` exposes `ciphertext` and `tag` independently). Used by
/// `EncryptProtocolVer2` in `ZolaCrypto.swift:2265-2391`.
pub fn aes_gcm_seal_12(key: &[u8], nonce12: &[u8], plain: &[u8], aad: &[u8]) -> (Vec<u8>, Vec<u8>) {
    assert_eq!(nonce12.len(), 12, "AES-GCM nonce must be 12 bytes");
    let nonce = Nonce::<U12>::from_slice(nonce12);
    let payload = Payload { msg: plain, aad };
    let sealed = match key.len() {
        16 => Gcm128::new_from_slice(key)
            .expect("AES-128 key")
            .encrypt(nonce, payload)
            .expect("AES-GCM seal"),
        24 => Gcm192::new_from_slice(key)
            .expect("AES-192 key")
            .encrypt(nonce, payload)
            .expect("AES-GCM seal"),
        32 => Gcm256::new_from_slice(key)
            .expect("AES-256 key")
            .encrypt(nonce, payload)
            .expect("AES-GCM seal"),
        _ => panic!("invalid AES-GCM key length {}", key.len()),
    };
    let split = sealed.len() - 16;
    (sealed[..split].to_vec(), sealed[split..].to_vec())
}

/// Companion to [`aes_gcm_seal_12`] — opens a separately-supplied ct + tag.
pub fn aes_gcm_open_12(
    key: &[u8],
    nonce12: &[u8],
    aad: &[u8],
    ct: &[u8],
    tag: &[u8],
) -> Option<Vec<u8>> {
    if nonce12.len() != 12 || tag.len() != 16 {
        return None;
    }
    let nonce = Nonce::<U12>::from_slice(nonce12);
    let mut sealed = ct.to_vec();
    sealed.extend_from_slice(tag);
    let payload = Payload { msg: &sealed, aad };
    match key.len() {
        16 => Gcm128::new_from_slice(key).ok()?.decrypt(nonce, payload).ok(),
        24 => Gcm192::new_from_slice(key).ok()?.decrypt(nonce, payload).ok(),
        32 => Gcm256::new_from_slice(key).ok()?.decrypt(nonce, payload).ok(),
        _ => None,
    }
}

/// Raw X25519 shared secret (32 bytes), **without** HKDF — the socket's
/// `EncryptProtocolVer2` uses these bytes directly as the outer AES-GCM key
/// (`ZolaCrypto.swift:2287-2289`).
pub fn x25519_shared(our_secret32: &[u8], their_public32: &[u8]) -> [u8; 32] {
    let secret_bytes: [u8; 32] = our_secret32
        .try_into()
        .expect("X25519 secret must be 32 bytes");
    let public_bytes: [u8; 32] = their_public32
        .try_into()
        .expect("X25519 public key must be 32 bytes");
    let secret = StaticSecret::from(secret_bytes);
    let public = PublicKey::from(public_bytes);
    secret.diffie_hellman(&public).to_bytes()
}

/// `ZolaLogin.encryptPhoneBoundValue` — `md5(prefix + phone.lowercased())`
/// hex `[5..21]` used as 16 ASCII bytes (AES-128), CBC zero IV PKCS#7, then
/// UPPERCASE hex. Used for passwords, `doLogin` tokens and `getKeySet` tokens.
pub fn encrypt_phone_bound_value(value: &str, phone: &str, prefix: &str) -> String {
    let digest = md5_hex(format!("{prefix}{}", phone.to_lowercase()).as_bytes());
    let key = &digest.as_bytes()[5..21];
    hex_upper(&aes_cbc_encrypt_iv(key, &[0u8; 16], value.as_bytes()))
}

/// Convenience wrapper using the SDK's default password-key prefix.
pub fn encrypt_phone_bound_value_default(value: &str, phone: &str) -> String {
    encrypt_phone_bound_value(value, phone, DEFAULT_PHONE_BOUND_PREFIX)
}

/// gzip wrapper matching `ZolaTransport.gzipCompress` (zlib `15+16`, default
/// compression level). Pairs with `crate::crypto::zlib_inflate` for inflate.
pub fn gzip_compress(data: &[u8]) -> Vec<u8> {
    let mut encoder = GzEncoder::new(Vec::new(), Compression::default());
    if encoder.write_all(data).is_err() {
        return Vec::new();
    }
    encoder.finish().unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    // Golden vector from `Tests/ZolaKitTests/ZolaKitTests.swift:383-388`
    // (`testCryptoVectorsAndFrameCodecParity`), synthetic IDFA from
    // `ZolaConstants.swift:95-97`. This is a Swift-produced value, not derived
    // from this Rust code.
    const GOLDEN_ZCID: &str = "1_166DBF93CC1D91B465795984762712B0AA167703FF97280D3055408744E639F4F1408DC182A12753B9D08FC854AC79697DBCB304DA0B41582329736B39A00D2C0A80B69183E713FA16E48BF31233647D";
    const SYNTHETIC_IDFA: &str = "5A0C1E2D-7B3F-4C11-9D2E-0123456789AB";
    const SYNTHETIC_PLATFORM: &str = "iP16Pro_@26.3.1_@NJ"; // platformString(shortModel: "iP16Pro", osVersion: "26.3.1")

    #[test]
    fn generate_zcid_matches_swift_golden_vector() {
        let zcid = generate_zcid(
            SYNTHETIC_IDFA,
            SYNTHETIC_PLATFORM,
            1_700_000_000_000,
            DEFAULT_IDENTITY_CIPHER_KEY,
        );
        assert_eq!(zcid, GOLDEN_ZCID);
    }

    #[test]
    fn param_key_from_golden_zcid() {
        // Independently computed from the Swift golden zcid with the documented
        // even-forward / odd-reversed rule (see MOBILE-PROTOCOL-SPEC §3.2).
        const EXPECTED: &str = "16B9C19B6758721BD4323B46A373160A";
        let key = param_key(GOLDEN_ZCID);
        assert_eq!(key.len(), 32);
        assert_eq!(String::from_utf8(key).unwrap(), EXPECTED);
        // The optional "1_" prefix must not affect derivation.
        assert_eq!(param_key(GOLDEN_ZCID), param_key(&GOLDEN_ZCID[2..]));
    }

    #[test]
    fn make_signature_matches_independent_md5_and_ignores_sig() {
        // Synthetic params; expected MD5 computed independently (Python hashlib).
        let mut params = BTreeMap::new();
        params.insert("b".to_string(), "2".to_string());
        params.insert("a".to_string(), "1".to_string());
        params.insert("Sig".to_string(), "ignored".to_string());
        params.insert("sig".to_string(), "WRONG".to_string());
        assert_eq!(
            make_signature(&params, "s3cr3t"),
            "8e1c6840f433201bd163e3df0a906e88"
        );

        // Case-insensitive sort: "A" before "b" even though BTreeMap puts "A" first
        // here too; flipping insertion order cannot change the result.
        let mut ci = BTreeMap::new();
        ci.insert("b".to_string(), "2".to_string());
        ci.insert("A".to_string(), "1".to_string());
        assert_eq!(make_signature(&ci, ""), md5_hex(b"A=1b=2"));
    }

    #[test]
    fn encrypt_phone_bound_value_matches_openssl_vector() {
        // Key = md5(prefix + "+84909123456")[5..21] ASCII; ciphertext computed
        // independently with `openssl enc -aes-128-cbc` + PKCS#7 + zero IV.
        assert_eq!(
            encrypt_phone_bound_value_default("zk_unit_access_token_secret", "+84909123456"),
            "6FBC21DE73F76992FC30127D3066E88246686B7C1BD24AF2C7BBAF0D20A74CA9"
        );
    }

    #[test]
    fn cbc_arbitrary_iv_roundtrip() {
        for key_len in [16usize, 24, 32] {
            let key = vec![0x5Au8; key_len];
            let iv = [0x11u8; 16];
            for plain in [b"".as_slice(), b"0123456789abcdef".as_slice(), b"meow~".as_slice()] {
                let ct = aes_cbc_encrypt_iv(&key, &iv, plain);
                assert_eq!(ct.len() % 16, 0);
                assert_eq!(aes_cbc_decrypt_iv(&key, &iv, &ct).unwrap(), plain);
            }
        }
        // Wrong IV must not decrypt to the plaintext.
        let key = [7u8; 32];
        let ct = aes_cbc_encrypt_iv(&key, &[0u8; 16], b"kitty");
        assert_ne!(aes_cbc_decrypt_iv(&key, &[9u8; 16], &ct), Some(b"kitty".to_vec()));
        assert!(aes_cbc_decrypt_iv(&key, &[0u8; 16], &[]).is_none());
    }

    #[test]
    fn xor_cyclic_is_symmetric_and_matches_small_vector() {
        assert_eq!(xor_cyclic(b"abc", b"XY"), b"9;;");
        assert_eq!(xor_cyclic(&xor_cyclic(b"meow meow", HTTP_KEY_DATA), HTTP_KEY_DATA), b"meow meow");
        assert_eq!(xor_cyclic(b"abc", b""), b"abc"); // Swift: empty key -> identity
    }

    #[test]
    fn failover_token_matches_independent_vector_and_roundtrips() {
        let token = failover_token(100_000_101, 64, DEFAULT_API_KEY);
        assert_eq!(token, "AlJSCVQFAAQADw5X");
        let raw = base64::engine::general_purpose::STANDARD.decode(token).unwrap();
        assert_eq!(xor_cyclic(&raw, DEFAULT_API_KEY.as_bytes()), b"100000101;64");
    }

    #[test]
    fn gcm_seal_open_roundtrip_and_tamper_detection() {
        let key = [0x42u8; 32];
        let nonce = [0x11u8; 12];
        let aad = b"zalo-aad";
        let plain = b"mrrp~ secret frame";
        let (ct, tag) = aes_gcm_seal_12(&key, &nonce, plain, aad);
        assert_eq!(ct.len(), plain.len());
        assert_eq!(tag.len(), 16);
        assert_eq!(aes_gcm_open_12(&key, &nonce, aad, &ct, &tag).unwrap(), plain);
        assert!(aes_gcm_open_12(&key, &nonce, b"wrong-aad", &ct, &tag).is_none());
        let mut bad_tag = tag;
        bad_tag[0] ^= 1;
        assert!(aes_gcm_open_12(&key, &nonce, aad, &ct, &bad_tag).is_none());
    }

    #[test]
    fn x25519_shared_matches_rfc7748_vector() {
        // RFC 7748 §6.1 — a public, independently published X25519 vector.
        let alice_secret = hex_decode("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
        let bob_public = hex_decode("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
        let expected = "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742";
        let shared = x25519_shared(&alice_secret, &bob_public);
        assert_eq!(
            shared.iter().map(|b| format!("{b:02x}")).collect::<String>(),
            expected
        );
    }

    #[test]
    fn gzip_compress_roundtrips_through_existing_inflate() {
        let plain = b"nyaaa~ gzip me, please!! ".repeat(40);
        let gz = gzip_compress(&plain);
        assert_eq!(&gz[..2], &[0x1f, 0x8b]); // gzip magic
        assert_eq!(crate::crypto::zlib_inflate(&gz).unwrap(), plain);
    }

    fn hex_decode(s: &str) -> Vec<u8> {
        (0..s.len())
            .step_by(2)
            .map(|i| u8::from_str_radix(&s[i..i + 2], 16).unwrap())
            .collect()
    }
}
