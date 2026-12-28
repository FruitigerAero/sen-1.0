#pragma once

#include <QString>
#include <QStringList>
#include <QByteArray>
#include <functional>

namespace Sen::Core::Media {

class MediaUtils {
public:
    static bool generateThumbnailFs(const QString& inputPath, const QString& outputPath, int width, int height, int quality = 85);

    static QByteArray generateThumbnailBuffer(const QByteArray& inputBuffer, int width, int height, int quality = 85);

    static QString videoThumbCacheDir();
    static QString cachedVideoThumbPath(const QString& key);
    static QString saveVideoThumbCache(const QString& key, const QByteArray& pngBytes);
    static QString generateCachedThumbnailFs(const QString& inputPath, const QString& cacheKey, int width = 256, int height = 256);

    static bool extractVideoThumbnail(const QString& videoPath, const QString& outputPath, qint64 timeOffsetMs = 1000);
    static void extractVideoThumbnailAsync(const QString& videoPath, const QString& outputPath,
                                           qint64 timeOffsetMs, std::function<void(bool ok)> done);

    // Reads width/height/duration (ms) with ffprobe.  Returns false when the
    // probe fails, leaving the outputs untouched so callers can fall back.
    static bool videoInfo(const QString& videoPath, int* width, int* height, qint64* durationMs);
    static void videoInfoAsync(const QString& videoPath,
                               std::function<void(bool ok, int width, int height, qint64 durationMs)> done);

    // Re-encode/copy a video with playback settings baked in.  tempo changes
    // both streams; pitchRatio (2^(semitones/12)) shifts audio using rubberband.
    // targetHeight <= 0 keeps the source resolution; copyVideo skips video
    // re-encoding (used for live pitch changes, which are audio-only).
    static QStringList transformArguments(const QString& inputPath, const QString& outputPath,
                                          int targetHeight, double tempo, double pitchRatio,
                                          bool copyVideo);
    static bool isJxlSupported();
    static bool isAllowedImageFormat(const QByteArray& format);
    static bool isAllowedImageBytes(const QByteArray& bytes);

    static QByteArray imageFormatOf(const QString& path);
    static bool transcodeImage(const QString& source, const QString& target);
    static QString matchPhotoToSuffix(const QString& path);

    static bool isIrCamera(const QString& deviceLabel);
};

}
