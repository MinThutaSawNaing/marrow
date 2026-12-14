#include "DocumentExporter.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>

#include <cmath>
#include <cstdint>

namespace DocumentExporter {

namespace {

QString safeXmlText(const QString& input) {
    QString out;
    out.reserve(input.size() + 16);
    for (const QChar ch : input) {
        const ushort u = ch.unicode();
        if ((u < 0x20 && u != 0x09 && u != 0x0A && u != 0x0D) || u == 0x7F) {
            continue;
        }
        switch (u) {
        case '&':  out.append(QStringLiteral("&amp;")); break;
        case '<':  out.append(QStringLiteral("&lt;")); break;
        case '>':  out.append(QStringLiteral("&gt;")); break;
        case '"':  out.append(QStringLiteral("&quot;")); break;
        case '\'': out.append(QStringLiteral("&apos;")); break;
        default:   out.append(ch); break;
        }
    }
    return out;
}

uint32_t computeCrc32(const QByteArray& data) {
    static uint32_t table[256];
    static bool initialized = false;
    if (!initialized) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        initialized = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    const auto* ptr = reinterpret_cast<const uint8_t*>(data.constData());
    for (int i = 0; i < data.size(); ++i) {
        crc = table[(crc ^ ptr[i]) & 0xFFu] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

void appendLe16(QByteArray& buf, uint16_t v) {
    buf.append(static_cast<char>(v & 0xFFu));
    buf.append(static_cast<char>((v >> 8) & 0xFFu));
}

void appendLe32(QByteArray& buf, uint32_t v) {
    buf.append(static_cast<char>(v & 0xFFu));
    buf.append(static_cast<char>((v >> 8) & 0xFFu));
    buf.append(static_cast<char>((v >> 16) & 0xFFu));
    buf.append(static_cast<char>((v >> 24) & 0xFFu));
}

struct ZipEntry {
    QByteArray name;
    QByteArray data;
    uint32_t crc = 0;
    uint32_t localOffset = 0;
};

bool writeStoredZip(const QString& outputPath, const QVector<ZipEntry>& rawEntries, QString* errorOut) {
    QVector<ZipEntry> entries = rawEntries;
    QByteArray out;
    out.reserve(65536);

    for (ZipEntry& e : entries) {
        e.crc = computeCrc32(e.data);
        e.localOffset = static_cast<uint32_t>(out.size());
        const uint32_t sz = static_cast<uint32_t>(e.data.size());

        appendLe32(out, 0x04034b50u);
        appendLe16(out, 20);
        appendLe16(out, 0x0800);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe32(out, e.crc);
        appendLe32(out, sz);
        appendLe32(out, sz);
        appendLe16(out, static_cast<uint16_t>(e.name.size()));
        appendLe16(out, 0);
        out.append(e.name);
        out.append(e.data);
    }

    const uint32_t cdOffset = static_cast<uint32_t>(out.size());
    for (const ZipEntry& e : entries) {
        const uint32_t sz = static_cast<uint32_t>(e.data.size());
        appendLe32(out, 0x02014b50u);
        appendLe16(out, 20);
        appendLe16(out, 20);
        appendLe16(out, 0x0800);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe32(out, e.crc);
        appendLe32(out, sz);
        appendLe32(out, sz);
        appendLe16(out, static_cast<uint16_t>(e.name.size()));
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe16(out, 0);
        appendLe32(out, 0);
        appendLe32(out, e.localOffset);
        out.append(e.name);
    }

    const uint32_t cdSize = static_cast<uint32_t>(out.size()) - cdOffset;
    appendLe32(out, 0x06054b50u);
    appendLe16(out, 0);
    appendLe16(out, 0);
    appendLe16(out, static_cast<uint16_t>(entries.size()));
    appendLe16(out, static_cast<uint16_t>(entries.size()));
    appendLe32(out, cdSize);
    appendLe32(out, cdOffset);
    appendLe16(out, 0);

    QFile f(outputPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to write file: %1").arg(outputPath);
        return false;
    }
    if (f.write(out) != out.size()) {
        if (errorOut) *errorOut = QStringLiteral("Incomplete write to: %1").arg(outputPath);
        return false;
    }
    f.close();
    return true;
}

QString wordAlignVal(const QString& alignKey) {
    if (alignKey == QStringLiteral("center")) return QStringLiteral("center");
    if (alignKey == QStringLiteral("right")) return QStringLiteral("right");
    if (alignKey == QStringLiteral("justify")) return QStringLiteral("both");
    return QStringLiteral("left");
}

QString buildRunXml(const QString& text, int halfPts, const QString& colorHex, bool bold, bool italic = false) {
    QString rPr = QStringLiteral(
        "<w:rPr>"
        "<w:rFonts w:ascii=\"Segoe UI\" w:hAnsi=\"Segoe UI\" w:cs=\"Segoe UI\"/>"
    );
    if (bold) rPr += QStringLiteral("<w:b/>");
    if (italic) rPr += QStringLiteral("<w:i/>");
    rPr += QStringLiteral("<w:color w:val=\"%1\"/>").arg(colorHex);
    rPr += QStringLiteral("<w:sz w:val=\"%1\"/><w:szCs w:val=\"%1\"/>").arg(halfPts);
    rPr += QStringLiteral("</w:rPr>");

    return QStringLiteral("<w:r>%1<w:t xml:space=\"preserve\">%2</w:t></w:r>")
        .arg(rPr, safeXmlText(text));
}

bool exportToDocx(const QJsonArray& documents, const QString& outputPath, QString* errorOut) {
    const int totalDocs = documents.size();

    const QString contentTypesXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
  <Default Extension="xml" ContentType="application/xml"/>
  <Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
  <Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>
  <Override PartName="/word/header1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml"/>
  <Override PartName="/word/footer1.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.footer+xml"/>
</Types>)");

    const QString rootRelsXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>)");

    const QString docRelsXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
  <Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/header" Target="header1.xml"/>
  <Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer" Target="footer1.xml"/>
</Relationships>)");

