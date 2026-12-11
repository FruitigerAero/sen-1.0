//! TRUE Zalo Mobile socket wire-frame codec (ZolaCrypto.swift:2262-2395).
//!
//! Pure crypto only — no sockets, no tokio. Converts a raw `ChatElement`
//! (see [`crate::mobile_protocol::frames::pack_chat_element`]) into the AES-GCM
//! wire frames the native client sends over its raw TCP socket, and back.
//!
//! * `seal_authen_frame` — cmd 1/sub 5 AUTHEN, double-GCM (`wireType 0x08`).
//! * `seal_frame` / `open_frame` — post-auth single-GCM (`wireType 0x04`).
//! * `open_authen_frame` — loopback/test verifier for the `0x08` frame.

use crate::mobile_protocol::crypto::{aes_gcm_open_12, aes_gcm_seal_12, x25519_shared};
use base64::Engine;
use x25519_dalek::{PublicKey, StaticSecret};

/// 12 random bytes for AES-GCM (uuid v4 already gives us OS randomness).
pub fn make_nonce(provided: Option<&[u8]>) -> Result<[u8; 12], String> {
    if let Some(n) = provided {
        if n.len() != 12 {
            return Err(format!("nonce must be 12 bytes, got {}", n.len()));
        }
        let mut out = [0u8; 12];
        out.copy_from_slice(n);
        return Ok(out);
    }
    let a = uuid::Uuid::new_v4();
    let mut out = [0u8; 12];
    out.copy_from_slice(&a.as_bytes()[..12]);
    Ok(out)
}

/// 32 random bytes for an ephemeral X25519 secret (two uuid v4's).
pub fn random_key32() -> [u8; 32] {
    let a = uuid::Uuid::new_v4();
    let b = uuid::Uuid::new_v4();
    let mut out = [0u8; 32];
    out[..16].copy_from_slice(a.as_bytes());
    out[16..].copy_from_slice(b.as_bytes());
    out
}

fn check_chat_element(ce: &[u8]) -> Result<u8, String> {
    if ce.len() < 23 {
        return Err(format!("ChatElement too short ({} < 23)", ce.len()));
    }
    let frame_size = u32::from_le_bytes([ce[0], ce[1], ce[2], ce[3]]) as usize;
    if frame_size != ce.len() {
        return Err(format!(
            "ChatElement frameSize mismatch ({} != {})",
            frame_size,
            ce.len()
        ));
    }
    let version = ce[4];
    if version != 1 && version != 2 {
        return Err(format!("unsupported ChatElement version {}", version));
    }
    Ok(version)
}

