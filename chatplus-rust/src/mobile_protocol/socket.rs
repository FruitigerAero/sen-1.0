//! Raw-TCP UXChatSocket transport (ZolaVoipSocket.swift).
//!
//! The native mobile client does **not** use WebSocket/TLS — it speaks a
//! binary protocol over a plain TCP socket (ports 443/8080) with a fake HTTP
//! GET preamble, then double-GCM `AUTHEN` (cmd 1 / sub 5). This module owns
//! that connection lifecycle; frame codecs live in `frames`/`socket_crypto`.
//!
//! Ponytail note: this is the smallest loop that does connect → auth →
//! send-and-wait → heartbeat. Fancy reconnect/backoff policies are deliberately
//! left to the caller until real-device testing shows they're needed.

use super::crypto::{xor_cyclic, SOCKET_KEY_DATA};
use super::frames::{pack_chat_element, unpack_chat_element, UnpackedChatElement};
use super::socket_crypto::{
    open_frame, seal_authen_frame, seal_frame, random_key32,
};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpStream;
use tokio::sync::mpsc;
use tokio::time::{timeout, Duration};

/// Max queued non-matching pushes. The channel is currently unread (the
/// one-shot group-send caller drops the socket after its reply), so bound
/// it: drop the oldest push on overflow instead of blocking the socket.
const EVENT_CHANNEL_CAPACITY: usize = 1000;

/// A socket endpoint from `login.get_key_set` (`SocketServer`).
#[derive(Clone, Debug)]
pub struct SocketEndpoint {
    pub host: String,
    pub port: u16,
    /// base64 32-byte Curve25519 public key.
    pub pub_key_b64: String,
}

/// Decode a ChatElement received off the wire. Kept here so callers don't
/// depend on the raw frame module directly.
pub fn decode_inbound(
    wire: &[u8],
    current_key: &[u8],
    previous_key: Option<&[u8]>,
    src_id: i32,
) -> Result<UnpackedChatElement, String> {
    let ce = open_frame(wire, current_key, previous_key)?;
    unpack_chat_element(&ce, src_id, SOCKET_KEY_DATA)
}

/// Build the canonical AUTHEN ChatElement body (cmd 1 / sub 5) and seal it
/// into a double-GCM `0x08` wire frame. Pure — no socket needed, so it can be
/// golden-tested against Swift fixtures.
#[allow(clippy::too_many_arguments)]
pub fn build_authen_wire(
    src_id: i32,
    session_key: &str,
    device_model: &str,
    imei: &str,
    client_version: u32,
    server_pub_b64: &str,
    key_set_id: &str,
    current_key: &[u8],
    seq_id: i32,
) -> Result<Vec<u8>, String> {
    // Canonical subCmd=5 body (ZolaCrypto.swift:1674-1760).
    let mut body = Vec::new();
    body.push(2u8); // platformType = iOS
    body.extend_from_slice(&0u32.to_le_bytes()); // nonce (cd4)
    body.extend_from_slice(&0u16.to_le_bytes()); // networkType
    body.extend_from_slice(&client_version.to_le_bytes());
    body.push(1u8); // flag4
    let model = device_model.as_bytes();
    body.extend_from_slice(&(model.len() as u16).to_le_bytes());
    body.extend_from_slice(model);
    let im = imei.as_bytes();
    body.extend_from_slice(&(im.len() as u16).to_le_bytes());
    body.extend_from_slice(im);
    body.extend_from_slice(&0u16.to_le_bytes()); // reserved
    body.extend_from_slice(&0u32.to_le_bytes()); // reserved
    let sk = session_key.as_bytes();
    body.extend_from_slice(&(sk.len() as u16).to_le_bytes());
    body.extend_from_slice(sk);

    let ce = pack_chat_element(
        &body,
        src_id,
        3, // srcType
        1, // msgType request
        1, // cmd AUTHEN
        5, // subCmd
        seq_id,
        1, // needAck
        src_id,
        3, // desType
        0, // gmi
        0, // retCode
        2, // version
        SOCKET_KEY_DATA,
    );
    let eph = random_key32();
    seal_authen_frame(
        &ce.payload,
        server_pub_b64,
        current_key,
        key_set_id,
        &eph,
        None,
        None,
    )
}

