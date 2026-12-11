#pragma once

#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QRectF>
#include <QString>

namespace Sen::Core::Platform::Shapes {

// Material 3 Expressive avatar silhouettes.  Keeping the geometry here means
// the QML background shape and the C++-masked avatar image always line up.
QPainterPath path(const QString& variant, const QRectF& rect);
QImage masked(const QImage& source, int diameter, const QString& variant);
QImage filled(const QString& variant, int size, const QColor& color);
QString normalize(const QString& variant);

} // namespace Sen::Core::Platform::Shapes
