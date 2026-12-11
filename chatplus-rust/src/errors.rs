// User-facing error descriptions migrated from error_catalog.cpp.
// Filesystem tracing stays in C++; this module owns only message selection.

#[derive(Clone)]
struct Msg {
    vi: String,
    en: String,
    show_code: bool,
    trace_raw: bool,
}

impl Msg {
    fn is_empty(&self) -> bool {
        self.vi.is_empty() && self.en.is_empty()
    }
}

fn make(vi: &str, en: &str, show_code: bool) -> Msg {
    Msg {
        vi: vi.to_owned(),
        en: en.to_owned(),
        show_code,
        trace_raw: false,
    }
}

fn api_error(code: i32) -> Option<Msg> {
    let m = match code {
        600 | -102 => make("phiên đăng nhập đã hết hạn", "your session has expired", false),
        114 => make("tham số không hợp lệ", "invalid parameters", false),
        429 => make(
            "thao tác quá nhanh, hãy thử lại sau ít phút",
            "too many requests, try again in a few minutes",
            false,
        ),
        -69 => make(
            "máy chủ yêu cầu ngừng thử lại (dịch vụ không dành cho phiên đăng nhập này)",
            "the server said to stop retrying (the service is not offered to this session)",
            false,
        ),
        18022 => make("chữ ký yêu cầu không hợp lệ", "the request signature was rejected", false),
        18060 => make(
            "máy chủ yêu cầu tham số được mã hoá",
            "the server requires encrypted parameters",
            false,
        ),
        126 => make("Tài khoản đã ngừng hoạt động.", "This account is no longer active.", false),
        164 => make(
            "Bạn không còn là thành viên trong nhóm này",
            "You are no longer a member of this group",
            false,
        ),
        166 => make(
            "Chỉ có trưởng/phó nhóm thực hiện được tính năng này.",
            "Only the group owner or deputies can do this.",
            false,
        ),
        204 => make(
            "Hiện tại Zalo chưa hỗ trợ chia sẻ tập tin định dạng này.",
            "Zalo doesn't support sharing this file type yet.",
            false,
        ),
        211 => make(
            "Phiên bản Zalo bên người nhận chưa hỗ trợ thu hồi tin nhắn",
            "The recipient's Zalo version doesn't support recalling messages",
            false,
        ),
        216 => make("Danh tính người dùng này không hợp lệ.", "This user's identity is invalid.", false),
        301 => make(
            "Bạn đã thu hồi quá số lần cho phép. Vui lòng thử lại sau 24 giờ.",
            "You've recalled too many times. Please try again in 24 hours.",
            false,
        ),
        120 => make(
            "Zalo: Hiện tại bạn không thể nhắn tin cho người lạ.",
            "Zalo: You can't message strangers right now.",
            false,
        ),
        121 => make(
            "Zalo: Tin nhắn có nội dung không phù hợp để gửi cho người lạ. Vui lòng kiểm tra lại.",
            "Zalo: This message isn't appropriate to send to a stranger. Please check it.",
            false,
        ),
        122 => make(
            "Bạn chưa thể gửi tin nhắn đến người này vì người này chặn không nhận tin nhắn từ người lạ.",
            "You can't message this person yet because they don't accept messages from strangers.",
            false,
        ),
        206 => make("Bạn không thể gửi File cho người lạ.", "You can't send files to strangers.", false),
        804 => make(
            "Bạn đã đạt giới hạn trả lời người lạ trong tháng. Để tránh rủi ro bị lừa đảo, bạn tạm thời sẽ không thể trả lời người này.",
            "You've reached this month's limit for replying to strangers. To avoid scams, you temporarily can't reply to this person.",
            false,
        ),
        _ => return None,
    };
    Some(m)
}

fn transport_error(raw: &str) -> Option<Msg> {
    if raw.is_empty() {
        return None;
    }
    if let Some(rest) = raw.strip_prefix("HTTP ") {
        let mut m = match rest.trim().parse::<i32>() {
            Ok(status) => match status {
                400 => make("Máy chủ Zalo từ chối yêu cầu.", "Zalo's server rejected the request.", true),
                401 | 403 => make(
                    "Bạn không có quyền thực hiện thao tác này.",
                    "You don't have permission for this action.",
                    true,
                ),
                404 => make(
                    "Không tìm thấy nội dung này trên máy chủ Zalo. Có thể nó đã bị xoá hoặc hết hạn.",
                    "This content was not found on Zalo's servers. It may have been deleted or expired.",
                    true,
                ),
                413 => make("Tệp quá lớn để gửi.", "The file is too large to send.", true),
                429 => make(
                    "Thao tác quá nhanh, hãy thử lại sau ít phút.",
                    "Too many requests, try again in a few minutes.",
                    true,
                ),
                s if (500..600).contains(&s) => make(
                    "Máy chủ Zalo đang bận. Vui lòng thử lại sau.",
                    "Zalo's servers are busy. Please try again later.",
                    true,
                ),
                _ => make(
                    "Lỗi kết nối tới máy chủ Zalo.",
                    "Connection to Zalo's servers failed.",
                    true,
                ),
            },
            Err(_) => return None,
        };
        m.trace_raw = true;
        return Some(m);
    }
    match raw {
        "local_file_error" => {
            return Some(make(
                "không đọc hoặc ghi được tệp trên máy này",
                "couldn't read or write the file on this computer",
                false,
            ))
        }
        "upload_timeout" => return Some(make("máy chủ không phản hồi", "the server didn't respond", false)),
        "not_logged_in" => return Some(make("bạn chưa đăng nhập", "you're not signed in", false)),
        "service_unavailable" => {
            return Some(make(
                "máy chủ Zalo chưa cung cấp dịch vụ này cho phiên đăng nhập hiện tại",
                "Zalo's servers don't offer this service to the current session",
                false,
            ))
        }
        "decrypt_failed" => {
            return Some(make("phản hồi từ máy chủ không hợp lệ", "the server reply was invalid", false))
        }
        _ => {}
    }
    let lower = raw.to_lowercase();
    let has = |s: &str| lower.contains(s);
    if has("canceled") || has("cancelled") || has("aborted") {
        return Some(make("yêu cầu đã bị huỷ", "the request was cancelled", false));
    }
    if has("host") || has("refused") || has("timed out") || has("timeout") || has("network")
        || has("unreachable") || has("closed") || has("temporary failure") || has("session")
    {
        let mut m = if has("host") && has("found") {
            make(
                "không tìm thấy máy chủ Zalo, kiểm tra kết nối mạng",
                "Zalo's server could not be found, check your network",
                false,
            )
        } else if has("refused") {
            make(
                "máy chủ Zalo từ chối kết nối, thử lại sau",
                "Zalo's server refused the connection, try again later",
                false,
            )
        } else if has("timed out") || has("timeout") {
            make(
                "kết nối tới máy chủ Zalo quá lâu",
                "the connection to Zalo's servers timed out",
                false,
            )
        } else {
            make("lỗi kết nối mạng", "network error", false)
        };
        m.trace_raw = true;
        return Some(m);
    }
    if has("ssl") || has("tls") || has("certificate") {
        let mut m = make(
            "không thiết lập được kết nối an toàn tới máy chủ Zalo",
            "a secure connection to Zalo's servers couldn't be established",
            false,
        );
        m.trace_raw = true;
        return Some(m);
    }
    None
}

