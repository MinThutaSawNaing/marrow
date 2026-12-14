#include "OcrBridge.h"
#include "DocumentExporter.h"
#include "DocxConverter.h"
#include "LayoutAnalyzer.h"
#include "PdfRenderer.h"
#include "PpOcrV6Engine.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>

namespace {

struct ModelPaths {
    QString detPath;
    QString recPath;
    QString dictPath;
};

ModelPaths resolveModelPaths() {
    ModelPaths p;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString cwd = QDir::currentPath();
    const QString envDir = qEnvironmentVariable("MARROW_MODEL_DIR");

    const QStringList dirs = {
        envDir,
        appDir + QStringLiteral("/models"),
        appDir + QStringLiteral("/../models"),
        appDir + QStringLiteral("/../../models"),
        cwd + QStringLiteral("/models")
    };

    for (const QString& dirPath : dirs) {
        if (dirPath.isEmpty()) continue;
        QDir dir(dirPath);
        if (!dir.exists()) continue;

        const QString det = dir.filePath(QStringLiteral("ppocrv6_medium_det.onnx"));
        const QString rec = dir.filePath(QStringLiteral("ppocrv6_medium_rec.onnx"));
        const QString dict = dir.filePath(QStringLiteral("ppocrv6_dict.txt"));
        if (QFileInfo::exists(det) && QFileInfo::exists(rec) && QFileInfo::exists(dict)) {
            p.detPath = QFileInfo(det).canonicalFilePath();
            p.recPath = QFileInfo(rec).canonicalFilePath();
            p.dictPath = QFileInfo(dict).canonicalFilePath();
            break;
        }
    }
    return p;
}

} // namespace

class OcrBridge::Worker : public QObject {
public:
    Worker(OcrBridge* bridge, std::atomic<bool>* runningFlag, std::atomic<bool>* cancelFlag)
        : m_bridge(bridge)
        , m_running(runningFlag)
        , m_cancelled(cancelFlag) {}

    bool ensureEngineLoaded(QString* fatalErrOut) {
        if (m_engine.isLoaded()) {
            return true;
        }

        QMetaObject::invokeMethod(m_bridge, [b = m_bridge]() {
            emit b->statusMessage(QStringLiteral("Loading native C++ PP-OCRv6_medium ONNX models..."));
        }, Qt::QueuedConnection);

        const ModelPaths paths = resolveModelPaths();
        if (paths.detPath.isEmpty()) {
            if (fatalErrOut) {
                *fatalErrOut = QStringLiteral(
                    "PP-OCRv6_medium model files not found in models/ "
                    "(expected ppocrv6_medium_det.onnx, ppocrv6_medium_rec.onnx, ppocrv6_dict.txt).");
            }
            return false;
        }

        PpOcrV6Engine::Config cfg;
        cfg.detModelPath = paths.detPath;
        cfg.recModelPath = paths.recPath;
        cfg.dictPath = paths.dictPath;

        QString loadErr;
        if (!m_engine.load(cfg, &loadErr)) {
            if (fatalErrOut) *fatalErrOut = loadErr;
            return false;
        }
        return true;
    }

    void processBatch(const QVector<BatchTask>& tasks) {
        const auto finish = [this](bool cancelled) {
            m_running->store(false);
            QMetaObject::invokeMethod(m_bridge, [b = m_bridge, cancelled]() {
                emit b->batchFinished(cancelled);
            }, Qt::QueuedConnection);
        };

        // Pre-load PP-OCRv6 if any task needs OCR up front (Image or PdfPage).
        // WordDoc loads PP-OCRv6 on-demand if it contains embedded images!
        bool needsOcrUpfront = false;
        for (const BatchTask& t : tasks) {
            if (t.sourceKind == SourceKind::Image || t.sourceKind == SourceKind::PdfPage) {
                needsOcrUpfront = true;
                break;
            }
        }
        if (needsOcrUpfront) {
            QString fatalErr;
            if (!ensureEngineLoaded(&fatalErr)) {
                QMetaObject::invokeMethod(m_bridge, [b = m_bridge, fatalErr]() {
                    emit b->fatalError(fatalErr);
                }, Qt::QueuedConnection);
                finish(false);
                return;
            }
        }

        const int total = tasks.size();
        QMetaObject::invokeMethod(m_bridge, [b = m_bridge, total]() {
            emit b->batchStarted(total);
        }, Qt::QueuedConnection);

        PdfRenderer::Document cachedPdf;

        for (int idx = 0; idx < total; ++idx) {
            if (m_cancelled->load()) {
                finish(true);
                return;
            }

            const BatchTask& task = tasks[idx];
            const QString label = task.displayName.isEmpty() ? task.filePath : task.displayName;
            QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label]() {
                emit b->itemStarted(idx, total, label);
            }, Qt::QueuedConnection);

            QElapsedTimer timer;
            timer.start();

