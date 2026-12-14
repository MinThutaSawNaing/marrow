#pragma once

#include <QString>
#include <QtGlobal>

#include <cmath>

namespace TokenEstimator {

// Fast, realistic BPE token count approximation (GPT-4o / Claude / Gemini).
// ASCII averages ~4 chars/token; CJK & non-ASCII average ~1.1-1.3 chars/token.
inline int estimateTextTokens(const QString& text) {
    if (text.trimmed().isEmpty()) {
        return 0;
    }
    int asciiChars = 0;
    int nonAsciiChars = 0;
    for (const QChar ch : text) {
        if (ch.unicode() <= 0x7F) {
            ++asciiChars;
        } else {
            ++nonAsciiChars;
        }
    }
    const double est = (asciiChars / 4.0) + (nonAsciiChars * 0.85);
    return qMax(1, static_cast<int>(std::ceil(est)));
}

// Standard high-detail multimodal LLM vision token cost (512px tile model).
// Used as the baseline for sending a raw photo or PDF page image to an LLM.
inline int estimateVisionTokens(int width, int height) {
    if (width <= 0 || height <= 0) {
        return 1105; // Typical A4 / document photo baseline
    }
    double w = static_cast<double>(width);
    double h = static_cast<double>(height);
    if (w > 2048.0 || h > 2048.0) {
        const double scale = 2048.0 / qMax(w, h);
        w *= scale;
        h *= scale;
    }
    const double shortSide = qMin(w, h);
    if (shortSide > 768.0) {
        const double scale = 768.0 / shortSide;
        w *= scale;
        h *= scale;
    }
    const int tilesX = qMax(1, static_cast<int>(std::ceil(w / 512.0)));
    const int tilesY = qMax(1, static_cast<int>(std::ceil(h / 512.0)));
    return 85 + 170 * tilesX * tilesY;
}

// Raw OOXML (.docx) token cost when uploaded/parsed raw + embedded image vision tokens.
inline int estimateDocxRawTokens(qint64 rawXmlBytes, int embeddedImageCount, int mdTokens) {
    const int xmlTokens = static_cast<int>(std::ceil(qMax<qint64>(0, rawXmlBytes) / 3.2));
    const int imgTokens = qMax(0, embeddedImageCount) * 765;
    const int total = xmlTokens + imgTokens;
    // Even tiny docx files carry heavy OOXML boilerplate (~1200+ tokens minimum)
    return qMax(total, qMax(mdTokens, 600));
}

inline int savingsPercent(int rawTokens, int mdTokens) {
    if (rawTokens <= 0 || mdTokens >= rawTokens) {
        return 0;
    }
    return qBound(0, qRound(((rawTokens - mdTokens) * 100.0) / rawTokens), 99);
}

inline QString formatTokenCount(int tokens) {
    if (tokens >= 1000) {
        return QStringLiteral("%1k").arg(tokens / 1000.0, 0, 'f', 1);
    }
    return QString::number(tokens);
}

} // namespace TokenEstimator
