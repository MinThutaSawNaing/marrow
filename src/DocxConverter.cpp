#include "DocxConverter.h"
#include "TokenEstimator.h"

#include <QtCore/private/qzipreader_p.h>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <cmath>

namespace DocxConverter {

namespace {

struct TextRun {
    QString text;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    bool code = false;
    QString hyperlinkUrl;
};

struct DocBlock {
    enum class Kind {
        Paragraph,
        Heading,
        ListItem,
        Table,
        ImageOcr
    };

    Kind kind = Kind::Paragraph;
    int headingLevel = 0;       // 1..6
    int listLevel = 0;          // 0..N
    bool listOrdered = false;
    int listNumber = 1;
    QString alignment = QStringLiteral("left");
    QString markdown;
    QString html;
    QString plainText;
    double confidence = 1.0;
};

struct StyleInfo {
    QString name;
    QString basedOn;
    int outlineLevel = -1; // 0..5 => Heading 1..6
};

int countWords(const QString& s) {
    static const QRegularExpression reWs(QStringLiteral(R"(\s+)"));
    const QString trimmed = s.trimmed();
    if (trimmed.isEmpty()) return 0;
    return trimmed.split(reWs, Qt::SkipEmptyParts).size();
}

bool isMonospaceFont(const QString& fontName) {
    const QString f = fontName.toLower();
    return f.contains(QStringLiteral("consolas")) ||
           f.contains(QStringLiteral("courier")) ||
           f.contains(QStringLiteral("cascadia")) ||
           f.contains(QStringLiteral("mono")) ||
           f.contains(QStringLiteral("menlo")) ||
           f.contains(QStringLiteral("monaco")) ||
           f.contains(QStringLiteral("fira code"));
}

QString normalizeZipPath(const QString& baseDir, const QString& target) {
    QString t = target;
    t.replace(QChar('\\'), QChar('/'));
    if (t.startsWith(QChar('/'))) {
        t = t.mid(1);
    } else if (!baseDir.isEmpty()) {
        t = baseDir + QChar('/') + t;
    }
    const QStringList parts = t.split(QChar('/'), Qt::SkipEmptyParts);
    QStringList resolved;
    for (const QString& part : parts) {
        if (part == QStringLiteral(".")) continue;
        if (part == QStringLiteral("..")) {
            if (!resolved.isEmpty()) resolved.removeLast();
        } else {
            resolved.append(part);
        }
    }
    return resolved.join(QChar('/'));
}

struct RelTarget {
    QString target;
    QString type;
    bool external = false;
};

QString attrByLocalName(const QXmlStreamAttributes& attrs, QLatin1String localName) {
    for (const QXmlStreamAttribute& a : attrs) {
        if (a.name() == localName) {
            return a.value().toString();
        }
    }
    return QString();
}

bool hasAttrByLocalName(const QXmlStreamAttributes& attrs, QLatin1String localName) {
    for (const QXmlStreamAttribute& a : attrs) {
        if (a.name() == localName) {
            return true;
        }
    }
    return false;
}

QHash<QString, RelTarget> parseRelationships(const QByteArray& xmlBytes) {
    QHash<QString, RelTarget> rels;
    if (xmlBytes.isEmpty()) return rels;

    QXmlStreamReader xml(xmlBytes);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("Relationship")) {
            const auto attrs = xml.attributes();
            const QString id = attrByLocalName(attrs, QLatin1String("Id"));
            if (!id.isEmpty()) {
                RelTarget rt;
                rt.target = attrByLocalName(attrs, QLatin1String("Target"));
                rt.type = attrByLocalName(attrs, QLatin1String("Type"));
                rt.external = (attrByLocalName(attrs, QLatin1String("TargetMode"))
                                   .compare(QLatin1String("External"), Qt::CaseInsensitive) == 0);
                rels.insert(id, rt);
            }
        }
    }
    return rels;
}

QHash<QString, StyleInfo> parseStyles(const QByteArray& xmlBytes) {
    QHash<QString, StyleInfo> styles;
    if (xmlBytes.isEmpty()) return styles;

    QXmlStreamReader xml(xmlBytes);
    QString currentId;
    StyleInfo current;
    bool inStyle = false;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("style")) {
                inStyle = true;
                current = StyleInfo{};
                currentId = attrByLocalName(xml.attributes(), QLatin1String("styleId"));
            } else if (inStyle) {
                if (name == QLatin1String("name")) {
                    current.name = attrByLocalName(xml.attributes(), QLatin1String("val"));
                } else if (name == QLatin1String("basedOn")) {
                    current.basedOn = attrByLocalName(xml.attributes(), QLatin1String("val"));
                } else if (name == QLatin1String("outlineLvl")) {
                    bool ok = false;
                    const int lvl = attrByLocalName(xml.attributes(), QLatin1String("val")).toInt(&ok);
                    if (ok && lvl >= 0 && lvl <= 5) {
                        current.outlineLevel = lvl;
                    }
                }
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("style")) {
            if (inStyle && !currentId.isEmpty()) {
                styles.insert(currentId, current);
            }
            inStyle = false;
            currentId.clear();
        }
    }
    return styles;
}

