#include "shape_utils.h"

#include "core/network/rust_config.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <QPainter>
#include <QTransform>

#include <cmath>

namespace Sen::Core::Platform::Shapes {

namespace {

constexpr double kPi = 3.14159265358979323846;

QPainterPath polarPath(const QRectF& rect, int lobes, double depth, int steps = 720) {
    const QPointF center = rect.center();
    const double rx = rect.width() / 2.0;
    const double ry = rect.height() / 2.0;
    QPainterPath p;
    for (int i = 0; i <= steps; ++i) {
        const double a = 2.0 * kPi * double(i) / double(steps);
        const double r = 1.0 - depth + depth * std::cos(double(lobes) * a);
        const QPointF pt(center.x() + rx * r * std::cos(a),
                         center.y() + ry * r * std::sin(a));
        if (i == 0) p.moveTo(pt);
        else p.lineTo(pt);
    }
    p.closeSubpath();
    return p;
}

} // namespace

QString normalize(const QString& variant) {
    const QJsonObject request{{QStringLiteral("op"), QStringLiteral("shape_normalize")},
                              {QStringLiteral("value"), variant}};
    const QByteArray rust = Sen::Core::Network::RustConfig::instance().callJson(
        "cp_ui_helper", QJsonDocument(request).toJson(QJsonDocument::Compact));
    const QString fromRust = QJsonDocument::fromJson(rust).object()
                                 .value(QStringLiteral("value")).toString();
    if (!fromRust.isEmpty()) return fromRust;
    const QString v = variant.trimmed().toLower();
    if (v == QLatin1String("squircle") || v == QLatin1String("cookie") || v == QLatin1String("clover")
        || v == QLatin1String("flower") || v == QLatin1String("diamond") || v == QLatin1String("pill")) {
        return v;
    }
    return QStringLiteral("circle");
}

QPainterPath path(const QString& variant, const QRectF& rect) {
    const QString v = normalize(variant);
    const qreal side = qMin(rect.width(), rect.height());
    QPainterPath p;
    if (v == QLatin1String("squircle")) {
        p.addRoundedRect(rect, side * 0.34, side * 0.34);
    } else if (v == QLatin1String("cookie")) {
        p = polarPath(rect, 12, 0.075);
    } else if (v == QLatin1String("clover")) {
        p = polarPath(rect, 4, 0.20);
    } else if (v == QLatin1String("flower")) {
        p = polarPath(rect, 8, 0.16);
    } else if (v == QLatin1String("diamond")) {
        QPainterPath square;
        square.addRoundedRect(QRectF(-side / 2.0, -side / 2.0, side, side), side * 0.18, side * 0.18);
        QTransform t;
        t.translate(rect.center().x(), rect.center().y());
        t.rotate(45.0);
        t.scale(0.70710678, 0.70710678);
        p = t.map(square);
    } else if (v == QLatin1String("pill")) {
        p.addRoundedRect(rect, qMin(rect.width(), rect.height()) / 2.0, qMin(rect.width(), rect.height()) / 2.0);
    } else {
        p.addEllipse(rect);
    }
    return p;
}

QImage masked(const QImage& source, int diameter, const QString& variant) {
    if (source.isNull()) return QImage();
    const int d = qMax(8, diameter);
    const int side = qMin(source.width(), source.height());
    if (side <= 0) return QImage();
    const QImage square = source.copy((source.width() - side) / 2, (source.height() - side) / 2, side, side)
                              .scaled(d, d, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QImage out(d, d, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipPath(path(variant, QRectF(0, 0, d, d)));
    painter.drawImage(0, 0, square);
    return out;
}

QImage filled(const QString& variant, int size, const QColor& color) {
    const int s = qMax(8, size);
    QImage out(s, s, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(path(variant, QRectF(0, 0, s, s)));
    return out;
}

} // namespace Sen::Core::Platform::Shapes
