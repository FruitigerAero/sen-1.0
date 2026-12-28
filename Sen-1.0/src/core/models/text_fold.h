#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVector>

namespace Sen::Core::Models {

inline QString leftWhole(const QString& text, qsizetype maxChars) {
    if (maxChars <= 0) return {};
    if (text.size() <= maxChars) return text;
    qsizetype cut = maxChars;
    if (text.at(cut - 1).isHighSurrogate() && text.at(cut).isLowSurrogate()) --cut;
    return text.first(cut);
}

inline QString foldForSearch(const QString& text) {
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
