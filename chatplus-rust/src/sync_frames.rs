// Phone-sync V2 wire format parser migrated from sync_v2_frames.cpp.
// Pure protobuf/frame decoding; zstd decompression stays in C++ (system lib).

use serde_json::{json, Value};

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
        if byte & 0x80 == 0 {
            return Some(result);
        }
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
        if f.number <= 0 {
            return None;
        }
        match f.wire_type {
            0 => f.varint = read_varint(data, &mut pos)?,
            1 => {
                if data.len() - pos < 8 {
                    return None;
                }
                f.bytes = data[pos..pos + 8].to_vec();
                pos += 8;
            }
            2 => {
                let len = read_varint(data, &mut pos)? as usize;
                if data.len() - pos < len {
                    return None;
                }
                f.bytes = data[pos..pos + len].to_vec();
                pos += len;
            }
            5 => {
                if data.len() - pos < 4 {
                    return None;
                }
                f.bytes = data[pos..pos + 4].to_vec();
                pos += 4;
            }
            _ => return None,
        }
        fields.push(f);
    }
    Some(fields)
}

fn s(bytes: &[u8]) -> String {
    String::from_utf8_lossy(bytes).into_owned()
}

fn i32_of(v: u64) -> i32 {
    (v as u32) as i32
}

fn parse_attach(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({
        "attachType": "", "action": "", "params": "", "title": "", "href": "",
        "thumb": "", "description": "", "catId": 0, "id": 0,
    });
    let obj = out.as_object_mut().unwrap();
    for f in fields {
        match (f.wire_type, f.number) {
            (0, 9) => {
                obj.insert("catId".into(), json!(i32_of(f.varint)));
            }
            (0, 10) => {
                obj.insert("id".into(), json!(i32_of(f.varint)));
            }
            (2, n) => {
                let key = match n {
                    1 => "attachType",
                    3 => "action",
                    4 => "params",
                    5 => "title",
                    6 => "href",
                    7 => "thumb",
                    8 => "description",
                    _ => continue,
                };
                obj.insert(key.into(), json!(s(&f.bytes)));
            }
            _ => {}
        }
    }
    Some(out)
}

fn parse_mention(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({ "uid": "", "pos": 0, "len": 0, "type": 0 });
    let obj = out.as_object_mut().unwrap();
    for f in fields {
        match (f.wire_type, f.number) {
            (2, 1) => {
                obj.insert("uid".into(), json!(s(&f.bytes)));
            }
            (0, 2) => {
                obj.insert("pos".into(), json!(i32_of(f.varint)));
            }
            (0, 3) => {
                obj.insert("len".into(), json!(i32_of(f.varint)));
            }
            (0, 4) => {
                obj.insert("type".into(), json!(i32_of(f.varint)));
            }
            _ => {}
        }
    }
    Some(out)
}

fn parse_quote(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({
        "attach": "", "ownerId": "", "ts": 0u64, "fromD": "", "cliMsgId": 0u64,
        "globalMsgId": 0u64, "msg": "", "cliMsgType": 0, "ttl": 0u64,
    });
    let obj = out.as_object_mut().unwrap();
    for f in fields {
        match (f.wire_type, f.number) {
            (2, 1) => {
                obj.insert("attach".into(), json!(s(&f.bytes)));
            }
            (2, 2) => {
                obj.insert("ownerId".into(), json!(s(&f.bytes)));
            }
            (2, 4) => {
                obj.insert("fromD".into(), json!(s(&f.bytes)));
            }
            (2, 7) => {
                obj.insert("msg".into(), json!(s(&f.bytes)));
            }
            (0, 3) => {
                obj.insert("ts".into(), json!(f.varint));
            }
            (0, 5) => {
                obj.insert("cliMsgId".into(), json!(f.varint));
            }
            (0, 6) => {
                obj.insert("globalMsgId".into(), json!(f.varint));
            }
            (0, 8) => {
                obj.insert("cliMsgType".into(), json!(i32_of(f.varint)));
            }
            (0, 9) => {
                obj.insert("ttl".into(), json!(f.varint));
            }
            _ => {}
        }
    }
    Some(out)
}