    const QString stylesXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:style w:type="paragraph" w:default="1" w:styleId="Normal">
    <w:name w:val="Normal"/>
    <w:rPr>
      <w:rFonts w:ascii="Segoe UI" w:hAnsi="Segoe UI" w:cs="Segoe UI"/>
      <w:color w:val="0F172A"/>
      <w:sz w:val="21"/><w:szCs w:val="21"/>
    </w:rPr>
  </w:style>
  <w:style w:type="paragraph" w:styleId="Heading2">
    <w:name w:val="heading 2"/>
    <w:basedOn w:val="Normal"/>
    <w:pPr>
      <w:keepNext/>
      <w:outlineLvl w:val="1"/>
    </w:pPr>
    <w:rPr>
      <w:b/>
      <w:sz w:val="21"/><w:szCs w:val="21"/>
    </w:rPr>
  </w:style>
</w:styles>)");

    const QString hdrText = (totalDocs > 1)
        ? QStringLiteral("Marrow  ·  Batch Export (%1 items)").arg(totalDocs)
        : QStringLiteral("Marrow  ·  Extracted Document");

    const QString headerXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:hdr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:p>
    <w:pPr><w:jc w:val="right"/></w:pPr>
    %1
  </w:p>
</w:hdr>)").arg(buildRunXml(hdrText, 17, QStringLiteral("64748B"), false));

    const QString footerXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:ftr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:p>
    <w:pPr><w:jc w:val="center"/></w:pPr>
    %1
    <w:r>
      <w:rPr><w:rFonts w:ascii="Segoe UI" w:hAnsi="Segoe UI"/><w:color w:val="64748B"/><w:sz w:val="17"/></w:rPr>
      <w:fldChar w:fldCharType="begin"/>
    </w:r>
    <w:r>
      <w:rPr><w:rFonts w:ascii="Segoe UI" w:hAnsi="Segoe UI"/><w:color w:val="64748B"/><w:sz w:val="17"/></w:rPr>
      <w:instrText xml:space="preserve"> PAGE </w:instrText>
    </w:r>
    <w:r>
      <w:rPr><w:rFonts w:ascii="Segoe UI" w:hAnsi="Segoe UI"/><w:color w:val="64748B"/><w:sz w:val="17"/></w:rPr>
      <w:fldChar w:fldCharType="separate"/>
    </w:r>
    <w:r>
      <w:rPr><w:rFonts w:ascii="Segoe UI" w:hAnsi="Segoe UI"/><w:color w:val="64748B"/><w:sz w:val="17"/></w:rPr>
      <w:fldChar w:fldCharType="end"/>
    </w:r>
  </w:p>
