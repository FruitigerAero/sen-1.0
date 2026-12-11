// Video transform argument builder. Ported from the Qt implementation so the
// settings-to-ffmpeg mapping lives in the Rust core.

pub fn transform_arguments(
    input: &str,
    output: &str,
    height: i32,
    tempo: f64,
    pitch: f64,
    copy_video: bool,
) -> Vec<String> {
    let mut args = vec![
        "-y".to_owned(),
        "-loglevel".to_owned(),
        "error".to_owned(),
        "-i".to_owned(),
        input.to_owned(),
    ];
    let mut vf: Vec<String> = Vec::new();
    if (tempo - 1.0).abs() > f64::EPSILON {
        vf.push(format!("setpts=PTS/{tempo:.4}"));
    }
    if height > 0 {
        vf.push(format!("scale=-2:{height}"));
    }
    if !vf.is_empty() {
        args.push("-vf".to_owned());
        args.push(vf.join(","));
    }

    let audio_filter = (tempo - 1.0).abs() > f64::EPSILON || (pitch - 1.0).abs() > f64::EPSILON;
    if audio_filter {
        args.push("-af".to_owned());
        args.push(format!("rubberband=tempo={tempo:.4}:pitch={pitch:.4}"));
    }
    if copy_video && height <= 0 && (tempo - 1.0).abs() <= f64::EPSILON {
        args.extend(["-c:v".to_owned(), "copy".to_owned()]);
    } else {
        args.extend([
            "-c:v".to_owned(),
            "libx264".to_owned(),
            "-preset".to_owned(),
            "veryfast".to_owned(),
            "-crf".to_owned(),
            "23".to_owned(),
        ]);
    }
    if audio_filter {
        args.extend(["-c:a".to_owned(), "aac".to_owned(), "-b:a".to_owned(), "128k".to_owned()]);
    } else {
        args.extend(["-c:a".to_owned(), "copy".to_owned()]);
    }
    args.extend(["-movflags".to_owned(), "+faststart".to_owned(), output.to_owned()]);
    args
}