fn fallback_server() -> Msg {
    let mut m = make("lỗi từ máy chủ Zalo", "an error from Zalo's servers", true);
    m.trace_raw = true;
    m
}

fn unknown_error() -> Msg {
    make("lỗi không xác định", "unknown error", false)
}

fn describe(code: i32, raw: &str) -> Msg {
    if code == 0 && raw.is_empty() {
        return unknown_error();
    }
    if let Some(m) = api_error(code) {
        return m;
    }
    if let Some(m) = transport_error(raw) {
        return m;
    }
    fallback_server()
}

pub fn render(code: i32, raw: &str, english: bool) -> String {
    let m = describe(code, raw);
    let mut text = if english { m.en.clone() } else { m.vi.clone() };
    if m.show_code && code != 0 {
        if english {
            text.push_str(&format!(" (code {code})"));
        } else {
            text.push_str(&format!(" (mã {code})"));
        }
    }
    text
}

pub fn phone_name(code: i32) -> &'static str {
    match code {
        1 => "NO_NETWORK",
        2 => "ABORTED",
        3 => "UNKNOWN_ERROR",
        4 => "PREPARE_NEW_SYNC_FAILED",
        5 => "REQUEST_BACKUP_FAILED",
        6 => "CLIENT_NOT_SUPPORT",
        7 => "BUSY_RESTORING",
        8 => "USER_REJECT_BACKUP",
        9 => "USER_DONT_CONFIRM",
        10 => "BACKUP_TIMEOUT",
        11 => "BACKUP_FAILED",
        12 => "NO_PERMISSION",
        13 => "INVALID_BACKUP_INFO",
        14 => "INVALID_BACKUP_ENCRYPT_FORMAT",
        15 => "DOWNLOAD_FAILED",
        16 => "LOW_STORAGE",
        17 => "DECRYPT_FAILED",
        18 => "SYNC_FAILED",
        19 => "GET_UID_FAILED",
        _ => "UNMAPPED",
    }
}

pub fn phone_message(code: i32, english: bool) -> String {
    let m = match code {
        1 => make(
            "Không có kết nối. Vui lòng kiểm tra lại mạng và thử lại.",
            "No connection. Please check your internet and then try again.",
            false,
        ),
        2 => make("Việc đồng bộ đã bị dừng.", "The sync was stopped.", false),
        6 => make(
            "Phiên bản Zalo trên điện thoại của bạn đã quá cũ. Vui lòng cập nhật phiên bản Zalo mới nhất trên điện thoại và thử lại.",
            "Your phone's Zalo app version is outdated. Please update to the latest version of Zalo on your phone and try again.",
            false,
        ),
        7 => make(
            "Điện thoại đang bận sao lưu dữ liệu. Vui lòng thử lại sau khi sao lưu hoàn tất.",
            "Your phone is in a backup process. Please try again when the backup is finished.",
            false,
        ),
        8 => make(
            "Bạn đã hủy yêu cầu đồng bộ trên điện thoại.",
            "You rejected the sync request on your phone.",
            false,
        ),
        9 => make(
            "Bạn cần xác nhận trên điện thoại để bắt đầu đồng bộ.",
            "You need to confirm on your phone to start syncing.",
            false,
        ),
        10 | 11 => make(
            "Vui lòng giữ Zalo mở và không tắt màn hình điện thoại khi đang chuẩn bị dữ liệu.",
            "Please keep the Zalo app open and do not turn off your phone while preparing the data.",
            false,
        ),
        16 => make(
            "Dung lượng trống trên ổ đĩa không đủ để đồng bộ tin nhắn từ điện thoại.",
            "There is not enough free space on your drive to sync message from your phone.",
            false,
        ),
        _ => make(
            "Đã xảy ra lỗi trong quá trình đồng bộ. Vui lòng thử lại.",
            "There were some error(s) in the process. Please try again.",
            false,
        ),
    };
    if english { m.en } else { m.vi }
}
