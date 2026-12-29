#pragma once

#include <QtQml/qqmlregistration.h>

#include <QHash>
#include <QStringList>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Sen::Core::Network {

class ZaloSession;

class StickerStore : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantList categories READ categories NOTIFY categoriesChanged FINAL)
    Q_PROPERTY(int currentCategory READ currentCategory NOTIFY stickersChanged FINAL)
    Q_PROPERTY(QString currentCategoryName READ currentCategoryName NOTIFY stickersChanged FINAL)
    Q_PROPERTY(QVariantList stickers READ stickers NOTIFY stickersChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY stickersChanged FINAL)
    Q_PROPERTY(QVariantList birthdayStickers READ birthdayStickers NOTIFY birthdayStickersChanged FINAL)
    Q_PROPERTY(QVariantList personalCategories READ personalCategories NOTIFY categoriesChanged FINAL)

public:
    static constexpr int kRecentId = -1;
    static constexpr int kMaxRecent = 24;
    static constexpr int kMaxSearch = 24;
    static constexpr int kBirthdaySuggestions = 8;
    static constexpr int kExtWebp = 2;

    struct Hooks {
        std::function<ZaloSession*()> session;
        std::function<void(const QString&, std::function<void(const QByteArray&, const QString&)>)> fetchBytes;
        std::function<void(qint64, qint64, int)> send;
        std::function<QString()> account;
    };

    static QVariantMap describe(const QJsonObject& detail);
    static QJsonArray stickerArray(const QJsonValue& data);
    static QVariantMap describeCategory(int cateId, const QJsonValue& data);

    explicit StickerStore(Hooks hooks, QObject* parent = nullptr);
    ~StickerStore() override;

    QVariantList categories() const;
    int currentCategory() const { return m_current; }
    QString currentCategoryName() const;
    QVariantList stickers() const { return m_stickers; }
    bool loading() const { return m_loading > 0; }
    QString searchQuery() const { return m_query; }
    QVariantList birthdayStickers() const { return m_birthday; }
    QVariantList personalCategories() const;

    QVariantMap info(const QString& stickerId) const { ensureCacheLoaded(); return m_info.value(stickerId); }
    void remember(const QVariantMap& info);
    void setCacheFile(const QString& path);
    void releaseInfo();

    Q_INVOKABLE void load();
    Q_INVOKABLE void selectCategory(int cateId);
    Q_INVOKABLE void search(const QString& keyword);
    Q_INVOKABLE void send(const QVariantMap& sticker);
    Q_INVOKABLE void loadBirthdayStickers();
    Q_INVOKABLE void loadPersonal();
    void lookup(const QString& keyword, int limit, std::function<void(const QVariantList&)> done);
    void prefetch(const QVariantList& stickers, const std::function<void()>& revised);
    void resolve(qint64 stickerId, std::function<void(const QVariantMap&)> deliver);
    void pumpQueue();
    int revision() const { return m_revision; }
    void reset();

    void applyPersonalForTesting(const QJsonObject& data) { applyPersonal(data); }
    void applyCatalogForTesting(const QJsonArray& cates) { applyCatalog(cates); }
    void applyCategoryForTesting(int cateId, const QJsonValue& data) { applyCategory(cateId, data); }

signals:
    void categoriesChanged();
    void stickersChanged();
    void loadingChanged();
    void birthdayStickersChanged();

private:
    ZaloSession* session() const { return m_hooks.session ? m_hooks.session() : nullptr; }
    void applyPersonal(const QJsonObject& data);
    void applyCatalog(const QJsonArray& cates);
    void applyCategory(int cateId, const QJsonValue& data);
    void backfillCategories();
    void setStickers(int cateId, const QVariantList& list, const QString& query = QString());
    void busy(int delta);
    QVariantList recent() const;
    void saveCache();
    void ensureCacheLoaded() const;
    void loadCache() const;

    Hooks m_hooks;
    QList<int> m_personal;
    QSet<int> m_cateDetailInFlight;
    QHash<int, QVariantMap> m_catalog;
    QList<int> m_catalogOrder;
    QList<int> m_excludedCates;
    QHash<int, QVariantList> m_byCategory;
    mutable QHash<QString, QVariantMap> m_info;
    mutable QStringList m_infoOrder;
    mutable bool m_cacheLoaded{false};
    QVariantList m_stickers;
    int m_current{kRecentId};
    QString m_query;
    int m_loading{0};
    bool m_loaded{false};
    QString m_cacheFile;
    QTimer m_saveTimer;
    quint64 m_searchSeq{0};
    quint64 m_resetGen{0};
    QVariantList m_birthday;
    bool m_birthdayLoading{false};
    bool m_birthdayAttempted{false};
    mutable QString m_recentUid;
    mutable QVariantList m_recentCache;
    bool m_pendingPersonal{false};
    QHash<QString, QList<std::function<void(const QVariantMap&)>>> m_waiters;
    QStringList m_queue;
    QHash<QString, int> m_attempts;
    int m_inFlight{0};
    QSet<QString> m_prefetching;
    int m_revision{0};
};

}
