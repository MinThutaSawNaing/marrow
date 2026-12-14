#pragma once

#include "Models.h"

#include <QString>
#include <QVector>

namespace LayoutAnalyzer {

struct WordBox {
    QString text;
    double confidence = 0.0;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;

    double width() const { return qMax(1.0, x2 - x1); }
    double height() const { return qMax(1.0, y2 - y1); }
    double cx() const { return (x1 + x2) * 0.5; }
    double cy() const { return (y1 + y2) * 0.5; }
};

// Reconstruct structured paragraphs, lines, alignments, indents, typography roles,
// HTML, Markdown, Plain Text, and rawJson from OCR WordBoxes.
OcrResult reconstructLayout(const QVector<WordBox>& rawBoxes,
                            int imgWidth,
                            int imgHeight,
                            const QString& imagePath,
                            int elapsedMs);

} // namespace LayoutAnalyzer