            if (!QFileInfo::exists(task.filePath)) {
                const QString err = QStringLiteral("File not found: %1").arg(task.filePath);
                QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, err]() {
                    emit b->itemFailed(idx, total, label, err);
                }, Qt::QueuedConnection);
                continue;
            }

            if (task.sourceKind == SourceKind::WordDoc) {
                OcrResult result;
                QString docErr;

                auto embeddedImageOcr = [this](const QImage& img,
                                               const QString& imgName,
                                               double* avgConfOut,
                                               QString* errOut) -> QString {
                    QString loadErr;
                    if (!ensureEngineLoaded(&loadErr)) {
                        if (errOut) *errOut = loadErr;
                        return QString();
                    }
                    QVector<LayoutAnalyzer::WordBox> boxes;
                    QString ocrErr;
                    if (!m_engine.recognizeImage(img, boxes, m_cancelled, &ocrErr)) {
                        if (errOut) *errOut = ocrErr;
                        return QString();
                    }
                    if (boxes.isEmpty()) {
                        return QString();
                    }
                    const OcrResult r = LayoutAnalyzer::reconstructLayout(
                        boxes, img.width(), img.height(), imgName, 0);
                    if (avgConfOut) *avgConfOut = r.avgConfidence;
                    return r.markdown;
                };

                const bool ok = DocxConverter::convertWordFile(
                    task.filePath, embeddedImageOcr, m_cancelled, result, &docErr);
                if (m_cancelled->load()) {
                    finish(true);
                    return;
                }
                if (!ok) {
                    QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, docErr]() {
                        emit b->itemFailed(idx, total, label, docErr);
                    }, Qt::QueuedConnection);
                    continue;
                }

                QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, result]() {
                    emit b->itemCompleted(idx, total, result);
                }, Qt::QueuedConnection);
                continue;
            }

            // Image or PDF page -> decode / render to QImage, then run PP-OCRv6_medium
            QImage img;
            QString previewPath;

            if (task.sourceKind == SourceKind::PdfPage) {
                if (!cachedPdf.isOpen() || cachedPdf.filePath() != task.filePath) {
                    QString openErr;
                    if (!cachedPdf.open(task.filePath, &openErr)) {
                        QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, openErr]() {
                            emit b->itemFailed(idx, total, label, openErr);
                        }, Qt::QueuedConnection);
                        continue;
                    }
                }

                QString renderErr;
                img = cachedPdf.renderPage(task.pageIndex, 2200, &renderErr);
                if (img.isNull()) {
                    QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, renderErr]() {
                        emit b->itemFailed(idx, total, label, renderErr);
                    }, Qt::QueuedConnection);
                    continue;
                }

                if (!task.previewOutputPath.isEmpty()) {
                    img.save(task.previewOutputPath, "PNG");
                    previewPath = task.previewOutputPath;
                }
            } else {
                QImageReader reader(task.filePath);
                reader.setAutoTransform(true); // EXIF orientation correction
                img = reader.read();
                if (img.isNull()) {
                    const QString err = QStringLiteral("Unable to decode image: %1").arg(reader.errorString());
                    QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, err]() {
                        emit b->itemFailed(idx, total, label, err);
                    }, Qt::QueuedConnection);
                    continue;
                }
            }

            QVector<LayoutAnalyzer::WordBox> boxes;
            QString ocrErr;
            const bool ok = m_engine.recognizeImage(img, boxes, m_cancelled, &ocrErr);
            if (m_cancelled->load()) {
                finish(true);
                return;
            }
            if (!ok) {
                QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, label, ocrErr]() {
                    emit b->itemFailed(idx, total, label, ocrErr);
                }, Qt::QueuedConnection);
                continue;
            }

            const int elapsedMs = static_cast<int>(timer.elapsed());
            OcrResult result = LayoutAnalyzer::reconstructLayout(
                boxes, img.width(), img.height(), label, elapsedMs);
            result.sourceKind = task.sourceKind;
            result.previewImagePath = previewPath;
            if (task.sourceKind == SourceKind::PdfPage) {
                result.rawJson.insert(QStringLiteral("source_kind"), QStringLiteral("pdf"));
            } else {
                result.rawJson.insert(QStringLiteral("source_kind"), QStringLiteral("image"));
            }

            QMetaObject::invokeMethod(m_bridge, [b = m_bridge, idx, total, result]() {
                emit b->itemCompleted(idx, total, result);
            }, Qt::QueuedConnection);
        }

        finish(false);
    }

private:
    OcrBridge* m_bridge = nullptr;
    std::atomic<bool>* m_running = nullptr;
    std::atomic<bool>* m_cancelled = nullptr;
    PpOcrV6Engine m_engine;
};

OcrBridge::OcrBridge(QObject* parent)
    : QObject(parent) {
    qRegisterMetaType<BatchTask>("BatchTask");
    qRegisterMetaType<OcrResult>("OcrResult");

    m_worker = new Worker(this, &m_running, &m_cancelled);
    m_worker->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_workerThread.start();
}

OcrBridge::~OcrBridge() {
    cancelBatch();
    m_workerThread.quit();
    m_workerThread.wait();
}

bool OcrBridge::isRunning() const {
    return m_running.load();
}

void OcrBridge::runBatch(const QVector<BatchTask>& tasks) {
    if (m_running.load() || tasks.isEmpty()) {
        return;
    }
    m_cancelled.store(false);
    m_running.store(true);

    emit statusMessage(QStringLiteral("Starting native C++ PP-OCRv6_medium pipeline..."));
    QMetaObject::invokeMethod(m_worker, [w = m_worker, tasks]() {
        w->processBatch(tasks);
    }, Qt::QueuedConnection);
}

void OcrBridge::cancelBatch() {
    if (m_running.load()) {
        m_cancelled.store(true);
    }
}

void OcrBridge::exportDocuments(const QJsonArray& documents,
                                const QString& format,
                                const QString& outputPath) {
    QString err;
    if (DocumentExporter::exportDocuments(documents, format, outputPath, &err)) {
        emit exportSucceeded(outputPath, format);
    } else {
        emit exportFailed(err.isEmpty() ? QStringLiteral("Failed to export document.") : err);
    }
}
