#include "mention_tracker.h"

#include <QVariantMap>

#include <algorithm>
#include <utility>

namespace Sen::Core::Models {

QString MentionTracker::labelFor(const QString& name) {
    const QString clean = name.simplified();
    return clean.isEmpty() ? QString() : QLatin1Char('@') + clean;
}

void MentionTracker::clear() {
    m_tags.clear();
    m_text.clear();
}

bool MentionTracker::isLive(const Tag& tag) const {
    if (!tag.intact) return false;
    const int end = tag.end;
    if (end >= m_text.size()) return true;
    const QChar next = m_text.at(end);
    if (next.isHighSurrogate() && end + 1 < m_text.size())
        return !QChar::isLetterOrNumber(QChar::surrogateToUcs4(next, m_text.at(end + 1)));
    return !next.isLetterOrNumber() && !next.isMark() && next != QLatin1Char('_');
}

void MentionTracker::reset(const QString& text, const QVariantList& mentions) {
    clear();
    for (const QVariant& v : mentions) {
        const QVariantMap m = v.toMap();
        const int pos = m.value(QStringLiteral("pos"), -1).toInt();
        const int len = m.value(QStringLiteral("len")).toInt();
        if (pos < 0 || len < 2 || pos > text.size() - len || text.at(pos) != QLatin1Char('@')) continue;
        add(m.value(QStringLiteral("uid")).toString(), pos, text.mid(pos, len), text);
    }
}

void MentionTracker::add(const QString& uid, int pos, const QString& label, const QString& text) {
    const int end = pos + int(label.size());
    if (uid.isEmpty() || label.size() < 2 || pos < 0 || QStringView(text).mid(pos, label.size()) != label) return;
    m_text = text;
    m_tags.removeIf([pos, end](const Tag& other) { return other.pos < end && other.end > pos; });
    const auto at = std::find_if(m_tags.begin(), m_tags.end(), [pos](const Tag& other) { return other.pos > pos; });
    m_tags.insert(at, Tag{uid, label, pos, end, true});
}

void MentionTracker::setTags(const QList<Tag>& tags, const QString& text) {
    m_tags = tags;
    m_text = text;
}

bool MentionTracker::applyEdit(Tag& tag, int start, int oldEnd, int grown) const {
    const int delta = grown - (oldEnd - start);
    const auto begins = [this, &tag](int from, int to) { return QStringView(tag.label).startsWith(piece(from, to)); };
    const auto ends = [this, &tag](int from, int to) { return QStringView(tag.label).endsWith(piece(from, to)); };
    if (start == oldEnd && start == tag.pos && !tag.intact && ends(tag.pos, tag.end + grown)) {
        tag.end += grown;
        return true;
    }
    if (oldEnd <= tag.pos) {
        tag.pos += delta;
        tag.end += delta;
        return true;
    }
    if (start >= tag.end) {
        if (!tag.intact && start == tag.end && begins(tag.pos, start + grown)) tag.end = start + grown;
        return true;
    }
    if (start < tag.pos || (start == tag.pos && oldEnd >= tag.end)) return false;
    tag.intact = false;
    if (start == tag.pos) {
        tag.end += delta;
        if (!ends(tag.pos, tag.end)) tag.pos += grown;
    } else if (oldEnd >= tag.end) {
        tag.end = begins(tag.pos, start + grown) ? start + grown : start;
    } else {
        tag.end += delta;
    }
    return true;
}

void MentionTracker::edit(int position, int removed, int added, const QString& text) {
    if (m_tags.isEmpty()) {
        m_text.clear();
        return;
    }
    const int oldSize = int(m_text.size());
    const int newSize = int(text.size());
    const int from = std::clamp(position, 0, std::min(oldSize, newSize));
    int oldEnd = std::clamp(from + removed, from, oldSize);
    int newEnd = oldEnd + newSize - oldSize;
    if (newEnd < from || newEnd > from + added || newEnd > newSize) {
        oldEnd = oldSize;
        newEnd = newSize;
    }
    int start = from;
    while (start < oldEnd && start < newEnd && m_text.at(start) == text.at(start)) ++start;
    while (oldEnd > start && newEnd > start && m_text.at(oldEnd - 1) == text.at(newEnd - 1)) {
        --oldEnd;
        --newEnd;
    }
    const int cut = oldEnd - start;
    const int grown = newEnd - start;
    if (cut == 0 && grown == 0) {
        m_text = text;
        return;
    }
    int loose = start;
    if (grown == 0) {
        while (loose > from && m_text.at(loose - 1) == m_text.at(loose - 1 + cut)) --loose;
    } else if (cut == 0) {
        while (loose > from && text.at(loose - 1) == text.at(loose - 1 + grown)) --loose;
    }
    m_text = text;
    QList<Tag> kept;
    kept.reserve(m_tags.size());
    for (Tag tag : std::as_const(m_tags)) {
        const bool unclear = loose < start && tag.pos < oldEnd && tag.end > loose;
        if (unclear || !applyEdit(tag, start, oldEnd, grown)) continue;
        if (!tag.intact) tag.intact = piece(tag.pos, tag.end) == tag.label;
        kept.append(tag);
    }
    m_tags = kept;
}

void MentionTracker::follow(const QString& text, int cursor) {
    if (text == m_text) return;
    const int oldSize = int(m_text.size());
    const int newSize = int(text.size());
    const int newEnd = std::clamp(cursor, 0, newSize);
    const int oldEnd = oldSize - (newSize - newEnd);
    if (oldEnd < 0 || QStringView(m_text).mid(oldEnd) != QStringView(text).mid(newEnd)) {
        edit(0, oldSize, newSize, text);
        return;
    }
    const int same = std::min(oldEnd, newEnd);
    const int from = QStringView(m_text).left(same) == QStringView(text).left(same) ? same : 0;
    edit(from, oldEnd - from, newEnd - from, text);
}

QList<MentionTracker::Tag> MentionTracker::liveTags() const {
    QList<Tag> live;
    for (const Tag& tag : m_tags) {
        if (isLive(tag)) live.append(tag);
    }
    std::sort(live.begin(), live.end(), [](const Tag& a, const Tag& b) { return a.pos < b.pos; });
    return live;
}

QVariantList MentionTracker::mentions() const {
    QVariantList out;
    for (const Tag& tag : liveTags()) {
        out.append(QVariantMap{{QStringLiteral("uid"), tag.uid},
                               {QStringLiteral("pos"), tag.pos},
                               {QStringLiteral("len"), tag.end - tag.pos}});
    }
    return out;
}

QVariantList MentionTracker::mentionsFor(const QString& text) const {
    return text == m_text ? mentions() : QVariantList();
}

}
