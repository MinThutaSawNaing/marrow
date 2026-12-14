#pragma once

#include "Models.h"

#include <QImage>
#include <QString>

#include <atomic>
#include <functional>

namespace DocxConverter {

// Callback used to run PP-OCRv6 on embedded images inside Word documents.
// Returns extracted Markdown (or empty string if no text was found).
using EmbeddedImageOcrFn = std::function<QString(const QImage& image,
                                                 const QString& imageName,
                                                 double* avgConfOut,
                                                 QString* errorOut)>;

// Convert a Word document (.docx, .rtf, or legacy .doc) into structured OcrResult
// containing clean LLM-ready Markdown, rich HTML, plain text, and token statistics.
bool convertWordFile(const QString& filePath,
                     const EmbeddedImageOcrFn& imageOcrFn,
                     const std::atomic<bool>* cancelFlag,
                     OcrResult& outResult,
                     QString* errorOut = nullptr);

} // namespace DocxConverter
