#include "LayoutAnalyzer.h"
#include "TokenEstimator.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace LayoutAnalyzer {

namespace {

struct LineBlock {
    QString text;
    double confidence = 0.0;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    QString alignment = QStringLiteral("left");
    QVector<WordBox> words;

    double width() const { return qMax(1.0, x2 - x1); }
    double height() const { return qMax(1.0, y2 - y1); }
    double cx() const { return (x1 + x2) * 0.5; }
    double cy() const { return (y1 + y2) * 0.5; }
};

struct ParaBlock {
    int index = 0;
    QVector<LineBlock> lines;
    QString alignment = QStringLiteral("left");
    QString role = QStringLiteral("body");
    double leftIndentPct = 0.0;
    double firstLineIndentPct = 0.0;
    double spaceBeforeRatio = 0.0;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    double confidence = 0.0;
    bool isListItem = false;
};

double percentile(QVector<double> values, double p) {
    if (values.isEmpty()) return 0.0;
    std::sort(values.begin(), values.end());
    const double k = (values.size() - 1) * (p / 100.0);
    const int f = static_cast<int>(std::floor(k));
    const int c = static_cast<int>(std::ceil(k));
    if (f == c) return values[static_cast<int>(k)];
    return values[f] * (c - k) + values[c] * (k - f);
}

double median(QVector<double> values) {
    if (values.isEmpty()) return 0.0;
    std::sort(values.begin(), values.end());
    const int n = values.size();
    if (n % 2 == 1) return values[n / 2];
    return 0.5 * (values[n / 2 - 1] + values[n / 2]);
}

bool matchesListMarker(const QString& text) {
    static const QRegularExpression re(
        QStringLiteral(R"(^\s*(?:[\x{2022}\x{2023}\x{25E6}\x{2043}\x{2219}\-\*\+]|(?:\d{1,3}|[a-zA-Z])[\.\)\:]|\((?:\d{1,3}|[a-zA-Z])\))\s+)")
    );
    return re.match(text).hasMatch();
}

QString cleanOcrFragment(const QString& text) {
    QString s = text.trimmed();
    if (s.isEmpty()) return s;

    static const QRegularExpression reRadioOpt(
        QStringLiteral(R"(^[O0o\x{FF2F}\x{FF10}\x{3007}\x{25CB}\x{25CF}\x{25CE}\x{25C9}\x{25EF}\x{25A1}\x{25A0}\x{2610}\x{2611}\x{2713}\x{2714}\x{00A9}\x{00AE}\x{00B0}]\s*([A-H][\.\)\:])\s*)"));
    static const QRegularExpression reRadioBool(
        QStringLiteral(R"(^[O0o\x{FF2F}\x{FF10}\x{3007}\x{25CB}\x{25CF}\x{25CE}\x{25C9}\x{25EF}\x{25A1}\x{25A0}\x{2610}\x{2611}]\s*(True|False|Yes|No)\b)"));
    static const QRegularExpression reRadioCap(
        QStringLiteral(R"(^[O\x{FF2F}\x{3007}\x{25CB}\x{25CF}\x{25CE}\x{25C9}\x{25EF}\x{25A1}\x{25A0}\x{2610}\x{2611}](?=[A-Z][a-z]{2,}))"));
    static const QRegularExpression reRadioSpacedCap(
        QStringLiteral(R"(^[O\x{FF2F}\x{3007}\x{25CB}\x{25CF}\x{25CE}\x{25C9}\x{25EF}\x{25A1}\x{25A0}\x{2610}\x{2611}]\s+(?=[A-Z][a-z]{2,}))"));
    static const QRegularExpression reUiIcon(
        QStringLiteral(R"((?:^|(?<=\s{2}))(?:=/|=|\x{2713}|\x{2714}|\x{2715}|\x{25A1}|\x{25A0}|\x{25CB}|\x{25CF}|\x{25CE}|\x{25C9}|\x{25EF}|\x{2610}|\x{2611})\s+(?=[A-Z]))"));

    s.replace(reRadioOpt, QStringLiteral(R"(\1 )"));
    s.replace(reRadioBool, QStringLiteral(R"(\1)"));
    s.remove(reRadioCap);
    s.remove(reRadioSpacedCap);
    s.remove(reUiIcon);
    return s.trimmed();
}

QVector<LineBlock> groupBoxesIntoLines(const QVector<WordBox>& rawBoxes) {
    QVector<WordBox> boxes;
    boxes.reserve(rawBoxes.size());
    for (const WordBox& b : rawBoxes) {
        WordBox copy = b;
        copy.text = cleanOcrFragment(copy.text);
        if (!copy.text.isEmpty() && copy.x2 > copy.x1 && copy.y2 > copy.y1) {
            boxes.append(copy);
        }
    }
    if (boxes.isEmpty()) return {};

    QVector<double> heights;
    heights.reserve(boxes.size());
    for (const WordBox& b : boxes) heights.append(b.height());
    const double medianH = heights.isEmpty() ? 20.0 : median(heights);

    std::sort(boxes.begin(), boxes.end(), [](const WordBox& a, const WordBox& b) {
        if (std::abs(a.cy() - b.cy()) > 1e-4) return a.cy() < b.cy();
        return a.x1 < b.x1;
    });

    QVector<QVector<WordBox>> lineGroups;
    for (const WordBox& box : boxes) {
        int bestIdx = -1;
        double bestDist = std::numeric_limits<double>::infinity();
        for (int idx = 0; idx < lineGroups.size(); ++idx) {
            const auto& group = lineGroups[idx];
            double gy1 = group[0].y1;
            double gy2 = group[0].y2;
            double cySum = 0.0;
            for (const WordBox& gb : group) {
                gy1 = qMin(gy1, gb.y1);
                gy2 = qMax(gy2, gb.y2);
                cySum += gb.cy();
            }
            const double gcy = cySum / group.size();
            const double gh = qMax(1.0, gy2 - gy1);

            const double overlap = qMax(0.0, qMin(box.y2, gy2) - qMax(box.y1, gy1));
            const double minH = qMin(box.height(), gh);
            const double vRatio = overlap / qMax(1.0, minH);
            const double cyDiff = std::abs(box.cy() - gcy);

            if (vRatio >= 0.45 || cyDiff <= 0.42 * qMin(medianH, qMax(box.height(), gh))) {
                if (cyDiff < bestDist) {
                    bestDist = cyDiff;
                    bestIdx = idx;
                }
            }
        }
        if (bestIdx >= 0) {
            lineGroups[bestIdx].append(box);
        } else {
            lineGroups.append({box});
        }
    }

    QVector<LineBlock> lines;
    lines.reserve(lineGroups.size());
    for (auto& group : lineGroups) {
        std::sort(group.begin(), group.end(), [](const WordBox& a, const WordBox& b) {
            return a.x1 < b.x1;
        });

        int totalChars = 0;
        double totalW = 0.0;
        for (const WordBox& b : group) {
            totalChars += qMax(1, b.text.size());
            totalW += b.width();
        }
        const double avgCharW = qMax(4.0, totalW / qMax(1, totalChars));

        QString merged;
        for (int i = 0; i < group.size(); ++i) {
            const WordBox& b = group[i];
            if (i > 0) {
                const double gap = b.x1 - group[i - 1].x2;
                if (gap > avgCharW * 3.0) {
                    const int spaces = qBound(2, static_cast<int>(std::llround(gap / avgCharW)), 8);
                    merged.append(QString(spaces, QChar(' ')));
                } else if (gap > avgCharW * 0.25) {
                    merged.append(QChar(' '));
                } else if (!group[i - 1].text.isEmpty() && !b.text.isEmpty()) {
                    const QChar prevCh = group[i - 1].text.back();
                    const QChar currCh = b.text.front();
                    if (prevCh.isLetterOrNumber() && currCh.isLetterOrNumber() &&
                        prevCh.unicode() < 0x2E80 && currCh.unicode() < 0x2E80) {
                        merged.append(QChar(' '));
                    }
                }
            }
            merged.append(b.text);
        }

        merged = cleanOcrFragment(merged);
        if (merged.isEmpty()) continue;

        double x1 = group[0].x1, y1 = group[0].y1, x2 = group[0].x2, y2 = group[0].y2;
        double confWeighted = 0.0;
        for (const WordBox& b : group) {
            x1 = qMin(x1, b.x1);
            y1 = qMin(y1, b.y1);
            x2 = qMax(x2, b.x2);
            y2 = qMax(y2, b.y2);
            confWeighted += b.confidence * qMax(1, b.text.size());
        }

        LineBlock lb;
        lb.text = merged;
        lb.confidence = confWeighted / qMax(1, totalChars);
        lb.x1 = x1;
        lb.y1 = y1;
        lb.x2 = x2;
        lb.y2 = y2;
        lb.words = group;
        lines.append(lb);
    }

    std::sort(lines.begin(), lines.end(), [](const LineBlock& a, const LineBlock& b) {
        if (std::abs(a.y1 - b.y1) > 1e-4) return a.y1 < b.y1;
        return a.x1 < b.x1;
    });
    return lines;
}

struct DocFrame {
    double left = 0.0;
    double right = 1.0;
    double width = 1.0;
    double center = 0.5;
};

DocFrame estimateDocumentFrame(const QVector<LineBlock>& lines, int imgWidth) {
    DocFrame df;
    if (lines.isEmpty()) {
        df.left = 0.0;
        df.right = double(qMax(1, imgWidth));
        df.width = df.right;
        df.center = df.right * 0.5;
        return df;
    }

    QVector<double> lefts, rights;
    lefts.reserve(lines.size());
    rights.reserve(lines.size());
    for (const LineBlock& ln : lines) {
        lefts.append(ln.x1);
        rights.append(ln.x2);
    }

    if (lines.size() >= 4) {
        df.left = percentile(lefts, 8.0);
        df.right = percentile(rights, 92.0);
    } else {
        df.left = *std::min_element(lefts.begin(), lefts.end());
        df.right = *std::max_element(rights.begin(), rights.end());
    }

    const double span = df.right - df.left;
    if (span < imgWidth * 0.35) {
        const double margin = qMin(df.left, qMax(0.0, double(imgWidth) - df.right));
        if (margin > 0.0 && (double(imgWidth) - 2.0 * margin) > span) {
            df.left = margin;
            df.right = double(imgWidth) - margin;
        } else {
            df.left = qMin(df.left, imgWidth * 0.08);
            df.right = qMax(df.right, imgWidth * 0.92);
        }
    }

    df.width = qMax(1.0, df.right - df.left);
    df.center = (df.left + df.right) * 0.5;
    return df;
}

QString classifySingleLineAlignment(const LineBlock& ln, const DocFrame& df, int imgWidth) {
    const double lm = ln.x1 - df.left;
    const double rm = df.right - ln.x2;
    const double widthRatio = ln.width() / df.width;
    const double centerOffset = std::abs(ln.cx() - df.center) / df.width;

    const double imgW = double(qMax(1, imgWidth));
    const double imgCenterOffset = std::abs(ln.cx() - imgW * 0.5) / imgW;
    if (imgCenterOffset <= 0.045 && ln.x1 >= imgW * 0.12 && (imgW - ln.x2) >= imgW * 0.12) {
        if (ln.width() / imgW <= 0.76) return QStringLiteral("center");
    }

    if (widthRatio >= 0.88) return QStringLiteral("left");
    if (centerOffset <= 0.06 && lm >= df.width * 0.06 && rm >= df.width * 0.06) {
        return QStringLiteral("center");
    }
    if (rm <= df.width * 0.06 && lm >= df.width * 0.16) {
        return QStringLiteral("right");
    }
    return QStringLiteral("left");
}

QString classifyParagraphAlignment(const QVector<LineBlock>& pLines, const DocFrame& df, int imgWidth) {
    if (pLines.isEmpty()) return QStringLiteral("left");
    if (pLines.size() == 1) return classifySingleLineAlignment(pLines[0], df, imgWidth);

    double sumCenterOff = 0.0;
    double maxCenterOff = 0.0;
    int marginsBothCount = 0;
    double minX1 = pLines[0].x1, maxX1 = pLines[0].x1;
    double minX2 = pLines[0].x2, maxX2 = pLines[0].x2;
    bool allNarrow = true;

    for (const LineBlock& ln : pLines) {
        const double co = std::abs(ln.cx() - df.center) / df.width;
        sumCenterOff += co;
        maxCenterOff = qMax(maxCenterOff, co);
        if ((ln.x1 - df.left) >= df.width * 0.04 && (df.right - ln.x2) >= df.width * 0.04) {
            ++marginsBothCount;
        }
        minX1 = qMin(minX1, ln.x1);
        maxX1 = qMax(maxX1, ln.x1);
        minX2 = qMin(minX2, ln.x2);
        maxX2 = qMax(maxX2, ln.x2);
        if (ln.width() / df.width >= 0.85) allNarrow = false;
    }

    const double meanCenterOff = sumCenterOff / pLines.size();
    const double leftSpread = maxX1 - minX1;
    const double rightSpread = maxX2 - minX2;

    if (meanCenterOff <= 0.055 && maxCenterOff <= 0.09 &&
        marginsBothCount >= qMax(1, static_cast<int>(pLines.size() * 0.6)) &&
        (leftSpread > df.width * 0.03 || allNarrow)) {
        return QStringLiteral("center");
    }

    double maxRightMargin = 0.0;
    double sumLeftMargin = 0.0;
    for (const LineBlock& ln : pLines) {
        maxRightMargin = qMax(maxRightMargin, std::abs(df.right - ln.x2) / df.width);
        sumLeftMargin += (ln.x1 - df.left) / df.width;
    }
    if (maxRightMargin <= 0.055 && (sumLeftMargin / pLines.size()) >= 0.14 &&
        rightSpread < leftSpread * 0.65) {
        return QStringLiteral("right");
    }

    const int bodyCount = pLines.size() - 1;
    if (bodyCount >= 2) {
        double paraLeft = pLines[0].x1;
        for (int i = 1; i < bodyCount; ++i) paraLeft = qMin(paraLeft, pLines[i].x1);
        int leftAligned = 0;
        int rightAligned = 0;
        for (int i = 0; i < bodyCount; ++i) {
            const LineBlock& ln = pLines[i];
            if (std::abs(ln.x1 - paraLeft) <= df.width * 0.045 ||
                (i == 0 && (ln.x1 - paraLeft) <= df.width * 0.14)) {
                ++leftAligned;
            }
            if (std::abs(df.right - ln.x2) <= df.width * 0.055) {
                ++rightAligned;
            }
        }
        if (leftAligned == bodyCount && rightAligned >= qMax(2, static_cast<int>(bodyCount * 0.8))) {
            return QStringLiteral("justify");
        }
    } else if (bodyCount == 1) {
        const LineBlock& firstLn = pLines[0];
        const LineBlock& lastLn = pLines[1];
        if ((firstLn.x1 - df.left) <= df.width * 0.12 &&
            std::abs(df.right - firstLn.x2) <= df.width * 0.045 &&
            firstLn.width() / df.width >= 0.88 &&
            (lastLn.x1 - df.left) <= df.width * 0.06) {
            return QStringLiteral("justify");
        }
    }

    return QStringLiteral("left");
}

QString renderHtml(const QVector<ParaBlock>& paragraphs) {
    QStringList chunks;
    chunks.reserve(paragraphs.size());
    for (const ParaBlock& p : paragraphs) {
        QStringList styles;
        styles << QStringLiteral("text-align: %1;").arg(p.alignment);
        if (p.leftIndentPct >= 2.0) {
            styles << QStringLiteral("margin-left: %1%;").arg(p.leftIndentPct, 0, 'f', 1);
        }
        if (p.firstLineIndentPct >= 2.0) {
            styles << QStringLiteral("text-indent: %1%;").arg(p.firstLineIndentPct, 0, 'f', 1);
        }

        int marginTopPx = 4;
        if (p.index > 0) {
            marginTopPx = qBound(8, static_cast<int>(std::llround(p.spaceBeforeRatio * 10.0)), 28);
        }
        styles << QStringLiteral("margin-top: %1px; margin-bottom: 6px;").arg(marginTopPx);

        QString tag = QStringLiteral("p");
        if (p.role == QStringLiteral("heading1")) {
            tag = QStringLiteral("h1");
            styles << QStringLiteral("font-size: 18px; font-weight: 700; color: #0F172A; line-height: 1.35;");
        } else if (p.role == QStringLiteral("heading2")) {
            tag = QStringLiteral("h2");
            styles << QStringLiteral("font-size: 15px; font-weight: 600; color: #1E293B; line-height: 1.4;");
        } else if (p.role == QStringLiteral("small")) {
            styles << QStringLiteral("font-size: 11.5px; color: #475569; line-height: 1.55;");
        } else {
            styles << QStringLiteral("font-size: 13px; color: #0F172A; line-height: 1.65;");
        }

        QStringList escapedLines;
        escapedLines.reserve(p.lines.size());
        for (const LineBlock& ln : p.lines) {
            escapedLines << ln.text.toHtmlEscaped();
        }
        chunks << QStringLiteral("<%1 data-para=\"%2\" style=\"%3\">%4</%1>")
                      .arg(tag)
                      .arg(p.index)
                      .arg(styles.join(QChar(' ')), escapedLines.join(QStringLiteral("<br/>")));
    }
    return chunks.join(QChar('\n'));
}

QString normalizeListPrefix(const QString& text) {
    static const QRegularExpression reBullet(QStringLiteral(R"(^\s*[•●▪■◦‣∙·–—]\s+)"));
    QString out = text;
    if (reBullet.match(out).hasMatch()) {
        out.replace(reBullet, QStringLiteral("- "));
    }
    return out;
}

QString renderMarkdown(const QVector<ParaBlock>& paragraphs) {
    QStringList blocks;
    blocks.reserve(paragraphs.size());
    for (const ParaBlock& p : paragraphs) {
        if (p.lines.isEmpty()) continue;

        // Headings: join cleanly onto one line with # / ## and no noisy HTML alignment wrappers
        if (p.role == QStringLiteral("heading1") || p.role == QStringLiteral("heading2")) {
            QStringList parts;
            for (const LineBlock& ln : p.lines) {
                const QString t = ln.text.trimmed();
                if (!t.isEmpty()) parts << t;
            }
            const QString headingText = parts.join(QChar(' '));
            if (!headingText.isEmpty()) {
                blocks << ((p.role == QStringLiteral("heading1") ? QStringLiteral("# ") : QStringLiteral("## ")) + headingText);
            }
            continue;
        }

        // Compute paragraph max line width to decide soft-wrap unwrapping vs intentional breaks
        double maxLineW = 1.0;
        for (const LineBlock& ln : p.lines) {
            maxLineW = qMax(maxLineW, ln.width());
        }

        // Smart line joining: unwrap soft-wrapped prose for clean, minimal-token LLM Markdown,
        // while keeping intentional line breaks on short lines or list markers.
        QString combined;
        for (int i = 0; i < p.lines.size(); ++i) {
            QString cur = p.lines[i].text.trimmed();
            if (cur.isEmpty()) continue;
            if (i == 0 && p.isListItem) {
                cur = normalizeListPrefix(cur);
            }

            if (combined.isEmpty()) {
                combined = cur;
                continue;
            }

            const LineBlock& prevLn = p.lines[i - 1];
            const bool prevShort = (prevLn.width() / maxLineW) < 0.72;
            const bool curStartsList = matchesListMarker(cur);

            if (curStartsList) {
                combined += QChar('\n') + normalizeListPrefix(cur);
            } else if (combined.endsWith(QChar('-')) && combined.size() >= 2 &&
                       combined[combined.size() - 2].isLetter() && cur[0].isLower()) {
                // De-hyphenate wrapped word (e.g. "optimi-" + "zation" -> "optimization")
                combined.chop(1);
                combined += cur;
            } else if (prevShort && (p.alignment == QStringLiteral("center") || p.alignment == QStringLiteral("right"))) {
                combined += QStringLiteral("  \n") + cur;
            } else if (prevShort && p.lines.size() <= 4 && !prevLn.text.trimmed().endsWith(QChar(','))) {
                combined += QStringLiteral("\n") + cur;
            } else {
                combined += QChar(' ') + cur;
            }
        }

        if (!combined.isEmpty()) {
            blocks << combined;
        }
    }
    return blocks.join(QStringLiteral("\n\n"));
}

QString renderFormattedText(const QVector<ParaBlock>& paragraphs, int width = 80) {
    QStringList blocks;
    blocks.reserve(paragraphs.size());
    for (const ParaBlock& p : paragraphs) {
        QStringList outLines;
        const int baseIndent = static_cast<int>(std::llround((p.leftIndentPct / 100.0) * width));
        const int flIndent = static_cast<int>(std::llround((p.firstLineIndentPct / 100.0) * width));

        for (int i = 0; i < p.lines.size(); ++i) {
            const QString& txt = p.lines[i].text;
            if (p.alignment == QStringLiteral("center")) {
                outLines << (QString(qMax(0, (width - txt.size()) / 2), QChar(' ')) + txt);
            } else if (p.alignment == QStringLiteral("right")) {
                outLines << (QString(qMax(0, width - txt.size()), QChar(' ')) + txt);
            } else {
                const int indent = baseIndent + (i == 0 ? flIndent : 0);
                outLines << (QString(qMax(0, indent), QChar(' ')) + txt);
            }
        }
        blocks << outLines.join(QChar('\n'));
    }
    return blocks.join(QStringLiteral("\n\n"));
}

int countWords(const QString& s) {
    static const QRegularExpression reWs(QStringLiteral(R"(\s+)"));
    const QString trimmed = s.trimmed();
    if (trimmed.isEmpty()) return 0;
    return trimmed.split(reWs, Qt::SkipEmptyParts).size();
}

} // namespace