/// Double-GCM AUTHEN frame (`ZolaCrypto.sealAuthenFrame`, :2262).
///
/// * `server_pub_b64` — base64 32-byte Curve25519 public key from the session's
///   `socketServers[]`.
/// * `current_key` — base64-decoded `keySetValue` (AES-256 key, 32 bytes).
/// * `eph_priv32` — our ephemeral X25519 secret; pass [`random_key32`] normally.
/// * `inner_nonce` / `outer_nonce` — optional fixed 12-byte nonces (tests only).
pub fn seal_authen_frame(
    chat_element: &[u8],
    server_pub_b64: &str,
    current_key: &[u8],
    key_set_id: &str,
    eph_priv32: &[u8],
    inner_nonce: Option<&[u8]>,
    outer_nonce: Option<&[u8]>,
) -> Result<Vec<u8>, String> {
    let version = check_chat_element(chat_element)?;
    let srv_pub = base64::engine::general_purpose::STANDARD
        .decode(server_pub_b64.trim())
        .map_err(|e| format!("bad server pub base64: {}", e))?;
    if srv_pub.len() != 32 {
        return Err(format!("server pub must decode to 32 bytes, got {}", srv_pub.len()));
    }
    if eph_priv32.len() != 32 {
        return Err("eph_priv32 must be 32 bytes".into());
    }

    let shared = x25519_shared(eph_priv32, &srv_pub);

    // Inner GCM over CE[5..].
    let inner_nonce = make_nonce(inner_nonce)?;
    let (inner_ct, inner_tag) = aes_gcm_seal_12(current_key, &inner_nonce, &chat_element[5..], &[]);

    // plainOuter = innerCT || innerTag || innerNonce || ASCII(keySetId) || u8(len)
    let ks_id = key_set_id.as_bytes();
    if ks_id.len() > u8::MAX as usize {
        return Err("keySetId too long".into());
    }
    let mut plain_outer = Vec::with_capacity(inner_ct.len() + 29 + ks_id.len());
    plain_outer.extend_from_slice(&inner_ct);
    plain_outer.extend_from_slice(&inner_tag);
    plain_outer.extend_from_slice(&inner_nonce);
    plain_outer.extend_from_slice(ks_id);
    plain_outer.push(ks_id.len() as u8);

    // Outer GCM with the X25519 shared secret.
    let outer_nonce = make_nonce(outer_nonce)?;
    let (outer_ct, outer_tag) = aes_gcm_seal_12(&shared, &outer_nonce, &plain_outer, &[]);

    let eph_secret = StaticSecret::from(<[u8; 32]>::try_from(eph_priv32).unwrap());
    let eph_pub = PublicKey::from(&eph_secret);
    let wire_type = version.wrapping_add(6); // 2 -> 0x08, 1 -> 0x07
    let total = 5 + outer_ct.len() + 16 + 12 + 32 + 32;

    let mut out = Vec::with_capacity(total);
    out.extend_from_slice(&(total as u32).to_le_bytes());
    out.push(wire_type);
    out.extend_from_slice(&outer_ct);
    out.extend_from_slice(&outer_tag);
    out.extend_from_slice(&outer_nonce);
    out.extend_from_slice(eph_pub.as_bytes());
    out.extend_from_slice(&srv_pub);
    Ok(out)
}

/// Post-auth single-GCM seal (`ZolaCrypto.sealFrame`, :2323).
pub fn seal_frame(chat_element: &[u8], current_key: &[u8], nonce: Option<&[u8]>) -> Result<Vec<u8>, String> {
    let version = check_chat_element(chat_element)?;
    let nonce = make_nonce(nonce)?;
    let (ct, tag) = aes_gcm_seal_12(current_key, &nonce, &chat_element[5..], &[]);
    let wire_type = version.wrapping_add(2); // 2 -> 0x04, 1 -> 0x03
    let total = 5 + ct.len() + 16 + 12;
    let mut out = Vec::with_capacity(total);
    out.extend_from_slice(&(total as u32).to_le_bytes());
    out.push(wire_type);
    out.extend_from_slice(&ct);
    out.extend_from_slice(&tag);
    out.extend_from_slice(&nonce);
    Ok(out)
}

/// Post-auth single-GCM open (`ZolaCrypto.openFrame`, :2353). Retries
/// `previous_key` on tag failure (key rotation). Returns the reconstructed
/// ChatElement bytes (u32LE frameSize || u8 version || plaintext).
pub fn open_frame(wire: &[u8], current_key: &[u8], previous_key: Option<&[u8]>) -> Result<Vec<u8>, String> {
    if wire.len() < 51 {
        return Err(format!("encrypted socket frame too short ({} < 51)", wire.len()));
    }
    let total = u32::from_le_bytes([wire[0], wire[1], wire[2], wire[3]]) as usize;
    if total != wire.len() {
        return Err(format!("wire length mismatch ({} != {})", total, wire.len()));
    }
    let wire_type = wire[4];
    if wire_type != 3 && wire_type != 4 {
        return Err(format!("unsupported inbound wireType {}", wire_type));
    }
    let ct_end = wire.len() - 28;
    let tag_end = wire.len() - 12;
    let ct = &wire[5..ct_end];
    let tag = &wire[ct_end..tag_end];
    let nonce = &wire[tag_end..];

    let plain = match aes_gcm_open_12(current_key, nonce, &[], ct, tag) {
        Some(p) => p,
        None => match previous_key.and_then(|k| aes_gcm_open_12(k, nonce, &[], ct, tag)) {
            Some(p) => p,
            None => return Err(format!("AES-GCM auth failed on socket frame (wireType={})", wire_type)),
        },
    };

    let ce_size = wire.len() - 28;
    let ce_version = wire_type.wrapping_sub(2);
    let mut out = Vec::with_capacity(ce_size);
    out.extend_from_slice(&(ce_size as u32).to_le_bytes());
    out.push(ce_version);
    out.extend_from_slice(&plain);
    Ok(out)
}

