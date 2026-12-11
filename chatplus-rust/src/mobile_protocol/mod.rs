//! TRUE Zalo Mobile (native iOS `client_type = 2`, protocol `261002802`) protocol layer.
//!
//! Ported from the frozen `ZolaKit-Swift` v1.0.0 snapshot; see
//! `MOBILE-PROTOCOL-SPEC.md` §1-3 for the algorithm contract. This is deliberately
//! separate from the legacy Zalo Web helpers in `crate::crypto`.
//!
//! Module map:
//! * [`crypto`]     — parity primitives (signature, zcid/paramKey, CBC/GCM/XOR, gzip).
//! * [`constants`]  — public SDK constants, hosts, headers, command IDs.
//! * [`http`]       — Mode 1 signed GET / Mode 2 encrypted POST transport.
//! * [`login`]      — device identity, ZDK `2001.*`, password / OTP login, hydration.
//!
//! Golden-vector status:
//! * `generate_zcid` — golden zcid ported from `ZolaKitTests.swift:383-388` and asserted.
//! * `param_key`, `make_signature`, `failover_token`, `encrypt_phone_bound_value`
//!   — independent vectors (Python hashlib / openssl base64) are asserted;
//!   the remaining Swift golden fixtures (frame codecs, keySet/auth frames) have
//!   not been ported yet and still need to be added as this module grows.
//! * CBC/GCM/XOR are additionally covered by round-trip tests.
//! * Login response fixtures (crypt key / profile, keySet / socket servers) and
//!   deterministic HTTP envelope/signature construction are asserted too.

// Staged protocol layer: modules are wired but not yet consumed by the app
// surface, so `dead_code` is expected until lib/net call into them.
#[allow(dead_code)]
pub mod constants;
#[allow(dead_code)]
pub mod crypto;
pub mod frames;
pub mod socket;
#[allow(dead_code)]
pub mod http;
pub mod messages;
pub mod history;
pub mod captcha;
pub mod socket_crypto;
#[allow(dead_code)]
pub mod login;
pub mod ffi;
pub mod verify_v3;

#[allow(unused_imports)]
pub use constants::{
    CMD_HTTP_SEND_E2EE, CMD_HTTP_SEND_NORMAL, CMD_SEND_1TO1_WITH_PROPS, CLIENT_TYPE_IOS,
    CLIENT_VERSION_IOS, CONTENT_TYPE_FORM, CONTENT_TYPE_FORM_CHARSET, DEFAULT_API_KEY,
    DEFAULT_API_SECRET, DEFAULT_DEVICE_IDENTIFIER, DEFAULT_FAILOVER_HOST, DEFAULT_FEMC_HOST,
    DEFAULT_FRIEND_HOST, DEFAULT_GROUP_API_HOST, DEFAULT_HARDWARE_MODEL, DEFAULT_IDFA,
    DEFAULT_IDENTITY_CIPHER_KEY, DEFAULT_IOS_VERSION, DEFAULT_MFETCH_HOST, DEFAULT_PHONE_BOUND_PREFIX,
    DEFAULT_REGISTER_HOST, DEFAULT_SCALE, DEFAULT_SEND_TO_ME_ID, DEFAULT_SHORT_MODEL,
    DEFAULT_ZDK_BASE_URL, DEFAULT_ZCID,
    ERROR_FEMC_INVALID_SESSION, ERROR_INVALID_SESSION_KEY, ERROR_SESSION_EXPIRED, HEADER_ACCEPT,
    HEADER_CONTENT_TYPE, HEADER_COOKIE, HEADER_RETRY, HEADER_SESSION_BOX_NAME,
    HEADER_SESSION_BOX_VALUE, HEADER_SESSION_KEY, HEADER_USER_AGENT, HEADER_V, HEADER_ZCID,
    HEADER_VALUE_RETRY_ZERO, HEADER_VALUE_V2, HTTP_FAILOVER_VERSION, HTTP_KEY_DATA, NONE_FRIEND_KEY_DATA,
    PATH_ACTIVE_ACCOUNT_BY_ACTIVATION_CODE, PATH_ACTIVE_ACCOUNT_BY_PASSWORD,
    PATH_ACTIVE_PASSWORD, PATH_DO_LOGIN, PATH_GET_ACTIVATION_CODE, PATH_GET_KEY_SET,
    PATH_VERIFY_ACCOUNT, PATH_VERIFY_CLIENT_INFO, PATH_ZDK_MINT, PATH_ZDK_REGISTER,
    SOCKET_KEY_DATA, SUBCMD_MCRYPT, SUBCMD_PLAIN, SUBCMD_SEND_FILE, SUBCMD_SEND_GIF,
    SUBCMD_SEND_LOCATION, SUBCMD_SEND_MEDIA, SUBCMD_SEND_PHOTO, SUBCMD_SEND_REACTION,
    SUBCMD_SEND_STICKER, SUBCMD_SEND_VIDEO, SUBCMD_SEND_VOICE, USER_AGENT_NATIVE,
    USER_AGENT_UX_HTTP, ZDK_APP_ID, ZDK_APP_VERSION, ZDK_BUNDLE_ID, ZDK_SECRET_KEY,
    ZDK_SDK_VERSION, CHECKSUM_MAGIC,
};

#[allow(unused_imports)]
pub use crypto::{
    aes_cbc_decrypt_iv, aes_cbc_encrypt_iv, aes_gcm_open_12, aes_gcm_seal_12,
    encrypt_phone_bound_value, encrypt_phone_bound_value_default, failover_token,
    generate_zcid, gzip_compress, hex_upper, make_signature, md5_hex, param_key,
    x25519_shared, xor_cyclic,
};

#[allow(unused_imports)]
pub use http::{
    build_encrypted_form, build_signed_get, decrypt_encrypted_data, decrypt_noised, form_encode,
    get_signed, native_user_agent, parse_envelope, post_encrypted, post_encrypted_with_options,
    url_encode, EnvelopeOptions, HttpClient,
};
#[allow(unused_imports)]
pub use messages::{build_mention_payload, build_text_body, send_failover_token, Mention, Quote, TextBody, TextOptions};
#[allow(unused_imports)]
pub use login::{
    active_account, active_password_login, do_login, extract_zcid_identity, generate_identity,
    get_activation_code, get_key_set, login_with_activation_code, login_with_password,
    normalize_phone, parse_challenge, parse_login_response, platform_string,
    request_activation_code, verify_client_info, verify_account, zdk_device_id, zdk_device_id_with,
    ActivationChallenge, DeviceIdentity, KeySet, LoginOutcome, LoginResult, MobileSession,
    PrecheckResult, VerificationMethod, ZdkDeviceId,
};