OcrResult reconstructLayout(const QVector<WordBox>& rawBoxes,
                            int imgWidth,
                            int imgHeight,
                            const QString& imagePath,
                            int elapsedMs) {
    OcrResult res;
    res.valid = true;
    res.imagePath = imagePath;
    res.imageWidth = imgWidth;
    res.imageHeight = imgHeight;
    res.elapsedMs = elapsedMs;

    QVector<LineBlock> lines = groupBoxesIntoLines(rawBoxes);
    if (lines.isEmpty()) {
        res.docFrame = QRectF(0, 0, imgWidth, imgHeight);
        res.html = QStringLiteral("<div class='empty-doc'>No readable text detected in this image.</div>");
        QJsonObject alignsObj{{QStringLiteral("left"), 0}, {QStringLiteral("center"), 0},
                              {QStringLiteral("right"), 0}, {QStringLiteral("justify"), 0}};
        QJsonObject statsObj{{QStringLiteral("paragraphs"), 0}, {QStringLiteral("lines"), 0},
                             {QStringLiteral("words"), 0}, {QStringLiteral("avg_confidence"), 0.0},
                             {QStringLiteral("alignments"), alignsObj}};
        res.rawJson = QJsonObject{
            {QStringLiteral("image_path"), imagePath},
            {QStringLiteral("image_width"), imgWidth},
            {QStringLiteral("image_height"), imgHeight},
            {QStringLiteral("elapsed_ms"), elapsedMs},
            {QStringLiteral("doc_frame"), QJsonArray{0, 0, imgWidth, imgHeight}},
            {QStringLiteral("stats"), statsObj},
            {QStringLiteral("paragraphs"), QJsonArray{}},
            {QStringLiteral("html"), res.html},
            {QStringLiteral("markdown"), QString()},
            {QStringLiteral("plain_text"), QString()}
        };
        return res;
    }

    const DocFrame df = estimateDocumentFrame(lines, imgWidth);
    QVector<double> lineHeights;
    lineHeights.reserve(lines.size());
    for (const LineBlock& ln : lines) lineHeights.append(ln.height());
    const double medianH = lineHeights.isEmpty() ? 20.0 : median(lineHeights);

    for (LineBlock& ln : lines) {
        ln.alignment = classifySingleLineAlignment(ln, df, imgWidth);
    }

    QVector<double> positiveGaps;
    for (int i = 1; i < lines.size(); ++i) {
        const double g = lines[i].y1 - lines[i - 1].y2;
        if (g >= 0.0) positiveGaps.append(g);
    }
    const double baseGap = positiveGaps.isEmpty() ? (medianH * 0.3) : percentile(positiveGaps, 35.0);
    const double paraGapThreshold = qMax(medianH * 0.68, baseGap * 1.85);

    struct RawPara {
        QVector<LineBlock> lines;
        double spaceBefore = 0.0;
    };
    QVector<RawPara> rawParas;
    QVector<LineBlock> currentGroup{lines[0]};
    double currentSpaceBefore = 0.0;

    for (int i = 1; i < lines.size(); ++i) {
        const LineBlock& prevLn = lines[i - 1];
        const LineBlock& currLn = lines[i];

        const double gap = currLn.y1 - prevLn.y2;
        const double hRatio = currLn.height() / qMax(1.0, prevLn.height());
        const double prevWidthRatio = prevLn.width() / df.width;
        const bool currIsList = matchesListMarker(currLn.text);

        const bool indentJump = (currLn.x1 - prevLn.x1) > qMax(medianH * 1.15, df.width * 0.045);
        const bool prevShortEnd = (df.right - prevLn.x2) > df.width * 0.14;

        const bool isFirstLineIndentCont =
            currentGroup.size() == 1 &&
            (prevLn.x1 - currLn.x1) > qMax(medianH * 0.8, df.width * 0.03) &&
            (prevLn.x1 - currLn.x1) < df.width * 0.22 &&
            std::abs(currLn.x1 - df.left) <= df.width * 0.06 &&
            (df.right - prevLn.x2) <= df.width * 0.14 &&
            gap <= paraGapThreshold;

        const bool alignmentShift =
            !isFirstLineIndentCont &&
            prevLn.alignment != currLn.alignment &&
            (prevLn.alignment == QStringLiteral("center") || prevLn.alignment == QStringLiteral("right") ||
             currLn.alignment == QStringLiteral("center") || currLn.alignment == QStringLiteral("right"));

        const bool fontSizeShift = (hRatio > 1.32 || hRatio < 0.74);

        const QString trimmedPrev = prevLn.text.trimmed();
        const bool endsWithPunct = !trimmedPrev.isEmpty() &&
                                   (trimmedPrev.endsWith('.') || trimmedPrev.endsWith('!') ||
                                    trimmedPrev.endsWith('?') || trimmedPrev.endsWith(':'));

        const bool isNewPara =
            gap > paraGapThreshold ||
            alignmentShift ||
            fontSizeShift ||
            currIsList ||
            (indentJump && prevShortEnd && currLn.alignment == QStringLiteral("left")) ||
            (prevWidthRatio < 0.62 && gap > medianH * 0.38 && endsWithPunct);

        if (isNewPara) {
            rawParas.append({currentGroup, currentSpaceBefore});
            currentGroup = {currLn};
            currentSpaceBefore = qMax(0.0, gap / qMax(1.0, medianH));
        } else {
            currentGroup.append(currLn);
        }
    }
    rawParas.append({currentGroup, currentSpaceBefore});

    QVector<ParaBlock> paragraphs;
    paragraphs.reserve(rawParas.size());

    for (int idx = 0; idx < rawParas.size(); ++idx) {
        QVector<LineBlock> pLines = rawParas[idx].lines;
        const QString alignment = classifyParagraphAlignment(pLines, df, imgWidth);
        for (LineBlock& ln : pLines) ln.alignment = alignment;

        if (alignment == QStringLiteral("center")) ++res.alignCenter;
        else if (alignment == QStringLiteral("right")) ++res.alignRight;
        else if (alignment == QStringLiteral("justify")) ++res.alignJustify;
        else ++res.alignLeft;

        double sumH = 0.0;
        double x1 = pLines[0].x1, y1 = pLines[0].y1, x2 = pLines[0].x2, y2 = pLines[0].y2;
        int totalChars = 0;
        double confWeighted = 0.0;
        for (const LineBlock& ln : pLines) {
            sumH += ln.height();
            x1 = qMin(x1, ln.x1);
            y1 = qMin(y1, ln.y1);
            x2 = qMax(x2, ln.x2);
            y2 = qMax(y2, ln.y2);
            const int len = qMax(1, ln.text.size());
            totalChars += len;
            confWeighted += ln.confidence * len;
        }
        const double avgH = sumH / pLines.size();
        const double scale = avgH / qMax(1.0, medianH);

        QString role = QStringLiteral("body");
        if (scale >= 1.50 && pLines.size() <= 3) role = QStringLiteral("heading1");
        else if (scale >= 1.24 && pLines.size() <= 3) role = QStringLiteral("heading2");
        else if (scale <= 0.78) role = QStringLiteral("small");

        double leftIndentPct = 0.0;
        double firstLineIndentPct = 0.0;
        if (alignment == QStringLiteral("left") || alignment == QStringLiteral("justify")) {
            if (pLines.size() >= 2) {
                double bodyLeft = pLines[1].x1;
                for (int k = 2; k < pLines.size(); ++k) bodyLeft = qMin(bodyLeft, pLines[k].x1);
                const double blockIndent = qMax(0.0, bodyLeft - df.left);
                const double flIndent = pLines[0].x1 - bodyLeft;
                if (blockIndent > df.width * 0.035) {
                    leftIndentPct = qMin(40.0, (blockIndent / df.width) * 100.0);
                }
                if (flIndent > qMax(medianH * 0.9, df.width * 0.03)) {
                    firstLineIndentPct = qMin(20.0, (flIndent / df.width) * 100.0);
                }
            } else {
                const double blockIndent = qMax(0.0, pLines[0].x1 - df.left);
                if (blockIndent > df.width * 0.04) {
                    leftIndentPct = qMin(40.0, (blockIndent / df.width) * 100.0);
                }
            }
        }

        ParaBlock pb;
        pb.index = idx;
        pb.lines = pLines;
        pb.alignment = alignment;
        pb.role = role;
        pb.leftIndentPct = leftIndentPct;
        pb.firstLineIndentPct = firstLineIndentPct;
        pb.spaceBeforeRatio = rawParas[idx].spaceBefore;
        pb.x1 = x1;
        pb.y1 = y1;
        pb.x2 = x2;
        pb.y2 = y2;
        pb.confidence = confWeighted / qMax(1, totalChars);
        pb.isListItem = matchesListMarker(pLines[0].text);
        paragraphs.append(pb);
    }

    int totalWords = 0;
    double confSum = 0.0;
    for (const LineBlock& ln : lines) {
        totalWords += countWords(ln.text);
        confSum += ln.confidence;
    }

    res.paragraphCount = paragraphs.size();
    res.lineCount = lines.size();
    res.wordCount = totalWords;
    res.avgConfidence = lines.isEmpty() ? 0.0 : (confSum / lines.size());
    res.docFrame = QRectF(df.left, lines.first().y1,
                          qMax(1.0, df.right - df.left),
                          qMax(1.0, lines.last().y2 - lines.first().y1));
    res.html = renderHtml(paragraphs);
    res.markdown = renderMarkdown(paragraphs);
    res.plainText = renderFormattedText(paragraphs);
    res.estimatedMdTokens = TokenEstimator::estimateTextTokens(res.markdown);
    res.estimatedRawTokens = TokenEstimator::estimateVisionTokens(imgWidth, imgHeight);

    QJsonArray parasJson;
    res.paragraphs.reserve(paragraphs.size());
    for (const ParaBlock& p : paragraphs) {
        ParagraphInfo pi;
        pi.index = p.index;
        pi.alignment = p.alignment;
        pi.role = p.role;
        pi.leftIndentPct = p.leftIndentPct;
        pi.firstLineIndentPct = p.firstLineIndentPct;
        pi.confidence = p.confidence;
        pi.bbox = QRectF(p.x1, p.y1, qMax(1.0, p.x2 - p.x1), qMax(1.0, p.y2 - p.y1));

        QStringList pTextLines;
        QJsonArray linesJson;
        pi.lines.reserve(p.lines.size());
        for (const LineBlock& ln : p.lines) {
            LineInfo li;
            li.text = ln.text;
            li.alignment = ln.alignment;
            li.confidence = ln.confidence;
            li.bbox = QRectF(ln.x1, ln.y1, qMax(1.0, ln.x2 - ln.x1), qMax(1.0, ln.y2 - ln.y1));
            pi.lines.append(li);
            pTextLines << ln.text;

            linesJson.append(QJsonObject{
                {QStringLiteral("text"), ln.text},
                {QStringLiteral("confidence"), std::round(ln.confidence * 10000.0) / 10000.0},
                {QStringLiteral("alignment"), ln.alignment},
                {QStringLiteral("bbox"), QJsonArray{
                    std::round(ln.x1 * 10.0) / 10.0,
                    std::round(ln.y1 * 10.0) / 10.0,
                    std::round(ln.x2 * 10.0) / 10.0,
                    std::round(ln.y2 * 10.0) / 10.0
                }}
            });
        }
        pi.text = pTextLines.join(QChar('\n'));
        res.paragraphs.append(pi);

        parasJson.append(QJsonObject{
            {QStringLiteral("index"), p.index},
            {QStringLiteral("alignment"), p.alignment},
            {QStringLiteral("role"), p.role},
            {QStringLiteral("left_indent_pct"), std::round(p.leftIndentPct * 100.0) / 100.0},
            {QStringLiteral("first_line_indent_pct"), std::round(p.firstLineIndentPct * 100.0) / 100.0},
            {QStringLiteral("space_before_ratio"), std::round(p.spaceBeforeRatio * 100.0) / 100.0},
            {QStringLiteral("is_list_item"), p.isListItem},
            {QStringLiteral("confidence"), std::round(p.confidence * 10000.0) / 10000.0},
            {QStringLiteral("bbox"), QJsonArray{
                std::round(p.x1 * 10.0) / 10.0,
                std::round(p.y1 * 10.0) / 10.0,
                std::round(p.x2 * 10.0) / 10.0,
                std::round(p.y2 * 10.0) / 10.0
            }},
            {QStringLiteral("text"), pi.text},
            {QStringLiteral("lines"), linesJson}
        });
    }

    QJsonObject alignsObj{
        {QStringLiteral("left"), res.alignLeft},
        {QStringLiteral("center"), res.alignCenter},
        {QStringLiteral("right"), res.alignRight},
        {QStringLiteral("justify"), res.alignJustify}
    };
    QJsonObject statsObj{
        {QStringLiteral("paragraphs"), res.paragraphCount},
        {QStringLiteral("lines"), res.lineCount},
        {QStringLiteral("words"), res.wordCount},
        {QStringLiteral("avg_confidence"), std::round(res.avgConfidence * 10000.0) / 10000.0},
        {QStringLiteral("alignments"), alignsObj}
    };
    res.rawJson = QJsonObject{
        {QStringLiteral("image_path"), imagePath},
        {QStringLiteral("image_width"), imgWidth},
        {QStringLiteral("image_height"), imgHeight},
        {QStringLiteral("elapsed_ms"), elapsedMs},
        {QStringLiteral("doc_frame"), QJsonArray{
            std::round(res.docFrame.left() * 10.0) / 10.0,
            std::round(res.docFrame.top() * 10.0) / 10.0,
            std::round(res.docFrame.right() * 10.0) / 10.0,
            std::round(res.docFrame.bottom() * 10.0) / 10.0
        }},
        {QStringLiteral("stats"), statsObj},
        {QStringLiteral("paragraphs"), parasJson},
        {QStringLiteral("html"), res.html},
        {QStringLiteral("markdown"), res.markdown},
        {QStringLiteral("plain_text"), res.plainText}
    };
    return res;
}

} // namespace LayoutAnalyzer