/// The live authenticated socket. Owns the TCP stream, read buffer, GCM keys
/// and a monotonic sequence counter. Not `Sync` — one task drives the loop.
pub struct MobileSocket {
    stream: TcpStream,
    read_buf: Vec<u8>,
    src_id: i32,
    current_key: Vec<u8>,
    previous_key: Option<Vec<u8>>,
    seq: i32,
    http_header_drained: bool,
    /// Pushed by the receive loop for messages that aren't a waiter response.
    pub events: mpsc::Receiver<UnpackedChatElement>,
    events_tx: mpsc::Sender<UnpackedChatElement>,
}

impl MobileSocket {
    /// Connect to an endpoint, drain the fake HTTP reply, authenticate and
    /// verify the AUTHEN response (msgType 3, cmd 1, retCode 0).
    pub async fn connect(
        endpoint: &SocketEndpoint,
        src_id: i32,
        session_key: &str,
        device_model: &str,
        imei: &str,
        client_version: u32,
        key_set_id: &str,
        current_key: &[u8],
    ) -> Result<Self, String> {
        let addr = format!("{}:{}", endpoint.host, endpoint.port);
        let mut stream = TcpStream::connect(&addr)
            .await
            .map_err(|e| format!("connect {}: {}", addr, e))?;

        // Fake HTTP GET preamble.
        let preamble = format!(
            "GET/HTTP/1.1\r\nHost: {}\r\nUser-Agent: Mozilla/5.0\r\n\r\n",
            endpoint.host
        );
        stream
            .write_all(preamble.as_bytes())
            .await
            .map_err(|e| format!("preamble write: {}", e))?;

        let (tx, rx) = mpsc::channel(EVENT_CHANNEL_CAPACITY);
        let mut sock = MobileSocket {
            stream,
            read_buf: Vec::with_capacity(8192),
            src_id,
            current_key: current_key.to_vec(),
            previous_key: None,
            seq: 1,
            http_header_drained: false,
            events: rx,
            events_tx: tx,
        };

        // Drain the server's HTTP header reply.
        sock.drain_http_header().await?;

        // Send AUTHEN and wait for cmd 1 reply with retCode 0.
        let wire = build_authen_wire(
            src_id,
            session_key,
            device_model,
            imei,
            client_version,
            &endpoint.pub_key_b64,
            key_set_id,
            current_key,
            sock.seq,
        )?;
        sock.seq = sock.seq.wrapping_add(1);
        sock.stream.write_all(&wire).await.map_err(|e| format!("authen write: {}", e))?;

        let reply = timeout(Duration::from_secs(8), sock.wait_for_cmd(1))
            .await
            .map_err(|_| "AUTHEN timeout".to_string())??;
        match reply.ret_code {
            0 => Ok(sock),
            -67 | -1 => Err(format!("AUTHEN rejected (retCode {})", reply.ret_code)),
            102 | -96 => Err(format!("session expired (retCode {})", reply.ret_code)),
            other => Err(format!("AUTHEN failed (retCode {})", other)),
        }
    }

    async fn drain_http_header(&mut self) -> Result<(), String> {
        if self.http_header_drained {
            return Ok(());
        }
        let marker = b"\r\n\r\n";
        loop {
            if let Some(pos) = find_subslice(&self.read_buf, marker) {
                self.read_buf.drain(..pos + marker.len());
                self.http_header_drained = true;
                return Ok(());
            }
            let mut chunk = [0u8; 4096];
            let n = timeout(Duration::from_secs(8), self.stream.read(&mut chunk))
                .await
                .map_err(|_| "HTTP header timeout".to_string())?
                .map_err(|e| format!("HTTP header read: {}", e))?;
            if n == 0 {
                return Err("socket closed before HTTP header".into());
            }
            self.read_buf.extend_from_slice(&chunk[..n]);
        }
    }

    /// Read enough bytes to have one complete wire frame.
    async fn ensure_frame(&mut self, need: usize) -> Result<(), String> {
        while self.read_buf.len() < need {
            let mut chunk = [0u8; 4096];
            let n = timeout(Duration::from_secs(20), self.stream.read(&mut chunk))
                .await
                .map_err(|_| "socket read timeout".to_string())?
                .map_err(|e| format!("socket read: {}", e))?;
            if n == 0 {
                return Err("socket closed".into());
            }
            self.read_buf.extend_from_slice(&chunk[..n]);
        }
        Ok(())
    }