fn parse_message(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({
        "senderId": "", "clientId": 0u64, "msgStatus": 0, "msgType": 0,
        "timestamp": 0u64, "globalId": "", "content": "", "attaches": [],
        "mentions": [], "quote": null, "ttl": 0u64,
    });
    let obj = out.as_object_mut().unwrap();
    for f in fields {
        match (f.wire_type, f.number) {
            (0, 2) => {
                obj.insert("clientId".into(), json!(f.varint));
            }
            (0, 3) => {
                obj.insert("msgStatus".into(), json!(i32_of(f.varint)));
            }
            (0, 4) => {
                obj.insert("msgType".into(), json!(i32_of(f.varint)));
            }
            (0, 5) => {
                obj.insert("timestamp".into(), json!(f.varint));
            }
            (2, 1) => {
                obj.insert("senderId".into(), json!(s(&f.bytes)));
            }
            (2, 6) => {
                obj.insert("globalId".into(), json!(s(&f.bytes)));
            }
            (2, 7) => {
                obj.insert("content".into(), json!(s(&f.bytes)));
            }
            (2, 8) => {
                if let Some(meta) = parse_proto(&f.bytes) {
                    for mf in meta {
                        match (mf.wire_type, mf.number) {
                            (2, 1) => {
                                if let Some(att) = parse_attach(&mf.bytes) {
                                    obj.get_mut("attaches").unwrap().as_array_mut().unwrap().push(att);
                                }
                            }
                            (2, 2) => {
                                if let Some(men) = parse_mention(&mf.bytes) {
                                    obj.get_mut("mentions").unwrap().as_array_mut().unwrap().push(men);
                                }
                            }
                            (2, 4) => {
                                if let Some(q) = parse_quote(&mf.bytes) {
                                    obj.insert("quote".into(), q);
                                }
                            }
                            (0, 6) => {
                                obj.insert("ttl".into(), json!(mf.varint));
                            }
                            _ => {}
                        }
                    }
                }
            }
            _ => {}
        }
    }
    Some(out)
}

fn parse_partition(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({ "id": "", "messages": [] });
    let obj = out.as_object_mut().unwrap();
    for f in fields {
        if f.number == 1 && f.wire_type == 2 {
            obj.insert("id".into(), json!(s(&f.bytes)));
        } else if f.number == 2 && f.wire_type == 2 {
            if let Some(msg) = parse_message(&f.bytes) {
                obj.get_mut("messages").unwrap().as_array_mut().unwrap().push(msg);
            }
        }
    }
    Some(out)
}

fn parse_conversation(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = json!({
        "convId": "", "convType": 0, "respondedByMe": false,
        "lastTs": 0u64, "lastGlobalId": 0u64, "lastClientId": 0u64,
    });
    let obj = out.as_object_mut().unwrap();
    let mut has_type = false;
    for f in fields {
        match (f.wire_type, f.number) {
            (2, 1) => {
                obj.insert("convId".into(), json!(s(&f.bytes)));
            }
            (0, 2) => {
                obj.insert("convType".into(), json!(i32_of(f.varint)));
                has_type = true;
            }
            (0, 3) => {
                obj.insert("respondedByMe".into(), json!(f.varint != 0));
            }
            (0, 4) => {
                obj.insert("lastTs".into(), json!(f.varint));
            }
            (0, 5) => {
                obj.insert("lastGlobalId".into(), json!(f.varint));
            }
            (0, 6) => {
                obj.insert("lastClientId".into(), json!(f.varint));
            }
            (2, 2) => return None,
            _ => {}
        }
    }
    let conv_id = obj.get("convId")?.as_str()?.to_owned();
    let conv_type = obj.get("convType")?.as_i64()? as i32;
    if conv_id.is_empty() || !has_type || (conv_type != 1 && conv_type != 2) {
        return None;
    }
    Some(out)
}

pub fn split_frames(data: &[u8]) -> Option<Vec<Vec<u8>>> {
    let mut frames = Vec::new();
    let mut pos = 0usize;
    while pos < data.len() {
        if data.len() - pos < 4 {
            return None;
        }
        let len = u32::from_le_bytes([data[pos], data[pos + 1], data[pos + 2], data[pos + 3]]) as usize;
        pos += 4;
        if data.len() - pos < len {
            return None;
        }
        frames.push(data[pos..pos + len].to_vec());
        pos += len;
    }
    Some(frames)
}

pub fn parse_chunk(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = Vec::new();
    for f in fields {
        if f.number == 2 && f.wire_type == 2 {
            if let Some(part) = parse_partition(&f.bytes) {
                out.push(part);
            }
        }
    }
    Some(Value::Array(out))
}

pub fn parse_conversation_chunk(data: &[u8]) -> Option<Value> {
    let fields = parse_proto(data)?;
    let mut out = Vec::new();
    for f in fields {
        if f.number == 2 && f.wire_type == 2 {
            out.push(parse_conversation(&f.bytes)?);
        }
    }
    Some(Value::Array(out))
}
