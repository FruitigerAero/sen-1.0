//! Byte-exact port of ZolaKit's HTTP failover and ChatElement frame codecs.
//! No new dependencies: everything builds on `crypto::xor_cyclic`.

use super::crypto::{xor_cyclic, CHECKSUM_MAGIC, HTTP_FAILOVER_VERSION, HTTP_KEY_DATA, SOCKET_KEY_DATA};

fn extend_i32(out: &mut Vec<u8>, v: i32) { out.extend_from_slice(&v.to_le_bytes()); }
fn extend_i64(out: &mut Vec<u8>, v: i64) { out.extend_from_slice(&v.to_le_bytes()); }
fn extend_i16(out: &mut Vec<u8>, v: i16) { out.extend_from_slice(&v.to_le_bytes()); }
fn extend_u32(out: &mut Vec<u8>, v: u32) { out.extend_from_slice(&v.to_le_bytes()); }
fn extend_u16(out: &mut Vec<u8>, v: u16) { out.extend_from_slice(&v.to_le_bytes()); }

fn read_u16(b: &[u8], at: usize) -> Result<u16, String> {
    let s = b.get(at..at + 2).ok_or("short u16")?;
    Ok(u16::from_le_bytes([s[0], s[1]]))
}
fn read_i16(b: &[u8], at: usize) -> Result<i16, String> {
    let s = b.get(at..at + 2).ok_or("short i16")?;
    Ok(i16::from_le_bytes([s[0], s[1]]))
}
fn read_u32(b: &[u8], at: usize) -> Result<u32, String> {
    let s = b.get(at..at + 4).ok_or("short u32")?;
    Ok(u32::from_le_bytes([s[0], s[1], s[2], s[3]]))
}
fn read_i32(b: &[u8], at: usize) -> Result<i32, String> {
    let s = b.get(at..at + 4).ok_or("short i32")?;
    Ok(i32::from_le_bytes([s[0], s[1], s[2], s[3]]))
}
fn read_i64(b: &[u8], at: usize) -> Result<i64, String> {
    let s = b.get(at..at + 8).ok_or("short i64")?;
    Ok(i64::from_le_bytes([s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]]))
}

