#pragma once

#include <QJsonObject>
#include <QMetaType>
#include <QRectF>
#include <QString>
#include <QVector>

enum class AppMode {
    PhotoToText,
    PdfToMd,
    WordToMd
};

enum class SourceKind {
    Image,
    PdfPage,
    WordDoc
};

enum class PhotoStatus {
    Queued,
    Processing,
    Ready,
    Error
};

struct BatchTask {
    SourceKind sourceKind = SourceKind::Image;
    QString filePath;
    int pageIndex = 0;
    int pageCount = 1;
    QString displayName;
    QString previewOutputPath;
};

struct LineInfo {
    QString text;
    QString alignment;
    double confidence = 0.0;
    QRectF bbox;
};

struct ParagraphInfo {
    int index = 0;
    QString alignment; // left, center, right, justify
    QString role;      // heading1, heading2, body, small
    double leftIndentPct = 0.0;
    double firstLineIndentPct = 0.0;
    double confidence = 0.0;
    QRectF bbox;
    QString text;
    QVector<LineInfo> lines;
};

struct OcrResult {
    bool valid = false;
    SourceKind sourceKind = SourceKind::Image;
    QString imagePath;
    QString previewImagePath;
    int imageWidth = 0;
    int imageHeight = 0;
    int elapsedMs = 0;
    QRectF docFrame;

    int paragraphCount = 0;
    int lineCount = 0;
    int wordCount = 0;
    double avgConfidence = 0.0;
    int alignLeft = 0;
    int alignCenter = 0;
    int alignRight = 0;
    int alignJustify = 0;

    int estimatedMdTokens = 0;
    int estimatedRawTokens = 0;
    int embeddedImagesOcred = 0;

    QString html;
    QString markdown;
    QString plainText;
    QVector<ParagraphInfo> paragraphs;
    QJsonObject rawJson;
};

struct PhotoItem {
    QString id;
    SourceKind sourceKind = SourceKind::Image;
    QString filePath;
    QString fileName;
    QString displayName;
    QString previewImagePath;
    int pageIndex = 0;
    int pageCount = 1;
    qint64 fileSizeBytes = 0;
    int width = 0;
    int height = 0;
    PhotoStatus status = PhotoStatus::Queued;
    QString errorMessage;
    OcrResult result;
};

Q_DECLARE_METATYPE(BatchTask)
Q_DECLARE_METATYPE(OcrResult)
