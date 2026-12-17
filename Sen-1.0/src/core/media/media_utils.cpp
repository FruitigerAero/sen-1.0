#include "media_utils.h"
#include "core/network/rust_config.h"

#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QBuffer>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>
#include <QFutureWatcher>
#include <QObject>
#include <QtConcurrent>
#include <cstdio>
#include <tuple>
#include <QDir>

namespace Sen::Core::Media {

namespace {

template <typename T, typename Fn>
void runBackground(Fn fn, std::function<void(const T&)> done) {
    auto* watcher = new QFutureWatcher<T>();
    QObject::connect(watcher, &QFutureWatcher<T>::finished, watcher,
                     [watcher, done = std::move(done)]() {
                         const T result = watcher->result();
                         watcher->deleteLater();
                         if (done) done(result);
                     });
    watcher->setFuture(QtConcurrent::run(std::move(fn)));
}

}

bool MediaUtils::generateThumbnailFs(const QString& inputPath, const QString& outputPath, int width, int height, int quality) {
    if (inputPath.isEmpty() || outputPath.isEmpty() || width <= 0 || height <= 0) {
        return false;
    }

    QImageReader reader(inputPath);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) {
        return false;
    }

    QImage scaled = image.scaled(width, height, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QFileInfo outInfo(outputPath);
    QDir().mkpath(outInfo.absolutePath());

    QString format = outInfo.suffix().toLower();
    if (format.isEmpty()) format = "jpg";

    QImageWriter writer(outputPath, format.toLatin1());
    writer.setQuality(quality);
    return writer.write(scaled);
}

QByteArray MediaUtils::generateThumbnailBuffer(const QByteArray& inputBuffer, int width, int height, int quality) {
    if (inputBuffer.isEmpty() || width <= 0 || height <= 0) {
        return QByteArray();
    }

    QImage image;
    if (!image.loadFromData(inputBuffer)) {
        return QByteArray();
    }

    QImage scaled = image.scaled(width, height, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QByteArray outBytes;
    QBuffer buffer(&outBytes);
    buffer.open(QIODevice::WriteOnly);

    QImageWriter writer(&buffer, "JPG");
    writer.setQuality(quality);
    if (!writer.write(scaled)) {
        return QByteArray();
    }
    return outBytes;
}

bool MediaUtils::extractVideoThumbnail(const QString& videoPath, const QString& outputPath, qint64 timeOffsetMs) {
    if (!QFile::exists(videoPath) || outputPath.isEmpty()) {
        return false;
    }

    QFileInfo outInfo(outputPath);
    QDir().mkpath(outInfo.absolutePath());

    double seconds = static_cast<double>(timeOffsetMs) / 1000.0;
    QStringList args;
    args << "-y" << "-ss" << QString::number(seconds, 'f', 2)
         << "-i" << videoPath
         << "-vframes" << "1"
         << "-q:v" << "2"
         << outputPath;

    QProcess proc;
    proc.start("ffmpeg", args);
    if (proc.waitForFinished(3000) && proc.exitCode() == 0 && QFile::exists(outputPath)) {
        return true;
    }

    QImage placeholder(320, 180, QImage::Format_RGB32);
    placeholder.fill(QColor("#18191A"));
    return placeholder.save(outputPath, "JPG");
}

void MediaUtils::extractVideoThumbnailAsync(const QString& videoPath, const QString& outputPath,
                                           qint64 timeOffsetMs, std::function<void(bool)> done) {
    runBackground<bool>([videoPath, outputPath, timeOffsetMs]() {
        return extractVideoThumbnail(videoPath, outputPath, timeOffsetMs);
    }, std::move(done));
}

bool MediaUtils::videoInfo(const QString& videoPath, int* width, int* height, qint64* durationMs) {
    if (!QFile::exists(videoPath)) return false;
    QStringList args;
    args << "-v" << "error"
         << "-select_streams" << "v:0"
         << "-show_entries" << "stream=width,height:format=duration"
         << "-of" << "default=noprint_wrappers=1"
         << videoPath;
    QProcess proc;
    proc.start("ffprobe", args);
    if (!proc.waitForFinished(4000) || proc.exitCode() != 0) return false;
    const QString out = QString::fromUtf8(proc.readAllStandardOutput());
    int w = 0, h = 0;
    qint64 dur = 0;
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
        const int eq = line.indexOf('=');
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("width")) w = value.toInt();
        else if (key == QLatin1String("height")) h = value.toInt();
        else if (key == QLatin1String("duration")) dur = qint64(value.toDouble() * 1000.0);
    }
    if (w <= 0 || h <= 0) return false;
    if (width) *width = w;
    if (height) *height = h;
    if (durationMs) *durationMs = qMax<qint64>(0, dur);
    return true;
}

