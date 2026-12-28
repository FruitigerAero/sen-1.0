#pragma once

#include <QList>
#include <QString>
#include <QVariantList>

namespace Sen::Core::Models {

class MentionTracker {
public:
    struct Tag {
        QString uid;
        QString label;
        int pos{0};
        int end{0};
        bool intact{true};
    };

    static QString labelFor(const QString& name);

    bool isEmpty() const { return m_tags.isEmpty(); }
    void clear();
    void reset(const QString& text, const QVariantList& mentions);
    void add(const QString& uid, int pos, const QString& label, const QString& text);
    void edit(int position, int removed, int added, const QString& text);
    void follow(const QString& text, int cursor);

    const QList<Tag>& tags() const { return m_tags; }
    void setTags(const QList<Tag>& tags, const QString& text);
    QList<Tag> liveTags() const;
    QVariantList mentions() const;
    QVariantList mentionsFor(const QString& text) const;

private:
    bool isLive(const Tag& tag) const;
    QStringView piece(int from, int to) const { return QStringView(m_text).mid(from, to - from); }
    bool applyEdit(Tag& tag, int start, int oldEnd, int grown) const;

    QList<Tag> m_tags;
    QString m_text;
};

}