/// `encryptHTTPData` / `xorHTTPData`: XOR payload with keystream derived from
/// LE32(frameSize) then LE32(srcId), cycling `keyData`. Symmetric for enc/dec.
pub fn encrypt_http_data(payload: &[u8], src_id: i32, frame_size: u32, key_data: &[u8]) -> Vec<u8> {
    let k1 = xor_cyclic(key_data, &frame_size.to_le_bytes());
    let k2 = xor_cyclic(&k1, &src_id.to_le_bytes());
    xor_cyclic(payload, &k2)
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct FailoverFrame {
    pub frame_bytes: Vec<u8>,
    pub cmd: i16,
    pub sub_cmd: i8,
    pub frame_size: u32,
    pub data_length: usize,
    pub checksum: u32,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct UnpackedFailoverFrame {
    pub frame_size: u32,
    pub version: i8,
    pub checksum: u32,
    pub src_id: i32,
    pub cmd: i16,
    pub sub_cmd: i8,
    pub session_key: String,
    pub des_id: i32,
    pub global_msg_id: i64,
    pub body_data: Vec<u8>,
}

/// Port of `packHttpFailoverFrame` (ZolaCrypto.swift:640).
pub fn pack_failover_frame(
    src_id: i32,
    des_id: i32,
    global_msg_id: i64,
    sub_cmd: i8,
    body: &[u8],
    session_key: &str,
    e2ee: bool,
    http_key: &[u8],
) -> Result<FailoverFrame, String> {
    if body.len() > u16::MAX as usize {
        return Err(format!("bodyData exceeds u16 limit ({})", body.len()));
    }
    let cmd: i16 = if e2ee { 10130 } else { 130 };
    let sk = session_key.as_bytes();
    let session_size = sk.len() as u16;

    let mut inner = Vec::new();
    if !e2ee { extend_i32(&mut inner, des_id); }
    extend_i64(&mut inner, global_msg_id);
    if !e2ee {
        inner.push(sub_cmd as u8);
        extend_u16(&mut inner, body.len() as u16);
    }
    inner.extend_from_slice(body);

    let data_len = sk.len() + inner.len() + 3 - if e2ee { 1 } else { 0 };
    let frame_size = (data_len + 16) as u32;
    let sum = (src_id as i64).wrapping_add(cmd as i64).wrapping_add(sub_cmd as i64);
    let checksum = (sum as u32) ^ CHECKSUM_MAGIC;

    let mut header = Vec::with_capacity(16);
    extend_u32(&mut header, frame_size);
    header.push(HTTP_FAILOVER_VERSION as u8);
    extend_u32(&mut header, checksum);
    extend_i32(&mut header, src_id);
    extend_i16(&mut header, cmd);
    header.push(sub_cmd as u8);

    let mut plain = Vec::with_capacity(data_len);
    extend_u16(&mut plain, session_size);
    plain.extend_from_slice(sk);
    if !e2ee { plain.push(1); }
    plain.extend_from_slice(&inner);

    let enc = encrypt_http_data(&plain, src_id, frame_size, http_key);
    let mut frame_bytes = header;
    frame_bytes.extend_from_slice(&enc);
    Ok(FailoverFrame { frame_bytes, cmd, sub_cmd, frame_size, data_length: data_len, checksum })
}

/// Port of `unpackHttpFailoverFrame` (ZolaCrypto.swift:715).
pub fn unpack_failover_frame(raw: &[u8], http_key: &[u8]) -> Result<UnpackedFailoverFrame, String> {
    if raw.len() < 16 {
        return Err(format!("HTTP failover frame too short ({} < 16)", raw.len()));
    }
    let frame_size = read_u32(raw, 0)?;
    let version = raw[4] as i8;
    let checksum = read_u32(raw, 5)?;
    let src_id = read_i32(raw, 9)?;
    let cmd = read_i16(raw, 13)?;
    let sub_cmd = raw[15] as i8;

    if frame_size as usize != raw.len() {
        return Err(format!("Frame size mismatch: header={} actual={}", frame_size, raw.len()));
    }
    let expected = ((src_id as i64).wrapping_add(cmd as i64).wrapping_add(sub_cmd as i64) as u32) ^ CHECKSUM_MAGIC;
    if checksum != expected { return Err("HTTP failover checksum mismatch".into()); }

    let plain = encrypt_http_data(&raw[16..], src_id, frame_size, http_key);
    let sk_len = read_u16(&plain, 0)? as usize;
    if 2 + sk_len > plain.len() { return Err("Truncated sessionKey in failover frame".into()); }
    let session_key = String::from_utf8_lossy(&plain[2..2 + sk_len]).to_string();
    let is_e2ee = cmd == 10130;
    let mut pos = 2 + sk_len;

    let (des_id, global_msg_id, inner_sub_cmd, body_data) = if cmd == 115 {
        (0, 0, sub_cmd, if pos < plain.len() { plain[pos..].to_vec() } else { Vec::new() })
    } else if !is_e2ee {
        pos += 1;
        let des = read_i32(&plain, pos)?;
        let gmi = read_i64(&plain, pos + 4)?;
        let inner_sub = plain[pos + 12] as i8;
        let body_len = read_u16(&plain, pos + 13)? as usize;
        pos += 15;
        if pos + body_len > plain.len() { return Err("Truncated bodyData in failover frame".into()); }
        (des, gmi, inner_sub, plain[pos..pos + body_len].to_vec())
    } else {
        let gmi = read_i64(&plain, pos)?;
        (0, gmi, sub_cmd, plain[pos + 8..].to_vec())
    };

    Ok(UnpackedFailoverFrame {
        frame_size, version, checksum, src_id, cmd, sub_cmd: inner_sub_cmd, session_key,
        des_id, global_msg_id, body_data,
    })
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ChatElementFrame {
    pub payload: Vec<u8>,
    pub frame_size: u32,
    pub checksum: u32,
    pub header_length: usize,
}

/// A decoded inbound ChatElement (ZolaCrypto.swift:1575 `unpackChatElementFrame`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct UnpackedChatElement {
    pub version: i8,
    pub need_ack: u8,
    pub msg_type: i8,
    pub seq_id: i32,
    pub src_id: i32,
    pub src_type: i8,
    pub cmd: i16,
    pub sub_cmd: i8,
    pub des_id: i32,
    pub des_type: i8,
    pub global_msg_id: i64,
    pub ret_code: i32,
    pub body: Vec<u8>,
}

/// Mirror of `packChatElementFrame`: validates checksum, decodes all header
/// variants (23 / 36 / 27 bytes), XOR-decrypts the body with `socket_key`
/// (unless empty or version 1). gzip/zlib decompression is left to the caller
/// for non-ACK frames (needs flate2 + format sniffing).
pub fn unpack_chat_element(ce: &[u8], src_id: i32, socket_key: &[u8]) -> Result<UnpackedChatElement, String> {
    if ce.len() < 23 {
        return Err(format!("ChatElement too short ({} < 23)", ce.len()));
    }
    let frame_size = read_u32(ce, 0)? as usize;
    if frame_size != ce.len() {
        return Err(format!("frameSize mismatch ({} != {})", frame_size, ce.len()));
    }
    let version = ce[4] as i8;
    let checksum = read_u32(ce, 5)?;
    let need_ack = ce[9];
    let msg_type = ce[10] as i8;
    let seq_id = read_i32(ce, 11)?;
    let in_src_id = read_i32(ce, 15)?;
    let src_type = ce[19] as i8;
    let cmd = read_i16(ce, 20)?;
    let sub_cmd = ce[22] as i8;
    let has_ret = msg_type == 3 || msg_type == 4;
    let hdr_len = if msg_type == 2 { 36 } else if has_ret { 27 } else { 23 };
    if ce.len() < hdr_len {
        return Err(format!("ChatElement shorter than {} byte header", hdr_len));
    }
    let mut des_id = 0i32;
    let mut des_type = 0i8;
    let mut global_msg_id = 0i64;
    let mut ret_code = 0i32;
    if msg_type == 2 {
        des_id = read_i32(ce, 23)?;
        des_type = ce[27] as i8;
        global_msg_id = read_i64(ce, 28)?;
    } else if has_ret {
        ret_code = read_i32(ce, 23)?;
    }

    let mut base = (need_ack as i64)
        .wrapping_add(msg_type as i64)
        .wrapping_add(seq_id as i64)
        .wrapping_add(in_src_id as i64)
        .wrapping_add(src_type as i64)
        .wrapping_add(cmd as i64)
        .wrapping_add(sub_cmd as i64);
    if msg_type == 2 {
        base = base.wrapping_add(des_id as i64).wrapping_add(des_type as i64).wrapping_add(global_msg_id);
    }
    if has_ret { base = base.wrapping_add(ret_code as i64); }
    let expected = (base as u32) ^ CHECKSUM_MAGIC;
    if checksum != expected {
        return Err(format!("ChatElement checksum mismatch ({:#x} != {:#x})", checksum, expected));
    }

    let enc = &ce[hdr_len..];
    let body = if enc.is_empty() || version == 1 {
        enc.to_vec()
    } else {
        // Body XOR keystream uses the frame's own srcId, not our local id.
        encrypt_http_data(enc, in_src_id, frame_size as u32, socket_key)
    };
    let _ = src_id; // caller-supplied id kept for API symmetry with Swift.
    Ok(UnpackedChatElement {
        version, need_ack, msg_type, seq_id, src_id: in_src_id, src_type, cmd, sub_cmd,
        des_id, des_type, global_msg_id, ret_code, body,
    })
}

/// Port of `packChatElementFrame` (ZolaCrypto.swift:1466) and the server-reply
/// variant `packServerChatElementFrame` (`:1511`). `has_ret_code` selects the
/// 27-byte msgType 3/4 header; msgType 2 uses the 36-byte header with des/gmi.
#[allow(clippy::too_many_arguments)]
pub fn pack_chat_element(
    body: &[u8],
    src_id: i32,
    src_type: i8,
    msg_type: i8,
    cmd: i16,
    sub_cmd: i8,
    seq_id: i32,
    need_ack: u8,
    des_id: i32,
    des_type: i8,
    global_msg_id: i64,
    ret_code: i32,
    version: i8,
    socket_key: &[u8],
) -> ChatElementFrame {
    let has_ret_code = msg_type == 3 || msg_type == 4;
    let hdr_len = if msg_type == 2 { 36 } else if has_ret_code { 27 } else { 23 };
    let frame_size = (hdr_len + body.len()) as u32;
    let norm_ack = if need_ack != 0 { 1i64 } else { 0 };
    let mut base = norm_ack
        .wrapping_add(msg_type as i64)
        .wrapping_add(seq_id as i64)
        .wrapping_add(src_id as i64)
        .wrapping_add(src_type as i64)
        .wrapping_add(cmd as i64)
        .wrapping_add(sub_cmd as i64);
    if msg_type == 2 {
        base = base.wrapping_add(des_id as i64).wrapping_add(des_type as i64).wrapping_add(global_msg_id);
    }
    if has_ret_code { base = base.wrapping_add(ret_code as i64); }
    let checksum = (base as u32) ^ CHECKSUM_MAGIC;

    let mut hdr = Vec::with_capacity(hdr_len);
    extend_u32(&mut hdr, frame_size);
    hdr.push(version as u8);
    extend_u32(&mut hdr, checksum);
    hdr.push(need_ack);
    hdr.push(msg_type as u8);
    extend_i32(&mut hdr, seq_id);
    extend_i32(&mut hdr, src_id);
    hdr.push(src_type as u8);
    extend_i16(&mut hdr, cmd);
    hdr.push(sub_cmd as u8);
    if msg_type == 2 {
        extend_i32(&mut hdr, des_id);
        hdr.push(des_type as u8);
        extend_i64(&mut hdr, global_msg_id);
    }
    if has_ret_code { extend_i32(&mut hdr, ret_code); }

    let enc = if body.is_empty() || version == 1 {
        body.to_vec()
    } else {
        encrypt_http_data(body, src_id, frame_size, socket_key)
    };
    let mut payload = hdr;
    payload.extend_from_slice(&enc);
    ChatElementFrame { payload, frame_size, checksum, header_length: hdr_len }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn http_data_roundtrip() {
        let data = b"hello zalo mobile";
        let enc = encrypt_http_data(data, 12345, 99, HTTP_KEY_DATA);
        assert_ne!(&enc, data);
        let dec = encrypt_http_data(&enc, 12345, 99, HTTP_KEY_DATA);
        assert_eq!(&dec, data);
    }

    #[test]
    fn failover_pack_unpack_normal() {
        let frame = pack_failover_frame(
            12345, 999, 555, 1, b"hi there", "SESSIONKEY012345", false, HTTP_KEY_DATA,
        ).unwrap();
        assert_eq!(frame.frame_bytes.len(), frame.frame_size as usize);
        assert_eq!(frame.cmd, 130);
        let up = unpack_failover_frame(&frame.frame_bytes, HTTP_KEY_DATA).unwrap();
        assert_eq!(up.src_id, 12345);
        assert_eq!(up.cmd, 130);
        assert_eq!(up.sub_cmd, 1);
        assert_eq!(up.session_key, "SESSIONKEY012345");
        assert_eq!(up.des_id, 999);
        assert_eq!(up.global_msg_id, 555);
        assert_eq!(up.body_data, b"hi there");
    }

    #[test]
    fn failover_pack_unpack_e2ee() {
        let frame = pack_failover_frame(
            42, 0, 777, 0, b"encrypted-payload", "E2EESESSION", true, HTTP_KEY_DATA,
        ).unwrap();
        assert_eq!(frame.cmd, 10130);
        let up = unpack_failover_frame(&frame.frame_bytes, HTTP_KEY_DATA).unwrap();
        assert_eq!(up.global_msg_id, 777);
        assert_eq!(up.body_data, b"encrypted-payload");
    }

    #[test]
    fn failover_rejects_bad_size_and_checksum() {
        let frame = pack_failover_frame(1, 2, 3, 1, b"x", "SK", false, HTTP_KEY_DATA).unwrap();
        assert!(unpack_failover_frame(&frame.frame_bytes[..10], HTTP_KEY_DATA).is_err());
        let mut bad = frame.frame_bytes.clone();
        bad[3] ^= 0xFF; // corrupt frameSize in header
        assert!(unpack_failover_frame(&bad, HTTP_KEY_DATA).is_err());
    }

    #[test]
    fn chat_element_header_sizes_and_checksum() {
        let base = pack_chat_element(b"abc", 10, 3, 1, 113, 1, 1, 1, 0, 0, 0, 0, 2, SOCKET_KEY_DATA);
        assert_eq!(base.header_length, 23);
        assert_eq!(base.payload.len(), 23 + 3);
        let group = pack_chat_element(b"abc", 10, 3, 2, 201, 1, 2, 1, 99, 4, 1234, 0, 2, SOCKET_KEY_DATA);
        assert_eq!(group.header_length, 36);
        assert_eq!(group.frame_size as usize, 36 + 3);
        let reply = pack_chat_element(b"ok", 10, 3, 3, 113, 0, 1, 0, 0, 0, 0, 0, 2, SOCKET_KEY_DATA);
        assert_eq!(reply.header_length, 27);
        // Checksum must be stable and non-trivial.
        assert_ne!(reply.checksum, 0);
        let reply2 = pack_chat_element(b"ok", 10, 3, 3, 113, 0, 1, 0, 0, 0, 0, 0, 2, SOCKET_KEY_DATA);
        assert_eq!(reply.checksum, reply2.checksum);
    }

    #[test]
    fn chat_element_empty_body_not_encrypted() {
        let frame = pack_chat_element(b"", 10, 3, 1, 2, 2, 1, 0, 0, 0, 0, 0, 2, SOCKET_KEY_DATA);
        assert_eq!(frame.payload.len(), 23);
    }
}
