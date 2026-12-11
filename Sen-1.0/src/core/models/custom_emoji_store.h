#pragma once

#include <QtQml/qqmlregistration.h>

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace Sen::Core::Models {

// Local library of user-made emojis.  Each entry is stored as a static PNG plus
// an animated WebP, because Zalo's custom-sticker endpoint needs both a still
// thumbnail URL and an animation URL.
class CustomEmojiStore : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantList items READ items NOTIFY changed FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY changed FINAL)
    Q_PROPERTY(QString directory READ directory CONSTANT FINAL)

public:
    explicit CustomEmojiStore(QObject* parent = nullptr);

    QVariantList items() const { return m_items; }
    int revision() const { return m_revision; }
    QString directory() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool addFromFile(const QString& filePath, const QString& name = QString());
    Q_INVOKABLE bool remove(const QString& id);

    // Used by ZaloClient when sending; returns an empty map when unknown.
    QVariantMap item(const QString& id) const;

signals:
    void changed();
    void importFailed(const QString& reason);

private:
    void load();
    void save() const;
    QString indexFile() const;
    static QString makeId();

    QVariantList m_items;
    int m_revision{0};
};

} // namespace Sen::Core::Models