// Map numId -> (ilvl -> isOrdered)
QHash<QString, QHash<int, bool>> parseNumbering(const QByteArray& xmlBytes) {
    QHash<QString, QHash<int, bool>> result;
    if (xmlBytes.isEmpty()) return result;

    QHash<QString, QHash<int, bool>> abstractMap;
    QHash<QString, QString> numToAbstract;

    QXmlStreamReader xml(xmlBytes);
    QString currentAbstractId;
    int currentLvl = -1;
    QString currentNumId;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("abstractNum")) {
                currentAbstractId = attrByLocalName(xml.attributes(), QLatin1String("abstractNumId"));
            } else if (name == QLatin1String("lvl") && !currentAbstractId.isEmpty()) {
                bool ok = false;
                currentLvl = attrByLocalName(xml.attributes(), QLatin1String("ilvl")).toInt(&ok);
                if (!ok) currentLvl = 0;
            } else if (name == QLatin1String("numFmt") && !currentAbstractId.isEmpty() && currentLvl >= 0) {
                const QString val = attrByLocalName(xml.attributes(), QLatin1String("val")).toLower();
                const bool ordered = (val != QStringLiteral("bullet") && val != QStringLiteral("none"));
                abstractMap[currentAbstractId].insert(currentLvl, ordered);
            } else if (name == QLatin1String("num")) {
                currentNumId = attrByLocalName(xml.attributes(), QLatin1String("numId"));
            } else if (name == QLatin1String("abstractNumId") && !currentNumId.isEmpty()) {
                const QString absId = attrByLocalName(xml.attributes(), QLatin1String("val"));
                if (!absId.isEmpty()) {
                    numToAbstract.insert(currentNumId, absId);
                }
            }
        } else if (xml.isEndElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("abstractNum")) {
                currentAbstractId.clear();
                currentLvl = -1;
            } else if (name == QLatin1String("lvl")) {
                currentLvl = -1;
            } else if (name == QLatin1String("num")) {
                currentNumId.clear();
            }
        }
    }

    for (auto it = numToAbstract.constBegin(); it != numToAbstract.constEnd(); ++it) {
        if (abstractMap.contains(it.value())) {
            result.insert(it.key(), abstractMap.value(it.value()));
        }
    }
    return result;
}

int detectHeadingLevel(const QString& styleId,
                       int directOutlineLvl,
                       const QHash<QString, StyleInfo>& styles) {
    if (directOutlineLvl >= 0 && directOutlineLvl <= 5) {
        return directOutlineLvl + 1;
    }
    if (styleId.isEmpty()) return 0;

    QString cur = styleId;
    QSet<QString> visited;
    while (!cur.isEmpty() && !visited.contains(cur)) {
        visited.insert(cur);
        const StyleInfo info = styles.value(cur);
        if (info.outlineLevel >= 0 && info.outlineLevel <= 5) {
            return info.outlineLevel + 1;
        }
        const QString lowerId = cur.toLower();
        const QString lowerName = info.name.toLower();
        if (lowerId == QStringLiteral("title") || lowerName == QStringLiteral("title")) {
            return 1;
        }
        if (lowerId == QStringLiteral("subtitle") || lowerName == QStringLiteral("subtitle")) {
            return 2;
        }
        static const QRegularExpression reHeading(QStringLiteral(R"(heading\s*([1-6]))"));
        auto m1 = reHeading.match(lowerName);
        if (m1.hasMatch()) return m1.captured(1).toInt();
        auto m2 = reHeading.match(lowerId);
        if (m2.hasMatch()) return m2.captured(1).toInt();

        cur = info.basedOn;
    }
    return 0;
}

QString formatRunsToMarkdown(const QVector<TextRun>& rawRuns, bool suppressBold = false) {
    // Merge consecutive runs with identical formatting
    QVector<TextRun> merged;
    for (const TextRun& r : rawRuns) {
        if (r.text.isEmpty()) continue;
        if (!merged.isEmpty() &&
            merged.last().bold == r.bold &&
            merged.last().italic == r.italic &&
            merged.last().strike == r.strike &&
            merged.last().code == r.code &&
            merged.last().hyperlinkUrl == r.hyperlinkUrl) {
            merged.last().text += r.text;
        } else {
            merged.append(r);
        }
    }

    QString out;
    for (const TextRun& r : merged) {
        QString t = r.text;
        if (t.trimmed().isEmpty()) {
            out += t;
            continue;
        }

        // Preserve leading/trailing whitespace outside emphasis markers
        int lead = 0;
        while (lead < t.size() && t[lead].isSpace()) ++lead;
        int trail = t.size();
        while (trail > lead && t[trail - 1].isSpace()) --trail;

        const QString prefix = t.left(lead);
        const QString suffix = t.mid(trail);
        QString core = t.mid(lead, trail - lead);

        if (r.code) {
            core = QStringLiteral("`%1`").arg(core);
        } else {
            const bool doBold = r.bold && !suppressBold;
            if (doBold && r.italic) {
                core = QStringLiteral("***%1***").arg(core);
            } else if (doBold) {
                core = QStringLiteral("**%1**").arg(core);
            } else if (r.italic) {
                core = QStringLiteral("*%1*").arg(core);
            }
            if (r.strike) {
                core = QStringLiteral("~~%1~~").arg(core);
            }
        }

        if (!r.hyperlinkUrl.isEmpty() && r.hyperlinkUrl != core) {
            core = QStringLiteral("[%1](%2)").arg(core, r.hyperlinkUrl);
        }

        out += prefix + core + suffix;
    }
    return out.trimmed();
}

QString formatRunsToHtml(const QVector<TextRun>& rawRuns) {
    QString out;
    for (const TextRun& r : rawRuns) {
        if (r.text.isEmpty()) continue;
        QString chunk = r.text.toHtmlEscaped();
        chunk.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
        if (r.code) {
            chunk = QStringLiteral("<code style=\"background:#F0F2EC;padding:1px 4px;border-radius:3px;font-family:Consolas,monospace;font-size:12px;\">%1</code>").arg(chunk);
        } else {
            if (r.bold) chunk = QStringLiteral("<b>%1</b>").arg(chunk);
            if (r.italic) chunk = QStringLiteral("<i>%1</i>").arg(chunk);
            if (r.strike) chunk = QStringLiteral("<s>%1</s>").arg(chunk);
        }
        if (!r.hyperlinkUrl.isEmpty()) {
            chunk = QStringLiteral("<a href=\"%1\" style=\"color:#00768C;text-decoration:none;\">%2</a>")
                        .arg(r.hyperlinkUrl.toHtmlEscaped(), chunk);
        }
        out += chunk;
    }
    return out.trimmed();
}