/// Loopback verifier for the double-GCM AUTHEN frame (`openAuthenFrame`, :2393).
/// Returns `(reconstructed_chat_element, key_set_id)`.
pub fn open_authen_frame(
    wire: &[u8],
    current_key: &[u8],
    eph_priv32: &[u8],
) -> Result<(Vec<u8>, String), String> {
    if wire.len() < 5 + 16 + 12 + 32 + 32 {
        return Err("AUTHEN wire frame too short".into());
    }
    let total = u32::from_le_bytes([wire[0], wire[1], wire[2], wire[3]]) as usize;
    if total != wire.len() {
        return Err(format!("wire length mismatch ({} != {})", total, wire.len()));
    }
    let wire_type = wire[4];
    if wire_type != 7 && wire_type != 8 {
        return Err(format!("unsupported AUTHEN wireType {}", wire_type));
    }
    // Layout: u32LE | u8 | outerCT | outerTag(16) | outerNonce(12) | ephPub(32) | srvPub(32)
    let body_end = wire.len() - 64;
    let ct_end = body_end - 28;
    let tag_end = body_end - 12;
    let outer_ct = &wire[5..ct_end];
    let outer_tag = &wire[ct_end..tag_end];
    let outer_nonce = &wire[tag_end..body_end];
    let srv_pub = &wire[wire.len() - 32..];

    if eph_priv32.len() != 32 {
        return Err("eph_priv32 must be 32 bytes".into());
    }
    let shared = x25519_shared(eph_priv32, srv_pub);
    let plain_outer = aes_gcm_open_12(&shared, outer_nonce, &[], outer_ct, outer_tag)
        .ok_or_else(|| "AUTHEN outer GCM auth failed".to_string())?;
    if plain_outer.len() < 28 + 1 {
        return Err("AUTHEN plainOuter too short".into());
    }
    let ks_len = *plain_outer.last().unwrap() as usize;
    if plain_outer.len() < 28 + ks_len + 1 {
        return Err("AUTHEN plainOuter keySetId truncated".into());
    }
    let ks_start = plain_outer.len() - 1 - ks_len;
    let key_set_id = String::from_utf8_lossy(&plain_outer[ks_start..ks_start + ks_len]).into_owned();
    let inner_blob = &plain_outer[..ks_start]; // innerCT || innerTag(16) || innerNonce(12)
    if inner_blob.len() < 28 {
        return Err("AUTHEN inner blob too short".into());
    }
    let inner_ct_end = inner_blob.len() - 28;
    let inner_tag_end = inner_blob.len() - 12;
    let inner_ct = &inner_blob[..inner_ct_end];
    let inner_tag = &inner_blob[inner_ct_end..inner_tag_end];
    let inner_nonce = &inner_blob[inner_tag_end..];
    let ce_body = aes_gcm_open_12(current_key, inner_nonce, &[], inner_ct, inner_tag)
        .ok_or_else(|| "AUTHEN inner GCM auth failed".to_string())?;

    let ce_size = 5 + ce_body.len();
    let ce_version = wire_type.wrapping_sub(6);
    let mut ce = Vec::with_capacity(ce_size);
    ce.extend_from_slice(&(ce_size as u32).to_le_bytes());
    ce.push(ce_version);
    ce.extend_from_slice(&ce_body);
    Ok((ce, key_set_id))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample_ce(body: &[u8]) -> Vec<u8> {
        // ChatElement frames must be >= 23 bytes; pad the body to keep tests valid.
        let mut padded = body.to_vec();
        if padded.len() < 18 {
            padded.resize(18, 0);
        }
        let mut ce = Vec::new();
        ce.extend_from_slice(&((5 + padded.len()) as u32).to_le_bytes());
        ce.push(2); // version
        ce.extend_from_slice(&padded);
        ce
    }

    #[test]
    fn nonce_helpers() {
        assert_eq!(make_nonce(Some(&[7u8; 12])).unwrap(), [7u8; 12]);
        assert!(make_nonce(Some(&[0u8; 5])).is_err());
        assert_eq!(make_nonce(None).unwrap().len(), 12);
        assert_eq!(random_key32().len(), 32);
        assert_ne!(random_key32(), random_key32());
    }

    #[test]
    fn seal_open_frame_roundtrip() {
        let key = [0x11u8; 32];
        let ce = sample_ce(&[1, 2, 3, 4, 5, 6, 7, 8]);
        let wire = seal_frame(&ce, &key, Some(&[9u8; 12])).unwrap();
        assert_eq!(wire[4], 0x04);
        let opened = open_frame(&wire, &key, None).unwrap();
        assert_eq!(opened, ce);
    }

    #[test]
    fn open_frame_retries_previous_key() {
        let old_key = [0x22u8; 32];
        let new_key = [0x33u8; 32];
        let ce = sample_ce(b"rotating keys");
        let wire = seal_frame(&ce, &old_key, Some(&[1u8; 12])).unwrap();
        assert!(open_frame(&wire, &new_key, None).is_err());
        let opened = open_frame(&wire, &new_key, Some(&old_key)).unwrap();
        assert_eq!(opened, ce);
    }

    #[test]
    fn authen_double_gcm_roundtrip() {
        let eph = random_key32();
        let server_secret = random_key32();
        let server_secret_obj = StaticSecret::from(server_secret);
        let server_public = PublicKey::from(&server_secret_obj);
        let srv_pub_b64 = base64::engine::general_purpose::STANDARD.encode(server_public.as_bytes());

        // The shared secret the server would derive (eph public x server secret).
        let eph_secret_obj = StaticSecret::from(<[u8; 32]>::try_from(eph).unwrap());
        let eph_public = PublicKey::from(&eph_secret_obj);
        // current_key is the session key; use it for both inner GCM and as the
        // verifier's current key (openAuthenFrame uses it for the inner layer).
        let current_key = [0x44u8; 32];
        let ce = sample_ce(&[0xAA, 0xBB, 0xCC]);

        let wire = seal_authen_frame(
            &ce,
            &srv_pub_b64,
            &current_key,
            "keyset-42",
            &eph,
            Some(&[3u8; 12]),
            Some(&[4u8; 12]),
        )
        .unwrap();
        assert_eq!(wire[4], 0x08);

        // Verify outer GCM decrypts with the X25519 shared secret derived from
        // the server side, and reconstruct the CE.
        let shared = x25519_shared(&server_secret, eph_public.as_bytes());
        let body_end = wire.len() - 64;
        let ct_end = body_end - 28;
        let tag_end = body_end - 12;
        let outer_plain = aes_gcm_open_12(
            &shared,
            &wire[tag_end..body_end],
            &[],
            &wire[5..ct_end],
            &wire[ct_end..tag_end],
        )
        .unwrap();
        assert!(String::from_utf8_lossy(&outer_plain).contains("keyset-42"));

        // open_authen_frame uses `eph_priv32` as the CLIENT secret to derive the
        // same shared secret as seal (both sides know client priv + server pub).
        let (opened_ce, ks) = open_authen_frame(&wire, &current_key, &eph).unwrap();
        assert_eq!(opened_ce, ce);
        assert_eq!(ks, "keyset-42");
    }

    #[test]
    fn rejects_bad_frames() {
        let key = [0x55u8; 32];
        assert!(seal_frame(&[0u8; 4], &key, None).is_err());
        assert!(open_frame(&[0u8; 10], &key, None).is_err());
        let mut wire = seal_frame(&sample_ce(b"ok"), &key, Some(&[0u8; 12])).unwrap();
        wire[3] ^= 1; // corrupt length
        assert!(open_frame(&wire, &key, None).is_err());
    }
}
