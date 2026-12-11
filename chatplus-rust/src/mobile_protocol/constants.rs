//! Protocol constants for the TRUE Zalo Mobile (native iOS `client_type = 2`,
//! protocol `261002802`) transport.
//!
//! All values are **public SDK constants** mirrored verbatim from
//! `ZolaKit-Swift/Sources/ZolaKit/ZolaConstants.swift` and the login/ZDK
//! defaults in `ZolaLogin.swift`. They are protocol identifiers, not user
//! credentials or secrets.
//!
//! The crypto key material (`defaultApiKey`, `defaultApiSecret`,
//! `defaultIdentityCipherKey`, `httpKeyData`, `socketKeyData`,
//! `noneFriendKeyData`, `httpFailoverVersion`, `checksumMagic`) already lives in
//! [`crate::mobile_protocol::crypto`]; it is re-exported here so that callers
//! can use `constants::*` as a single source of truth.
//!
//! Reference: `MOBILE-PROTOCOL-SPEC.md` §1 (the task calls this "§0").

pub use super::crypto::{
    CHECKSUM_MAGIC, DEFAULT_API_KEY, DEFAULT_API_SECRET, DEFAULT_IDENTITY_CIPHER_KEY,
    DEFAULT_PHONE_BOUND_PREFIX, HTTP_FAILOVER_VERSION, HTTP_KEY_DATA, NONE_FRIEND_KEY_DATA,
    SOCKET_KEY_DATA,
};

/// `ZolaConstants.swift:4`
pub const SDK_VERSION: &str = "1.0.0";
/// `ZolaConstants.swift:6`
pub const CLIENT_TYPE_IOS: i32 = 2;
/// `ZolaConstants.swift:7`
pub const CLIENT_VERSION_IOS: i64 = 261002802;
/// `ZolaConstants.swift:8`
pub const API_VERSION_V3: &str = "3.0";
/// `ZolaConstants.swift:9`
pub const API_VERSION_FAILOVER: &str = "2.0";

// Hosts — `ZolaConstants.swift:78-88`, `ZolaLogin.swift:534`.
pub const DEFAULT_FEMC_HOST: &str = "https://fe-mc.chat.zalo.me";
pub const DEFAULT_MFETCH_HOST: &str = "https://fe-gr-chat.zalo.me";
pub const DEFAULT_GROUP_API_HOST: &str = "https://group.api.zaloapp.com";
pub const DEFAULT_TAPI_HOST: &str = "https://tapi.api.zaloapp.com";
pub const DEFAULT_GETPAGE_HOST: &str = "https://getpage.api.zaloapp.com";
pub const DEFAULT_FRIEND_HOST: &str = "https://friend.api.zaloapp.com";
pub const DEFAULT_REGISTER_HOST: &str = "https://register.zaloapp.com";
pub const DEFAULT_ZDK_BASE_URL: &str = "https://centralized.zaloapp.com";
pub const DEFAULT_FAILOVER_HOST: &str = "https://failover.zingmp3.vn";
pub const DEFAULT_FAILOVER_URL_E2EE: &str = "https://failover.zingmp3.vn/api/e2e";
pub const DEFAULT_UPLOAD_CONFIG_URL: &str =
    "https://photo.talk.zing.vn/api/v1/video/upload-config";

// Login / helper endpoints — `MOBILE-PROTOCOL-SPEC.md` §2, `ZolaClient.swift:4086`.
pub const PATH_VERIFY_CLIENT_INFO: &str = "/api/register/verifyClientInfo";
pub const PATH_ACTIVE_PASSWORD: &str = "/api/register/activePasswordWithQuestion";
pub const PATH_ACTIVE_ACCOUNT_BY_PASSWORD: &str = "/api/register/activeAccountByPassword";
pub const PATH_GET_ACTIVATION_CODE: &str = "/api/register/getActivationCode";
pub const PATH_ACTIVE_ACCOUNT_BY_ACTIVATION_CODE: &str =
    "/api/register/activeAccountByActivationCode";
