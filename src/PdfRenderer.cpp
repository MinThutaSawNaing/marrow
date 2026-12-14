#include "PdfRenderer.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>

#include <QByteArray>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace {

void ensureMtaApartment() {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (const winrt::hresult_error&) {
        // Already initialized on this thread.
    }
}

QString formatWinrtError(const winrt::hresult_error& ex) {
    const std::wstring msg(ex.message().c_str());
    return QString::fromStdWString(msg);
}

winrt::Windows::Data::Pdf::PdfDocument loadPdfFromFileBytes(const QString& pdfPath, QString* errorOut) {
    QFile file(pdfPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Unable to open PDF file: %1").arg(QFileInfo(pdfPath).fileName());
        }
        return nullptr;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    if (bytes.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("PDF file is empty: %1").arg(QFileInfo(pdfPath).fileName());
        }
        return nullptr;
    }

    try {
        winrt::Windows::Storage::Streams::InMemoryRandomAccessStream inStream;
        {
            winrt::Windows::Storage::Streams::DataWriter writer(inStream.GetOutputStreamAt(0));
            const auto* begin = reinterpret_cast<const uint8_t*>(bytes.constData());
            writer.WriteBytes(winrt::array_view<const uint8_t>(begin, begin + bytes.size()));
            writer.StoreAsync().get();
            writer.FlushAsync().get();
            writer.DetachStream();
        }
        inStream.Seek(0);

        auto doc = winrt::Windows::Data::Pdf::PdfDocument::LoadFromStreamAsync(inStream).get();
        if (!doc) {
            if (errorOut) {
                *errorOut = QStringLiteral("Windows PDF engine could not parse: %1").arg(QFileInfo(pdfPath).fileName());
            }
            return nullptr;
        }
        if (doc.IsPasswordProtected()) {
            if (errorOut) {
                *errorOut = QStringLiteral("PDF is password-protected: %1").arg(QFileInfo(pdfPath).fileName());
            }
            return nullptr;
        }
        return doc;
    } catch (const winrt::hresult_error& ex) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to load PDF (%1): %2")
                            .arg(QFileInfo(pdfPath).fileName(), formatWinrtError(ex));
        }
        return nullptr;
    } catch (const std::exception& ex) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to load PDF: %1").arg(QString::fromUtf8(ex.what()));
        }
        return nullptr;
    }
}

QImage renderPdfPageInternal(const winrt::Windows::Data::Pdf::PdfDocument& doc,
                             int pageIndex,
                             int maxDimensionPx,
                             QString* errorOut) {
    if (!doc) {
        if (errorOut) *errorOut = QStringLiteral("PDF document is not open.");
        return QImage();
    }
    const uint32_t count = doc.PageCount();
    if (pageIndex < 0 || static_cast<uint32_t>(pageIndex) >= count) {
        if (errorOut) {
            *errorOut = QStringLiteral("PDF page index %1 out of range (1..%2).")
                            .arg(pageIndex + 1)
                            .arg(count);
        }
        return QImage();
    }

    try {
        auto page = doc.GetPage(static_cast<uint32_t>(pageIndex));
        const auto sz = page.Size();
        const double srcW = std::max(1.0, static_cast<double>(sz.Width));
        const double srcH = std::max(1.0, static_cast<double>(sz.Height));

        // PdfPage::Size() is in DIPs (96 DPI). Render at ~2.2x (~211 DPI) for crisp OCR,
        // clamped to maxDimensionPx on the longest side.
        double scale = 2.2;
        const double maxDim = static_cast<double>(std::max(120, maxDimensionPx));
        if (std::max(srcW, srcH) * scale > maxDim) {
            scale = maxDim / std::max(srcW, srcH);
        } else if (maxDimensionPx < 600) {
            scale = maxDim / std::max(srcW, srcH);
        }

        const uint32_t dstW = std::max<uint32_t>(16u, static_cast<uint32_t>(std::llround(srcW * scale)));
        const uint32_t dstH = std::max<uint32_t>(16u, static_cast<uint32_t>(std::llround(srcH * scale)));

        winrt::Windows::Data::Pdf::PdfPageRenderOptions opts;
        opts.DestinationWidth(dstW);
        opts.DestinationHeight(dstH);
        opts.BackgroundColor(winrt::Windows::UI::Color{255, 255, 255, 255});

        winrt::Windows::Storage::Streams::InMemoryRandomAccessStream outStream;
        page.RenderToStreamAsync(outStream, opts).get();

        const uint64_t outSize = outStream.Size();
        if (outSize == 0 || outSize > 128ull * 1024ull * 1024ull) {
            if (errorOut) *errorOut = QStringLiteral("PDF page rendered to an empty stream.");
            return QImage();
        }

        winrt::Windows::Storage::Streams::DataReader reader(outStream.GetInputStreamAt(0));
        reader.LoadAsync(static_cast<uint32_t>(outSize)).get();

        QByteArray pngBytes(static_cast<int>(outSize), Qt::Uninitialized);
        auto* begin = reinterpret_cast<uint8_t*>(pngBytes.data());
        reader.ReadBytes(winrt::array_view<uint8_t>(begin, begin + outSize));
        reader.DetachStream();

        QImage img = QImage::fromData(pngBytes, "PNG");
        if (img.isNull()) {
            img = QImage::fromData(pngBytes);
        }
        if (img.isNull() && errorOut) {
            *errorOut = QStringLiteral("Failed to decode rendered PDF page image.");
        }
        return img;
    } catch (const winrt::hresult_error& ex) {
        if (errorOut) {
            *errorOut = QStringLiteral("PDF render failed (page %1): %2")
                            .arg(pageIndex + 1)
                            .arg(formatWinrtError(ex));
        }
        return QImage();
    } catch (const std::exception& ex) {
        if (errorOut) {
            *errorOut = QStringLiteral("PDF render failed: %1").arg(QString::fromUtf8(ex.what()));
        }
        return QImage();
    }
}

} // namespace

