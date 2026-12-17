#include "custom_emoji_store.h"

#include <QColor>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent>

namespace Sen::Core::Models {

namespace {
constexpr int kMaxSide = 512;

QString makeId() {
    return QString::number(QDateTime::currentMSecsSinceEpoch())
        + QLatin1Char('-') + QString::number(QRandomGenerator::global()->bounded(100000, 999999));
}

// Zalo's sticker renderer requires a multi-frame WebP.  A single-frame WebP is
// treated as an invalid sticker and shows up blank on normal Zalo clients, so
// every generated asset is checked and repaired when necessary.
int webpFrameCount(const QString& path) {
    if (!QFile::exists(path)) return -1;
    QProcess probe;
    probe.start(QStringLiteral("ffprobe"),
                {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-count_frames"),
                 QStringLiteral("-select_streams"), QStringLiteral("v:0"),
                 QStringLiteral("-show_entries"), QStringLiteral("stream=nb_read_frames"),
                 QStringLiteral("-of"), QStringLiteral("csv=p=0"), path});
    if (!probe.waitForFinished(10000) || probe.exitCode() != 0) return -1;
    bool ok = false;
    const int count = probe.readAllStandardOutput().trimmed().toInt(&ok);
    return ok ? count : -1;
}

bool makeLoopedWebP(const QString& stillPath, const QString& outPath) {
    if (QFile::exists(outPath)) QFile::remove(outPath);
    // libwebp_anim drops duplicate frames, so two identical images collapse
    // into a single-frame WebP.  Nudge a few pixels on frame two to keep both.
    QImage first(stillPath);
    if (first.isNull()) return false;
    QImage second = first;
    // Pick a pixel that is not already the colour we write, otherwise libwebp
    // sees two identical frames and collapses them back into one.
    int x = -1;
    int y = -1;
    QColor patch(Qt::white);
    const int limit = qMin(64, qMin(first.width(), first.height()));
    for (int py = 0; py < limit && x < 0; ++py) {
        for (int px = 0; px < limit; ++px) {
            const QColor c = first.pixelColor(px, py);
            if (c.red() + c.green() + c.blue() < 600) {
                x = px;
                y = py;
                break;
            }
        }
    }
    if (x < 0) {
        x = 0;
        y = 0;
        patch = QColor(Qt::black);
    }
    for (int dy = 0; dy < 4; ++dy)
        for (int dx = 0; dx < 4; ++dx)
            if (x + dx < second.width() && y + dy < second.height())
                second.setPixelColor(x + dx, y + dy, patch);

    const QString prefix = QFileInfo(outPath).completeBaseName();
    const QDir dir = QFileInfo(outPath).absoluteDir();
    const QString firstPath = dir.filePath(prefix + QStringLiteral("-f0.png"));
    const QString secondPath = dir.filePath(prefix + QStringLiteral("-f1.png"));
    if (!first.save(firstPath, "PNG") || !second.save(secondPath, "PNG")) {
        QFile::remove(firstPath);
        QFile::remove(secondPath);
        return false;
    }

    const QString scale = QStringLiteral("scale='min(512,iw)':'min(512,ih)':force_original_aspect_ratio=decrease");
    const QString filter = QStringLiteral("[0:v]%1[a];[1:v]%1[b];[a][b]concat=n=2:v=1:a=0[v]").arg(scale);
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"),
               {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                QStringLiteral("-i"), firstPath, QStringLiteral("-i"), secondPath,
                QStringLiteral("-filter_complex"), filter,
                QStringLiteral("-map"), QStringLiteral("[v]"),
                QStringLiteral("-an"), QStringLiteral("-c:v"), QStringLiteral("libwebp_anim"),
                QStringLiteral("-loop"), QStringLiteral("0"), QStringLiteral("-q:v"),
                QStringLiteral("78"), outPath});
    const bool ok = proc.waitForFinished(15000) && proc.exitCode() == 0 && QFile::exists(outPath);
    QFile::remove(firstPath);
    QFile::remove(secondPath);
    return ok;
}

bool ensureAnimatedWebP(const QString& stillPath, const QString& webpPath) {
    const int frames = webpFrameCount(webpPath);
    if (frames >= 2 || frames < 0) return false;
    const bool made = makeLoopedWebP(stillPath, webpPath);
    if (made && webpFrameCount(webpPath) < 2) {
        qWarning() << "[custom-emoji] WebP still has one frame:" << webpPath;
    }
    return made;
}

struct EmojiImportResult {
    enum class Error { None, Read, Decode, Save };
    Error error{Error::None};
    QVariantMap item;
};

EmojiImportResult importEmoji(const QString& path, const QString& name, const QString& dir) {
    EmojiImportResult result;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) {
        // Qt's image plugins don't cover everything people pick (HEIC from
        // phones, exotic WebP variants...).  Let ffmpeg decode the first frame
        // before giving up.
        QProcess probe;
        probe.start(QStringLiteral("ffmpeg"),
                    {QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-i"), path, QStringLiteral("-frames:v"), QStringLiteral("1"),
                     QStringLiteral("-f"), QStringLiteral("image2pipe"),
                     QStringLiteral("-vcodec"), QStringLiteral("png"), QStringLiteral("-")});
        if (probe.waitForFinished(15000) && probe.exitCode() == 0) {
            const QByteArray bytes = probe.readAllStandardOutput();
            if (!bytes.isEmpty()) image.loadFromData(bytes, "PNG");
        }
    }
    if (image.isNull()) {
        qWarning() << "[custom-emoji] cannot decode image:" << path << reader.errorString();
        result.error = EmojiImportResult::Error::Decode;
        return result;
    }
    if (image.width() > kMaxSide || image.height() > kMaxSide) {
        image = image.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QDir().mkpath(dir);
    const QString id = makeId();
    const QString staticName = id + QStringLiteral(".png");
    const QString webpName = id + QStringLiteral(".webp");
    const QString staticPath = QDir(dir).filePath(staticName);
    const QString webpPath = QDir(dir).filePath(webpName);
    if (!image.save(staticPath, "PNG")) {
        result.error = EmojiImportResult::Error::Save;
        return result;
    }

    QStringList args{
        QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-i"), path,
        QStringLiteral("-vf"),
        QStringLiteral("scale='min(512,iw)':'min(512,ih)':force_original_aspect_ratio=decrease"),
        QStringLiteral("-an"),
        QStringLiteral("-c:v"), QStringLiteral("libwebp_anim"),
        QStringLiteral("-loop"), QStringLiteral("0"),
        QStringLiteral("-q:v"), QStringLiteral("78"),
        webpPath,
    };
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"), args);
    const bool ok = proc.waitForFinished(15000) && proc.exitCode() == 0 && QFile::exists(webpPath);
    if (!ok && QFile::exists(webpPath)) QFile::remove(webpPath);
    if (!ok) {
        // Fall back to a static WebP so the emoji still works without ffmpeg.
        if (!image.save(webpPath, "WEBP", 90) || !QFile::exists(webpPath)) {
            QFile::copy(staticPath, webpPath);
        }
    }
    ensureAnimatedWebP(staticPath, webpPath);

    result.item = QVariantMap{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name.trimmed().isEmpty() ? QFileInfo(path).completeBaseName() : name.trimmed()},
        {QStringLiteral("staticPath"), staticPath},
        {QStringLiteral("webpPath"), webpPath},
        {QStringLiteral("staticUrl"), QUrl::fromLocalFile(staticPath).toString()},
        {QStringLiteral("webpUrl"), QUrl::fromLocalFile(webpPath).toString()},
        {QStringLiteral("preview"), QUrl::fromLocalFile(webpPath).toString()},
        {QStringLiteral("width"), image.width()},
        {QStringLiteral("height"), image.height()},
    };
    return result;
}
}