pub const PATH_VERIFY_ACCOUNT: &str = "/api/register/verifyAccount";
pub const PATH_DO_LOGIN: &str = "/api/login/doLogin";
pub const PATH_GET_KEY_SET: &str = "/api/helper/getKeySet?";
pub const PATH_SET_PASSWORD: &str = "/api/login/setPassword";
pub const PATH_ZDK_REGISTER: &str = "/sdk/mobile/ios";
pub const PATH_ZDK_MINT: &str = "/id/mobile/ios";
pub const PATH_LOGIN_OTP_V2: &str = "/api/v2/login/otp?";
pub const PATH_LOGIN_OTP: &str = "/api/v1/login/otp?";
pub const PATH_LOGIN_OTP_VERIFY: &str = "/api/v1/login/otp/verify?";
pub const PATH_LOGIN_OTP_ACTIVE: &str = "/api/v1/login/otp/active?";

// User agents — `ZolaConstants.swift:92-97`.
pub const USER_AGENT_NATIVE: &str = "Zalo/261002 (iPhone; iOS 26.3.1; Scale/3.00)";
pub const USER_AGENT_UX_HTTP: &str = "vng.com.vn.zalo.useragent";

// Synthetic device profile published in `ZolaConstants.swift:95-97` and
// `ZolaLogin.swift:221-232`. These are SDK test values, never real devices.
pub const DEFAULT_IDFA: &str = "5A0C1E2D-7B3F-4C11-9D2E-0123456789AB";
pub const DEFAULT_SHORT_MODEL: &str = "iP16Pro";
pub const DEFAULT_IOS_VERSION: &str = "26.3.1";
pub const DEFAULT_DEVICE_NAME: &str = "iPhone 16 Pro";
pub const DEFAULT_HARDWARE_MODEL: &str = "iPhone17,1";
pub const DEFAULT_WIDTH: u32 = 402;
pub const DEFAULT_HEIGHT: u32 = 874;
pub const DEFAULT_SCALE: &str = "3.00";
/// Golden zcid from `ZolaKitTests.swift:383-388` / `ZolaLogin.swift:223`.
pub const DEFAULT_ZCID: &str = "1_166DBF93CC1D91B465795984762712B0AA167703FF97280D3055408744E639F4F1408DC182A12753B9D08FC854AC79697DBCB304DA0B41582329736B39A00D2C0A80B69183E713FA16E48BF31233647D";
/// Synthetic device identifier from `ZolaLogin.swift:224`.
pub const DEFAULT_DEVICE_IDENTIFIER: &str = "2001.SSZ-ZolaKitSyntheticPlaceholderDeviceId-34.1";

// Headers — `ZolaConstants.swift:99-100`, `ZolaTransport.swift:103-109,152-165`,
// `ZolaLogin.swift:2401-2409`.
pub const HEADER_SESSION_BOX_NAME: &str = "znw-ss-name";
pub const HEADER_SESSION_BOX_VALUE: &str = "znw-ss-value";
pub const HEADER_ZCID: &str = "zcid";
pub const HEADER_SESSION_KEY: &str = "session_key";
pub const HEADER_COOKIE: &str = "cookie";
pub const HEADER_V: &str = "v";
pub const HEADER_RETRY: &str = "retry";
pub const HEADER_ACCEPT: &str = "accept";
pub const HEADER_USER_AGENT: &str = "user-agent";
pub const HEADER_CONTENT_TYPE: &str = "content-type";
pub const CONTENT_TYPE_FORM: &str = "application/x-www-form-urlencoded";
pub const CONTENT_TYPE_FORM_CHARSET: &str = "application/x-www-form-urlencoded; charset=utf-8";
pub const CONTENT_TYPE_OCTET_STREAM: &str = "application/octet-stream";
pub const HEADER_VALUE_V2: &str = "v2";
pub const HEADER_VALUE_RETRY_ZERO: &str = "0";

// Command / subcommand IDs — `ZolaConstants.swift:22-49,51-76`.
pub const CMD_HTTP_SEND_NORMAL: i16 = 130;
pub const CMD_HTTP_SEND_E2EE: i16 = 10130;
pub const CMD_SEND_1TO1_WITH_PROPS: i16 = 113;
pub const CMD_GET_OFFLINE_FAILOVER: i16 = 115;
pub const SUBCMD_PLAIN: i8 = 1;
pub const SUBCMD_SEND_VOICE: i8 = 31;
pub const SUBCMD_SEND_PHOTO: i8 = 32;
pub const SUBCMD_SEND_STICKER: i8 = 36;
pub const SUBCMD_SEND_MEDIA: i8 = 36;
pub const SUBCMD_SEND_DOODLE: i8 = 37;
pub const SUBCMD_SEND_LINK_BUBBLE: i8 = 38;
pub const SUBCMD_MCRYPT: i8 = 41;
pub const SUBCMD_SEND_LOCATION: i8 = 43;
pub const SUBCMD_SEND_VIDEO: i8 = 44;
pub const SUBCMD_SEND_FILE: i8 = 46;
pub const SUBCMD_SEND_GIF: i8 = 49;
pub const SUBCMD_SEND_REACTION: i8 = 55;

