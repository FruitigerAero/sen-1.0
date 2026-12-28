#include "media_utils.h"

#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QBuffer>
#include <QColorSpace>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QDebug>
#include <QFutureWatcher>
#include <QObject>
#include <QtConcurrent>
#include <cstdio>
#include <tuple>
#include <QDir>
#include <QSet>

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

QString MediaUtils::videoThumbCacheDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    return base + QStringLiteral("/video_thumbs");
}

static QString videoThumbFilePath(const QString& key) {
    if (key.isEmpty()) return {};
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
    return MediaUtils::videoThumbCacheDir() + QLatin1Char('/') + QString::fromLatin1(hash) + QStringLiteral(".png");
}

QString MediaUtils::cachedVideoThumbPath(const QString& key) {
    const QString path = videoThumbFilePath(key);
    if (path.isEmpty()) return {};
    const QFileInfo fi(path);
    return (fi.exists() && fi.isFile() && fi.size() > 0) ? path : QString();
}

QString MediaUtils::saveVideoThumbCache(const QString& key, const QByteArray& pngBytes) {
    constexpr qsizetype kMaxThumbBytes = 16 * 1024 * 1024;
    constexpr int kMaxCachedFiles = 200;
    if (key.isEmpty() || pngBytes.isEmpty() || pngBytes.size() > kMaxThumbBytes) return {};
    const QString dirPath = videoThumbCacheDir();
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) return {};
    const QString target = videoThumbFilePath(key);
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(pngBytes) != pngBytes.size() || !file.commit()) {
        return {};
    }
    QFileInfoList entries = dir.entryInfoList(QStringList{QStringLiteral("*.png")}, QDir::Files, QDir::Time);
    for (int i = kMaxCachedFiles; i < entries.size(); ++i) {
        QFile::remove(entries.at(i).absoluteFilePath());
    }
    return target;
}

QString MediaUtils::generateCachedThumbnailFs(const QString& inputPath, const QString& cacheKey, int width, int height) {
    const QString existing = cachedVideoThumbPath(cacheKey);
    if (!existing.isEmpty()) return existing;
    const QString target = videoThumbFilePath(cacheKey);
    if (target.isEmpty()) return {};
    if (!generateThumbnailFs(inputPath, target, width, height, 90)) return {};
    return target;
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

bool MediaUtils::isJxlSupported() {
    return QImageReader::supportedImageFormats().contains("jxl");
}

bool MediaUtils::isAllowedImageFormat(const QByteArray& format) {
    static const QSet<QByteArray> allowed{"jpeg", "png", "gif", "webp", "jxl"};
    return allowed.contains(format.toLower());
}

bool MediaUtils::isAllowedImageBytes(const QByteArray& bytes) {
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return false;
    QImageReader reader(&buffer);
    return reader.canRead() && isAllowedImageFormat(reader.format());
}

QByteArray MediaUtils::imageFormatOf(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = file.read(12);
    file.close();
    if (head.startsWith(QByteArrayLiteral("\xFF\x0A")) || head == QByteArray("\x00\x00\x00\x0CJXL \r\n\x87\n", 12)) return "jxl";
    return QImageReader::imageFormat(path);
}

bool MediaUtils::transcodeImage(const QString& source, const QString& target) {
    const QString suffix = QFileInfo(target).suffix().toLower();
    const bool png = suffix == QLatin1String("png");
    QImage image;
    {
        QImageReader reader(source);
        reader.setDecideFormatFromContent(true);
        reader.setAutoTransform(true);
        image = reader.read();
    }
    if (image.isNull()) return false;
    if (!png && image.hasAlphaChannel()) {
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        flat.setColorSpace(image.colorSpace());
        QPainter painter(&flat);
        painter.drawImage(0, 0, image);
        painter.end();
        image = flat;
    }
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) return false;
    QImageWriter writer(&out, png ? "png" : "jpeg");
    if (!png) writer.setQuality(95);
    if (!writer.write(image)) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

QString MediaUtils::matchPhotoToSuffix(const QString& path) {
    const QByteArray format = imageFormatOf(path);
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    const QByteArray wanted = suffix == QLatin1String("jpg") ? QByteArrayLiteral("jpeg") : suffix.toLatin1();
    if (format.isEmpty() || format == wanted) return path;
    const bool readable = format == "jxl" || format == "png" || format == "jpeg";
    if (readable && (wanted == "jpeg" || wanted == "png") && transcodeImage(path, path)) return path;
    const QString realSuffix = format == "jpeg" ? QStringLiteral("jpg") : QString::fromLatin1(format);
    const QFileInfo fi(path);
    const QString stem = fi.completeBaseName().isEmpty() ? fi.fileName() : fi.completeBaseName();
    QString candidate = fi.absolutePath() + QLatin1Char('/') + stem + QLatin1Char('.') + realSuffix;
    for (int n = 1; QFileInfo::exists(candidate) && n < 10000; ++n) {
        candidate = fi.absolutePath() + QLatin1Char('/') + stem + QStringLiteral(" (%1).").arg(n) + realSuffix;
    }
    return QFile::rename(path, candidate) ? candidate : path;
}

bool MediaUtils::isIrCamera(const QString& deviceLabel) {
    if (deviceLabel.isEmpty()) return false;
    const QString s = deviceLabel.toLower();
    return s.contains("ir ") || s.contains(" ir") || s.contains("infrared")
        || s.contains("windows hello") || s.contains("ir-camera") || s.contains("ir_camera");
}

}
