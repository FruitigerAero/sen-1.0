#pragma once

#include <QString>
#include <QJsonDocument>
#include <QJsonObject>
#include "core/network/rust_config.h"
#include <QStringList>
#include <QStringView>
#include <QVector>

namespace Sen::Core::Models {

inline QString foldForSearch(const QString& text) {
    const QJsonObject request{{QStringLiteral("text"), text}};
    const QByteArray response = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_text_fold"), QJsonDocument(request).toJson(QJsonDocument::Compact));
    if (!response.isEmpty()) {
        const QString folded = QJsonDocument::fromJson(response).object()
                                   .value(QStringLiteral("value")).toString();
        if (!folded.isEmpty() || text.isEmpty()) return folded;
    }
    const QString decomposed = text.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar c : decomposed) {
        if (c.category() == QChar::Mark_NonSpacing) continue;
        if (c == QChar(0x0111) || c == QChar(0x0110)) out.append(QLatin1Char('d'));
        else out.append(c.toLower());
    }
    return out;
}

inline QStringList foldTerms(const QString& query) {
    return foldForSearch(query).simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

inline bool containsAllTerms(QStringView foldedHaystack, const QStringList& terms) {
    if (terms.isEmpty()) return false;
    for (const QString& t : terms) {
        if (!foldedHaystack.contains(QStringView(t))) return false;
    }
    return true;
}

inline bool containsAllTerms(const QString& foldedHaystack, const QStringList& terms) {
    return containsAllTerms(QStringView(foldedHaystack), terms);
}

}