QString formatRunsToPlain(const QVector<TextRun>& rawRuns) {
    QString out;
    for (const TextRun& r : rawRuns) {
        out += r.text;
    }
    return out.trimmed();
}

struct ParsedParagraph {
    QVector<TextRun> runs;
    QString styleId;
    int directOutlineLvl = -1;
    QString alignment = QStringLiteral("left");
    QString numId;
    int listLevel = 0;
    QStringList embeddedRelIds;
};

bool parseBoolToggleAttr(const QXmlStreamAttributes& attrs) {
    if (!hasAttrByLocalName(attrs, QLatin1String("val"))) return true;
    const QString v = attrByLocalName(attrs, QLatin1String("val")).toLower();
    return v != QStringLiteral("0") && v != QStringLiteral("false") && v != QStringLiteral("off");
}

ParsedParagraph readParagraphElement(QXmlStreamReader& xml,
                                     const QHash<QString, RelTarget>& rels) {
    ParsedParagraph para;
    QString currentHyperlinkUrl;
    int depth = 1; // Already positioned at <w:p>

    while (!xml.atEnd() && depth > 0) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            const auto name = xml.name();
            if (name == QLatin1String("pStyle")) {
                para.styleId = attrByLocalName(xml.attributes(), QLatin1String("val"));
            } else if (name == QLatin1String("outlineLvl")) {
                bool ok = false;
                const int lvl = attrByLocalName(xml.attributes(), QLatin1String("val")).toInt(&ok);
                if (ok) para.directOutlineLvl = lvl;
            } else if (name == QLatin1String("jc")) {
                const QString jc = attrByLocalName(xml.attributes(), QLatin1String("val")).toLower();
                if (jc == QStringLiteral("center")) para.alignment = QStringLiteral("center");
                else if (jc == QStringLiteral("right") || jc == QStringLiteral("end")) para.alignment = QStringLiteral("right");
                else if (jc == QStringLiteral("both") || jc == QStringLiteral("distribute")) para.alignment = QStringLiteral("justify");
                else para.alignment = QStringLiteral("left");
            } else if (name == QLatin1String("ilvl")) {
                bool ok = false;
                const int lvl = attrByLocalName(xml.attributes(), QLatin1String("val")).toInt(&ok);
                if (ok) para.listLevel = qBound(0, lvl, 6);
            } else if (name == QLatin1String("numId")) {
                para.numId = attrByLocalName(xml.attributes(), QLatin1String("val"));
            } else if (name == QLatin1String("hyperlink")) {
                const QString rid = attrByLocalName(xml.attributes(), QLatin1String("id"));
                if (!rid.isEmpty() && rels.contains(rid)) {
                    currentHyperlinkUrl = rels.value(rid).target;
                }
            } else if (name == QLatin1String("r")) {
                // Read a single run <w:r>...</w:r>
                TextRun run;
                run.hyperlinkUrl = currentHyperlinkUrl;
                int runDepth = 1;
                while (!xml.atEnd() && runDepth > 0) {
                    xml.readNext();
                    if (xml.isStartElement()) {
                        ++runDepth;
                        const auto rn = xml.name();
                        if (rn == QLatin1String("b")) {
                            run.bold = parseBoolToggleAttr(xml.attributes());
                        } else if (rn == QLatin1String("i")) {
                            run.italic = parseBoolToggleAttr(xml.attributes());
                        } else if (rn == QLatin1String("strike") || rn == QLatin1String("dstrike")) {
                            run.strike = parseBoolToggleAttr(xml.attributes());
                        } else if (rn == QLatin1String("rFonts")) {
                            const QString ascii = attrByLocalName(xml.attributes(), QLatin1String("ascii"));
                            const QString hAnsi = attrByLocalName(xml.attributes(), QLatin1String("hAnsi"));
                            if (isMonospaceFont(ascii) || isMonospaceFont(hAnsi)) {
                                run.code = true;
                            }
                        } else if (rn == QLatin1String("rStyle")) {
                            const QString rs = attrByLocalName(xml.attributes(), QLatin1String("val")).toLower();
                            if (rs.contains(QStringLiteral("code")) || rs.contains(QStringLiteral("verbatim"))) {
                                run.code = true;
                            }
                        } else if (rn == QLatin1String("t")) {
                            run.text += xml.readElementText();
                            --runDepth; // readElementText consumes the end element
                        } else if (rn == QLatin1String("tab")) {
                            run.text += QStringLiteral(" ");
                        } else if (rn == QLatin1String("br") || rn == QLatin1String("cr")) {
                            run.text += QStringLiteral("\n");
                        } else if (rn == QLatin1String("blip")) {
                            const QString embedId = attrByLocalName(xml.attributes(), QLatin1String("embed"));
                            if (!embedId.isEmpty()) {
                                para.embeddedRelIds.append(embedId);
                            }
                        } else if (rn == QLatin1String("imagedata")) {
                            const QString rid = attrByLocalName(xml.attributes(), QLatin1String("id"));
                            if (!rid.isEmpty()) {
                                para.embeddedRelIds.append(rid);
                            }
                        }
                    } else if (xml.isEndElement()) {
                        --runDepth;
                    }
                }
                --depth; // We consumed </w:r>
                if (!run.text.isEmpty()) {
                    para.runs.append(run);
                }
            }
        } else if (xml.isEndElement()) {
            if (xml.name() == QLatin1String("hyperlink")) {
                currentHyperlinkUrl.clear();
            }
            --depth;
        }
    }

    return para;
}

struct TableData {
    QVector<QStringList> mdRows;
    QVector<QStringList> htmlRows;
    QVector<QStringList> plainRows;
    QStringList embeddedRelIds;
};