void MediaUtils::videoInfoAsync(const QString& videoPath,
                               std::function<void(bool, int, int, qint64)> done) {
    runBackground<std::tuple<bool, int, int, qint64>>([videoPath]() {
        int w = 0;
        int h = 0;
        qint64 dur = 0;
        const bool ok = videoInfo(videoPath, &w, &h, &dur);
        return std::tuple<bool, int, int, qint64>{ok, w, h, dur};
    }, [done = std::move(done)](const std::tuple<bool, int, int, qint64>& r) {
        if (done) done(std::get<0>(r), std::get<1>(r), std::get<2>(r), std::get<3>(r));
    });
}

QStringList MediaUtils::transformArguments(const QString& inputPath, const QString& outputPath,
                                           int targetHeight, double tempo, double pitchRatio,
                                           bool copyVideo) {
    // Rust core owns the settings -> ffmpeg mapping when available.
    const QJsonObject request{
        {"input", inputPath}, {"output", outputPath}, {"height", targetHeight},
        {"tempo", tempo}, {"pitch", pitchRatio}, {"copyVideo", copyVideo}};
    const QByteArray result = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_media_transform_args"), QJsonDocument(request).toJson(QJsonDocument::Compact));
    if (!result.isEmpty()) {
        const QJsonArray array = QJsonDocument::fromJson(result).array();
        if (!array.isEmpty()) {
            if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
                fprintf(stderr, "[rust-core] media args from Rust (%d items)\n", array.size());
            QStringList args;
            for (const QJsonValue& v : array) args.append(v.toString());
            return args;
        }
    }

    QStringList args{"-y", "-loglevel", "error", "-i", inputPath};
    QStringList vf;
    if (!qFuzzyCompare(tempo, 1.0)) vf << QStringLiteral("setpts=PTS/%1").arg(tempo, 0, 'f', 4);
    if (targetHeight > 0) vf << QStringLiteral("scale=-2:%1").arg(targetHeight);
    if (!vf.isEmpty()) args << "-vf" << vf.join(QLatin1Char(','));

    const bool audioFilter = !qFuzzyCompare(tempo, 1.0) || !qFuzzyCompare(pitchRatio, 1.0);
    if (audioFilter) {
        args << "-af"
             << QStringLiteral("rubberband=tempo=%1:pitch=%2").arg(tempo, 0, 'f', 4).arg(pitchRatio, 0, 'f', 4);
    }
    if (copyVideo && targetHeight <= 0 && qFuzzyCompare(tempo, 1.0)) args << "-c:v" << "copy";
    else args << "-c:v" << "libx264" << "-preset" << "veryfast" << "-crf" << "23";
    if (audioFilter) args << "-c:a" << "aac" << "-b:a" << "128k";
    else args << "-c:a" << "copy";
    args << "-movflags" << "+faststart" << outputPath;
    return args;
}

bool MediaUtils::transformVideo(const QString& inputPath, const QString& outputPath,
                                int targetHeight, double tempo, double pitchRatio,
                                bool copyVideo, QString* error) {
    if (!QFile::exists(inputPath)) {
        if (error) *error = QStringLiteral("missing_input");
        return false;
    }
    if (tempo <= 0.01 || tempo > 100 || pitchRatio <= 0.01 || pitchRatio > 100) {
        if (error) *error = QStringLiteral("invalid_settings");
        return false;
    }
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"), transformArguments(inputPath, outputPath, targetHeight,
                                                            tempo, pitchRatio, copyVideo));
    if (!proc.waitForFinished(10 * 60 * 1000) || proc.exitCode() != 0 || !QFile::exists(outputPath)) {
        if (error) *error = QString::fromUtf8(proc.readAllStandardError()).trimmed().left(200);
        QFile::remove(outputPath);
        return false;
    }
    return true;
}

bool MediaUtils::isJxlSupported() {
    return QImageReader::supportedImageFormats().contains("jxl");
}

bool MediaUtils::isIrCamera(const QString& deviceLabel) {
    if (deviceLabel.isEmpty()) return false;
    const QString s = deviceLabel.toLower();
    return s.contains("ir ") || s.contains(" ir") || s.contains("infrared")
        || s.contains("windows hello") || s.contains("ir-camera") || s.contains("ir_camera");
}

}
