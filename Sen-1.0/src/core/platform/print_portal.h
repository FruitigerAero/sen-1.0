#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantMap>

class QProcess;

namespace Sen::Core::Platform {

class PrintPortal : public QObject {
    Q_OBJECT

public:
    enum class Result { Sent, Cancelled, NoPrinter, Failed };
    Q_ENUM(Result)

    explicit PrintPortal(QObject* parent = nullptr);
    ~PrintPortal() override;

    bool busy() const { return !m_image.isNull(); }
    void print(const QImage& image, const QString& title);

    static bool writePdf(const QImage& image, const QString& path, const QString& title, const QVariantMap& pageSetup);
    static Result classifyLpFailure(const QString& stderrText);

signals:
    void finished(Sen::Core::Platform::PrintPortal::Result result);

private slots:
    void onPrepareResponse(uint response, const QVariantMap& results);
    void onPrintResponse(uint response, const QVariantMap& results);

private:
    QString beginRequest(const char* slot);
    void clearRequest();
    void finish(Result result);
    void printWithLp();
    QString newPdfPath() const;

    QImage m_image;
    QString m_title;
    QString m_pdfPath;
    QString m_requestPath;
    const char* m_requestSlot{nullptr};
    QProcess* m_lp{nullptr};
    quint64 m_seq{0};
};

}
