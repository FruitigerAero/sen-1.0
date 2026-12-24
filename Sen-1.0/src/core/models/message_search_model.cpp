#include "message_search_model.h"

#include <QThread>

namespace Sen::Core::Models {

MessageSearchModel::MessageSearchModel(Provider provider, QObject* parent, int minLength)
    : MessageSearchModel(AsyncProvider{}, parent, minLength) {
    m_provider = std::move(provider);
}

MessageSearchModel::MessageSearchModel(AsyncProvider provider, QObject* parent, int minLength)
    : QAbstractListModel(parent), m_asyncProvider(std::move(provider)), m_minLength(qMax(1, minLength)) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &MessageSearchModel::run);
}

int MessageSearchModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_hits.size());
}

QVariant MessageSearchModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_hits.size()) return {};
    const Hit& h = m_hits.at(index.row());
    switch (role) {
    case MsgIdRole: return h.msgId;
    case ConvIdRole: return h.convId;
    case ConvNameRole: return h.convName;
    case AvatarRole: return h.avatar;
    case IsGroupRole: return h.isGroup;
    case SenderNameRole: return h.senderName;
    case TextRole: return h.text;
    case TsRole: return h.ts;
    default: return {};
    }
}

QHash<int, QByteArray> MessageSearchModel::roleNames() const {
    return {{MsgIdRole, "msgId"}, {ConvIdRole, "convId"}, {ConvNameRole, "convName"}, {AvatarRole, "avatar"},
            {IsGroupRole, "isGroup"}, {SenderNameRole, "senderName"}, {TextRole, "text"}, {TsRole, "ts"}};
}

void MessageSearchModel::setQuery(const QString& query) {
    m_query = query.trimmed();
    ++m_generation;
    if (m_query.size() < m_minLength) {
        m_debounce.stop();
        if (!m_hits.isEmpty()) {
            beginResetModel();
            m_hits.clear();
            endResetModel();
            emit countChanged();
        }
        return;
    }
    m_debounce.start();
}

void MessageSearchModel::clear() {
    ++m_generation;
    m_debounce.stop();
    if (m_hits.isEmpty()) return;
    beginResetModel();
    m_hits.clear();
    endResetModel();
    emit countChanged();
}

void MessageSearchModel::runNow() {
    m_debounce.stop();
    ++m_generation;
    run();
}

void MessageSearchModel::applyHits(QVector<Hit> hits) {
    beginResetModel();
    m_hits = std::move(hits);
    endResetModel();
    emit countChanged();
}

void MessageSearchModel::run() {
    const QString query = m_query;
    const int generation = m_generation;
    if (m_asyncProvider) {
        if (query.size() < m_minLength) {
            applyHits({});
            return;
        }
        m_asyncProvider(query, [this, generation](QVector<Hit> hits) {
            auto commit = [this, generation, hits = std::move(hits)]() mutable {
                if (generation != m_generation) return;
                applyHits(std::move(hits));
            };
            if (QThread::currentThread() == thread()) commit();
            else QMetaObject::invokeMethod(this, std::move(commit), Qt::QueuedConnection);
        });
        return;
    }
    QVector<Hit> hits = (m_provider && query.size() >= m_minLength) ? m_provider(query) : QVector<Hit>();
    if (generation != m_generation) return;
    applyHits(std::move(hits));
}

}