TableData readTableElement(QXmlStreamReader& xml,
                           const QHash<QString, RelTarget>& rels) {
    TableData tbl;
    int depth = 1; // At <w:tbl>

    while (!xml.atEnd() && depth > 0) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            if (xml.name() == QLatin1String("tr")) {
                QStringList mdCells;
                QStringList htmlCells;
                QStringList plainCells;
                int trDepth = 1;
                while (!xml.atEnd() && trDepth > 0) {
                    xml.readNext();
                    if (xml.isStartElement()) {
                        ++trDepth;
                        if (xml.name() == QLatin1String("tc")) {
                            QStringList cellMdParts;
                            QStringList cellHtmlParts;
                            QStringList cellPlainParts;
                            int tcDepth = 1;
                            while (!xml.atEnd() && tcDepth > 0) {
                                xml.readNext();
                                if (xml.isStartElement()) {
                                    ++tcDepth;
                                    if (xml.name() == QLatin1String("p")) {
                                        const ParsedParagraph p = readParagraphElement(xml, rels);
                                        --tcDepth; // readParagraphElement consumed </w:p>
                                        for (const QString& rid : p.embeddedRelIds) {
                                            tbl.embeddedRelIds.append(rid);
                                        }
                                        const QString md = formatRunsToMarkdown(p.runs).replace(QStringLiteral("\n"), QStringLiteral(" "));
                                        const QString ht = formatRunsToHtml(p.runs);
                                        const QString pl = formatRunsToPlain(p.runs).replace(QStringLiteral("\n"), QStringLiteral(" "));
                                        if (!md.isEmpty()) cellMdParts << md;
                                        if (!ht.isEmpty()) cellHtmlParts << ht;
                                        if (!pl.isEmpty()) cellPlainParts << pl;
                                    }
                                } else if (xml.isEndElement()) {
                                    --tcDepth;
                                }
                            }
                            --trDepth; // consumed </w:tc>
                            QString joinedMd = cellMdParts.join(QStringLiteral(" "));
                            joinedMd.replace(QStringLiteral("|"), QStringLiteral("\\|"));
                            mdCells << joinedMd;
                            htmlCells << cellHtmlParts.join(QStringLiteral("<br/>"));
                            plainCells << cellPlainParts.join(QStringLiteral(" "));
                        }
                    } else if (xml.isEndElement()) {
                        --trDepth;
                    }
                }
                --depth; // consumed </w:tr>
                if (!mdCells.isEmpty()) {
                    tbl.mdRows.append(mdCells);
                    tbl.htmlRows.append(htmlCells);
                    tbl.plainRows.append(plainCells);
                }
            }
        } else if (xml.isEndElement()) {
            --depth;
        }
    }
    return tbl;
}

