#include "sticker_store.h"

#include "zalo_session.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <memory>

namespace Sen::Core::Network {

namespace {

constexpr int kMaxStickerInfo = 2000;
constexpr int kMaxStickerInFlight = 4;

QString idText(const QJsonValue& v) {
    return jsonIdText(v);
}

}

QVariantMap StickerStore::describe(const QJsonObject& d) {
    const QString id = idText(d.value("id").isUndefined() ? d.value("sticker_id") : d.value("id"));
    if (id.isEmpty() || id == "0") return {};
    const QString still = d.value("stickerUrl").toString();
    const QString sprite = d.value("stickerSpriteUrl").toString();
    const QString webp = d.value("stickerWebpUrl").toString();
    const int ext = d.value("ext").toInt();
    const int frames = d.value("totalFrames").toInt();
    QString animated;
    if (ext == kExtWebp && !sprite.isEmpty()) animated = sprite;
    else if (!webp.isEmpty()) animated = webp;
    const bool useSprite = animated.isEmpty() && frames > 1 && !sprite.isEmpty();
    return {{"id", id},
            {"cateId", d.value("cateId").isUndefined() ? d.value("cate_id").toVariant() : d.value("cateId").toVariant()},
            {"type", d.value("type").toInt()},
            {"url", still.isEmpty() ? (animated.isEmpty() ? sprite : animated) : still},
            {"animatedUrl", animated},
            {"spriteUrl", useSprite ? sprite : QString()},
            {"frames", useSprite ? frames : 1},
            {"duration", qBound(30, d.value("duration").toInt(100), 2000)},
            {"text", d.value("text").toString()}};
}

QJsonArray StickerStore::stickerArray(const QJsonValue& data) {
    if (data.isArray()) return data.toArray();
    const QJsonObject o = data.toObject();
    for (const char* key : {"stickers", "data", "sticker", "items"}) {
        if (o.value(key).isArray()) return o.value(key).toArray();
    }
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (it.value().isArray()) return it.value().toArray();
    }
    return {};
}

QVariantMap StickerStore::describeCategory(int cateId, const QJsonValue& data) {
    const QJsonObject root = data.toObject();
    const QJsonObject c = root.value("cate").isObject() ? root.value("cate").toObject() : root;
    const QString name = c.value("name").toString();
    QString iconUrl = c.value("iconUrl").toString();
    if (iconUrl.isEmpty()) iconUrl = c.value("thumbImg").toString();
    if (iconUrl.startsWith(QStringLiteral("http://")))
        iconUrl.replace(0, 7, QStringLiteral("https://"));
    if (name.isEmpty() && iconUrl.isEmpty()) return {};
    return {{"id", cateId}, {"name", name}, {"iconUrl", iconUrl}};
}

StickerStore::StickerStore(Hooks hooks, QObject* parent) : QObject(parent), m_hooks(std::move(hooks)) {
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(2000);
    connect(&m_saveTimer, &QTimer::timeout, this, &StickerStore::saveCache);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    setCacheFile(dir.isEmpty() ? QString() : dir + "/sticker-info.json");
}

StickerStore::~StickerStore() {
    if (m_saveTimer.isActive()) saveCache();
}

void StickerStore::setCacheFile(const QString& path) {
    if (m_saveTimer.isActive()) saveCache();
    m_cacheFile = path;
    m_info.clear();
    m_infoOrder.clear();
    m_cacheLoaded = false;
}

void StickerStore::ensureCacheLoaded() const {
    if (m_cacheLoaded) return;
    m_cacheLoaded = true;
    loadCache();
}

void StickerStore::loadCache() const {
    if (m_cacheFile.isEmpty()) return;
    QFile f(m_cacheFile);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = o.begin(); it != o.end() && m_info.size() < kMaxStickerInfo; ++it) {
        m_info.insert(it.key(), it.value().toObject().toVariantMap());
        m_infoOrder.append(it.key());
    }
}