    /// Pop one inbound wire frame (length-prefixed) from the buffer.
    async fn next_wire(&mut self) -> Result<Vec<u8>, String> {
        self.ensure_frame(5).await?;
        let len = u32::from_le_bytes([
            self.read_buf[0], self.read_buf[1], self.read_buf[2], self.read_buf[3],
        ]) as usize;
        if len < 51 || len > 1024 * 1024 {
            return Err(format!("bad inbound wire length {}", len));
        }
        self.ensure_frame(len).await?;
        Ok(self.read_buf.drain(..len).collect())
    }

    /// Receive and decode one ChatElement, routing non-matching pushes to
    /// `events`. Used by the wait loop.
    async fn recv_element(&mut self) -> Result<UnpackedChatElement, String> {
        loop {
            let wire = self.next_wire().await?;
            match decode_inbound(
                &wire,
                &self.current_key,
                self.previous_key.as_deref(),
                self.src_id,
            ) {
                Ok(el) => return Ok(el),
                Err(e) => {
                    // A stale-key frame is expected during rotation; skip it.
                    if e.contains("auth failed") || e.contains("checksum") {
                        continue;
                    }
                    return Err(e);
                }
            }
        }
    }

    /// Wait for a reply with the given cmd (or seqId), routing other pushes
    /// to the events channel. Returns the matching element.
    async fn wait_for_cmd(&mut self, cmd: i16) -> Result<UnpackedChatElement, String> {
        loop {
            let el = self.recv_element().await?;
            if el.cmd == cmd && (el.msg_type == 3 || el.msg_type == 4) {
                if el.ret_code == -67 {
                    // refreshable key rotation: caller must call getKeySet and
                    // update keys; surface the retCode for now.
                    return Ok(el);
                }
                return Ok(el);
            }
            self.forward_event(el);
        }
    }

    fn forward_event(&mut self, el: UnpackedChatElement) {
        match self.events_tx.try_send(el) {
            Ok(()) => {}
            Err(mpsc::error::TrySendError::Full(el)) => {
                match self.events.try_recv() {
                    Ok(oldest) => eprintln!(
                        "[mobile-socket] events channel full; dropping oldest push cmd={} seq={}",
                        oldest.cmd, oldest.seq_id
                    ),
                    Err(e) => eprintln!("[mobile-socket] events channel full; drop-oldest failed: {e}"),
                }
                let _ = self.events_tx.try_send(el);
            }
            Err(mpsc::error::TrySendError::Closed(_)) => {}
        }
    }

    /// Send a sealed ChatElement and wait for the matching reply cmd.
    pub async fn send_and_wait(
        &mut self,
        body: &[u8],
        msg_type: i8,
        cmd: i16,
        sub_cmd: i8,
        des_id: i32,
        des_type: i8,
        global_msg_id: i64,
        expected_cmds: &[i16],
    ) -> Result<UnpackedChatElement, String> {
        let seq = self.seq;
        self.seq = self.seq.wrapping_add(1);
        let ce = pack_chat_element(
            body,
            self.src_id,
            3,
            msg_type,
            cmd,
            sub_cmd,
            seq,
            1,
            des_id,
            des_type,
            global_msg_id,
            0,
            2,
            SOCKET_KEY_DATA,
        );
        let wire = seal_frame(&ce.payload, &self.current_key, None)?;
        self.stream.write_all(&wire).await.map_err(|e| format!("send: {}", e))?;
        timeout(Duration::from_secs(8), self.wait_for_any(expected_cmds))
            .await
            .map_err(|_| format!("sendAndWait timeout (cmd {})", cmd))?
    }

    async fn wait_for_any(&mut self, cmds: &[i16]) -> Result<UnpackedChatElement, String> {
        loop {
            let el = self.recv_element().await?;
            if cmds.contains(&el.cmd) && (el.msg_type == 3 || el.msg_type == 4) {
                return Ok(el);
            }
            self.forward_event(el);
        }
    }