</w:ftr>)").arg(buildRunXml(QStringLiteral("Page "), 17, QStringLiteral("64748B"), false));

    QString body;
    body.reserve(16384);
    constexpr double kPrintableTwips = 6.9 * 1440.0;
    static const QRegularExpression reWideGap(QStringLiteral(R"(\s{4,})"));

    for (int docIdx = 0; docIdx < totalDocs; ++docIdx) {
        if (docIdx > 0) {
            body += QStringLiteral("<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>");
        }

        const QJsonObject item = documents[docIdx].toObject();
        const QString imgPath = item.value(QStringLiteral("image_path")).toString(
            QStringLiteral("Photo_%1").arg(docIdx + 1));
        const QString fileName = QFileInfo(imgPath).fileName();
        const QJsonObject stats = item.value(QStringLiteral("stats")).toObject();
        const QJsonArray paras = item.value(QStringLiteral("paragraphs")).toArray();
        const int paraCount = stats.value(QStringLiteral("paragraphs")).toInt(paras.size());
        const double avgConf = stats.value(QStringLiteral("avg_confidence")).toDouble();

        if (totalDocs > 1) {
            const QString metaTxt = (avgConf > 0.0)
                ? QStringLiteral("%1 para · %2% conf").arg(paraCount).arg(qRound(avgConf * 100.0))
                : QStringLiteral("%1 para").arg(paraCount);

            body += QStringLiteral(R"(
<w:tbl>
  <w:tblPr>
    <w:jc w:val="center"/>
    <w:tblW w:w="9936" w:type="dxa"/>
    <w:tblBorders>
      <w:top w:val="single" w:sz="4" w:space="0" w:color="CBD5E1"/>
      <w:left w:val="single" w:sz="4" w:space="0" w:color="CBD5E1"/>
      <w:bottom w:val="single" w:sz="4" w:space="0" w:color="CBD5E1"/>
      <w:right w:val="single" w:sz="4" w:space="0" w:color="CBD5E1"/>
      <w:insideH w:val="none"/><w:insideV w:val="none"/>
    </w:tblBorders>
  </w:tblPr>
  <w:tblGrid><w:gridCol w:w="7056"/><w:gridCol w:w="2880"/></w:tblGrid>
  <w:tr>
    <w:tc>
      <w:tcPr>
        <w:tcW w:w="7056" w:type="dxa"/>
        <w:shd w:val="clear" w:color="auto" w:fill="F1F5F9"/>
        <w:tcMar><w:top w:w="85" w:type="dxa"/><w:bottom w:w="85" w:type="dxa"/><w:left w:w="130" w:type="dxa"/><w:right w:w="80" w:type="dxa"/></w:tcMar>
      </w:tcPr>
      <w:p>
        <w:pPr><w:pStyle w:val="Heading2"/><w:keepNext/><w:spacing w:before="0" w:after="0"/></w:pPr>
        %1%2
      </w:p>
    </w:tc>
    <w:tc>
      <w:tcPr>
        <w:tcW w:w="2880" w:type="dxa"/>
        <w:shd w:val="clear" w:color="auto" w:fill="F1F5F9"/>
        <w:tcMar><w:top w:w="85" w:type="dxa"/><w:bottom w:w="85" w:type="dxa"/><w:left w:w="80" w:type="dxa"/><w:right w:w="130" w:type="dxa"/></w:tcMar>
      </w:tcPr>
      <w:p>
        <w:pPr><w:jc w:val="right"/><w:spacing w:before="20" w:after="0"/></w:pPr>
        %3
      </w:p>
    </w:tc>
  </w:tr>
</w:tbl>
<w:p><w:pPr><w:spacing w:before="0" w:after="120"/></w:pPr></w:p>)")
                .arg(buildRunXml(QStringLiteral("Photo %1 of %2  —  ").arg(docIdx + 1).arg(totalDocs),
                                 21, QStringLiteral("1D4ED8"), true),
                     buildRunXml(fileName, 21, QStringLiteral("0F172A"), true),
                     buildRunXml(metaTxt, 17, QStringLiteral("475569"), false));
        }

        if (paras.isEmpty()) {
            body += QStringLiteral("<w:p>%1</w:p>")
                        .arg(buildRunXml(QStringLiteral("No readable text detected in this photo."),
                                         21, QStringLiteral("64748B"), false, true));
            continue;
        }

        for (int pIdx = 0; pIdx < paras.size(); ++pIdx) {
            const QJsonObject pObj = paras[pIdx].toObject();
            const QJsonArray lines = pObj.value(QStringLiteral("lines")).toArray();
            if (lines.isEmpty()) continue;

            const QString align = wordAlignVal(pObj.value(QStringLiteral("alignment")).toString(QStringLiteral("left")));
            const double leftPct = pObj.value(QStringLiteral("left_indent_pct")).toDouble();
            const double flPct = pObj.value(QStringLiteral("first_line_indent_pct")).toDouble();
            const double spaceRatio = pObj.value(QStringLiteral("space_before_ratio")).toDouble(0.5);
            const QString role = pObj.value(QStringLiteral("role")).toString(QStringLiteral("body"));

            const int beforeTwips = (pIdx == 0) ? 0
                : static_cast<int>(std::llround(qBound(4.0, spaceRatio * 6.5, 18.0) * 20.0));
            const int afterTwips = 100;

            QString pPr = QStringLiteral("<w:pPr><w:jc w:val=\"%1\"/>").arg(align);
            if (leftPct >= 2.0 || flPct >= 2.0) {
                const int leftTwips = (leftPct >= 2.0)
                    ? static_cast<int>(std::llround(qMin(2.4 * 1440.0, (leftPct / 100.0) * kPrintableTwips)))
                    : 0;
                const int flTwips = (flPct >= 2.0)
                    ? static_cast<int>(std::llround(qMin(1.2 * 1440.0, (flPct / 100.0) * kPrintableTwips)))
                    : 0;
                pPr += QStringLiteral("<w:ind");
                if (leftTwips > 0) pPr += QStringLiteral(" w:left=\"%1\"").arg(leftTwips);
                if (flTwips > 0) pPr += QStringLiteral(" w:firstLine=\"%1\"").arg(flTwips);
                pPr += QStringLiteral("/>");
            }
            pPr += QStringLiteral("<w:spacing w:before=\"%1\" w:after=\"%2\" w:line=\"293\" w:lineRule=\"auto\"/>")
                       .arg(beforeTwips).arg(afterTwips);
            pPr += QStringLiteral("</w:pPr>");

            int halfPts = 21;
            QString colorHex = QStringLiteral("0F172A");
            bool bold = false;
            if (role == QStringLiteral("heading1")) {
                halfPts = 30; bold = true; colorHex = QStringLiteral("0F172A");
            } else if (role == QStringLiteral("heading2")) {
                halfPts = 25; bold = true; colorHex = QStringLiteral("1E293B");
            } else if (role == QStringLiteral("small")) {
                halfPts = 19; bold = false; colorHex = QStringLiteral("475569");
            }

            QString runs;
            for (int lIdx = 0; lIdx < lines.size(); ++lIdx) {
                const QString lineText = lines[lIdx].toObject().value(QStringLiteral("text")).toString();
                const QStringList parts = lineText.split(reWideGap);
                for (int pi = 0; pi < parts.size(); ++pi) {
                    if (pi > 0) runs += QStringLiteral("<w:r><w:tab/></w:r>");
                    runs += buildRunXml(parts[pi], halfPts, colorHex, bold);
                }
                if (lIdx < lines.size() - 1) runs += QStringLiteral("<w:r><w:br/></w:r>");
            }
            body += QStringLiteral("<w:p>%1%2</w:p>").arg(pPr, runs);
        }
    }

    const QString documentXml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
            xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">
  <w:body>
    %1
    <w:sectPr>
      <w:headerReference w:type="default" r:id="rId2"/>
      <w:footerReference w:type="default" r:id="rId3"/>
      <w:pgSz w:w="12240" w:h="15840"/>
      <w:pgMar w:top="1080" w:right="1152" w:bottom="1080" w:left="1152" w:header="540" w:footer="540" w:gutter="0"/>
    </w:sectPr>
  </w:body>