void StickerStore::saveCache() {
    ensureCacheLoaded();
    m_saveTimer.stop();
    if (m_cacheFile.isEmpty()) return;
    QDir().mkpath(QFileInfo(m_cacheFile).absolutePath());
    QJsonObject o;
    for (auto it = m_info.cbegin(); it != m_info.cend(); ++it) o.insert(it.key(), QJsonObject::fromVariantMap(it.value()));
    QSaveFile f(m_cacheFile);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

void StickerStore::releaseInfo() {
    if (m_info.isEmpty() || m_cacheFile.isEmpty()) return;
    saveCache();
    m_info.clear();
    m_infoOrder.clear();
    m_cacheLoaded = false;
}

void StickerStore::remember(const QVariantMap& info) {
    ensureCacheLoaded();
    const QString id = info.value("id").toString();
    if (id.isEmpty() || m_info.value(id) == info) return;
    if (!m_info.contains(id)) {
        if (m_info.size() >= kMaxStickerInfo && !m_infoOrder.isEmpty()) m_info.remove(m_infoOrder.takeFirst());
        m_infoOrder.append(id);
    }
    m_info.insert(id, info);
    m_saveTimer.start();
}

void StickerStore::busy(int delta) {
    const bool was = loading();
    m_loading = qMax(0, m_loading + delta);
    if (was != loading()) emit loadingChanged();
}

QVariantList StickerStore::recent() const {
    const QString uid = m_hooks.account ? m_hooks.account() : QString();
    if (uid.isEmpty()) return {};
    if (uid != m_recentUid) {
        m_recentUid = uid;
        m_recentCache = QJsonDocument::fromJson(QSettings().value("stickers/recent/" + uid).toByteArray()).array().toVariantList();
    }
    return m_recentCache;
}

QString StickerStore::currentCategoryName() const {
    if (!m_query.isEmpty()) return QString();
    if (m_current == kRecentId) return tr("Gần đây");
    return m_catalog.value(m_current).value(QStringLiteral("name")).toString();
}

QVariantList StickerStore::categories() const {
    QVariantList out;
    QList<int> seen;
    auto entryFor = [this](int id) {
        QVariantMap c = m_catalog.value(id);
        if (c.isEmpty()) c = {{"id", id}, {"name", QString()}, {"iconUrl", QString()}};
        if (c.value("iconUrl").toString().isEmpty() && !m_byCategory.value(id).isEmpty())
            c.insert("iconUrl", m_byCategory.value(id).first().toMap().value("url"));
        return c;
    };
    if (!recent().isEmpty())
        out.append(QVariantMap{{"id", kRecentId}, {"name", tr("Gần đây")}, {"iconUrl", QString()}});
    for (int id : m_personal) {
        if (seen.contains(id)) continue;
        seen.append(id);
        out.append(entryFor(id));
    }
    for (int id : m_catalogOrder) {
        if (seen.contains(id) || m_excludedCates.contains(id)) continue;
        seen.append(id);
        out.append(entryFor(id));
    }
    return out;
}

QVariantList StickerStore::personalCategories() const {
    QVariantList out;
    for (int id : m_personal) {
        const QVariantMap cached = m_catalog.value(id);
        QString name = cached.value(QStringLiteral("name")).toString();
        QString iconUrl = cached.value(QStringLiteral("iconUrl")).toString();
        if (name.isEmpty()) name = tr("Sticker của tôi");
        out.append(QVariantMap{{QStringLiteral("id"), id},
                               {QStringLiteral("name"), name},
                               {QStringLiteral("iconUrl"), iconUrl}});
    }
    return out;
}

void StickerStore::loadPersonal() {
    load();
    if (!m_personal.isEmpty()) {
        m_pendingPersonal = false;
        selectCategory(m_personal.first());
    } else {
        m_pendingPersonal = true;
    }
}

void StickerStore::setStickers(int cateId, const QVariantList& list, const QString& query) {
    m_current = cateId;
    m_stickers = list;
    m_query = query;
    emit stickersChanged();
}

void StickerStore::load() {
    if (m_loaded) {
        if (m_query.isEmpty()) selectCategory(m_current);
        return;
    }
    ZaloSession* s = session();
    if (!s) {
        setStickers(kRecentId, recent());
        return;
    }
    m_loaded = true;
    setStickers(kRecentId, recent());
    QPointer<StickerStore> self(this);
    const quint64 gen = m_resetGen;
    busy(1);
    s->fetchPersonalStickerList([self, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (!self || gen != self->m_resetGen) return;
        self->busy(-1);
        if (ok) self->applyPersonal(data.toObject());
    });
    busy(1);
    s->fetchStickerCategories([self, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (!self || gen != self->m_resetGen) return;
        if (!ok) {
            self->busy(-1);
            return;
        }
        const QJsonObject o = data.toObject();
        self->m_excludedCates.clear();
        for (const QString& key : {QStringLiteral("exIds"), QStringLiteral("exCateIds")}) {
            for (const QJsonValue& v : o.value(key).toArray()) {
                const int id = v.toVariant().toInt();
                if (id > 0 && !self->m_excludedCates.contains(id)) self->m_excludedCates.append(id);
            }
        }
        const QJsonArray fallback = o.value("data").toArray();
        QString url = o.value("dataUrl").toString();
        if (url.startsWith(QStringLiteral("http://")))
            url.replace(0, 7, QStringLiteral("https://"));
        if (url.isEmpty() || !self->m_hooks.fetchBytes) {
            self->applyCatalog(fallback);
            self->busy(-1);
            return;
        }
        self->m_hooks.fetchBytes(url, [self, gen, fallback](const QByteArray& bytes, const QString& error) {
            if (!self || gen != self->m_resetGen) return;
            const QJsonArray cates = error.isEmpty() ? QJsonDocument::fromJson(bytes).array() : QJsonArray();
            self->applyCatalog(cates.isEmpty() ? fallback : cates);
            self->busy(-1);
        });
    });
}

void StickerStore::applyPersonal(const QJsonObject& data) {
    m_personal.clear();
    for (const QJsonValue& v : data.value("sticker_cates").toArray()) {
        const int id = v.toVariant().toInt();
        if (id > 0 && !m_personal.contains(id)) m_personal.append(id);
    }
    emit categoriesChanged();
    backfillCategories();
    if (m_pendingPersonal && !m_personal.isEmpty()) {
        m_pendingPersonal = false;
        selectCategory(m_personal.first());
    } else if (m_current == kRecentId && m_stickers.isEmpty() && !m_personal.isEmpty()) {
        selectCategory(m_personal.first());
    }
}

void StickerStore::applyCatalog(const QJsonArray& cates) {
    for (const QJsonValue& v : cates) {
        const QJsonObject c = v.toObject();
        const int id = c.value("id").toVariant().toInt();
        if (id <= 0 || m_excludedCates.contains(id)) continue;
        QString iconUrl = c.value("iconUrl").toString();
        if (iconUrl.isEmpty()) iconUrl = c.value("thumbImg").toString();
        if (iconUrl.startsWith(QStringLiteral("http://")))
            iconUrl.replace(0, 7, QStringLiteral("https://"));
        m_catalog.insert(id, {{"id", id}, {"name", c.value("name").toString()}, {"iconUrl", iconUrl}});
        if (!m_catalogOrder.contains(id)) m_catalogOrder.append(id);
    }
    emit categoriesChanged();
    backfillCategories();
    if (m_current == kRecentId && m_stickers.isEmpty() && recent().isEmpty()) {
        const QVariantList cats = categories();
        if (!cats.isEmpty()) selectCategory(cats.first().toMap().value("id").toInt());
    } else if (m_current != kRecentId && !m_catalog.value(m_current).isEmpty()) {
        emit stickersChanged();
    }
}

void StickerStore::backfillCategories() {
    ZaloSession* s = session();
    if (!s) return;
    QPointer<StickerStore> self(this);
    const quint64 gen = m_resetGen;
    for (int cid : m_personal) {
        if (cid <= 0 || m_catalog.contains(cid) || m_cateDetailInFlight.contains(cid)) continue;
        m_cateDetailInFlight.insert(cid);
        s->fetchStickerCategoryDetail(cid, [self, cid, gen](bool ok, const QJsonValue& data, const QString&, int) {
            if (!self || gen != self->m_resetGen) return;
            self->m_cateDetailInFlight.remove(cid);
            if (!ok) return;
            const QVariantMap entry = describeCategory(cid, data);
            if (entry.isEmpty()) return;
            self->m_catalog.insert(cid, entry);
            emit self->categoriesChanged();
            if (self->m_current == cid) emit self->stickersChanged();
        });
    }
}

void StickerStore::selectCategory(int cateId) {
    if (cateId == kRecentId) {
        setStickers(kRecentId, recent());
        return;
    }
    if (m_byCategory.contains(cateId)) {
        setStickers(cateId, m_byCategory.value(cateId));
        return;
    }
    setStickers(cateId, {});
    ZaloSession* s = session();
    if (!s) return;
    busy(1);
    QPointer<StickerStore> self(this);
    s->fetchCategoryStickers(cateId, [self, cateId](bool ok, const QJsonValue& data, const QString&, int) {
        if (!self) return;
        self->busy(-1);
        if (ok) self->applyCategory(cateId, data);
    });
}

void StickerStore::applyCategory(int cateId, const QJsonValue& data) {
    QVariantList list;
    for (const QJsonValue& v : stickerArray(data)) {
        QVariantMap info = describe(v.toObject());
        if (info.isEmpty()) continue;
        if (info.value("cateId").toInt() == 0) info.insert("cateId", cateId);
        remember(info);
        list.append(info);
    }
    m_byCategory.insert(cateId, list);
    if (m_current == cateId && m_query.isEmpty()) setStickers(cateId, list);
    emit categoriesChanged();
}

void StickerStore::lookup(const QString& keyword, int limit, std::function<void(const QVariantList&)> done) {
    ZaloSession* s = session();
    if (!s) {
        done({});
        return;
    }
    QPointer<StickerStore> self(this);
    auto finish = [self, done](const QList<qint64>& ids) {
        if (!self) return;
        constexpr int kMaxInFlight = 4;
        auto results = std::make_shared<QHash<qint64, QVariantMap>>();
        auto pending = std::make_shared<QList<qint64>>();
        auto inFlight = std::make_shared<int>(0);
        auto publish = [self, ids, results, done]() {
            if (!self) return;
            QVariantList list;
            for (qint64 id : ids) {
                if (results->contains(id)) list.append(results->value(id));
            }
            done(list);
        };
        ZaloSession* session = self->session();
        for (qint64 id : ids) {
            const QVariantMap cached = self->info(QString::number(id));
            if (!cached.isEmpty() || !session) {
                if (!cached.isEmpty()) results->insert(id, cached);
                continue;
            }
            pending->append(id);
        }
        if (pending->isEmpty()) {
            publish();
            return;
        }
        auto pump = std::make_shared<std::function<void()>>();
        std::weak_ptr<std::function<void()>> weakPump = pump;
        *pump = [self, pending, inFlight, results, publish, weakPump]() {
            if (!self) return;
            ZaloSession* s2 = self->session();
            while (*inFlight < kMaxInFlight && !pending->isEmpty()) {
                if (!s2) {
                    pending->clear();
                    break;
                }
                const qint64 id = pending->takeFirst();
                ++*inFlight;
                const auto keepAlive = weakPump.lock();
                s2->fetchStickerDetail(id, [self, id, results, pending, inFlight, publish, keepAlive](bool ok, const QJsonValue& d, const QString&, int) {
                    if (self && ok) {
                        const QVariantMap info = describe(d.toObject());
                        if (!info.isEmpty()) {
                            self->remember(info);
                            results->insert(id, info);
                        }
                    }
                    --*inFlight;
                    if (keepAlive) (*keepAlive)();
                    else if (pending->isEmpty() && *inFlight == 0) publish();
                });
            }
            if (pending->isEmpty() && *inFlight == 0) publish();
        };
        (*pump)();
    };
    s->searchStickers(keyword, [self, finish, keyword, limit](bool ok, const QJsonValue& data, const QString&, int) {
        if (!self) return;
        QList<qint64> ids;
        QJsonArray suggested = ok ? data.toObject().value("sugg_sticker").toArray() : QJsonArray();
        if (suggested.isEmpty() && ok)
            suggested = data.toObject().value("suggestions").toObject().value("sugg_sticker").toArray();
        for (const QJsonValue& v : suggested) {
            const qint64 id = v.toObject().value("sticker_id").toVariant().toLongLong();
            if (id > 0 && !ids.contains(id)) ids.append(id);
            if (ids.size() >= limit) break;
        }
        ZaloSession* session = self->session();
        if (!ids.isEmpty() || !session) {
            finish(ids);
            return;
        }
        session->searchStickerIds(keyword, limit, [finish, limit](bool ok2, const QJsonValue& d2, const QString&, int) {
            QList<qint64> found;
            for (const QJsonValue& v : (ok2 ? stickerArray(d2) : QJsonArray())) {
                const qint64 id = v.toObject().value("sticker_id").toVariant().toLongLong();
                if (id > 0 && !found.contains(id)) found.append(id);
                if (found.size() >= limit) break;
            }
            finish(found);
        });
    });
}

void StickerStore::prefetch(const QVariantList& stickers, const std::function<void()>& revised) {
    ZaloSession* s = session();
    if (!s) return;
    for (const QVariant& v : stickers) {
        const QString id = v.toMap().value("id").toString();
        if (id.isEmpty() || !info(id).value("url").toString().isEmpty() || m_prefetching.contains(id)) continue;
        m_prefetching.insert(id);
        QPointer<StickerStore> self(this);
        const quint64 gen = m_resetGen;
        s->fetchStickerDetail(id.toLongLong(), [self, gen, id, revised](bool ok, const QJsonValue& d, const QString&, int) {
            if (!self || gen != self->m_resetGen) return;
            self->m_prefetching.remove(id);
            const QVariantMap resolved = ok ? describe(d.toObject()) : QVariantMap();
            if (resolved.value("url").toString().isEmpty()) return;
            self->remember(resolved);
            ++self->m_revision;
            revised();
        });
    }
}

void StickerStore::resolve(qint64 stickerId, std::function<void(const QVariantMap&)> deliver) {
    if (stickerId <= 0) return;
    const QString key = QString::number(stickerId);
    const bool alreadyRequested = m_waiters.contains(key);
    m_waiters[key].append(std::move(deliver));
    if (alreadyRequested) return;
    m_queue.append(key);
    pumpQueue();
}

void StickerStore::pumpQueue() {
    ZaloSession* s = session();
    if (!s) return;
    while (m_inFlight < kMaxStickerInFlight && !m_queue.isEmpty()) {
        const QString key = m_queue.takeFirst();
        ++m_inFlight;
        const quint64 gen = m_resetGen;
        QPointer<StickerStore> self(this);
        s->fetchStickerDetail(key.toLongLong(), [self, key, gen](bool ok, const QJsonValue& d, const QString&, int) {
            if (!self || gen != self->m_resetGen || !self->m_waiters.contains(key)) return;
            --self->m_inFlight;
            QTimer::singleShot(0, self.data(), &StickerStore::pumpQueue);
            const QVariantMap resolved = ok ? describe(d.toObject()) : QVariantMap();
            if (resolved.value("url").toString().isEmpty()) {
                const int attempt = ++self->m_attempts[key];
                if (attempt < 3) {
                    QTimer::singleShot(30000, self.data(), [self, key, gen]() {
                        if (self && gen == self->m_resetGen && self->m_waiters.contains(key) && !self->m_queue.contains(key)) {
                            self->m_queue.append(key);
                            self->pumpQueue();
                        }
                    });
                } else {
                    self->m_waiters.remove(key);
                }
                return;
            }
            self->m_attempts.remove(key);
            const auto waiters = self->m_waiters.take(key);
            self->remember(resolved);
            for (const auto& deliver : waiters) deliver(resolved);
        });
    }
}

void StickerStore::search(const QString& keyword) {
    const QString q = keyword.trimmed();
    if (q.isEmpty()) {
        m_query.clear();
        selectCategory(m_current);
        return;
    }
    const quint64 seq = ++m_searchSeq;
    const quint64 gen = m_resetGen;
    setStickers(m_current, {}, q);
    if (!session()) return;
    busy(1);
    QPointer<StickerStore> self(this);
    lookup(q, kMaxSearch, [self, seq, gen, q](const QVariantList& list) {
        if (!self || gen != self->m_resetGen) return;
        self->busy(-1);
        if (seq != self->m_searchSeq) return;
        self->setStickers(self->m_current, list, q);
    });
}

void StickerStore::loadBirthdayStickers() {
    if (m_birthdayAttempted || !m_birthday.isEmpty() || m_birthdayLoading || !session()) return;
    m_birthdayAttempted = true;
    m_birthdayLoading = true;
    const quint64 gen = m_resetGen;
    QPointer<StickerStore> self(this);
    lookup(QStringLiteral("sinh nhật"), kBirthdaySuggestions, [self, gen](const QVariantList& list) {
        if (!self || gen != self->m_resetGen) return;
        if (!list.isEmpty()) {
            self->m_birthdayLoading = false;
            self->m_birthday = list;
            emit self->birthdayStickersChanged();
            return;
        }
        self->lookup(QStringLiteral("birthday"), kBirthdaySuggestions, [self, gen](const QVariantList& fallback) {
            if (!self || gen != self->m_resetGen) return;
            self->m_birthdayLoading = false;
            self->m_birthday = fallback;
            emit self->birthdayStickersChanged();
        });
    });
}

void StickerStore::send(const QVariantMap& sticker) {
    const qint64 id = sticker.value("id").toLongLong();
    if (id <= 0) return;
    if (m_hooks.send) m_hooks.send(id, sticker.value("cateId").toLongLong(), sticker.value("type").toInt());
    const QString uid = m_hooks.account ? m_hooks.account() : QString();
    if (uid.isEmpty()) return;
    QVariantList list = recent();
    for (int i = list.size() - 1; i >= 0; --i) {
        if (list.at(i).toMap().value("id").toString() == sticker.value("id").toString()) list.removeAt(i);
    }
    list.prepend(sticker);
    while (list.size() > kMaxRecent) list.removeLast();
    QSettings().setValue("stickers/recent/" + uid,
                         QJsonDocument(QJsonArray::fromVariantList(list)).toJson(QJsonDocument::Compact));
    m_recentUid = uid;
    m_recentCache = list;
    emit categoriesChanged();
    if (m_current == kRecentId && m_query.isEmpty()) setStickers(kRecentId, list);
}

void StickerStore::reset() {
    m_recentUid.clear();
    m_recentCache.clear();
    ++m_resetGen;
    ++m_searchSeq;
    const bool wasLoading = loading();
    m_loading = 0;
    m_personal.clear();
    m_cateDetailInFlight.clear();
    m_catalogOrder.clear();
    m_excludedCates.clear();
    m_byCategory.clear();
    m_loaded = false;
    m_query.clear();
    m_birthday.clear();
    m_birthdayLoading = false;
    m_birthdayAttempted = false;
    m_pendingPersonal = false;
    m_waiters.clear();
    m_queue.clear();
    m_attempts.clear();
    m_inFlight = 0;
    m_prefetching.clear();
    setStickers(kRecentId, {});
    if (wasLoading) emit loadingChanged();
    emit categoriesChanged();
    emit birthdayStickersChanged();
}

}