    /// Send a heartbeat (cmd 2 / sub 2). Fire-and-forget.
    pub async fn heartbeat(&mut self) -> Result<(), String> {
        let mut body = Vec::new();
        body.push(0x01);
        body.push(0x02);
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_secs() as u32;
        body.extend_from_slice(&now.to_le_bytes());
        let seq = self.seq;
        self.seq = self.seq.wrapping_add(1);
        let ce = pack_chat_element(
            &body, self.src_id, 3, 1, 2, 2, seq, 1, self.src_id, 3, 0, 0, 2, SOCKET_KEY_DATA,
        );
        let wire = seal_frame(&ce.payload, &self.current_key, None)?;
        self.stream.write_all(&wire).await.map_err(|e| format!("heartbeat: {}", e))?;
        Ok(())
    }

    /// Apply a fresh key set after a `-67` rotation.
    pub fn rotate_keys(&mut self, new_key: Vec<u8>, new_key_set_id: &str) {
        self.previous_key = Some(std::mem::replace(&mut self.current_key, new_key));
        let _ = new_key_set_id; // keySetId only matters for the next AUTHEN.
    }
}

fn find_subslice(haystack: &[u8], needle: &[u8]) -> Option<usize> {
    if needle.is_empty() || haystack.len() < needle.len() {
        return None;
    }
    haystack.windows(needle.len()).position(|w| w == needle)
}

#[cfg(test)]
mod tests {
    use super::*;
    use base64::Engine;

    #[test]
    fn authen_body_layout() {
        // Build a wire frame; it must be a valid 0x08 double-GCM frame.
        let server_secret = random_key32();
        let server_pub = x25519_dalek::PublicKey::from(&x25519_dalek::StaticSecret::from(
            <[u8; 32]>::try_from(server_secret).unwrap(),
        ));
        let b64 = base64::engine::general_purpose::STANDARD.encode(server_pub.as_bytes());
        let wire = build_authen_wire(
            12345,
            "SESSIONKEY012345",
            "iP16Pro_@26.3.1_@NJ",
            "5A0C1E2D-7B3F-4C11-9D2E-0123456789AB",
            261002802,
            &b64,
            "keyset-1",
            &[0x66u8; 32],
            1,
        )
        .unwrap();
        assert_eq!(wire[4], 0x08);
        assert_eq!(u32::from_le_bytes([wire[0], wire[1], wire[2], wire[3]]) as usize, wire.len());
    }

    #[test]
    fn find_marker() {
        assert_eq!(find_subslice(b"abc\r\n\r\ndef", b"\r\n\r\n"), Some(3));
        assert_eq!(find_subslice(b"abc", b"\r\n\r\n"), None);
    }

    #[tokio::test]
    async fn events_channel_is_bounded_and_drops_oldest() {
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let client = TcpStream::connect(addr).await.unwrap();
        let (_peer, _) = listener.accept().await.unwrap();
        let (tx, rx) = mpsc::channel(EVENT_CHANNEL_CAPACITY);
        let mut sock = MobileSocket {
            stream: client,
            read_buf: Vec::new(),
            src_id: 1,
            current_key: vec![0u8; 32],
            previous_key: None,
            seq: 1,
            http_header_drained: true,
            events: rx,
            events_tx: tx,
        };
        let mk = |seq_id: i32| UnpackedChatElement {
            version: 2,
            need_ack: 0,
            msg_type: 2,
            seq_id,
            src_id: 1,
            src_type: 3,
            cmd: 999,
            sub_cmd: 0,
            des_id: 1,
            des_type: 3,
            global_msg_id: 0,
            ret_code: 0,
            body: Vec::new(),
        };
        for seq in 0..=(EVENT_CHANNEL_CAPACITY as i32) {
            sock.forward_event(mk(seq));
        }
        // Capacity+1 pushes: seq 0 dropped as oldest, queue holds 1..=1000.
        assert_eq!(sock.events.try_recv().unwrap().seq_id, 1);
        let mut count = 1;
        while sock.events.try_recv().is_ok() {
            count += 1;
        }
        assert_eq!(count, EVENT_CHANNEL_CAPACITY);
    }
}