// Dedicated MTA worker thread keeps WinRT PdfDocument completely safe from STA deadlocks
// regardless of whether callers invoke Document from GUI thread, QThread, or std::thread.
struct PdfRenderer::Document::Impl {
    QString path;
    winrt::Windows::Data::Pdf::PdfDocument doc{nullptr};
    int pages = 0;

    mutable std::mutex mtx;
    mutable std::condition_variable cvWork;
    mutable std::condition_variable cvDone;
    mutable std::function<void()> pendingTask;
    mutable bool taskPending = false;
    bool stopping = false;
    std::thread mtaThread;

    Impl() {
        mtaThread = std::thread([this]() {
            ensureMtaApartment();
            for (;;) {
                std::function<void()> fn;
                {
                    std::unique_lock<std::mutex> lock(mtx);
                    cvWork.wait(lock, [this]() { return taskPending || stopping; });
                    if (stopping && !taskPending) {
                        doc = nullptr;
                        break;
                    }
                    fn = std::move(pendingTask);
                }
                if (fn) {
                    fn();
                }
                {
                    std::lock_guard<std::mutex> lock(mtx);
                    taskPending = false;
                }
                cvDone.notify_one();
            }
        });
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> lock(mtx);
            stopping = true;
        }
        cvWork.notify_one();
        if (mtaThread.joinable()) {
            mtaThread.join();
        }
    }

    void runSync(std::function<void()> fn) const {
        std::unique_lock<std::mutex> lock(mtx);
        pendingTask = std::move(fn);
        taskPending = true;
        cvWork.notify_one();
        cvDone.wait(lock, [this]() { return !taskPending; });
    }
};

PdfRenderer::Document::Document()
    : m_impl(std::make_unique<Impl>()) {}

PdfRenderer::Document::~Document() = default;

bool PdfRenderer::Document::open(const QString& pdfPath, QString* errorOut) {
    bool ok = false;
    QString err;
    m_impl->runSync([&]() {
        m_impl->doc = nullptr;
        m_impl->path.clear();
        m_impl->pages = 0;

        auto loaded = loadPdfFromFileBytes(pdfPath, &err);
        if (loaded) {
            m_impl->path = pdfPath;
            m_impl->doc = std::move(loaded);
            m_impl->pages = static_cast<int>(m_impl->doc.PageCount());
            ok = true;
        }
    });
    if (!ok && errorOut) {
        *errorOut = err;
    }
    return ok;
}

void PdfRenderer::Document::close() {
    m_impl->runSync([this]() {
        m_impl->doc = nullptr;
        m_impl->path.clear();
        m_impl->pages = 0;
    });
}

bool PdfRenderer::Document::isOpen() const {
    return m_impl->pages > 0 && !m_impl->path.isEmpty();
}

int PdfRenderer::Document::pageCount() const {
    return m_impl->pages;
}

QString PdfRenderer::Document::filePath() const {
    return m_impl->path;
}

QImage PdfRenderer::Document::renderPage(int pageIndex, int maxDimensionPx, QString* errorOut) const {
    QImage out;
    QString err;
    m_impl->runSync([&]() {
        out = renderPdfPageInternal(m_impl->doc, pageIndex, maxDimensionPx, &err);
    });
    if (out.isNull() && errorOut) {
        *errorOut = err;
    }
    return out;
}

int PdfRenderer::getPageCount(const QString& pdfPath, QString* errorOut) {
    int count = -1;
    QString err;
    std::thread worker([&]() {
        ensureMtaApartment();
        auto doc = loadPdfFromFileBytes(pdfPath, &err);
        if (doc) {
            count = static_cast<int>(doc.PageCount());
        }
    });
    worker.join();
    if (errorOut && count < 0) {
        *errorOut = err;
    }
    return count;
}

QImage PdfRenderer::renderPage(const QString& pdfPath,
                               int pageIndex,
                               int maxDimensionPx,
                               QString* errorOut) {
    QImage out;
    QString err;
    std::thread worker([&]() {
        ensureMtaApartment();
        auto doc = loadPdfFromFileBytes(pdfPath, &err);
        if (doc) {
            out = renderPdfPageInternal(doc, pageIndex, maxDimensionPx, &err);
        }
    });
    worker.join();
    if (errorOut && out.isNull()) {
        *errorOut = err;
    }
    return out;
}