</w:document>)").arg(body);

    const QVector<ZipEntry> entries = {
        {QByteArray("[Content_Types].xml"), contentTypesXml.toUtf8()},
        {QByteArray("_rels/.rels"), rootRelsXml.toUtf8()},
        {QByteArray("word/_rels/document.xml.rels"), docRelsXml.toUtf8()},
        {QByteArray("word/styles.xml"), stylesXml.toUtf8()},
        {QByteArray("word/header1.xml"), headerXml.toUtf8()},
        {QByteArray("word/footer1.xml"), footerXml.toUtf8()},
        {QByteArray("word/document.xml"), documentXml.toUtf8()},
    };
    return writeStoredZip(outputPath, entries, errorOut);
}

bool writeTextFile(const QString& outputPath, const QString& content, QString* errorOut) {
    QFile f(outputPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to write file: %1").arg(outputPath);
        return false;
    }
    const QByteArray bytes = content.toUtf8();
    if (f.write(bytes) != bytes.size()) {
        if (errorOut) *errorOut = QStringLiteral("Incomplete write to: %1").arg(outputPath);
        return false;
    }
    f.close();
    return true;
}

bool exportToHtml(const QJsonArray& documents, const QString& outputPath, QString* errorOut) {
    QStringList sections;
    const int total = documents.size();
    for (int i = 0; i < total; ++i) {
        const QJsonObject item = documents[i].toObject();
        const QString name = QFileInfo(item.value(QStringLiteral("image_path")).toString(
            QStringLiteral("Document %1").arg(i + 1))).fileName().toHtmlEscaped();
        const QString body = item.value(QStringLiteral("html")).toString();
        sections << QStringLiteral(
            "<article class=\"page-sheet\">\n"
            "  <header class=\"page-meta\">Photo %1 of %2 &middot; %3</header>\n"
            "  <div class=\"page-content\">%4</div>\n"
            "</article>").arg(i + 1).arg(total).arg(name, body);
    }

    const QString fullHtml = QStringLiteral(R"(<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8" />
  <title>Marrow Export</title>
  <style>
    body {
      margin: 0;
      padding: 32px;
      background: #F7F8F4;
      font-family: "Inter", "Segoe UI", -apple-system, BlinkMacSystemFont, sans-serif;
      color: #1D1D1D;
    }
    .page-sheet {
      max-width: 820px;
      margin: 0 auto 28px auto;
      background: #FFFFFF;
      border: 1px solid #E2E5DC;
      border-radius: 8px;
      padding: 36px 48px;
      box-shadow: 0 1px 3px rgba(29, 29, 29, 0.06);
    }
    .page-meta {
      font-size: 11px;
      font-weight: 700;
      letter-spacing: 0.05em;
      text-transform: uppercase;
      color: #1D1D1D;
      background: #C1FF72;
      border: 1px solid #7ED957;
      border-radius: 6px;
      padding: 8px 12px;
      margin-bottom: 20px;
    }
    @media print {
      body { background: #FFFFFF; padding: 0; }
      .page-sheet { box-shadow: none; border: none; page-break-after: always; }
    }
  </style>
</head>
<body>
%1
</body>
</html>
)").arg(sections.join(QChar('\n')));

    return writeTextFile(outputPath, fullHtml, errorOut);
}

bool exportToMarkdown(const QJsonArray& documents, const QString& outputPath, QString* errorOut) {
    QStringList parts;
    const int total = documents.size();
    for (int i = 0; i < total; ++i) {
        const QJsonObject item = documents[i].toObject();
        const QString rawPath = item.value(QStringLiteral("image_path")).toString(
            QStringLiteral("Document %1").arg(i + 1));
        const QString name = rawPath.contains(QStringLiteral(" · Page "))
            ? rawPath
            : QFileInfo(rawPath).fileName();
        const QString kind = item.value(QStringLiteral("source_kind")).toString();
        const QString label = (kind == QStringLiteral("pdf")) ? QStringLiteral("Page")
                            : (kind == QStringLiteral("word")) ? QStringLiteral("Document")
                            : QStringLiteral("Photo");
        const QString md = item.value(QStringLiteral("markdown")).toString().trimmed();
        if (total > 1) {
            parts << QStringLiteral("<!-- %1 %2 of %3: %4 -->\n\n%5").arg(label).arg(i + 1).arg(total).arg(name, md);
        } else {
            parts << md;
        }
    }
    return writeTextFile(outputPath, parts.join(QStringLiteral("\n\n---\n\n")), errorOut);
}

bool exportToText(const QJsonArray& documents, const QString& outputPath, QString* errorOut) {
    QStringList parts;
    const int total = documents.size();
    for (int i = 0; i < total; ++i) {
        const QJsonObject item = documents[i].toObject();
        const QString rawPath = item.value(QStringLiteral("image_path")).toString(
            QStringLiteral("Document %1").arg(i + 1));
        const QString name = rawPath.contains(QStringLiteral(" · Page "))
            ? rawPath
            : QFileInfo(rawPath).fileName();
        const QString kind = item.value(QStringLiteral("source_kind")).toString();
        const QString label = (kind == QStringLiteral("pdf")) ? QStringLiteral("Page")
                            : (kind == QStringLiteral("word")) ? QStringLiteral("Document")
                            : QStringLiteral("Photo");
        const QString txt = item.value(QStringLiteral("plain_text")).toString().trimmed();
        if (total > 1) {
            parts << QStringLiteral("=== %1 %2 of %3: %4 ===\n\n%5").arg(label).arg(i + 1).arg(total).arg(name, txt);
        } else {
            parts << txt;
        }
    }
    return writeTextFile(outputPath, parts.join(QStringLiteral("\n\n\n")), errorOut);
}

} // namespace

bool exportDocuments(const QJsonArray& documents,
                     const QString& format,
                     const QString& outputPath,
                     QString* errorOut) {
    const QString fmt = format.toLower().trimmed();
    if (fmt == QStringLiteral("docx")) return exportToDocx(documents, outputPath, errorOut);
    if (fmt == QStringLiteral("html")) return exportToHtml(documents, outputPath, errorOut);
    if (fmt == QStringLiteral("md") || fmt == QStringLiteral("markdown")) return exportToMarkdown(documents, outputPath, errorOut);
    if (fmt == QStringLiteral("txt")) return exportToText(documents, outputPath, errorOut);
    if (errorOut) *errorOut = QStringLiteral("Unsupported export format: %1").arg(format);
    return false;
}

} // namespace DocumentExporter