void finalizeResult(const QString& sourcePath,
                    const QVector<DocBlock>& blocks,
                    qint64 rawXmlBytes,
                    int embeddedImagesOcred,
                    int elapsedMs,
                    OcrResult& outResult) {
    QStringList mdParts;
    QStringList htmlParts;
    QStringList plainParts;

    QJsonArray parasJson;
    outResult.paragraphs.clear();

    int totalWords = 0;
    int totalLines = 0;
    double confSum = 0.0;
    int alignLeft = 0, alignCenter = 0, alignRight = 0, alignJustify = 0;

    for (int i = 0; i < blocks.size(); ++i) {
        const DocBlock& b = blocks[i];
        if (b.markdown.trimmed().isEmpty()) continue;

        mdParts << b.markdown;
        htmlParts << b.html;
        plainParts << b.plainText;

        const QStringList pLines = b.plainText.split(QChar('\n'), Qt::SkipEmptyParts);
        totalLines += qMax(1, pLines.size());
        totalWords += countWords(b.plainText);
        confSum += b.confidence;

        if (b.alignment == QStringLiteral("center")) ++alignCenter;
        else if (b.alignment == QStringLiteral("right")) ++alignRight;
        else if (b.alignment == QStringLiteral("justify")) ++alignJustify;
        else ++alignLeft;

        QString role = QStringLiteral("body");
        if (b.kind == DocBlock::Kind::Heading) {
            role = (b.headingLevel <= 1) ? QStringLiteral("heading1") : QStringLiteral("heading2");
        }

        ParagraphInfo pi;
        pi.index = parasJson.size();
        pi.alignment = b.alignment;
        pi.role = role;
        pi.confidence = b.confidence;
        pi.text = b.plainText;

        QJsonArray linesJson;
        for (const QString& ln : pLines) {
            LineInfo li;
            li.text = ln;
            li.alignment = b.alignment;
            li.confidence = b.confidence;
            pi.lines.append(li);
            linesJson.append(QJsonObject{
                {QStringLiteral("text"), ln},
                {QStringLiteral("confidence"), b.confidence},
                {QStringLiteral("alignment"), b.alignment}
            });
        }
        outResult.paragraphs.append(pi);

        parasJson.append(QJsonObject{
            {QStringLiteral("index"), pi.index},
            {QStringLiteral("alignment"), pi.alignment},
            {QStringLiteral("role"), pi.role},
            {QStringLiteral("left_indent_pct"), b.kind == DocBlock::Kind::ListItem ? b.listLevel * 4.0 : 0.0},
            {QStringLiteral("first_line_indent_pct"), 0.0},
            {QStringLiteral("space_before_ratio"), 0.8},
            {QStringLiteral("is_list_item"), b.kind == DocBlock::Kind::ListItem},
            {QStringLiteral("confidence"), b.confidence},
            {QStringLiteral("text"), pi.text},
            {QStringLiteral("lines"), linesJson}
        });
    }

    // Join consecutive list items with single newline; separate other blocks with blank lines
    QString finalMd;
    bool prevWasList = false;
    for (int i = 0; i < blocks.size(); ++i) {
        const DocBlock& b = blocks[i];
        if (b.markdown.trimmed().isEmpty()) continue;
        const bool isList = (b.kind == DocBlock::Kind::ListItem);
        if (!finalMd.isEmpty()) {
            finalMd += (prevWasList && isList) ? QStringLiteral("\n") : QStringLiteral("\n\n");
        }
        finalMd += b.markdown;
        prevWasList = isList;
    }

    outResult.valid = true;
    outResult.sourceKind = SourceKind::WordDoc;
    outResult.imagePath = sourcePath;
    outResult.imageWidth = 880;
    outResult.imageHeight = 1240;
    outResult.elapsedMs = elapsedMs;
    outResult.paragraphCount = outResult.paragraphs.size();
    outResult.lineCount = totalLines;
    outResult.wordCount = totalWords;
    outResult.avgConfidence = outResult.paragraphs.isEmpty() ? 1.0 : (confSum / outResult.paragraphs.size());
    outResult.alignLeft = alignLeft;
    outResult.alignCenter = alignCenter;
    outResult.alignRight = alignRight;
    outResult.alignJustify = alignJustify;
    outResult.embeddedImagesOcred = embeddedImagesOcred;

    outResult.markdown = finalMd;
    outResult.html = htmlParts.join(QChar('\n'));
    outResult.plainText = plainParts.join(QStringLiteral("\n\n"));

    outResult.estimatedMdTokens = TokenEstimator::estimateTextTokens(outResult.markdown);
    outResult.estimatedRawTokens = TokenEstimator::estimateDocxRawTokens(
        rawXmlBytes, embeddedImagesOcred, outResult.estimatedMdTokens);

    QJsonObject alignsObj{
        {QStringLiteral("left"), alignLeft},
        {QStringLiteral("center"), alignCenter},
        {QStringLiteral("right"), alignRight},
        {QStringLiteral("justify"), alignJustify}
    };
    QJsonObject statsObj{
        {QStringLiteral("paragraphs"), outResult.paragraphCount},
        {QStringLiteral("lines"), outResult.lineCount},
        {QStringLiteral("words"), outResult.wordCount},
        {QStringLiteral("avg_confidence"), std::round(outResult.avgConfidence * 10000.0) / 10000.0},
        {QStringLiteral("alignments"), alignsObj},
        {QStringLiteral("estimated_md_tokens"), outResult.estimatedMdTokens},
        {QStringLiteral("estimated_raw_tokens"), outResult.estimatedRawTokens},
        {QStringLiteral("embedded_images_ocred"), embeddedImagesOcred}
    };
    outResult.rawJson = QJsonObject{
        {QStringLiteral("image_path"), sourcePath},
        {QStringLiteral("source_kind"), QStringLiteral("word")},
        {QStringLiteral("image_width"), outResult.imageWidth},
        {QStringLiteral("image_height"), outResult.imageHeight},
        {QStringLiteral("elapsed_ms"), elapsedMs},
        {QStringLiteral("stats"), statsObj},
        {QStringLiteral("paragraphs"), parasJson},
        {QStringLiteral("html"), outResult.html},
        {QStringLiteral("markdown"), outResult.markdown},
        {QStringLiteral("plain_text"), outResult.plainText}
    };
}