pub const CMD_FRIEND_SEND_REQUEST: i16 = 373;
pub const SUBCMD_FRIEND_SEND_REQUEST: i8 = 3;
pub const CMD_FRIEND_ACCEPT_REQUEST: i16 = 374;
pub const SUBCMD_FRIEND_ACCEPT_REQUEST: i8 = 1;
pub const CMD_FRIEND_REJECT_REQUEST: i16 = 375;
pub const SUBCMD_FRIEND_REJECT_REQUEST: i8 = 2;
pub const CMD_FRIEND_REQUEST_STATUS: i16 = 378;
pub const SUBCMD_FRIEND_REQUEST_STATUS: i8 = 1;
pub const CMD_FRIEND_LIST_SENT: i16 = 396;
pub const SUBCMD_FRIEND_LIST_SENT: i8 = 4;
pub const CMD_FRIEND_UNDO_REQUEST: i16 = 397;
pub const SUBCMD_FRIEND_UNDO_REQUEST: i8 = 1;
pub const CMD_FRIEND_DISCOVER_LIST: i16 = 1582;
pub const SUBCMD_FRIEND_DISCOVER_LIST: i8 = 0;
pub const CMD_FRIEND_LIST_REQUESTS: i16 = 1584;
pub const SUBCMD_FRIEND_LIST_REQUESTS: i8 = 2;

/// `ZolaConstants.swift:90`
pub const DEFAULT_SEND_TO_ME_ID: i64 = 204_278_670;

// Session / error codes — `ZolaConstants.swift:102-106`.
pub const ERROR_SESSION_EXPIRED: i32 = 102;
pub const ERROR_INVALID_SESSION_KEY: i32 = -67;
pub const ERROR_FEMC_INVALID_SESSION: i32 = -96;
pub const MIN_POLL_INTERVAL_SECONDS: f64 = 0.8;
pub const MAX_SEEN_IDS: usize = 2000;

// ZDK `2001.*` device identifier constants — `ZolaLogin.swift:857-861`.
pub const ZDK_SDK_VERSION: &str = "4.3.0730";
pub const ZDK_APP_ID: &str = "0";
pub const ZDK_BUNDLE_ID: &str = "vn.com.vng.zingalo";
pub const ZDK_APP_VERSION: &str = "261002";
pub const ZDK_SECRET_KEY: &str = "@#centralize#@";
/// Grace window before expiry in `ensureDeviceIdentifier` (`ZolaLogin.swift:943`).
pub const ZDK_EXPIRY_GRACE_MS: i64 = 60_000;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn constants_match_swift_sdk_snapshot() {
        assert_eq!(CLIENT_TYPE_IOS, 2);
        assert_eq!(CLIENT_VERSION_IOS, 261002802);
        assert_eq!(SDK_VERSION, "1.0.0");
        assert_eq!(API_VERSION_V3, "3.0");
        assert_eq!(API_VERSION_FAILOVER, "2.0");
        assert_eq!(DEFAULT_API_KEY.len(), 32);
        assert_eq!(DEFAULT_API_SECRET.len(), 32);
        assert_eq!(DEFAULT_IDENTITY_CIPHER_KEY.len(), 32);
        assert_eq!(HTTP_KEY_DATA.len(), 32);
        assert_eq!(SOCKET_KEY_DATA.len(), 32);
        assert_eq!(NONE_FRIEND_KEY_DATA.len(), 32);
        assert_eq!(CHECKSUM_MAGIC, 0x6CE7_DAA0);
        assert_eq!(HTTP_FAILOVER_VERSION, 2);
        assert_eq!(DEFAULT_SEND_TO_ME_ID, 204_278_670);
        assert_eq!(ZDK_SECRET_KEY, "@#centralize#@");
        assert_eq!(HEADER_VALUE_V2, "v2");
    }
}