CustomEmojiStore::CustomEmojiStore(QObject* parent) : QObject(parent) {
    load();
}

QString CustomEmojiStore::directory() const {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("custom-emojis"));
}

QString CustomEmojiStore::indexFile() const {
    return QDir(directory()).filePath(QStringLiteral("index.json"));
}

void CustomEmojiStore::load() {
    QVariantList out;
    QVector<QPair<QString, QString>> repairs;
    QFile file(indexFile());
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray array = QJsonDocument::fromJson(file.readAll()).object()
                                     .value(QStringLiteral("items")).toArray();
        for (const QJsonValue& value : array) {
            const QJsonObject entry = value.toObject();
            const QString id = entry.value(QStringLiteral("id")).toString();
            const QString staticName = entry.value(QStringLiteral("static")).toString();
            const QString webpName = entry.value(QStringLiteral("webp")).toString();
            if (id.isEmpty() || staticName.isEmpty()) continue;
            const QString staticPath = QDir(directory()).filePath(staticName);
            const QString webpPath = QDir(directory()).filePath(webpName);
            if (!QFile::exists(staticPath)) continue;
            // Older emoji were saved as one-frame WebPs, which normal Zalo
            // clients refuse to render. Repair them off the GUI thread.
            if (!webpName.isEmpty()) repairs.append({staticPath, webpPath});
            out.append(QVariantMap{
                {QStringLiteral("id"), id},
                {QStringLiteral("name"), entry.value(QStringLiteral("name")).toString()},
                {QStringLiteral("staticPath"), staticPath},
                {QStringLiteral("webpPath"), webpPath},
                {QStringLiteral("staticUrl"), QUrl::fromLocalFile(staticPath).toString()},
                {QStringLiteral("webpUrl"), QFile::exists(webpPath) ? QUrl::fromLocalFile(webpPath).toString()
                                                                    : QUrl::fromLocalFile(staticPath).toString()},
                {QStringLiteral("preview"), QFile::exists(webpPath) ? QUrl::fromLocalFile(webpPath).toString()
                                                                    : QUrl::fromLocalFile(staticPath).toString()},
                {QStringLiteral("width"), entry.value(QStringLiteral("width")).toInt()},
                {QStringLiteral("height"), entry.value(QStringLiteral("height")).toInt()},
            });
        }
    }
    m_items = out;
    ++m_revision;
    emit changed();
    if (repairs.isEmpty()) return;
    auto* watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher]() {
        const QStringList repaired = watcher->result();
        watcher->deleteLater();
        if (repaired.isEmpty()) return;
        const QString suffix = QStringLiteral("?t=%1").arg(QDateTime::currentMSecsSinceEpoch());
        for (QVariant& value : m_items) {
            QVariantMap item = value.toMap();
            const QString webpPath = item.value(QStringLiteral("webpPath")).toString();
            if (!repaired.contains(webpPath)) continue;
            const QString url = QUrl::fromLocalFile(webpPath).toString() + suffix;
            item.insert(QStringLiteral("webpUrl"), url);
            item.insert(QStringLiteral("preview"), url);
            value = item;
        }
        ++m_revision;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([repairs = std::move(repairs)]() {
        QStringList repaired;
        for (const auto& pair : repairs) {
            if (ensureAnimatedWebP(pair.first, pair.second)) repaired.append(pair.second);
        }
        return repaired;
    }));
}

