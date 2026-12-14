#pragma once

#include "Models.h"

#include <QJsonArray>
#include <QObject>
#include <QStringList>
#include <QThread>
#include <QVector>

#include <atomic>

class PpOcrV6Engine;

class OcrBridge : public QObject {
    Q_OBJECT
public:
    explicit OcrBridge(QObject* parent = nullptr);
    ~OcrBridge() override;

    bool isRunning() const;
    void runBatch(const QVector<BatchTask>& tasks);
    void cancelBatch();

    void exportDocuments(const QJsonArray& documents, const QString& format, const QString& outputPath);

signals:
    void statusMessage(const QString& message);
    void batchStarted(int total);
    void itemStarted(int index, int total, const QString& label);
    void itemCompleted(int index, int total, const OcrResult& result);
    void itemFailed(int index, int total, const QString& label, const QString& error);
    void batchFinished(bool cancelled);
    void fatalError(const QString& error);

    void exportSucceeded(const QString& outputPath, const QString& format);
    void exportFailed(const QString& error);

private:
    class Worker;

    QThread m_workerThread;
    Worker* m_worker = nullptr;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancelled{false};
};
