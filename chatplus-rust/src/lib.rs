// Chat+ Rust core — first staged slice: central API configuration.
// No endpoints, hosts or secrets are hard-coded here; everything comes from a
// runtime config file supplied by the host application.

mod config;
mod errors;
mod crypto;
mod emoji;
mod emoji_data;
mod english_words;
mod ffi;
mod material;
mod offline_helpers;
mod text_fold;
mod ui_helpers;
mod sync_frames;
mod sync_crypto;
mod media;
mod mobile_protocol;
mod net;

pub use config::ApiConfig;
pub use media::transform_arguments;