void CustomEmojiStore::refresh() {
    load();
}

void CustomEmojiStore::save() const {
    QJsonArray array;
    for (const QVariant& value : m_items) {
        const QVariantMap item = value.toMap();
        array.append(QJsonObject{
            {QStringLiteral("id"), item.value(QStringLiteral("id")).toString()},
            {QStringLiteral("name"), item.value(QStringLiteral("name")).toString()},
            {QStringLiteral("static"), QFileInfo(item.value(QStringLiteral("staticPath")).toString()).fileName()},
            {QStringLiteral("webp"), QFileInfo(item.value(QStringLiteral("webpPath")).toString()).fileName()},
            {QStringLiteral("width"), item.value(QStringLiteral("width")).toInt()},
            {QStringLiteral("height"), item.value(QStringLiteral("height")).toInt()},
        });
    }
    QDir().mkpath(directory());
    QFile file(indexFile());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("items"), array}}).toJson(QJsonDocument::Compact));
}

void CustomEmojiStore::addFromFile(const QString& filePath, const QString& name) {
    // QML hands us QUrl::toString() values, so "file:///tmp/my%20photo.png" is
    // common.  Convert before touching the filesystem or every path with a
    // space or a non-ASCII character fails silently.
    QString path = filePath.trimmed();
    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
        path = QUrl(path).toLocalFile();
    if (path.isEmpty() || !QFile::exists(path)) {
        qWarning() << "[custom-emoji] missing file:" << filePath;
        emit importFailed(QObject::tr("Không đọc được tệp ảnh.", "Couldn't read the image file."));
        return;
    }
    const QString dir = directory();
    auto* watcher = new QFutureWatcher<EmojiImportResult>(this);
    connect(watcher, &QFutureWatcher<EmojiImportResult>::finished, this, [this, watcher]() {
        const EmojiImportResult result = watcher->result();
        watcher->deleteLater();
        if (result.error == EmojiImportResult::Error::Decode) {
            emit importFailed(QObject::tr("Tệp này không phải ảnh.",
                                          "This file isn't an image (try PNG, JPG, GIF or WebP)."));
            return;
        }
        if (result.error == EmojiImportResult::Error::Read) {
            emit importFailed(QObject::tr("Không đọc được tệp ảnh.", "Couldn't read the image file."));
            return;
        }
        if (result.error == EmojiImportResult::Error::Save) {
            emit importFailed(QObject::tr("Không lưu được ảnh.", "Couldn't save the image."));
            return;
        }
        m_items.prepend(result.item);
        save();
        ++m_revision;
        emit changed();
        emit imported();
    });
    watcher->setFuture(QtConcurrent::run([path, name, dir]() { return importEmoji(path, name, dir); }));
}

bool CustomEmojiStore::remove(const QString& id) {
    for (int i = 0; i < m_items.size(); ++i) {
        const QVariantMap item = m_items.at(i).toMap();
        if (item.value(QStringLiteral("id")).toString() != id) continue;
        QFile::remove(item.value(QStringLiteral("staticPath")).toString());
        QFile::remove(item.value(QStringLiteral("webpPath")).toString());
        m_items.removeAt(i);
        save();
        ++m_revision;
        emit changed();
        return true;
    }
    return false;
}

QVariantMap CustomEmojiStore::item(const QString& id) const {
    for (const QVariant& value : m_items) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("id")).toString() == id) return item;
    }
    return {};
}

} // namespace Sen::Core::Models
