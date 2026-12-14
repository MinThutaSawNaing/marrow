#pragma once

#include <QImage>
#include <QString>

#include <memory>

class PdfRenderer {
public:
    // Thread-safe helpers (automatically execute WinRT calls on an MTA thread).
    static int getPageCount(const QString& pdfPath, QString* errorOut = nullptr);
    static QImage renderPage(const QString& pdfPath,
                             int pageIndex,
                             int maxDimensionPx = 2200,
                             QString* errorOut = nullptr);

    // Reusable handle for rendering multiple pages of the same PDF without re-parsing.
    // Must be used on a non-STA worker thread (calls ensureMtaApartment() automatically).
    class Document {
    public:
        Document();
        ~Document();
        Document(const Document&) = delete;
        Document& operator=(const Document&) = delete;

        bool open(const QString& pdfPath, QString* errorOut = nullptr);
        void close();
        bool isOpen() const;
        int pageCount() const;
        QString filePath() const;
        QImage renderPage(int pageIndex,
                          int maxDimensionPx = 2200,
                          QString* errorOut = nullptr) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
};
