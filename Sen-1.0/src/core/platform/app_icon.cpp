#include "app_icon.h"

#include <QDir>
#include <QFile>
#include <QPainter>
#include <QStandardPaths>
#include <QSvgRenderer>

namespace Sen::Core::Platform {

QImage AppIcon::render(const QColor& accent, int size) {
    Q_UNUSED(accent)
    if (size <= 0) return {};

    static QSvgRenderer renderer(QStringLiteral(":/Sen/assets/icons/sen.svg"));
    if (!renderer.isValid()) return {};

    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    return image;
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
    Q_UNUSED(accent)
    static bool installed = false;
    if (installed) return;

    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dataHome.isEmpty()) return;

    const QString svgDir = dataHome + QStringLiteral("/icons/hicolor/scalable/apps");
    if (QDir().mkpath(svgDir)) {
        QFile source(QStringLiteral(":/Sen/assets/icons/sen.svg"));
        QFile file(svgDir + QStringLiteral("/sen.svg"));
        if (source.open(QIODevice::ReadOnly)
            && file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(source.readAll());
        }
    }

    for (const int size : {16, 24, 32, 48, 64, 128, 256, 512}) {
        const QString dir = dataHome + QStringLiteral("/icons/hicolor/%1x%1/apps").arg(size);
        if (!QDir().mkpath(dir)) continue;
        const QImage image = render(accent, size);
        if (!image.isNull()) image.save(dir + QStringLiteral("/sen.png"), "PNG");
    }

    installed = true;
}

} // namespace Sen::Core::Platform
