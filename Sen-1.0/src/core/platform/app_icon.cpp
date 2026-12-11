#include "app_icon.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

namespace Sen::Core::Platform {

namespace {

const QImage& sourceIcon() {
    static const QImage source = [] {
        QImage img(QStringLiteral(":/Sen/assets/icons/zalo-source.png"));
        return img.convertToFormat(QImage::Format_ARGB32);
    }();
    return source;
}

QColor fallbackAccent() {
    return QColor(0x67, 0x50, 0xA4);
}

} // namespace

QImage AppIcon::render(const QColor& accent, int size) {
    const QImage& source = sourceIcon();
    if (source.isNull() || size <= 0) return {};

    QImage scaled = source;
    if (source.width() != size || source.height() != size) {
        scaled = source.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                     .convertToFormat(QImage::Format_ARGB32);
    }

    const QColor bg = accent.isValid() ? accent : fallbackAccent();
    QImage out(scaled.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);

    for (int y = 0; y < scaled.height(); ++y) {
        const QRgb* in = reinterpret_cast<const QRgb*>(scaled.constScanLine(y));
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < scaled.width(); ++x) {
            const QRgb pixel = in[x];
            const int alpha = qAlpha(pixel);
            if (alpha == 0) {
                row[x] = 0;
                continue;
            }
            // The Zalo mark is pure blue (0,104,255) on white. Map source
            // brightness onto accent -> white so antialiased edges stay smooth.
            const qreal whiteness = (qRed(pixel) + qGreen(pixel) + qBlue(pixel)) / 765.0;
            qreal t = (whiteness - 0.55) / 0.40;
            t = qBound(0.0, t, 1.0);
            const int r = qRound(bg.red() * (1.0 - t) + 255.0 * t);
            const int g = qRound(bg.green() * (1.0 - t) + 255.0 * t);
            const int b = qRound(bg.blue() * (1.0 - t) + 255.0 * t);
            row[x] = qPremultiply(qRgba(r, g, b, alpha));
        }
    }
    return out;
}

QIcon AppIcon::icon(const QColor& accent) {
    QIcon result;
    for (const int size : {16, 24, 32, 48, 64, 128, 256, 512}) {
        const QImage image = render(accent, size);
        if (!image.isNull()) result.addPixmap(QPixmap::fromImage(image));
    }
    return result;
}

void AppIcon::installThemeIcon(const QColor& accent) {
    static QColor lastAccent;
    const QColor effective = accent.isValid() ? accent : fallbackAccent();
    if (lastAccent.isValid() && lastAccent == effective) return;

    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dataHome.isEmpty()) return;

    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly)) return;
    const QImage large = render(effective, 512);
    if (large.isNull() || !large.save(&buffer, "PNG")) return;
    buffer.close();

    const QString svgDir = dataHome + QStringLiteral("/icons/hicolor/scalable/apps");
    if (QDir().mkpath(svgDir)) {
        const QString svg = QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"512\" height=\"512\" "
            "viewBox=\"0 0 512 512\"><image width=\"512\" height=\"512\" "
            "href=\"data:image/png;base64,%1\"/></svg>")
            .arg(QString::fromLatin1(png.toBase64()));
        QFile file(svgDir + QStringLiteral("/sen.svg"));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) file.write(svg.toUtf8());
    }

    for (const int size : {16, 24, 32, 48, 64, 128, 256, 512}) {
        const QString dir = dataHome + QStringLiteral("/icons/hicolor/%1x%1/apps").arg(size);
        if (!QDir().mkpath(dir)) continue;
        const QImage image = render(effective, size);
        if (!image.isNull()) image.save(dir + QStringLiteral("/sen.png"), "PNG");
    }

    lastAccent = effective;
}

} // namespace Sen::Core::Platform