bool convertDocxArchive(const QString& docxPath,
                        const QString& originalPath,
                        const EmbeddedImageOcrFn& imageOcrFn,
                        const std::atomic<bool>* cancelFlag,
                        OcrResult& outResult,
                        QString* errorOut) {
    QElapsedTimer timer;
    timer.start();

    QZipReader zip(docxPath);
    if (!zip.isReadable()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Unable to open Word archive (.docx): %1").arg(QFileInfo(originalPath).fileName());
        }
        return false;
    }

    const QByteArray docXml = zip.fileData(QStringLiteral("word/document.xml"));
    if (docXml.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid .docx file (missing word/document.xml): %1")
                            .arg(QFileInfo(originalPath).fileName());
        }
        return false;
    }

    const QByteArray stylesXml = zip.fileData(QStringLiteral("word/styles.xml"));
    const QByteArray numberingXml = zip.fileData(QStringLiteral("word/numbering.xml"));
    const QByteArray relsXml = zip.fileData(QStringLiteral("word/_rels/document.xml.rels"));

    const qint64 rawXmlBytes = docXml.size() + stylesXml.size() + numberingXml.size() + relsXml.size();

    const QHash<QString, RelTarget> rels = parseRelationships(relsXml);
    const QHash<QString, StyleInfo> styles = parseStyles(stylesXml);
    const QHash<QString, QHash<int, bool>> numbering = parseNumbering(numberingXml);

    QVector<DocBlock> blocks;
    int embeddedImagesOcred = 0;
    QSet<QString> processedImages;
    QHash<QString, int> orderedListCounters;

    auto processEmbeddedImages = [&](const QStringList& relIds) {
        if (!imageOcrFn) return;
        for (const QString& rid : relIds) {
            if (cancelFlag && cancelFlag->load()) return;
            if (!rels.contains(rid)) continue;
            const RelTarget rt = rels.value(rid);
            if (rt.external) continue;

            const QString zipImgPath = normalizeZipPath(QStringLiteral("word"), rt.target);
            if (processedImages.contains(zipImgPath)) continue;
            processedImages.insert(zipImgPath);

            const QByteArray imgBytes = zip.fileData(zipImgPath);
            if (imgBytes.isEmpty()) continue;

            QImage img = QImage::fromData(imgBytes);
            if (img.isNull() || img.width() < 24 || img.height() < 24) {
                continue; // Skip decorative 1px spacers / tiny icons
            }

            double conf = 0.0;
            QString ocrErr;
            const QString imgName = QFileInfo(zipImgPath).fileName();
            const QString ocrMd = imageOcrFn(img, imgName, &conf, &ocrErr).trimmed();
            ++embeddedImagesOcred;

            if (!ocrMd.isEmpty()) {
                QStringList quotedLines;
                quotedLines << QStringLiteral("> **[Image OCR: %1]**").arg(imgName);
                quotedLines << QStringLiteral(">");
                for (const QString& line : ocrMd.split(QChar('\n'))) {
                    quotedLines << (line.trimmed().isEmpty() ? QStringLiteral(">") : QStringLiteral("> ") + line);
                }

                DocBlock imgBlock;
                imgBlock.kind = DocBlock::Kind::ImageOcr;
                imgBlock.alignment = QStringLiteral("left");
                imgBlock.confidence = conf > 0.0 ? conf : 0.95;
                imgBlock.markdown = quotedLines.join(QChar('\n'));
                imgBlock.plainText = QStringLiteral("[Image OCR: %1]\n%2").arg(imgName, ocrMd);
                imgBlock.html = QStringLiteral(
                    "<div style=\"margin:10px 0;padding:10px 14px;background:#F7F8F4;"
                    "border-left:3px solid #0097B2;border-radius:4px;font-size:12.5px;color:#1D1D1D;\">"
                    "<div style=\"font-size:10.5px;font-weight:700;color:#00768C;margin-bottom:4px;\">"
                    "PP-OCRv6 EMBEDDED IMAGE &middot; %1</div>%2</div>")
                    .arg(imgName.toHtmlEscaped(),
                         ocrMd.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br/>")));
                blocks.append(imgBlock);
            }
        }
    };

    QXmlStreamReader xml(docXml);
    bool inBody = false;

    while (!xml.atEnd()) {
        if (cancelFlag && cancelFlag->load()) {
            return false;
        }
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("body")) {
                inBody = true;
            } else if (inBody && name == QLatin1String("p")) {
                const ParsedParagraph p = readParagraphElement(xml, rels);
                const int headingLvl = detectHeadingLevel(p.styleId, p.directOutlineLvl, styles);
                const QString mdText = formatRunsToMarkdown(p.runs, headingLvl > 0);
                const QString htmlText = formatRunsToHtml(p.runs);
                const QString plainText = formatRunsToPlain(p.runs);

                if (!mdText.isEmpty()) {
                    DocBlock block;
                    block.alignment = p.alignment;
                    block.confidence = 1.0;

                    if (headingLvl > 0) {
                        orderedListCounters.clear();
                        block.kind = DocBlock::Kind::Heading;
                        block.headingLevel = qBound(1, headingLvl, 6);
                        block.markdown = QString(block.headingLevel, QChar('#')) + QChar(' ') + mdText;
                        block.plainText = plainText;
                        const int fontPx = (block.headingLevel == 1) ? 19 : (block.headingLevel == 2 ? 15 : 13.5);
                        block.html = QStringLiteral("<h%1 style=\"text-align:%2;font-size:%3px;font-weight:700;color:#0F172A;margin:14px 0 6px 0;\">%4</h%1>")
                                         .arg(qMin(block.headingLevel, 4))
                                         .arg(p.alignment)
                                         .arg(fontPx)
                                         .arg(htmlText);
                    } else if (!p.numId.isEmpty() && p.numId != QStringLiteral("0")) {
                        block.kind = DocBlock::Kind::ListItem;
                        block.listLevel = p.listLevel;
                        bool isOrdered = false;
                        if (numbering.contains(p.numId) && numbering[p.numId].contains(p.listLevel)) {
                            isOrdered = numbering[p.numId].value(p.listLevel);
                        }
                        block.listOrdered = isOrdered;
                        const QString indent(p.listLevel * 2, QChar(' '));
                        if (isOrdered) {
                            const QString key = QStringLiteral("%1:%2").arg(p.numId).arg(p.listLevel);
                            const int nextNum = orderedListCounters.value(key, 0) + 1;
                            orderedListCounters.insert(key, nextNum);
                            block.listNumber = nextNum;
                            block.markdown = QStringLiteral("%1%2. %3").arg(indent).arg(nextNum).arg(mdText);
                            block.plainText = QStringLiteral("%1%2. %3").arg(indent).arg(nextNum).arg(plainText);
                        } else {
                            block.markdown = QStringLiteral("%1- %2").arg(indent, mdText);
                            block.plainText = QStringLiteral("%1• %2").arg(indent, plainText);
                        }
                        const int marginLeftPx = 18 + p.listLevel * 18;
                        const QString marker = isOrdered
                            ? QStringLiteral("%1.").arg(block.listNumber)
                            : QStringLiteral("&bull;");
                        block.html = QStringLiteral(
                            "<p style=\"text-align:%1;margin:4px 0 4px %2px;font-size:13px;color:#0F172A;line-height:1.6;\">"
                            "<span style=\"color:#475569;font-weight:600;\">%3 </span>%4</p>")
                            .arg(p.alignment)
                            .arg(marginLeftPx)
                            .arg(marker, htmlText);
                    } else {
                        orderedListCounters.clear();
                        block.kind = DocBlock::Kind::Paragraph;
                        block.markdown = mdText;
                        block.plainText = plainText;
                        block.html = QStringLiteral(
                            "<p style=\"text-align:%1;margin:6px 0;font-size:13px;color:#0F172A;line-height:1.65;\">%2</p>")
                            .arg(p.alignment, htmlText);
                    }
                    blocks.append(block);
                }

                if (!p.embeddedRelIds.isEmpty()) {
                    processEmbeddedImages(p.embeddedRelIds);
                }
            } else if (inBody && name == QLatin1String("tbl")) {
                orderedListCounters.clear();
                const TableData tbl = readTableElement(xml, rels);
                if (!tbl.mdRows.isEmpty()) {
                    int maxCols = 0;
                    for (const QStringList& r : tbl.mdRows) {
                        maxCols = qMax(maxCols, r.size());
                    }
                    if (maxCols > 0) {
                        QStringList mdTableLines;
                        QStringList plainTableLines;
                        QString htmlTable = QStringLiteral(
                            "<table style=\"width:100%;border-collapse:collapse;margin:12px 0;font-size:12px;\">");

                        for (int r = 0; r < tbl.mdRows.size(); ++r) {
                            QStringList mdRow = tbl.mdRows[r];
                            QStringList htRow = tbl.htmlRows[r];
                            QStringList plRow = tbl.plainRows[r];
                            while (mdRow.size() < maxCols) mdRow << QString();
                            while (htRow.size() < maxCols) htRow << QString();
                            while (plRow.size() < maxCols) plRow << QString();

                            mdTableLines << (QStringLiteral("| ") + mdRow.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
                            if (r == 0) {
                                QStringList seps;
                                seps.reserve(maxCols);
                                for (int c = 0; c < maxCols; ++c) seps << QStringLiteral("---");
                                mdTableLines << (QStringLiteral("| ") + seps.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
                            }
                            plainTableLines << plRow.join(QStringLiteral(" | "));

                            htmlTable += QStringLiteral("<tr>");
                            for (int c = 0; c < maxCols; ++c) {
                                if (r == 0) {
                                    htmlTable += QStringLiteral(
                                        "<th style=\"background:#F8FAFC;border:1px solid #CBD5E1;padding:6px 8px;text-align:left;font-weight:600;color:#0F172A;\">%1</th>")
                                        .arg(htRow[c]);
                                } else {
                                    htmlTable += QStringLiteral(
                                        "<td style=\"border:1px solid #E2E8F0;padding:6px 8px;color:#1E293B;\">%1</td>")
                                        .arg(htRow[c]);
                                }
                            }
                            htmlTable += QStringLiteral("</tr>");
                        }
                        htmlTable += QStringLiteral("</table>");

                        DocBlock tblBlock;
                        tblBlock.kind = DocBlock::Kind::Table;
                        tblBlock.alignment = QStringLiteral("left");
                        tblBlock.confidence = 1.0;
                        tblBlock.markdown = mdTableLines.join(QChar('\n'));
                        tblBlock.html = htmlTable;
                        tblBlock.plainText = plainTableLines.join(QChar('\n'));
                        blocks.append(tblBlock);
                    }
                }
                if (!tbl.embeddedRelIds.isEmpty()) {
                    processEmbeddedImages(tbl.embeddedRelIds);
                }
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("body")) {
            inBody = false;
        }
    }

    // Fallback: if document had media files not referenced via standard blip (e.g. shapes/headers)
    // and produced zero text, scan word/media/* with PP-OCRv6!
    if (blocks.isEmpty() && imageOcrFn) {
        const auto entries = zip.fileInfoList();
        for (const auto& entry : entries) {
            if (cancelFlag && cancelFlag->load()) return false;
            if (!entry.isFile) continue;
            if (!entry.filePath.startsWith(QStringLiteral("word/media/"), Qt::CaseInsensitive)) continue;
            if (processedImages.contains(entry.filePath)) continue;

            const QByteArray imgBytes = zip.fileData(entry.filePath);
            QImage img = QImage::fromData(imgBytes);
            if (img.isNull() || img.width() < 24 || img.height() < 24) continue;

            double conf = 0.0;
            QString ocrErr;
            const QString imgName = QFileInfo(entry.filePath).fileName();
            const QString ocrMd = imageOcrFn(img, imgName, &conf, &ocrErr).trimmed();
            ++embeddedImagesOcred;
            if (!ocrMd.isEmpty()) {
                DocBlock imgBlock;
                imgBlock.kind = DocBlock::Kind::ImageOcr;
                imgBlock.confidence = conf > 0.0 ? conf : 0.95;
                imgBlock.markdown = ocrMd;
                imgBlock.plainText = ocrMd;
                imgBlock.html = QStringLiteral("<p style=\"font-size:13px;line-height:1.65;color:#0F172A;\">%1</p>")
                                    .arg(ocrMd.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br/>")));
                blocks.append(imgBlock);
            }
        }
    }

    zip.close();
    finalizeResult(originalPath, blocks, rawXmlBytes, embeddedImagesOcred,
                   static_cast<int>(timer.elapsed()), outResult);
    return true;
}

bool convertRtfFile(const QString& filePath, OcrResult& outResult, QString* errorOut) {
    QElapsedTimer timer;
    timer.start();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to open RTF file.");
        return false;
    }
    const QByteArray data = file.readAll();
    file.close();

    QString plain;
    plain.reserve(data.size() / 2);

    int i = 0;
    const int n = data.size();
    int skipDepth = 0;
    int braceDepth = 0;

    auto isSkipDest = [](const QByteArray& word) {
        return word == "fonttbl" || word == "colortbl" || word == "stylesheet" ||
               word == "info" || word == "pict" || word == "object" ||
               word == "header" || word == "footer" || word == "themedata" ||
               word == "colorschememapping" || word == "datastore";
    };

    while (i < n) {
        const char ch = data[i];
        if (ch == '{') {
            ++braceDepth;
            ++i;
            continue;
        }
        if (ch == '}') {
            if (skipDepth > 0 && braceDepth == skipDepth) {
                skipDepth = 0;
            }
            braceDepth = qMax(0, braceDepth - 1);
            ++i;
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            ++i;
            continue;
        }
        if (ch == '\\') {
            ++i;
            if (i >= n) break;
            const char next = data[i];
            if (next == '\\' || next == '{' || next == '}') {
                if (skipDepth == 0) plain.append(QChar::fromLatin1(next));
                ++i;
            } else if (next == '*') {
                if (skipDepth == 0) skipDepth = braceDepth;
                ++i;
            } else if (next == '\'' && i + 2 < n) {
                bool ok = false;
                const int code = data.mid(i + 1, 2).toInt(&ok, 16);
                if (ok && skipDepth == 0) plain.append(QChar(code));
                i += 3;
            } else if (next == '~') {
                if (skipDepth == 0) plain.append(QChar(' '));
                ++i;
            } else {
                const int start = i;
                while (i < n && ((data[i] >= 'a' && data[i] <= 'z') || (data[i] >= 'A' && data[i] <= 'Z'))) {
                    ++i;
                }
                const QByteArray word = data.mid(start, i - start);
                QByteArray numPart;
                if (i < n && (data[i] == '-' || (data[i] >= '0' && data[i] <= '9'))) {
                    const int ns = i;
                    ++i;
                    while (i < n && data[i] >= '0' && data[i] <= '9') ++i;
                    numPart = data.mid(ns, i - ns);
                }
                if (i < n && data[i] == ' ') ++i;

                if (isSkipDest(word) && skipDepth == 0) {
                    skipDepth = braceDepth;
                } else if (skipDepth == 0) {
                    if (word == "par" || word == "line") {
                        plain.append(QChar('\n'));
                    } else if (word == "tab") {
                        plain.append(QChar('\t'));
                    } else if (word == "u" && !numPart.isEmpty()) {
                        int cp = numPart.toInt();
                        if (cp < 0) cp += 65536;
                        plain.append(QChar(cp));
                        if (i < n && data[i] == '?') ++i;
                    }
                }
            }
            continue;
        }
        if (skipDepth == 0) {
            plain.append(QChar::fromLatin1(ch));
        }
        ++i;
    }

    QVector<DocBlock> blocks;
    for (const QString& line : plain.split(QChar('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        DocBlock b;
        b.kind = DocBlock::Kind::Paragraph;
        b.markdown = trimmed;
        b.plainText = trimmed;
        b.html = QStringLiteral("<p style=\"margin:6px 0;font-size:13px;color:#0F172A;line-height:1.65;\">%1</p>")
                     .arg(trimmed.toHtmlEscaped());
        blocks.append(b);
    }

    finalizeResult(filePath, blocks, data.size(), 0, static_cast<int>(timer.elapsed()), outResult);
    return true;
}

bool convertLegacyDocViaWordCom(const QString& docPath,
                                const EmbeddedImageOcrFn& imageOcrFn,
                                const std::atomic<bool>* cancelFlag,
                                OcrResult& outResult,
                                QString* errorOut) {
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("Unable to create temporary workspace for legacy .doc conversion.");
        return false;
    }

    const QString outDocx = QDir::toNativeSeparators(tempDir.filePath(QStringLiteral("converted.docx")));
    const QString inDoc = QDir::toNativeSeparators(QFileInfo(docPath).absoluteFilePath());

    QString escapedIn = inDoc;
    escapedIn.replace(QStringLiteral("'"), QStringLiteral("''"));
    QString escapedOut = outDocx;
    escapedOut.replace(QStringLiteral("'"), QStringLiteral("''"));

    const QString script = QStringLiteral(
        "$ErrorActionPreference='Stop';"
        "$w = New-Object -ComObject Word.Application;"
        "$w.Visible = $false; $w.DisplayAlerts = 0;"
        "try { $d = $w.Documents.Open('%1', $false, $true); $d.SaveAs([ref]'%2', [ref]16); $d.Close($false); }"
        "finally { $w.Quit(); }"
    ).arg(escapedIn, escapedOut);

    QProcess proc;
    proc.start(QStringLiteral("powershell.exe"),
               {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"), script});
    if (proc.waitForFinished(20000) && proc.exitCode() == 0 && QFileInfo::exists(outDocx)) {
        return convertDocxArchive(outDocx, docPath, imageOcrFn, cancelFlag, outResult, errorOut);
    }

    if (errorOut) {
        *errorOut = QStringLiteral(
            "Legacy binary .doc requires Microsoft Word installed to auto-convert. "
            "Please save '%1' as .docx (Word Document) for instant native conversion.")
            .arg(QFileInfo(docPath).fileName());
    }
    return false;
}

} // namespace

bool convertWordFile(const QString& filePath,
                     const EmbeddedImageOcrFn& imageOcrFn,
                     const std::atomic<bool>* cancelFlag,
                     OcrResult& outResult,
                     QString* errorOut) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Unable to read Word document: %1").arg(QFileInfo(filePath).fileName());
        }
        return false;
    }
    const QByteArray magic = file.read(8);
    file.close();

    // Detect by file signature first (handles misnamed .doc files that are actually .docx or .rtf!)
    if (magic.startsWith("PK\x03\x04")) {
        return convertDocxArchive(filePath, filePath, imageOcrFn, cancelFlag, outResult, errorOut);
    }
    if (magic.startsWith("{\\rtf")) {
        return convertRtfFile(filePath, outResult, errorOut);
    }
    if (magic.size() >= 4 &&
        static_cast<unsigned char>(magic[0]) == 0xD0 &&
        static_cast<unsigned char>(magic[1]) == 0xCF &&
        static_cast<unsigned char>(magic[2]) == 0x11 &&
        static_cast<unsigned char>(magic[3]) == 0xE0) {
        return convertLegacyDocViaWordCom(filePath, imageOcrFn, cancelFlag, outResult, errorOut);
    }

    // Fallback by extension
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext == QStringLiteral("docx")) {
        return convertDocxArchive(filePath, filePath, imageOcrFn, cancelFlag, outResult, errorOut);
    }
    if (ext == QStringLiteral("rtf")) {
        return convertRtfFile(filePath, outResult, errorOut);
    }

    if (errorOut) {
        *errorOut = QStringLiteral("Unsupported or corrupted Word file: %1").arg(QFileInfo(filePath).fileName());
    }
    return false;
}

} // namespace DocxConverter
