#include "MainWindow.h"
#include "CursorFieldWidget.h"
#include "Icons.h"
#include "ImageInspector.h"
#include "OcrBridge.h"
#include "PdfRenderer.h"
#include "Theme.h"
#include "TokenEstimator.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace {

const QStringList kImageExtensions = {
    "png", "jpg", "jpeg", "webp", "bmp", "tif", "tiff"
};
const QStringList kPdfExtensions = { "pdf" };
const QStringList kWordExtensions = { "docx", "doc", "rtf" };

bool isSupportedImageFile(const QString& path) {
    return kImageExtensions.contains(QFileInfo(path).suffix().toLower());
}

bool isSupportedPdfFile(const QString& path) {
    return kPdfExtensions.contains(QFileInfo(path).suffix().toLower());
}

bool isSupportedWordFile(const QString& path) {
    return kWordExtensions.contains(QFileInfo(path).suffix().toLower());
}

bool matchesModeFile(AppMode mode, const QString& path) {
    if (mode == AppMode::PdfToMd) return isSupportedPdfFile(path);
    if (mode == AppMode::WordToMd) return isSupportedWordFile(path);
    return isSupportedImageFile(path);
}

QString formatFileSize(qint64 bytes) {
    if (bytes >= 1024 * 1024) {
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    }
    if (bytes >= 1024) {
        return QStringLiteral("%1 KB").arg(qMax<qint64>(1, bytes / 1024));
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QPixmap makeRoundedThumbnail(const QString& filePath, int size = 40) {
    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull()) {
        QPixmap fallback(size, size);
        fallback.fill(QColor("#E2E8F0"));
        return fallback;
    }

    const qreal dpr = 2.0;
    const int px = int(size * dpr);
    QImage scaled = img.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int x = (scaled.width() - px) / 2;
    const int y = (scaled.height() - px) / 2;
    QImage cropped = scaled.copy(x, y, px, px);

    QPixmap out(px, px);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, size, size), 6, 6);
    p.setClipPath(path);
    p.drawImage(QRectF(0, 0, size, size), cropped);
    return out;
}

QPixmap makeBadgeThumbnail(const QString& topTag,
                           const QString& subTag,
                           const QColor& bg,
                           const QColor& border,
                           const QColor& fg,
                           int size = 40) {
    const qreal dpr = 2.0;
    const int px = int(size * dpr);
    QPixmap out(px, px);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(0.5, 0.5, size - 1.0, size - 1.0), 7, 7);

    QFont f1("Segoe UI", 8, QFont::Bold);
    p.setFont(f1);
    p.setPen(fg);
    p.drawText(QRectF(0, 5, size, 16), Qt::AlignCenter, topTag);

    QFont f2("Segoe UI", 7, QFont::DemiBold);
    p.setFont(f2);
    QColor subColor = fg;
    subColor.setAlpha(185);
    p.setPen(subColor);
    p.drawText(QRectF(0, 20, size, 15), Qt::AlignCenter, subTag);
    return out;
}

QImage renderWordPreviewImage(const PhotoItem& item) {
    const int w = 880;
    const int h = 1240;
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    if (!item.result.valid) {
        // Crisp queued Word document cover card
        p.fillRect(img.rect(), QColor("#FFFFFF"));
        p.setPen(QPen(QColor("#E2E5DC"), 2.0));
        p.setBrush(QColor("#F0F2EC"));
        p.drawRoundedRect(QRectF(360, 390, 160, 160), 28, 28);

        const QPixmap icon = Icons::pixmapFromSvg(Icons::wordFile(), QColor("#1D1D1D"), 78);
        p.drawPixmap(QPointF(440 - 39, 470 - 39), icon);

        QFont titleFont("Segoe UI", 22, QFont::Bold);
        p.setFont(titleFont);
        p.setPen(QColor("#1D1D1D"));
        p.drawText(QRectF(72, 580, w - 144, 60), Qt::AlignCenter | Qt::TextWordWrap, item.fileName);

        QFont metaFont("Segoe UI", 13, QFont::DemiBold);
        p.setFont(metaFont);
        p.setPen(QColor("#00768C"));
        p.drawText(QRectF(72, 650, w - 144, 34), Qt::AlignCenter,
                   QStringLiteral("Word Document · %1").arg(formatFileSize(item.fileSizeBytes)));

        QFont subFont("Segoe UI", 12);
        p.setFont(subFont);
        p.setPen(QColor("#5C6157"));
        p.drawText(QRectF(110, 706, w - 220, 80), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                   QStringLiteral("Click Convert to MD to extract clean Markdown with headings, tables, lists, "
                                  "and automatic PP-OCRv6 text recognition on embedded images."));
        return img;
    }

    // Header band on rendered document preview
    p.fillRect(QRect(0, 0, w, 54), QColor("#F7F8F4"));
    p.setPen(QPen(QColor("#E2E5DC"), 1.0));
    p.drawLine(0, 54, w, 54);

    QFont headerFont("Segoe UI", 10.5, QFont::DemiBold);
    p.setFont(headerFont);
    p.setPen(QColor("#1D1D1D"));
    p.drawText(QRect(44, 14, w - 88, 26), Qt::AlignVCenter | Qt::AlignLeft,
               QStringLiteral("WORD DOCUMENT PREVIEW  ·  %1").arg(item.fileName));

    // Render structured HTML onto the page using QTextDocument (GUI thread safe!)
    QTextDocument doc;
    doc.setDefaultFont(QFont("Segoe UI", 10));
    doc.setPageSize(QSizeF(w - 96, h - 110));
    doc.setHtml(QStringLiteral(
        "<div style=\"font-family:'Segoe UI',sans-serif;color:#1D1D1D;line-height:1.6;\">%1</div>")
        .arg(item.result.html));

    p.save();
    p.translate(48, 76);
    p.setClipRect(0, 0, w - 96, h - 108);
    doc.drawContents(&p, QRectF(0, 0, w - 96, h - 108));
    p.restore();

    return img;
}

QString wrapDocumentHtml(const QString& innerHtml) {
    return QStringLiteral(R"(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8" />
<style>
body {
    font-family: "Inter", "Segoe UI", -apple-system, BlinkMacSystemFont, sans-serif;
    color: #1D1D1D;
    margin: 0;
    padding: 0;
}
.page-divider {
    margin: 18px 0 12px 0;
    padding-bottom: 5px;
    border-bottom: 1px solid #E2E5DC;
    font-size: 10.5px;
    font-weight: 700;
    letter-spacing: 0.6px;
    text-transform: uppercase;
    color: #5C6157;
}
.empty-doc {
    color: #5C6157;
    font-size: 12.5px;
    text-align: center;
    padding: 130px 28px 20px 28px;
    line-height: 1.65;
}
.empty-title {
    color: #1D1D1D;
    font-size: 14px;
    font-weight: 700;
    margin-bottom: 8px;
}
.feature-row {
    margin-top: 16px;
}
.feature-pill {
    display: inline-block;
    background: #F0F2EC;
    color: #1D1D1D;
    border: 1px solid #E2E5DC;
    border-radius: 4px;
    padding: 2px 8px;
    margin: 0 3px;
    font-size: 10.5px;
    font-weight: 600;
}
</style>
</head>
<body>%1</body>
</html>)").arg(innerHtml);
}

// Clickable enterprise mode card for the Main Menu
class ModeCardFrame : public QFrame {
public:
    explicit ModeCardFrame(std::function<void()> onClick, QWidget* parent = nullptr)
        : QFrame(parent)
        , m_onClick(std::move(onClick)) {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && m_onClick) {
            m_onClick();
            event->accept();
            return;
        }
        QFrame::mouseReleaseEvent(event);
    }

private:
    std::function<void()> m_onClick;
};

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Marrow"));
    setWindowIcon(Icons::fromColorSvg(Icons::appLogoSvg(), 64));

    // Strict 2:1 Fixed Desktop Window (1280 x 640)
    setFixedSize(1280, 640);
    setWindowFlags(windowFlags() & ~Qt::WindowMaximizeButtonHint);
    setAcceptDrops(true);

    setStyleSheet(Theme::enterpriseStyleSheet());

    m_bridge = new OcrBridge(this);
    connect(m_bridge, &OcrBridge::statusMessage, this, &MainWindow::onEngineStatus);
    connect(m_bridge, &OcrBridge::batchStarted, this, &MainWindow::onBatchStarted);
    connect(m_bridge, &OcrBridge::itemStarted, this, &MainWindow::onItemStarted);
    connect(m_bridge, &OcrBridge::itemCompleted, this, &MainWindow::onItemCompleted);
    connect(m_bridge, &OcrBridge::itemFailed, this, &MainWindow::onItemFailed);
    connect(m_bridge, &OcrBridge::batchFinished, this, &MainWindow::onBatchFinished);
    connect(m_bridge, &OcrBridge::fatalError, this, &MainWindow::onFatalError);
    connect(m_bridge, &OcrBridge::exportSucceeded, this, &MainWindow::onExportSucceeded);
    connect(m_bridge, &OcrBridge::exportFailed, this, &MainWindow::onExportFailed);

    buildUi();
    updateActionStates();
    setStatus(QStringLiteral("Ready · Select a converter or drop any file into the window"), "#52BE23");
}

void MainWindow::buildUi() {
    auto* root = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_rootStack = new QStackedWidget(root);
    m_rootStack->addWidget(buildHomePage());   // Index 0: Main Menu Landing Hub
    m_rootStack->addWidget(buildEditorPage()); // Index 1: 3-Column Editor Workspace
    m_rootStack->setCurrentIndex(0);
    if (m_cursorField) m_cursorField->setActive(true);

    rootLayout->addWidget(m_rootStack, 1);
    rootLayout->addWidget(buildStatusBar());

    setCentralWidget(root);
}

QWidget* MainWindow::buildHomePage() {
    auto* page = new QWidget(this);
    page->setObjectName("HomePage");

    auto* splitLayout = new QHBoxLayout(page);
    splitLayout->setContentsMargins(0, 0, 0, 0);
    splitLayout->setSpacing(0);

    // =========================================================================
    // LEFT PANE (488px): Architectural Editorial Brand & Token Footprint Spec
    // =========================================================================
    auto* leftPane = new QFrame(page);
    leftPane->setObjectName("HomeLeftPane");
    leftPane->setFixedWidth(488);

    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(44, 36, 44, 32);
    leftLayout->setSpacing(0);

    // Quiet brand header (Marrow mark with generous clear space >= 1/8 tile width)
    auto* brandRow = new QHBoxLayout();
    brandRow->setSpacing(11);

    auto* logoIcon = new QLabel(leftPane);
    logoIcon->setFixedSize(30, 30);
    logoIcon->setPixmap(Icons::colorPixmapFromSvg(Icons::appLogoSvg(), 30));
    brandRow->addWidget(logoIcon, 0, Qt::AlignVCenter);

    auto* brandTitle = new QLabel(QStringLiteral("Marrow"), leftPane);
    brandTitle->setObjectName("BrandTitle");
    brandRow->addWidget(brandTitle, 0, Qt::AlignVCenter);

    auto* verTag = new QLabel(QStringLiteral("v2.0"), leftPane);
    verTag->setObjectName("VersionTag");
    brandRow->addWidget(verTag, 0, Qt::AlignVCenter);
    brandRow->addStretch(1);
    leftLayout->addLayout(brandRow);

    leftLayout->addSpacing(44);

    // Tight, left-aligned headline (no centered SaaS marketing fluff)
    auto* headline = new QLabel(QStringLiteral("Reduce your LLM\ntoken costs."), leftPane);
    headline->setObjectName("HeroTitle");
    headline->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    leftLayout->addWidget(headline);

    leftLayout->addSpacing(14);

    auto* subtitle = new QLabel(
        QStringLiteral("Turn heavy photos, PDFs, and Word files into clean, structured Markdown locally before prompting your LLM."),
        leftPane);
    subtitle->setObjectName("HeroSubtitle");
    subtitle->setWordWrap(true);
    subtitle->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    leftLayout->addWidget(subtitle);

    leftLayout->addSpacing(32);

    // Tactile Token Footprint Comparison Card
    auto* specCard = new QFrame(leftPane);
    specCard->setObjectName("TokenSpecCard");
    auto* specLayout = new QVBoxLayout(specCard);
    specLayout->setContentsMargins(18, 16, 18, 16);
    specLayout->setSpacing(11);

    auto* specHeader = new QLabel(QStringLiteral("TYPICAL INPUT FOOTPRINT  ·  PER PAGE"), specCard);
    specHeader->setObjectName("SpecHeader");
    specLayout->addWidget(specHeader);

    auto addFootprintRow = [&](const QString& label,
                               const QString& value,
                               int barWidthPx,
                               bool accent) {
        auto* rowWrap = new QVBoxLayout();
        rowWrap->setContentsMargins(0, 0, 0, 0);
        rowWrap->setSpacing(5);

        auto* top = new QHBoxLayout();
        top->setContentsMargins(0, 0, 0, 0);
        auto* lbl = new QLabel(label, specCard);
        lbl->setObjectName(accent ? "SpecRowLabelAccent" : "SpecRowLabel");
        top->addWidget(lbl);
        top->addStretch(1);
        auto* val = new QLabel(value, specCard);
        val->setObjectName(accent ? "SpecMonoBadge" : "SpecMonoVal");
        top->addWidget(val);
        rowWrap->addLayout(top);

        auto* track = new QFrame(specCard);
        track->setFixedHeight(6);
        track->setStyleSheet("background-color: #E2E5DC; border-radius: 3px; border: none;");
        auto* tl = new QHBoxLayout(track);
        tl->setContentsMargins(0, 0, 0, 0);
        tl->setSpacing(0);
        auto* fill = new QFrame(track);
        fill->setFixedSize(barWidthPx, 6);
        fill->setStyleSheet(accent
            ? "background-color: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #0097B2, stop:0.55 #7ED957, stop:1 #52BE23); border-radius: 3px; border: none;"
            : "background-color: #BFC5B8; border-radius: 3px; border: none;");
        tl->addWidget(fill, 0, Qt::AlignLeft);
        tl->addStretch(1);
        rowWrap->addWidget(track);

        specLayout->addLayout(rowWrap);
    };

    addFootprintRow(QStringLiteral("Raw Word (.docx XML)"), QStringLiteral("~2,400 tok"), 362, false);
    addFootprintRow(QStringLiteral("Raw Photo / PDF Page"), QStringLiteral("~1,105 tok"), 172, false);
    addFootprintRow(QStringLiteral("Clean Markdown Output"), QStringLiteral("~260 tok · -78%"), 46, true);

    leftLayout->addWidget(specCard);
    leftLayout->addStretch(1);

    // Quiet bottom technical spec line
    auto* footerLine = new QHBoxLayout();
    footerLine->setSpacing(7);
    auto* localDot = new QLabel(leftPane);
    localDot->setFixedSize(8, 8);
    localDot->setStyleSheet("background-color: #52BE23; border-radius: 4px;");
    footerLine->addWidget(localDot, 0, Qt::AlignVCenter);

    auto* specFooter = new QLabel(QStringLiteral("PP-OCRv6 Medium · 50+ languages · 100% offline"), leftPane);
    specFooter->setObjectName("SpecFooter");
    footerLine->addWidget(specFooter, 0, Qt::AlignVCenter);
    footerLine->addStretch(1);
    leftLayout->addLayout(footerLine);

    splitLayout->addWidget(leftPane);

    // =========================================================================
    // RIGHT PANE (792px): Tactile Native Workflow Selector + Quick Drop Strip
    // =========================================================================
    auto* rightPane = new QWidget(page);
    rightPane->setObjectName("HomeRightPane");

    auto* rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(52, 44, 52, 34);
    rightLayout->setSpacing(0);

    auto* sectionRow = new QHBoxLayout();
    auto* secLbl = new QLabel(QStringLiteral("CHOOSE A CONVERTER"), rightPane);
    secLbl->setObjectName("WorkflowSectionLabel");
    sectionRow->addWidget(secLbl);
    sectionRow->addStretch(1);
    auto* shortcutHint = new QLabel(QStringLiteral("Press 1–3 or click to open"), rightPane);
    shortcutHint->setStyleSheet("color: #6D7268; font-size: 11px; font-weight: 500;");
    sectionRow->addWidget(shortcutHint);
    rightLayout->addLayout(sectionRow);

    rightLayout->addSpacing(14);

    auto buildWorkflowRow = [&](AppMode mode,
                                const QString& iconSvg,
                                const QString& titleText,
                                const QString& formatsText,
                                const QString& descText,
                                const QString& keyNum) -> QFrame* {
        auto* row = new ModeCardFrame([this, mode]() { openMode(mode); }, rightPane);
        row->setObjectName("WorkflowRow");
        row->setFixedHeight(104);

        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(20, 0, 20, 0);
        rl->setSpacing(18);

        // Monochrome tactile icon well
        auto* iconWell = new QLabel(row);
        iconWell->setObjectName("RowIconWell");
        iconWell->setFixedSize(46, 46);
        iconWell->setAlignment(Qt::AlignCenter);
        iconWell->setPixmap(Icons::pixmapFromSvg(iconSvg, QColor("#1D1D1D"), 21));
        rl->addWidget(iconWell, 0, Qt::AlignVCenter);

        // Title + inline format spec + crisp tight description lockup
        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(4);
        textCol->addStretch(1);

        auto* titleLine = new QHBoxLayout();
        titleLine->setContentsMargins(0, 0, 0, 0);
        titleLine->setSpacing(10);

        auto* tLbl = new QLabel(titleText, row);
        tLbl->setObjectName("RowTitle");
        titleLine->addWidget(tLbl, 0, Qt::AlignVCenter);

        auto* fLbl = new QLabel(formatsText, row);
        fLbl->setObjectName("RowFormats");
        titleLine->addWidget(fLbl, 0, Qt::AlignVCenter);
        titleLine->addStretch(1);
        textCol->addLayout(titleLine);

        auto* dLbl = new QLabel(descText, row);
        dLbl->setObjectName("RowDesc");
        dLbl->setWordWrap(true);
        textCol->addWidget(dLbl);
        textCol->addStretch(1);

        rl->addLayout(textCol, 1);

        // Keyboard shortcut keycap + quiet arrow
        auto* keycap = new QLabel(keyNum, row);
        keycap->setObjectName("Keycap");
        keycap->setFixedSize(24, 24);
        keycap->setAlignment(Qt::AlignCenter);
        rl->addWidget(keycap, 0, Qt::AlignVCenter);

        auto* arrow = new QLabel(row);
        arrow->setFixedSize(16, 16);
        arrow->setPixmap(Icons::pixmapFromSvg(Icons::arrowRight(), QColor("#6D7268"), 15));
        rl->addWidget(arrow, 0, Qt::AlignVCenter);

        return row;
    };

    rightLayout->addWidget(buildWorkflowRow(
        AppMode::PhotoToText,
        Icons::imagePlus(),
        QStringLiteral("Photo to Text / MD"),
        QStringLiteral("PNG · JPG · WEBP · TIFF"),
        QStringLiteral("Extract formatted text and lean Markdown from photos, scans, and screenshots with layout preservation."),
        QStringLiteral("1")));

    rightLayout->addSpacing(12);

    rightLayout->addWidget(buildWorkflowRow(
        AppMode::PdfToMd,
        Icons::pdfFile(),
        QStringLiteral("PDF to MD"),
        QStringLiteral("MULTI-PAGE PDF"),
        QStringLiteral("Render every PDF page natively and extract clean, LLM-ready Markdown with PP-OCRv6."),
        QStringLiteral("2")));

    rightLayout->addSpacing(12);

    rightLayout->addWidget(buildWorkflowRow(
        AppMode::WordToMd,
        Icons::wordFile(),
        QStringLiteral("Word to MD"),
        QStringLiteral("DOCX · DOC · RTF"),
        QStringLiteral("Convert headings, lists, links, and GFM tables — plus automatic PP-OCRv6 OCR on embedded images."),
        QStringLiteral("3")));

    rightLayout->addSpacing(22);

    // Quick unified Drop / Browse strip
    auto* dropStrip = new ModeCardFrame([this]() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this,
            QStringLiteral("Open Photos, PDFs, or Word Documents"),
            QString(),
            QStringLiteral("All Supported (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff *.pdf *.docx *.doc *.rtf);;"
                           "Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff);;"
                           "PDF Documents (*.pdf);;"
                           "Word Documents (*.docx *.doc *.rtf)"));
        if (files.isEmpty()) return;
        AppMode detected = AppMode::PhotoToText;
        for (const QString& f : files) {
            if (isSupportedPdfFile(f)) { detected = AppMode::PdfToMd; break; }
            if (isSupportedWordFile(f)) { detected = AppMode::WordToMd; break; }
            if (isSupportedImageFile(f)) { detected = AppMode::PhotoToText; break; }
        }
        openMode(detected);
        addPathsToQueue(files);
    }, rightPane);
    dropStrip->setObjectName("HomeDropStrip");
    dropStrip->setFixedHeight(86);

    auto* dl = new QHBoxLayout(dropStrip);
    dl->setContentsMargins(22, 0, 22, 0);
    dl->setSpacing(14);

    auto* dropIcon = new QLabel(dropStrip);
    dropIcon->setFixedSize(36, 36);
    dropIcon->setAlignment(Qt::AlignCenter);
    dropIcon->setStyleSheet("background-color: #F0F2EC; border-radius: 8px; border: none;");
    dropIcon->setPixmap(Icons::pixmapFromSvg(Icons::uploadCloud(), QColor("#1D1D1D"), 18));
    dl->addWidget(dropIcon, 0, Qt::AlignVCenter);

    auto* dropTextCol = new QVBoxLayout();
    dropTextCol->setContentsMargins(0, 0, 0, 0);
    dropTextCol->setSpacing(3);
    dropTextCol->addStretch(1);
    auto* dropTitle = new QLabel(QStringLiteral("Drop any file here, or click to browse"), dropStrip);
    dropTitle->setStyleSheet("color: #1D1D1D; font-size: 12.5px; font-weight: 600; border: none;");
    dropTextCol->addWidget(dropTitle);
    auto* dropSub = new QLabel(QStringLiteral("Automatically routes images, PDFs, and Word files to the right workflow"), dropStrip);
    dropSub->setStyleSheet("color: #5C6157; font-size: 11px; border: none;");
    dropTextCol->addWidget(dropSub);
    dropTextCol->addStretch(1);
    dl->addLayout(dropTextCol, 1);

    rightLayout->addWidget(dropStrip);
    rightLayout->addStretch(1);

    splitLayout->addWidget(rightPane, 1);

    // Marrow theme-colored fluid cursor trail overlay (sits above all layers, click-through)
    m_cursorField = new CursorFieldWidget(page);
    m_cursorField->setGeometry(0, 0, 1280, 612);
    m_cursorField->raise();
    m_cursorField->setActive(true);

    return page;
}

QWidget* MainWindow::buildEditorPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    layout->addWidget(buildTopBar());

    // 3-Column Enterprise Workspace (1280 = 248 + 496 + 536)
    auto* workspace = new QWidget(page);
    auto* wsLayout = new QHBoxLayout(workspace);
    wsLayout->setContentsMargins(0, 0, 0, 0);
    wsLayout->setSpacing(0);

    QFrame* queuePanel = buildQueuePanel();
    queuePanel->setFixedWidth(248);

    QFrame* inspectorPanel = buildInspectorPanel();
    inspectorPanel->setFixedWidth(496);

    QFrame* outputPanel = buildOutputPanel();
    outputPanel->setFixedWidth(536);

    wsLayout->addWidget(queuePanel);
    wsLayout->addWidget(inspectorPanel);
    wsLayout->addWidget(outputPanel);

    layout->addWidget(workspace, 1);
    return page;
}

QFrame* MainWindow::buildTopBar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("TopBar");
    bar->setFixedHeight(56);

    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(14, 0, 16, 0);
    layout->setSpacing(9);

    // Back to Main Menu button
    m_btnBackMenu = new QPushButton(QStringLiteral("Menu"), bar);
    m_btnBackMenu->setObjectName("BackMenuButton");
    m_btnBackMenu->setIcon(Icons::fromSvg(Icons::arrowLeft(), QColor("#1D1D1D"), 14));
    m_btnBackMenu->setFixedHeight(32);
    m_btnBackMenu->setToolTip(QStringLiteral("Return to Main Menu"));
    m_btnBackMenu->setCursor(Qt::PointingHandCursor);
    connect(m_btnBackMenu, &QPushButton::clicked, this, &MainWindow::returnToMainMenu);
    layout->addWidget(m_btnBackMenu, 0, Qt::AlignVCenter);

    auto* leftDiv = new QFrame(bar);
    leftDiv->setFixedSize(1, 22);
    leftDiv->setStyleSheet("background-color: #E2E5DC;");
    layout->addWidget(leftDiv, 0, Qt::AlignVCenter);

    // Official Marrow App Tile (28x28)
    auto* logoIcon = new QLabel(bar);
    logoIcon->setFixedSize(28, 28);
    logoIcon->setPixmap(Icons::colorPixmapFromSvg(Icons::appLogoSvg(), 28));
    layout->addWidget(logoIcon, 0, Qt::AlignVCenter);

    auto* title = new QLabel(QStringLiteral("Marrow"), bar);
    title->setObjectName("BrandTitle");
    layout->addWidget(title, 0, Qt::AlignVCenter);

    m_modeBadge = new QLabel(QStringLiteral("PHOTO → TEXT / MD"), bar);
    m_modeBadge->setObjectName("EnterpriseBadge");
    m_modeBadge->setFixedHeight(20);
    m_modeBadge->setAlignment(Qt::AlignCenter);
    m_modeBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    layout->addWidget(m_modeBadge, 0, Qt::AlignVCenter);

    layout->addStretch(1);

    // Secondary batch buttons
    m_btnAddPhotos = new QPushButton(QStringLiteral("Add Photos"), bar);
    m_btnAddPhotos->setIcon(Icons::fromSvg(Icons::imagePlus(), QColor("#1D1D1D"), 15));
    m_btnAddPhotos->setFixedHeight(32);
    m_btnAddPhotos->setCursor(Qt::PointingHandCursor);
    connect(m_btnAddPhotos, &QPushButton::clicked, this, &MainWindow::onAddFiles);
    layout->addWidget(m_btnAddPhotos, 0, Qt::AlignVCenter);

    m_btnAddFolder = new QPushButton(QStringLiteral("Add Folder"), bar);
    m_btnAddFolder->setIcon(Icons::fromSvg(Icons::folderOpen(), QColor("#1D1D1D"), 15));
    m_btnAddFolder->setFixedHeight(32);
    m_btnAddFolder->setCursor(Qt::PointingHandCursor);
    connect(m_btnAddFolder, &QPushButton::clicked, this, &MainWindow::onAddFolder);
    layout->addWidget(m_btnAddFolder, 0, Qt::AlignVCenter);

    m_btnClear = new QPushButton(QStringLiteral("Clear"), bar);
    m_btnClear->setIcon(Icons::fromSvg(Icons::trashIcon(), QColor("#5C6157"), 14));
    m_btnClear->setFixedHeight(32);
    m_btnClear->setCursor(Qt::PointingHandCursor);
    connect(m_btnClear, &QPushButton::clicked, this, &MainWindow::onClearQueue);
    layout->addWidget(m_btnClear, 0, Qt::AlignVCenter);

    // Subtle vertical divider
    auto* divider = new QFrame(bar);
    divider->setFixedSize(1, 22);
    divider->setStyleSheet("background-color: #E2E5DC;");
    layout->addWidget(divider, 0, Qt::AlignVCenter);

    // Primary CTA: Marrow Ink (#1D1D1D) on Lime (#C1FF72) — 14.3:1 AAA
    m_btnExtract = new QPushButton(QStringLiteral("Extract Text"), bar);
    m_btnExtract->setObjectName("PrimaryButton");
    m_btnExtract->setIcon(Icons::fromSvg(Icons::scanText(), QColor("#1D1D1D"), 15));
    m_btnExtract->setFixedHeight(32);
    m_btnExtract->setCursor(Qt::PointingHandCursor);
    connect(m_btnExtract, &QPushButton::clicked, this, &MainWindow::onExtractClicked);
    layout->addWidget(m_btnExtract, 0, Qt::AlignVCenter);

    // Export dropdown
    m_btnExport = new QPushButton(QStringLiteral("Export  ▾"), bar);
    m_btnExport->setObjectName("ExportButton");
    m_btnExport->setIcon(Icons::fromSvg(Icons::download(), QColor("#1D1D1D"), 15));
    m_btnExport->setFixedHeight(32);
    m_btnExport->setCursor(Qt::PointingHandCursor);

    m_exportMenu = new QMenu(this);
    rebuildExportMenu();
    m_btnExport->setMenu(m_exportMenu);
    layout->addWidget(m_btnExport, 0, Qt::AlignVCenter);

    return bar;
}

void MainWindow::rebuildExportMenu() {
    if (!m_exportMenu) return;
    m_exportMenu->clear();

    if (m_mode == AppMode::PdfToMd || m_mode == AppMode::WordToMd) {
        m_exportMenu->addAction(QStringLiteral("Markdown (.md) — All Combined (LLM-Ready)"),
                                this, [this]() { onExportFormat("md", 1); });
        m_exportMenu->addAction(QStringLiteral("Markdown (.md) — Current Item"),
                                this, [this]() { onExportFormat("md", 0); });
        m_exportMenu->addSeparator();
        m_exportMenu->addAction(QStringLiteral("Word Document (.docx) — All Combined"),
                                this, [this]() { onExportFormat("docx", 1); });
        m_exportMenu->addAction(QStringLiteral("Formatted HTML (.html)"),
                                this, [this]() { onExportFormat("html", -1); });
        m_exportMenu->addAction(QStringLiteral("Formatted Plain Text (.txt)"),
                                this, [this]() { onExportFormat("txt", -1); });
    } else {
        m_exportMenu->addAction(QStringLiteral("Markdown (.md) — LLM-Ready"),
                                this, [this]() { onExportFormat("md", -1); });
        m_exportMenu->addSeparator();
        m_exportMenu->addAction(QStringLiteral("Word Document (.docx) — All Photos (Organized)"),
                                this, [this]() { onExportFormat("docx", 1); });
        m_exportMenu->addAction(QStringLiteral("Word Document (.docx) — Current Photo"),
                                this, [this]() { onExportFormat("docx", 0); });
        m_exportMenu->addSeparator();
        m_exportMenu->addAction(QStringLiteral("Formatted HTML (.html)"),
                                this, [this]() { onExportFormat("html", -1); });
        m_exportMenu->addAction(QStringLiteral("Formatted Plain Text (.txt)"),
                                this, [this]() { onExportFormat("txt", -1); });
    }
}

QFrame* MainWindow::buildQueuePanel() {
    auto* panel = new QFrame(this);
    panel->setObjectName("QueuePanel");

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Sub-header
    auto* header = new QFrame(panel);
    header->setObjectName("SubHeader");
    header->setFixedHeight(42);
    auto* hLayout = new QHBoxLayout(header);
    hLayout->setContentsMargins(14, 0, 12, 0);

    auto* lbl = new QLabel(QStringLiteral("BATCH QUEUE"), header);
    lbl->setObjectName("SectionLabel");
    hLayout->addWidget(lbl, 0, Qt::AlignVCenter);

    hLayout->addStretch(1);

    m_queueCountPill = new QLabel(QStringLiteral("0"), header);
    m_queueCountPill->setObjectName("CountPill");
    m_queueCountPill->setFixedHeight(20);
    m_queueCountPill->setMinimumWidth(24);
    m_queueCountPill->setAlignment(Qt::AlignCenter);
    m_queueCountPill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    hLayout->addWidget(m_queueCountPill, 0, Qt::AlignVCenter);

    layout->addWidget(header);

    // Stack: clean empty state (0) vs active queue list (1)
    m_queueStack = new QStackedWidget(panel);

    auto* emptyPage = new QWidget(m_queueStack);
    emptyPage->setStyleSheet("background-color: #FFFFFF;");
    auto* emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->setContentsMargins(20, 20, 20, 20);
    emptyLayout->setSpacing(8);
    emptyLayout->addStretch(1);

    m_queueEmptyIcon = new QLabel(emptyPage);
    m_queueEmptyIcon->setAlignment(Qt::AlignCenter);
    m_queueEmptyIcon->setPixmap(Icons::pixmapFromSvg(Icons::imagesStack(), QColor("#8E9487"), 28));
    emptyLayout->addWidget(m_queueEmptyIcon);

    m_queueEmptyTitle = new QLabel(QStringLiteral("No photos queued"), emptyPage);
    m_queueEmptyTitle->setAlignment(Qt::AlignCenter);
    m_queueEmptyTitle->setStyleSheet("color: #1D1D1D; font-size: 12px; font-weight: 600;");
    emptyLayout->addWidget(m_queueEmptyTitle);

    m_queueEmptySub = new QLabel(QStringLiteral("Add multiple photos or drag\na folder anywhere to begin."), emptyPage);
    m_queueEmptySub->setAlignment(Qt::AlignCenter);
    m_queueEmptySub->setWordWrap(true);
    m_queueEmptySub->setStyleSheet("color: #6D7268; font-size: 11px; line-height: 1.4;");
    emptyLayout->addWidget(m_queueEmptySub);

    emptyLayout->addStretch(1);

    m_queueList = new QListWidget(m_queueStack);
    m_queueList->setObjectName("PhotoQueue");
    m_queueList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queueList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_queueList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    connect(m_queueList, &QListWidget::currentRowChanged, this, &MainWindow::onQueueSelectionChanged);

    m_queueStack->addWidget(emptyPage);
    m_queueStack->addWidget(m_queueList);
    m_queueStack->setCurrentIndex(0);
    layout->addWidget(m_queueStack, 1);

    // Footer with batch progress
    auto* footer = new QFrame(panel);
    footer->setStyleSheet("QFrame { background-color: #F7F8F4; border-top: 1px solid #E2E5DC; }");
    footer->setFixedHeight(48);
    auto* fLayout = new QVBoxLayout(footer);
    fLayout->setContentsMargins(12, 8, 12, 8);
    fLayout->setSpacing(5);

    auto* summaryRow = new QHBoxLayout();
    summaryRow->setContentsMargins(0, 0, 0, 0);
    summaryRow->setSpacing(6);

    m_queueSummaryLabel = new QLabel(QStringLiteral("0 items queued"), footer);
    m_queueSummaryLabel->setStyleSheet("color: #4F534B; font-size: 11px; font-weight: 500; border: none;");
    summaryRow->addWidget(m_queueSummaryLabel, 1);

    m_progressPctLabel = new QLabel(QStringLiteral("0%"), footer);
    m_progressPctLabel->setStyleSheet("color: #5C6157; font-family: 'Cascadia Code', 'Consolas', monospace; font-size: 10.5px; font-weight: 700; border: none;");
    summaryRow->addWidget(m_progressPctLabel, 0, Qt::AlignRight);
    fLayout->addLayout(summaryRow);

    m_batchProgress = new QProgressBar(footer);
    m_batchProgress->setRange(0, 100);
    m_batchProgress->setValue(0);
    m_batchProgress->setTextVisible(false);
    fLayout->addWidget(m_batchProgress);

    layout->addWidget(footer);
    return panel;
}

QFrame* MainWindow::buildInspectorPanel() {
    auto* panel = new QFrame(this);
    panel->setObjectName("InspectorPanel");

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Sub-header with zoom & overlay controls
    auto* header = new QFrame(panel);
    header->setObjectName("SubHeader");
    header->setFixedHeight(42);
    auto* hLayout = new QHBoxLayout(header);
    hLayout->setContentsMargins(14, 0, 12, 0);
    hLayout->setSpacing(4);

    auto* lbl = new QLabel(QStringLiteral("SOURCE DOCUMENT"), header);
    lbl->setObjectName("SectionLabel");
    hLayout->addWidget(lbl, 0, Qt::AlignVCenter);

    hLayout->addStretch(1);

    auto* btnOut = new QPushButton(header);
    btnOut->setObjectName("IconButton");
    btnOut->setIcon(Icons::fromSvg(Icons::zoomOut(), QColor("#4F534B"), 14));
    btnOut->setToolTip(QStringLiteral("Zoom Out"));
    btnOut->setCursor(Qt::PointingHandCursor);
    hLayout->addWidget(btnOut, 0, Qt::AlignVCenter);

    m_zoomLabel = new QLabel(QStringLiteral("100%"), header);
    m_zoomLabel->setStyleSheet("color: #4F534B; font-size: 11px; font-weight: 600; min-width: 38px;");
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    hLayout->addWidget(m_zoomLabel, 0, Qt::AlignVCenter);

    auto* btnIn = new QPushButton(header);
    btnIn->setObjectName("IconButton");
    btnIn->setIcon(Icons::fromSvg(Icons::zoomIn(), QColor("#4F534B"), 14));
    btnIn->setToolTip(QStringLiteral("Zoom In"));
    btnIn->setCursor(Qt::PointingHandCursor);
    hLayout->addWidget(btnIn, 0, Qt::AlignVCenter);

    auto* btnFit = new QPushButton(header);
    btnFit->setObjectName("IconButton");
    btnFit->setIcon(Icons::fromSvg(Icons::maximizeFit(), QColor("#4F534B"), 14));
    btnFit->setToolTip(QStringLiteral("Fit to View"));
    btnFit->setCursor(Qt::PointingHandCursor);
    hLayout->addWidget(btnFit, 0, Qt::AlignVCenter);

    auto* sep = new QFrame(header);
    sep->setFixedSize(1, 16);
    sep->setStyleSheet("background-color: #CFD4C8; margin: 0 4px;");
    hLayout->addWidget(sep, 0, Qt::AlignVCenter);

    m_btnOverlays = new QPushButton(QStringLiteral("Layout"), header);
    m_btnOverlays->setObjectName("GhostButton");
    m_btnOverlays->setIcon(Icons::fromSvg(Icons::layersIcon(), QColor("#0097B2"), 14));
    m_btnOverlays->setFixedHeight(28);
    m_btnOverlays->setCheckable(true);
    m_btnOverlays->setChecked(true);
    m_btnOverlays->setToolTip(QStringLiteral("Toggle paragraph & alignment bounding boxes"));
    m_btnOverlays->setCursor(Qt::PointingHandCursor);
    connect(m_btnOverlays, &QPushButton::toggled, this, &MainWindow::onToggleOverlays);
    hLayout->addWidget(m_btnOverlays, 0, Qt::AlignVCenter);

    layout->addWidget(header);

    // Canvas
    m_inspector = new ImageInspector(panel);
    connect(btnIn, &QPushButton::clicked, m_inspector, &ImageInspector::zoomIn);
    connect(btnOut, &QPushButton::clicked, m_inspector, &ImageInspector::zoomOut);
    connect(btnFit, &QPushButton::clicked, m_inspector, &ImageInspector::zoomFit);
    connect(m_inspector, &ImageInspector::zoomChanged, this, [this](double z) {
        m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(z * 100.0)));
    });
    connect(m_inspector, &ImageInspector::filesDropped, this, &MainWindow::addPathsToQueue);
    connect(m_inspector, &ImageInspector::requestAddPhotos, this, &MainWindow::onAddFiles);
    layout->addWidget(m_inspector, 1);

    return panel;
}

QFrame* MainWindow::buildOutputPanel() {
    auto* panel = new QFrame(this);
    panel->setObjectName("OutputPanel");

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Sub-header with view tabs + scope + token pill + copy button
    auto* header = new QFrame(panel);
    header->setObjectName("SubHeader");
    header->setFixedHeight(42);
    auto* hLayout = new QHBoxLayout(header);
    hLayout->setContentsMargins(12, 0, 12, 0);
    hLayout->setSpacing(6);

    // View mode segmented control
    auto* modeBar = new QFrame(header);
    modeBar->setObjectName("SegmentBar");
    modeBar->setFixedHeight(28);
    auto* mLayout = new QHBoxLayout(modeBar);
    mLayout->setContentsMargins(2, 2, 2, 2);
    mLayout->setSpacing(2);

    m_tabFormatted = new QPushButton(QStringLiteral("Formatted"), modeBar);
    m_tabMarkdown = new QPushButton(QStringLiteral("Markdown"), modeBar);
    m_tabPlain = new QPushButton(QStringLiteral("Plain"), modeBar);
    for (auto* b : {m_tabFormatted, m_tabMarkdown, m_tabPlain}) {
        b->setObjectName("SegmentBtn");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        mLayout->addWidget(b);
    }
    m_tabFormatted->setChecked(true);

    auto* modeGroup = new QButtonGroup(this);
    modeGroup->addButton(m_tabFormatted, 0);
    modeGroup->addButton(m_tabMarkdown, 1);
    modeGroup->addButton(m_tabPlain, 2);
    connect(modeGroup, &QButtonGroup::idClicked, this, &MainWindow::onViewModeChanged);
    hLayout->addWidget(modeBar, 0, Qt::AlignVCenter);

    // Scope toggle (Current vs All Batch)
    auto* scopeBar = new QFrame(header);
    scopeBar->setObjectName("SegmentBar");
    scopeBar->setFixedHeight(28);
    auto* sLayout = new QHBoxLayout(scopeBar);
    sLayout->setContentsMargins(2, 2, 2, 2);
    sLayout->setSpacing(2);

    m_scopeCurrent = new QPushButton(QStringLiteral("Current"), scopeBar);
    m_scopeAll = new QPushButton(QStringLiteral("All"), scopeBar);
    for (auto* b : {m_scopeCurrent, m_scopeAll}) {
        b->setObjectName("SegmentBtn");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        sLayout->addWidget(b);
    }
    m_scopeCurrent->setChecked(true);

    auto* scopeGroup = new QButtonGroup(this);
    scopeGroup->addButton(m_scopeCurrent, 0);
    scopeGroup->addButton(m_scopeAll, 1);
    connect(scopeGroup, &QButtonGroup::idClicked, this, [this](int id) {
        onScopeChanged(id == 1);
    });
    hLayout->addWidget(scopeBar, 0, Qt::AlignVCenter);

    hLayout->addStretch(1);

    // Live LLM Token Savings Pill
    m_tokenPill = new QLabel(header);
    m_tokenPill->setObjectName("TokenPill");
    m_tokenPill->setFixedHeight(24);
    m_tokenPill->setAlignment(Qt::AlignCenter);
    m_tokenPill->setVisible(false);
    hLayout->addWidget(m_tokenPill, 0, Qt::AlignVCenter);

    // Copy button
    m_btnCopy = new QPushButton(QStringLiteral("Copy Rich"), header);
    m_btnCopy->setObjectName("GhostButton");
    m_btnCopy->setIcon(Icons::fromSvg(Icons::copyIcon(), QColor("#0097B2"), 14));
    m_btnCopy->setFixedHeight(28);
    m_btnCopy->setCursor(Qt::PointingHandCursor);
    connect(m_btnCopy, &QPushButton::clicked, this, &MainWindow::onCopyFormatted);
    hLayout->addWidget(m_btnCopy, 0, Qt::AlignVCenter);

    layout->addWidget(header);

    // Paper canvas container
    auto* paperContainer = new QFrame(panel);
    paperContainer->setObjectName("PaperContainer");
    auto* pLayout = new QVBoxLayout(paperContainer);
    pLayout->setContentsMargins(14, 14, 14, 14);
    pLayout->setSpacing(0);

    m_outputStack = new QStackedWidget(paperContainer);

    m_formattedViewer = new QTextBrowser(m_outputStack);
    m_formattedViewer->setObjectName("FormattedViewer");
    m_formattedViewer->setOpenExternalLinks(false);

    m_codeViewer = new QPlainTextEdit(m_outputStack);
    m_codeViewer->setObjectName("CodeViewer");
    m_codeViewer->setReadOnly(true);

    m_outputStack->addWidget(m_formattedViewer);
    m_outputStack->addWidget(m_codeViewer);
    pLayout->addWidget(m_outputStack, 1);

    layout->addWidget(paperContainer, 1);
    return panel;
}

QFrame* MainWindow::buildStatusBar() {
    auto* bar = new QFrame(this);
    bar->setObjectName("StatusBar");
    bar->setFixedHeight(28);

    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(8);

    m_statusDot = new QLabel(bar);
    m_statusDot->setFixedSize(8, 8);
    m_statusDot->setStyleSheet("background-color: #52BE23; border-radius: 4px;");
    layout->addWidget(m_statusDot);

    m_statusLabel = new QLabel(bar);
    m_statusLabel->setObjectName("StatusText");
    layout->addWidget(m_statusLabel);

    layout->addStretch(1);

    m_telemetryLabel = new QLabel(QStringLiteral("Marrow · PP-OCRv6 Medium (Local C++)"), bar);
    m_telemetryLabel->setObjectName("TelemetryText");
    layout->addWidget(m_telemetryLabel);

    return bar;
}

void MainWindow::openMode(AppMode mode) {
    if (m_bridge->isRunning()) {
        setStatus(QStringLiteral("Wait for or cancel the active batch before switching modes"), "#D97706");
        return;
    }

    const bool switchingMode = m_hasOpenedModeOnce && (m_mode != mode);
    m_mode = mode;
    m_hasOpenedModeOnce = true;

    if (switchingMode) {
        onClearQueue();
    }

    applyModeUi();
    if (m_cursorField) m_cursorField->setActive(false);
    m_rootStack->setCurrentIndex(1);

    // Default to Markdown view for PDF to MD & Word to MD; Formatted for Photo to Text/MD
    if (m_mode == AppMode::PdfToMd || m_mode == AppMode::WordToMd) {
        m_tabMarkdown->setChecked(true);
        onViewModeChanged(1);
    } else {
        m_tabFormatted->setChecked(true);
        onViewModeChanged(0);
    }

    if (m_photos.isEmpty()) {
        if (m_mode == AppMode::PdfToMd) {
            setStatus(QStringLiteral("PDF to MD · Drop PDF files or click Add PDFs to start"), "#0097B2");
        } else if (m_mode == AppMode::WordToMd) {
            setStatus(QStringLiteral("Word to MD · Drop DOCX/DOC/RTF files or click Add Word to start"), "#0097B2");
        } else {
            setStatus(QStringLiteral("Photo to Text / MD · Drop photos or click Add Photos to start"), "#0097B2");
        }
    }
    updateActionStates();
    refreshTelemetry();
}

void MainWindow::returnToMainMenu() {
    if (m_bridge->isRunning()) {
        const auto ans = QMessageBox::question(
            this,
            QStringLiteral("Conversion in Progress"),
            QStringLiteral("A batch conversion is currently running. Cancel it and return to the Main Menu?"));
        if (ans != QMessageBox::Yes) return;
        m_bridge->cancelBatch();
    }
    m_rootStack->setCurrentIndex(0);
    if (m_cursorField) m_cursorField->setActive(true);
    setStatus(QStringLiteral("Ready · Select a converter or drop any file into the window"), "#52BE23");
    m_telemetryLabel->setText(QStringLiteral("Marrow · PP-OCRv6 Medium (Local C++)"));
}

void MainWindow::applyModeUi() {
    m_inspector->setMode(m_mode);
    rebuildExportMenu();

    const QString modeBadgeCss = QStringLiteral(
        "background-color: #C1FF72; color: #1D1D1D; border: 1px solid #7ED957; "
        "border-radius: 4px; padding: 0px 7px; font-size: 8.5px; font-weight: 700; letter-spacing: 0.7px;");

    if (m_mode == AppMode::PdfToMd) {
        m_modeBadge->setText(QStringLiteral("PDF → MD"));
        m_modeBadge->setStyleSheet(modeBadgeCss);
        m_btnAddPhotos->setText(QStringLiteral("Add PDFs"));
        m_btnAddPhotos->setIcon(Icons::fromSvg(Icons::pdfFile(), QColor("#1D1D1D"), 15));
        m_queueEmptyIcon->setPixmap(Icons::pixmapFromSvg(Icons::pdfFile(), QColor("#8E9487"), 28));
        m_queueEmptyTitle->setText(QStringLiteral("No PDF pages queued"));
        m_queueEmptySub->setText(QStringLiteral("Add PDF files or drag a folder\nanywhere to convert to Markdown."));
        m_btnOverlays->setVisible(true);
    } else if (m_mode == AppMode::WordToMd) {
        m_modeBadge->setText(QStringLiteral("WORD → MD"));
        m_modeBadge->setStyleSheet(modeBadgeCss);
        m_btnAddPhotos->setText(QStringLiteral("Add Word"));
        m_btnAddPhotos->setIcon(Icons::fromSvg(Icons::wordFile(), QColor("#1D1D1D"), 15));
        m_queueEmptyIcon->setPixmap(Icons::pixmapFromSvg(Icons::wordFile(), QColor("#8E9487"), 28));
        m_queueEmptyTitle->setText(QStringLiteral("No Word files queued"));
        m_queueEmptySub->setText(QStringLiteral("Add .docx, .doc, or .rtf files\nto convert into lean Markdown."));
        m_btnOverlays->setVisible(false);
    } else {
        m_modeBadge->setText(QStringLiteral("PHOTO → TEXT / MD"));
        m_modeBadge->setStyleSheet(modeBadgeCss);
        m_btnAddPhotos->setText(QStringLiteral("Add Photos"));
        m_btnAddPhotos->setIcon(Icons::fromSvg(Icons::imagePlus(), QColor("#1D1D1D"), 15));
        m_queueEmptyIcon->setPixmap(Icons::pixmapFromSvg(Icons::imagesStack(), QColor("#8E9487"), 28));
        m_queueEmptyTitle->setText(QStringLiteral("No photos queued"));
        m_queueEmptySub->setText(QStringLiteral("Add multiple photos or drag\na folder anywhere to begin."));
        m_btnOverlays->setVisible(true);
    }

    refreshOutputView();
    updateCopyButtonAppearance();
}

void MainWindow::updateCopyButtonAppearance() {
    if (m_viewMode == 1) {
        m_btnCopy->setText(QStringLiteral("Copy MD"));
        m_btnCopy->setToolTip(QStringLiteral("Copy clean LLM-ready Markdown to clipboard"));
    } else if (m_viewMode == 2) {
        m_btnCopy->setText(QStringLiteral("Copy Text"));
        m_btnCopy->setToolTip(QStringLiteral("Copy plain text to clipboard"));
    } else {
        m_btnCopy->setText(QStringLiteral("Copy Rich"));
        m_btnCopy->setToolTip(QStringLiteral("Copy formatted text (preserves paragraphs & alignments in Word/Docs)"));
    }
    m_btnCopy->setIcon(Icons::fromSvg(Icons::copyIcon(), QColor("#0097B2"), 14));
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    if (m_rootStack && m_rootStack->currentIndex() == 0 && event->modifiers() == Qt::NoModifier) {
        if (event->key() == Qt::Key_1) {
            openMode(AppMode::PhotoToText);
            return;
        }
        if (event->key() == Qt::Key_2) {
            openMode(AppMode::PdfToMd);
            return;
        }
        if (event->key() == Qt::Key_3) {
            openMode(AppMode::WordToMd);
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            paths.append(url.toLocalFile());
        }
    }
    if (paths.isEmpty()) return;

    // Smart auto-routing when files are dropped onto the Main Menu!
    if (m_rootStack->currentIndex() == 0) {
        AppMode detected = AppMode::PhotoToText;
        bool found = false;
        for (const QString& p : paths) {
            if (isSupportedPdfFile(p)) { detected = AppMode::PdfToMd; found = true; break; }
            if (isSupportedWordFile(p)) { detected = AppMode::WordToMd; found = true; break; }
            if (isSupportedImageFile(p)) { detected = AppMode::PhotoToText; found = true; break; }
        }
        if (!found) {
            // Check directory contents if a folder was dropped
            for (const QString& p : paths) {
                QFileInfo fi(p);
                if (!fi.isDir()) continue;
                QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    const QString fp = it.next();
                    if (isSupportedPdfFile(fp)) { detected = AppMode::PdfToMd; found = true; break; }
                    if (isSupportedWordFile(fp)) { detected = AppMode::WordToMd; found = true; break; }
                    if (isSupportedImageFile(fp)) { detected = AppMode::PhotoToText; found = true; break; }
                }
                if (found) break;
            }
        }
        openMode(detected);
    }

    addPathsToQueue(paths);
    event->acceptProposedAction();
}

void MainWindow::onAddFiles() {
    QString title;
    QString filter;
    if (m_mode == AppMode::PdfToMd) {
        title = QStringLiteral("Select PDF Files to Convert to Markdown");
        filter = QStringLiteral("PDF Documents (*.pdf);;All Files (*.*)");
    } else if (m_mode == AppMode::WordToMd) {
        title = QStringLiteral("Select Word Documents to Convert to Markdown");
        filter = QStringLiteral("Word Documents (*.docx *.doc *.rtf);;All Files (*.*)");
    } else {
        title = QStringLiteral("Select Photos to Extract");
        filter = QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff);;All Files (*.*)");
    }

    const QStringList files = QFileDialog::getOpenFileNames(this, title, QString(), filter);
    if (!files.isEmpty()) {
        addPathsToQueue(files);
    }
}

void MainWindow::onAddFolder() {
    QString title = QStringLiteral("Select Folder Containing Photos");
    if (m_mode == AppMode::PdfToMd) title = QStringLiteral("Select Folder Containing PDFs");
    else if (m_mode == AppMode::WordToMd) title = QStringLiteral("Select Folder Containing Word Documents");

    const QString dirPath = QFileDialog::getExistingDirectory(this, title);
    if (!dirPath.isEmpty()) {
        addPathsToQueue({dirPath});
    }
}

void MainWindow::addPathsToQueue(const QStringList& rawPaths) {
    QStringList expanded;
    for (const QString& p : rawPaths) {
        QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString fp = it.next();
                if (matchesModeFile(m_mode, fp)) {
                    expanded.append(QDir::cleanPath(fp));
                }
            }
        } else if (fi.isFile() && matchesModeFile(m_mode, p)) {
            expanded.append(QDir::cleanPath(p));
        }
    }

    const bool wasEmpty = m_photos.isEmpty();
    int addedCount = 0;
    QStringList errors;

    for (const QString& filePath : expanded) {
        const QFileInfo fi(filePath);

        if (m_mode == AppMode::PdfToMd) {
            bool duplicate = false;
            for (const PhotoItem& existing : m_photos) {
                if (existing.filePath.compare(filePath, Qt::CaseInsensitive) == 0) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) continue;

            QString pdfErr;
            const int pageCount = PdfRenderer::getPageCount(filePath, &pdfErr);
            if (pageCount <= 0) {
                errors.append(pdfErr.isEmpty()
                    ? QStringLiteral("Could not open PDF: %1").arg(fi.fileName())
                    : pdfErr);
                continue;
            }

            for (int pageIdx = 0; pageIdx < pageCount; ++pageIdx) {
                PhotoItem item;
                item.id = QUuid::createUuid().toString(QUuid::Id128);
                item.sourceKind = SourceKind::PdfPage;
                item.filePath = filePath;
                item.fileName = fi.fileName();
                item.pageIndex = pageIdx;
                item.pageCount = pageCount;
                item.fileSizeBytes = fi.size();
                item.displayName = (pageCount > 1)
                    ? QStringLiteral("%1 · Page %2/%3").arg(fi.fileName()).arg(pageIdx + 1).arg(pageCount)
                    : fi.fileName();
                item.status = PhotoStatus::Queued;

                const int newIndex = m_photos.size();
                m_photos.append(item);

                auto* listItem = new QListWidgetItem();
                listItem->setSizeHint(QSize(224, 62));
                m_queueList->addItem(listItem);
                rebuildQueueRow(newIndex);
                ++addedCount;
            }
        } else if (m_mode == AppMode::WordToMd) {
            bool duplicate = false;
            for (const PhotoItem& existing : m_photos) {
                if (existing.filePath.compare(filePath, Qt::CaseInsensitive) == 0) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) continue;

            PhotoItem item;
            item.id = QUuid::createUuid().toString(QUuid::Id128);
            item.sourceKind = SourceKind::WordDoc;
            item.filePath = filePath;
            item.fileName = fi.fileName();
            item.displayName = fi.fileName();
            item.fileSizeBytes = fi.size();
            item.status = PhotoStatus::Queued;

            const int newIndex = m_photos.size();
            m_photos.append(item);

            auto* listItem = new QListWidgetItem();
            listItem->setSizeHint(QSize(224, 62));
            m_queueList->addItem(listItem);
            rebuildQueueRow(newIndex);
            ++addedCount;
        } else {
            bool duplicate = false;
            for (const PhotoItem& existing : m_photos) {
                if (existing.filePath.compare(filePath, Qt::CaseInsensitive) == 0) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) continue;

            PhotoItem item;
            item.id = QUuid::createUuid().toString(QUuid::Id128);
            item.sourceKind = SourceKind::Image;
            item.filePath = filePath;
            item.fileName = fi.fileName();
            item.displayName = fi.fileName();
            item.fileSizeBytes = fi.size();

            QImageReader reader(filePath);
            reader.setAutoTransform(true);
            const QSize sz = reader.size();
            item.width = sz.width();
            item.height = sz.height();
            item.status = PhotoStatus::Queued;

            const int newIndex = m_photos.size();
            m_photos.append(item);

            auto* listItem = new QListWidgetItem();
            listItem->setSizeHint(QSize(224, 62));
            m_queueList->addItem(listItem);
            rebuildQueueRow(newIndex);
            ++addedCount;
        }
    }

    if (!errors.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Unable to Load File"), errors.join(QStringLiteral("\n")));
    }

    if (addedCount > 0) {
        if (m_selectedIndex < 0 && !m_photos.isEmpty()) {
            m_queueList->setCurrentRow(0);
        }
        // Auto-select "All" scope when adding a multi-page PDF so full Markdown is ready immediately
        if (wasEmpty && m_mode == AppMode::PdfToMd && m_photos.size() > 1) {
            m_scopeAll->setChecked(true);
            onScopeChanged(true);
        }
        const QString unit = (m_mode == AppMode::PdfToMd) ? QStringLiteral("PDF page(s)")
                           : (m_mode == AppMode::WordToMd) ? QStringLiteral("Word file(s)")
                           : QStringLiteral("photo(s)");
        const QString actionWord = (m_mode == AppMode::PhotoToText) ? QStringLiteral("Extract") : QStringLiteral("Convert to MD");
        setStatus(QStringLiteral("Added %1 %2 to queue · Click %3").arg(addedCount).arg(unit, actionWord), "#0097B2");
    } else if (expanded.isEmpty() && !rawPaths.isEmpty()) {
        const QString expected = (m_mode == AppMode::PdfToMd) ? QStringLiteral(".pdf files")
                               : (m_mode == AppMode::WordToMd) ? QStringLiteral(".docx, .doc, or .rtf files")
                               : QStringLiteral("image files");
        setStatus(QStringLiteral("No matching %1 found in selection").arg(expected), "#D97706");
    }
    updateActionStates();
}

void MainWindow::rebuildQueueRow(int index) {
    if (index < 0 || index >= m_photos.size() || index >= m_queueList->count()) {
        return;
    }
    const PhotoItem& item = m_photos[index];
    QListWidgetItem* listItem = m_queueList->item(index);

    auto* card = new QWidget();
    card->setStyleSheet("background: transparent;");
    auto* layout = new QHBoxLayout(card);
    layout->setContentsMargins(8, 7, 6, 7);
    layout->setSpacing(8);

    // Thumbnail
    auto* thumb = new QLabel(card);
    thumb->setFixedSize(40, 40);
    if (item.sourceKind == SourceKind::Image) {
        thumb->setPixmap(makeRoundedThumbnail(item.filePath, 40));
    } else if (item.sourceKind == SourceKind::PdfPage) {
        if (!item.previewImagePath.isEmpty() && QFileInfo::exists(item.previewImagePath)) {
            thumb->setPixmap(makeRoundedThumbnail(item.previewImagePath, 40));
        } else {
            thumb->setPixmap(makeBadgeThumbnail(
                QStringLiteral("PDF"),
                QStringLiteral("P.%1").arg(item.pageIndex + 1),
                QColor("#E6F6F9"), QColor("#8CD5E2"), QColor("#1D1D1D"), 40));
        }
    } else {
        const QString extTag = QFileInfo(item.filePath).suffix().toUpper();
        thumb->setPixmap(makeBadgeThumbnail(
            QStringLiteral("DOC"),
            extTag.isEmpty() ? QStringLiteral("WORD") : extTag.left(4),
            QColor("#F0F2EC"), QColor("#CFD4C8"), QColor("#1D1D1D"), 40));
    }
    layout->addWidget(thumb);

    // Text stack
    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(3);

    auto* nameLbl = new QLabel(card);
    const QFontMetrics fm(QFont("Segoe UI", 9, QFont::DemiBold));
    const QString shownName = item.displayName.isEmpty() ? item.fileName : item.displayName;
    nameLbl->setText(fm.elidedText(shownName, Qt::ElideMiddle, 134));
    nameLbl->setToolTip(item.filePath);
    nameLbl->setStyleSheet("color: #1D1D1D; font-size: 11.5px; font-weight: 600;");
    textCol->addWidget(nameLbl);

    auto* metaRow = new QHBoxLayout();
    metaRow->setContentsMargins(0, 0, 0, 0);
    metaRow->setSpacing(5);

    QString pillText = QStringLiteral("Queued");
    QString pillStyle = QStringLiteral("background:#F0F2EC; color:#4F534B;");
    if (item.status == PhotoStatus::Processing) {
        pillText = (item.sourceKind == SourceKind::WordDoc) ? QStringLiteral("Converting...") : QStringLiteral("Scanning...");
        pillStyle = QStringLiteral("background:#E6F6F9; color:#1D1D1D;");
    } else if (item.status == PhotoStatus::Ready) {
        pillText = QStringLiteral("Done");
        pillStyle = QStringLiteral("background:#C1FF72; color:#1D1D1D;");
    } else if (item.status == PhotoStatus::Error) {
        pillText = QStringLiteral("Error");
        pillStyle = QStringLiteral("background:#FEF2F2; color:#DC2626;");
    }

    auto* pill = new QLabel(pillText, card);
    pill->setStyleSheet(pillStyle + " border-radius: 4px; padding: 1px 6px; font-size: 9.5px; font-weight: 700;");
    metaRow->addWidget(pill);

    if (item.status == PhotoStatus::Ready) {
        if (item.sourceKind == SourceKind::WordDoc) {
            const QString meta = item.result.embeddedImagesOcred > 0
                ? QStringLiteral("~%1 tok · %2 img").arg(TokenEstimator::formatTokenCount(item.result.estimatedMdTokens))
                                                    .arg(item.result.embeddedImagesOcred)
                : QStringLiteral("~%1 tok").arg(TokenEstimator::formatTokenCount(item.result.estimatedMdTokens));
            auto* tokLbl = new QLabel(meta, card);
            tokLbl->setStyleSheet("color: #64748B; font-size: 9.5px; font-weight: 600;");
            metaRow->addWidget(tokLbl);
        } else {
            auto* confLbl = new QLabel(QStringLiteral("%1% conf").arg(qRound(item.result.avgConfidence * 100.0)), card);
            confLbl->setStyleSheet("color: #64748B; font-size: 9.5px; font-weight: 600;");
            confLbl->setToolTip(QStringLiteral("Average PP-OCRv6 text recognition confidence"));
            metaRow->addWidget(confLbl);
        }
    } else if (item.sourceKind == SourceKind::PdfPage) {
        auto* pgLbl = new QLabel(QStringLiteral("Page %1 of %2").arg(item.pageIndex + 1).arg(item.pageCount), card);
        pgLbl->setStyleSheet("color: #94A3B8; font-size: 9.5px;");
        metaRow->addWidget(pgLbl);
    } else if (item.sourceKind == SourceKind::WordDoc) {
        auto* szLbl = new QLabel(formatFileSize(item.fileSizeBytes), card);
        szLbl->setStyleSheet("color: #94A3B8; font-size: 9.5px;");
        metaRow->addWidget(szLbl);
    } else if (item.width > 0 && item.height > 0) {
        auto* dimLbl = new QLabel(QStringLiteral("%1×%2").arg(item.width).arg(item.height), card);
        dimLbl->setStyleSheet("color: #94A3B8; font-size: 9.5px;");
        metaRow->addWidget(dimLbl);
    }
    metaRow->addStretch(1);
    textCol->addLayout(metaRow);

    layout->addLayout(textCol, 1);

    // Subtle remove button
    auto* removeBtn = new QPushButton(QStringLiteral("×"), card);
    removeBtn->setFixedSize(20, 20);
    removeBtn->setCursor(Qt::PointingHandCursor);
    removeBtn->setToolTip(QStringLiteral("Remove from queue"));
    removeBtn->setStyleSheet(
        "QPushButton { background: transparent; border: none; color: #94A3B8; font-size: 14px; font-weight: 700; padding: 0; }"
        "QPushButton:hover { color: #DC2626; background: #FEF2F2; border-radius: 4px; }"
    );
    const QString photoId = item.id;
    connect(removeBtn, &QPushButton::clicked, this, [this, photoId]() {
        onRemovePhoto(photoId);
    });
    layout->addWidget(removeBtn, 0, Qt::AlignTop);

    m_queueList->setItemWidget(listItem, card);
}

void MainWindow::onRemovePhoto(const QString& photoId) {
    if (m_bridge->isRunning()) return;
    int idx = -1;
    for (int i = 0; i < m_photos.size(); ++i) {
        if (m_photos[i].id == photoId) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return;

    m_photos.removeAt(idx);
    delete m_queueList->takeItem(idx);

    if (m_photos.isEmpty()) {
        m_selectedIndex = -1;
        m_inspector->clear();
        refreshOutputView();
        refreshTelemetry();
    } else {
        const int nextRow = qMin(idx, m_photos.size() - 1);
        m_queueList->setCurrentRow(nextRow);
    }
    updateActionStates();
}

void MainWindow::onClearQueue() {
    if (m_bridge->isRunning()) return;
    m_photos.clear();
    m_queueList->clear();
    m_selectedIndex = -1;
    m_batchProgress->setProperty("complete", false);
    m_batchProgress->style()->unpolish(m_batchProgress);
    m_batchProgress->style()->polish(m_batchProgress);
    m_batchProgress->setRange(0, 100);
    m_batchProgress->setValue(0);
    m_progressPctLabel->setText(QStringLiteral("0%"));
    m_progressPctLabel->setStyleSheet("color: #64748B; font-family: 'Cascadia Code', 'Consolas', monospace; font-size: 10.5px; font-weight: 700; border: none;");
    m_inspector->clear();
    refreshOutputView();
    refreshTelemetry();
    updateActionStates();
    setStatus(QStringLiteral("Queue cleared"), "#64748B");
}

void MainWindow::onExtractClicked() {
    if (m_bridge->isRunning()) {
        m_bridge->cancelBatch();
        setStatus(QStringLiteral("Cancelling batch conversion..."), "#D97706");
        return;
    }

    if (m_photos.isEmpty()) {
        onAddFiles();
        return;
    }

    m_activeBatchIndices.clear();
    QVector<BatchTask> tasks;

    auto appendTask = [&](int i) {
        const PhotoItem& item = m_photos[i];
        BatchTask t;
        t.sourceKind = item.sourceKind;
        t.filePath = item.filePath;
        t.pageIndex = item.pageIndex;
        t.pageCount = item.pageCount;
        t.displayName = item.displayName.isEmpty() ? item.fileName : item.displayName;
        if (item.sourceKind == SourceKind::PdfPage && m_tempDir.isValid()) {
            t.previewOutputPath = m_tempDir.filePath(QStringLiteral("pdf_%1.png").arg(item.id));
        }
        m_activeBatchIndices.append(i);
        tasks.append(t);
    };

    // Prioritize queued/failed items; if all are already Ready, re-run all
    for (int i = 0; i < m_photos.size(); ++i) {
        if (m_photos[i].status != PhotoStatus::Ready) {
            appendTask(i);
        }
    }
    if (m_activeBatchIndices.isEmpty()) {
        for (int i = 0; i < m_photos.size(); ++i) {
            m_photos[i].status = PhotoStatus::Queued;
            m_photos[i].result = OcrResult{};
            rebuildQueueRow(i);
            appendTask(i);
        }
    }

    m_batchProgress->setProperty("complete", false);
    m_batchProgress->style()->unpolish(m_batchProgress);
    m_batchProgress->style()->polish(m_batchProgress);
    m_batchProgress->setRange(0, 100);
    m_batchProgress->setValue(0);
    m_progressPctLabel->setText(QStringLiteral("0%"));
    m_progressPctLabel->setStyleSheet("color: #00768C; font-family: 'Cascadia Code', 'Consolas', monospace; font-size: 10.5px; font-weight: 700; border: none;");
    m_bridge->runBatch(tasks);
    updateActionStates();
}

void MainWindow::onQueueSelectionChanged() {
    m_selectedIndex = m_queueList->currentRow();
    refreshCurrentView();
}

void MainWindow::refreshCurrentView() {
    if (m_selectedIndex < 0 || m_selectedIndex >= m_photos.size()) {
        m_inspector->clear();
    } else {
        PhotoItem& item = m_photos[m_selectedIndex];
        if (item.sourceKind == SourceKind::Image) {
            m_inspector->setPhoto(item.filePath, item.result);
        } else if (item.sourceKind == SourceKind::PdfPage) {
            if (item.previewImagePath.isEmpty() || !QFileInfo::exists(item.previewImagePath)) {
                QString err;
                const QImage preview = PdfRenderer::renderPage(item.filePath, item.pageIndex, 1400, &err);
                if (!preview.isNull() && m_tempDir.isValid()) {
                    const QString previewPath = m_tempDir.filePath(QStringLiteral("pdf_preview_%1.png").arg(item.id));
                    if (preview.save(previewPath, "PNG")) {
                        item.previewImagePath = previewPath;
                        rebuildQueueRow(m_selectedIndex);
                    }
                    m_inspector->setImage(preview, item.result);
                } else {
                    m_inspector->clear();
                }
            } else {
                m_inspector->setPhoto(item.previewImagePath, item.result);
            }
        } else if (item.sourceKind == SourceKind::WordDoc) {
            m_inspector->setImage(renderWordPreviewImage(item), item.result);
        }
    }
    refreshOutputView();
    refreshTelemetry();
}

void MainWindow::refreshOutputView() {
    const QString html = buildCombinedHtml(m_allBatchScope);
    m_formattedViewer->setHtml(wrapDocumentHtml(html));

    if (m_viewMode == 1) {
        m_codeViewer->setPlainText(buildCombinedMarkdown(m_allBatchScope));
    } else if (m_viewMode == 2) {
        m_codeViewer->setPlainText(buildCombinedPlainText(m_allBatchScope));
    }

    // Update live LLM Token Savings pill
    int mdTokens = 0;
    int rawTokens = 0;
    computeScopeTokens(m_allBatchScope, mdTokens, rawTokens);
    if (mdTokens > 0) {
        const int savedPct = TokenEstimator::savingsPercent(rawTokens, mdTokens);
        if (savedPct >= 5) {
            m_tokenPill->setText(QStringLiteral("~%1 tok · -%2%")
                                     .arg(TokenEstimator::formatTokenCount(mdTokens))
                                     .arg(savedPct));
            m_tokenPill->setToolTip(
                QStringLiteral("Clean Markdown: ~%1 LLM tokens\nRaw input baseline: ~%2 tokens\nEstimated token reduction: %3%")
                    .arg(mdTokens)
                    .arg(rawTokens)
                    .arg(savedPct));
        } else {
            m_tokenPill->setText(QStringLiteral("~%1 tok").arg(TokenEstimator::formatTokenCount(mdTokens)));
            m_tokenPill->setToolTip(QStringLiteral("Estimated clean Markdown token count: ~%1 LLM tokens").arg(mdTokens));
        }
        m_tokenPill->setVisible(true);
    } else {
        m_tokenPill->setVisible(false);
    }
}

void MainWindow::computeScopeTokens(bool allBatch, int& outMdTokens, int& outRawTokens) const {
    outMdTokens = 0;
    outRawTokens = 0;
    if (!allBatch) {
        if (m_selectedIndex >= 0 && m_selectedIndex < m_photos.size() && m_photos[m_selectedIndex].result.valid) {
            outMdTokens = m_photos[m_selectedIndex].result.estimatedMdTokens;
            outRawTokens = m_photos[m_selectedIndex].result.estimatedRawTokens;
        }
        return;
    }
    for (const PhotoItem& item : m_photos) {
        if (!item.result.valid) continue;
        outMdTokens += item.result.estimatedMdTokens;
        outRawTokens += item.result.estimatedRawTokens;
    }
}

QString MainWindow::buildCombinedHtml(bool allBatch) const {
    if (!allBatch) {
        if (m_selectedIndex < 0 || m_selectedIndex >= m_photos.size()) {
            if (m_mode == AppMode::PdfToMd) {
                return QStringLiteral("<div class='empty-doc'>"
                                      "<div class='empty-title'>PDF to LLM-Ready Markdown</div>"
                                      "Add one or more PDF files and click <b>Convert to MD</b> to extract<br/>"
                                      "clean, token-efficient Markdown powered by native PP-OCRv6."
                                      "<div class='feature-row'>"
                                      "<span class='feature-pill'>Multi-Page PDF</span>"
                                      "<span class='feature-pill'>PP-OCRv6 Engine</span>"
                                      "<span class='feature-pill'>Low-Token Markdown</span>"
                                      "</div></div>");
            }
            if (m_mode == AppMode::WordToMd) {
                return QStringLiteral("<div class='empty-doc'>"
                                      "<div class='empty-title'>Word to LLM-Ready Markdown</div>"
                                      "Add Word documents (.docx, .doc, .rtf) and click <b>Convert to MD</b><br/>"
                                      "to produce compact Markdown with automatic PP-OCRv6 on embedded images."
                                      "<div class='feature-row'>"
                                      "<span class='feature-pill'>Headings &amp; Lists</span>"
                                      "<span class='feature-pill'>GFM Tables</span>"
                                      "<span class='feature-pill'>PP-OCRv6 Image OCR</span>"
                                      "</div></div>");
            }
            return QStringLiteral("<div class='empty-doc'>"
                                  "<div class='empty-title'>Formatted Document &amp; Markdown Preview</div>"
                                  "Add one or more photos and click <b>Extract Text</b> to reconstruct<br/>"
                                  "paragraphs, alignments, and token-lean Markdown."
                                  "<div class='feature-row'>"
                                  "<span class='feature-pill'>Paragraphs</span>"
                                  "<span class='feature-pill'>Clean Markdown</span>"
                                  "<span class='feature-pill'>Left · Center · Right · Justify</span>"
                                  "</div></div>");
        }
        const PhotoItem& item = m_photos[m_selectedIndex];
        const QString shown = (item.displayName.isEmpty() ? item.fileName : item.displayName).toHtmlEscaped();
        if (item.status == PhotoStatus::Processing) {
            return QStringLiteral("<div class='empty-doc'>Processing <b>%1</b> with PP-OCRv6...</div>").arg(shown);
        }
        if (item.status == PhotoStatus::Error) {
            return QStringLiteral("<div class='empty-doc' style='color:#DC2626;'><b>Conversion Error</b><br/><br/>%1</div>")
                .arg(item.errorMessage.toHtmlEscaped());
        }
        if (!item.result.valid) {
            const QString cta = (m_mode == AppMode::PhotoToText) ? QStringLiteral("Extract") : QStringLiteral("Convert to MD");
            return QStringLiteral("<div class='empty-doc'>Queued: <b>%1</b><br/><br/>Click <b>%2</b> to process.</div>")
                .arg(shown, cta);
        }
        return item.result.html;
    }

    QStringList parts;
    int pageNum = 0;
    for (const PhotoItem& item : m_photos) {
        if (!item.result.valid) continue;
        ++pageNum;
        const QString shown = (item.displayName.isEmpty() ? item.fileName : item.displayName).toHtmlEscaped();
        parts.append(QStringLiteral("<div class='page-divider'>Item %1 &middot; %2</div>%3")
                         .arg(pageNum)
                         .arg(shown, item.result.html));
    }
    if (parts.isEmpty()) {
        return QStringLiteral("<div class='empty-doc'>No converted items in batch yet. Click <b>Convert</b> / <b>Extract</b> to process the queue.</div>");
    }
    return parts.join("\n");
}

QString MainWindow::buildCombinedMarkdown(bool allBatch) const {
    if (!allBatch) {
        if (m_selectedIndex >= 0 && m_selectedIndex < m_photos.size() && m_photos[m_selectedIndex].result.valid) {
            return m_photos[m_selectedIndex].result.markdown;
        }
        return QString();
    }
    QStringList parts;
    int pageNum = 0;
    for (const PhotoItem& item : m_photos) {
        if (!item.result.valid) continue;
        ++pageNum;
        const QString shown = item.displayName.isEmpty() ? item.fileName : item.displayName;
        const QString tag = (item.sourceKind == SourceKind::WordDoc) ? QStringLiteral("Document") : QStringLiteral("Page");
        parts.append(QStringLiteral("<!-- %1 %2: %3 -->\n\n%4").arg(tag).arg(pageNum).arg(shown, item.result.markdown));
    }
    return parts.join("\n\n---\n\n");
}

QString MainWindow::buildCombinedPlainText(bool allBatch) const {
    if (!allBatch) {
        if (m_selectedIndex >= 0 && m_selectedIndex < m_photos.size() && m_photos[m_selectedIndex].result.valid) {
            return m_photos[m_selectedIndex].result.plainText;
        }
        return QString();
    }
    QStringList parts;
    int pageNum = 0;
    for (const PhotoItem& item : m_photos) {
        if (!item.result.valid) continue;
        ++pageNum;
        const QString shown = item.displayName.isEmpty() ? item.fileName : item.displayName;
        parts.append(QStringLiteral("=== Item %1: %2 ===\n\n%3").arg(pageNum).arg(shown, item.result.plainText));
    }
    return parts.join("\n\n\n");
}

void MainWindow::refreshTelemetry() {
    if (m_selectedIndex >= 0 && m_selectedIndex < m_photos.size() && m_photos[m_selectedIndex].result.valid) {
        const OcrResult& r = m_photos[m_selectedIndex].result;
        const int savedPct = TokenEstimator::savingsPercent(r.estimatedRawTokens, r.estimatedMdTokens);
        if (r.sourceKind == SourceKind::WordDoc) {
            m_telemetryLabel->setText(
                QStringLiteral("%1 blocks · %2 words · ~%3 tok (-%4%) · %5 img OCR · %6 ms")
                    .arg(r.paragraphCount)
                    .arg(r.wordCount)
                    .arg(r.estimatedMdTokens)
                    .arg(savedPct)
                    .arg(r.embeddedImagesOcred)
                    .arg(r.elapsedMs));
        } else {
            m_telemetryLabel->setText(
                QStringLiteral("%1 para · %2 words · ~%3 tok (-%4%) · %5% conf · %6 ms")
                    .arg(r.paragraphCount)
                    .arg(r.wordCount)
                    .arg(r.estimatedMdTokens)
                    .arg(savedPct)
                    .arg(r.avgConfidence * 100.0, 0, 'f', 1)
                    .arg(r.elapsedMs));
        }
    } else {
        m_telemetryLabel->setText(QStringLiteral("Marrow · PP-OCRv6 Medium (Local C++)"));
    }
}

void MainWindow::updateActionStates() {
    const bool running = m_bridge->isRunning();
    int readyCount = 0;
    double confSum = 0.0;
    int totalMdTokens = 0;
    for (const PhotoItem& p : m_photos) {
        if (p.status == PhotoStatus::Ready) {
            ++readyCount;
            confSum += p.result.avgConfidence;
            totalMdTokens += p.result.estimatedMdTokens;
        }
    }

    const QString unit = (m_mode == AppMode::PdfToMd) ? QStringLiteral("pages")
                       : (m_mode == AppMode::WordToMd) ? QStringLiteral("docs")
                       : QStringLiteral("photos");

    m_queueCountPill->setText(QString::number(m_photos.size()));
    m_queueStack->setCurrentIndex(m_photos.isEmpty() ? 0 : 1);
    if (m_photos.isEmpty()) {
        m_queueSummaryLabel->setText(QStringLiteral("0 %1 queued").arg(unit));
    } else if (readyCount > 0) {
        if (m_mode == AppMode::WordToMd) {
            m_queueSummaryLabel->setText(
                QStringLiteral("%1/%2 ready · ~%3 tok")
                    .arg(readyCount)
                    .arg(m_photos.size())
                    .arg(TokenEstimator::formatTokenCount(totalMdTokens)));
        } else {
            const double avg = (confSum / readyCount) * 100.0;
            m_queueSummaryLabel->setText(
                QStringLiteral("%1 %2 · %3 ready · %4%")
                    .arg(m_photos.size())
                    .arg(unit)
                    .arg(readyCount)
                    .arg(avg, 0, 'f', 1));
        }
    } else {
        m_queueSummaryLabel->setText(QStringLiteral("%1 %2 queued").arg(m_photos.size()).arg(unit));
    }

    m_btnAddPhotos->setEnabled(!running);
    m_btnAddFolder->setEnabled(!running);
    m_btnClear->setEnabled(!running && !m_photos.isEmpty());
    m_btnExport->setEnabled(!running && readyCount > 0);
    m_btnCopy->setEnabled(readyCount > 0);

    if (running) {
        m_btnExtract->setText(QStringLiteral("Cancel"));
        m_btnExtract->setObjectName("DangerButton");
        m_btnExtract->setIcon(Icons::fromSvg(Icons::stopCircle(), QColor("#C1FF72"), 15));
    } else {
        if (m_mode == AppMode::PhotoToText) {
            m_btnExtract->setText(m_photos.size() > 1 ? QStringLiteral("Extract All") : QStringLiteral("Extract Text"));
        } else {
            m_btnExtract->setText(m_photos.size() > 1 ? QStringLiteral("Convert All") : QStringLiteral("Convert to MD"));
        }
        m_btnExtract->setObjectName("PrimaryButton");
        m_btnExtract->setIcon(Icons::fromSvg(Icons::scanText(), QColor("#1D1D1D"), 15));
    }
    m_btnExtract->style()->unpolish(m_btnExtract);
    m_btnExtract->style()->polish(m_btnExtract);
}

void MainWindow::setStatus(const QString& text, const QString& dotColor) {
    m_statusLabel->setText(text);
    m_statusDot->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 4px;").arg(dotColor));
}

void MainWindow::onViewModeChanged(int mode) {
    m_viewMode = mode;
    m_outputStack->setCurrentIndex(mode == 0 ? 0 : 1);
    updateCopyButtonAppearance();
    refreshOutputView();
}

void MainWindow::onScopeChanged(bool allBatch) {
    m_allBatchScope = allBatch;
    refreshOutputView();
}

void MainWindow::onToggleOverlays(bool checked) {
    m_inspector->setShowOverlays(checked);
}

void MainWindow::onCopyFormatted() {
    auto* mime = new QMimeData();
    if (m_viewMode == 0) {
        mime->setHtml(wrapDocumentHtml(buildCombinedHtml(m_allBatchScope)));
        mime->setText(buildCombinedPlainText(m_allBatchScope));
    } else if (m_viewMode == 1) {
        mime->setText(buildCombinedMarkdown(m_allBatchScope));
    } else {
        mime->setText(buildCombinedPlainText(m_allBatchScope));
    }
    QApplication::clipboard()->setMimeData(mime);

    // Crisp confirmation feedback
    m_btnCopy->setText(QStringLiteral("Copied"));
    m_btnCopy->setIcon(Icons::fromSvg(Icons::checkIcon(), QColor("#52BE23"), 14));
    if (m_viewMode == 1) {
        setStatus(QStringLiteral("Copied LLM-ready Markdown to clipboard"), "#52BE23");
    } else {
        setStatus(QStringLiteral("Copied formatted output to clipboard"), "#52BE23");
    }

    QTimer::singleShot(1800, this, [this]() {
        updateCopyButtonAppearance();
    });
}

QJsonArray MainWindow::collectExportDocuments(bool allBatch) const {
    QJsonArray docs;
    if (!allBatch && m_selectedIndex >= 0 && m_selectedIndex < m_photos.size() &&
        m_photos[m_selectedIndex].result.valid) {
        docs.append(m_photos[m_selectedIndex].result.rawJson);
        return docs;
    }
    for (const PhotoItem& item : m_photos) {
        if (item.result.valid) {
            docs.append(item.result.rawJson);
        }
    }
    return docs;
}

void MainWindow::onExportFormat(const QString& format, int forceAll) {
    const bool exportAll = (forceAll == 1) ? true : (forceAll == 0 ? false : m_allBatchScope);
    const QJsonArray docs = collectExportDocuments(exportAll);
    if (docs.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("No Converted Documents"),
                                 QStringLiteral("Run extraction/conversion first before exporting."));
        return;
    }

    QString prefix = QStringLiteral("Marrow");
    if (m_mode == AppMode::PdfToMd) prefix = QStringLiteral("Marrow_PDF");
    else if (m_mode == AppMode::WordToMd) prefix = QStringLiteral("Marrow_Word");

    QString filter;
    QString defaultName = exportAll ? (prefix + QStringLiteral("_Batch")) : (prefix + QStringLiteral("_Document"));
    if (format == "docx") {
        filter = QStringLiteral("Word Document (*.docx)");
        defaultName += ".docx";
    } else if (format == "html") {
        filter = QStringLiteral("HTML Document (*.html)");
        defaultName += ".html";
    } else if (format == "md") {
        filter = QStringLiteral("Markdown (*.md)");
        defaultName += ".md";
    } else {
        filter = QStringLiteral("Text File (*.txt)");
        defaultName += ".txt";
    }

    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Export Document"), defaultName, filter);
    if (outPath.isEmpty()) return;

    setStatus(QStringLiteral("Exporting %1 item(s) to %2...").arg(docs.size()).arg(format.toUpper()), "#0097B2");
    m_bridge->exportDocuments(docs, format, outPath);
}

void MainWindow::onEngineStatus(const QString& msg) {
    setStatus(msg, "#0097B2");
}

void MainWindow::onBatchStarted(int total) {
    m_batchProgress->setProperty("complete", false);
    m_batchProgress->style()->unpolish(m_batchProgress);
    m_batchProgress->style()->polish(m_batchProgress);
    m_batchProgress->setRange(0, 100);
    m_batchProgress->setValue(0);
    m_progressPctLabel->setText(QStringLiteral("0%"));
    setStatus(QStringLiteral("Processing batch of %1 item(s)...").arg(total), "#0097B2");
}

void MainWindow::onItemStarted(int index, int total, const QString& label) {
    if (index < 0 || index >= m_activeBatchIndices.size()) return;
    const int photoIdx = m_activeBatchIndices[index];
    if (photoIdx < 0 || photoIdx >= m_photos.size()) return;

    m_photos[photoIdx].status = PhotoStatus::Processing;
    rebuildQueueRow(photoIdx);
    setStatus(QStringLiteral("Processing %1 of %2: %3").arg(index + 1).arg(total).arg(label), "#0097B2");
    if (m_selectedIndex == photoIdx) {
        refreshOutputView();
    }
}

void MainWindow::onItemCompleted(int index, int total, const OcrResult& result) {
    if (index < 0 || index >= m_activeBatchIndices.size()) return;
    const int photoIdx = m_activeBatchIndices[index];
    if (photoIdx < 0 || photoIdx >= m_photos.size()) return;

    m_photos[photoIdx].status = PhotoStatus::Ready;
    m_photos[photoIdx].result = result;
    if (!result.previewImagePath.isEmpty()) {
        m_photos[photoIdx].previewImagePath = result.previewImagePath;
    }
    rebuildQueueRow(photoIdx);

    const int pct = qBound(0, qRound(((index + 1) * 100.0) / qMax(1, total)), 100);
    m_batchProgress->setValue(pct);
    m_progressPctLabel->setText(QStringLiteral("%1%").arg(pct));

    if (m_selectedIndex == photoIdx || m_allBatchScope) {
        refreshCurrentView();
    }
    updateActionStates();
    setStatus(QStringLiteral("Completed %1 of %2 (~%3 LLM tokens)")
                  .arg(index + 1).arg(total).arg(result.estimatedMdTokens), "#52BE23");
}

void MainWindow::onItemFailed(int index, int total, const QString& label, const QString& error) {
    if (index < 0 || index >= m_activeBatchIndices.size()) return;
    const int photoIdx = m_activeBatchIndices[index];
    if (photoIdx < 0 || photoIdx >= m_photos.size()) return;

    m_photos[photoIdx].status = PhotoStatus::Error;
    m_photos[photoIdx].errorMessage = error;
    rebuildQueueRow(photoIdx);

    const int pct = qBound(0, qRound(((index + 1) * 100.0) / qMax(1, total)), 100);
    m_batchProgress->setValue(pct);
    m_progressPctLabel->setText(QStringLiteral("%1%").arg(pct));

    if (m_selectedIndex == photoIdx) {
        refreshCurrentView();
    }
    updateActionStates();
    setStatus(QStringLiteral("Error on %1: %2").arg(label, error), "#DC2626");
}

void MainWindow::onBatchFinished(bool cancelled) {
    updateActionStates();
    if (cancelled) {
        for (int idx : m_activeBatchIndices) {
            if (idx >= 0 && idx < m_photos.size() && m_photos[idx].status == PhotoStatus::Processing) {
                m_photos[idx].status = PhotoStatus::Queued;
                rebuildQueueRow(idx);
            }
        }
        setStatus(QStringLiteral("Batch conversion cancelled"), "#D97706");
    } else {
        m_batchProgress->setRange(0, 100);
        m_batchProgress->setValue(100);
        m_batchProgress->setProperty("complete", true);
        m_batchProgress->style()->unpolish(m_batchProgress);
        m_batchProgress->style()->polish(m_batchProgress);
        m_progressPctLabel->setText(QStringLiteral("100%"));
        m_progressPctLabel->setStyleSheet("color: #1D1D1D; font-family: 'Cascadia Code', 'Consolas', monospace; font-size: 10.5px; font-weight: 700; border: none;");

        int mdTok = 0, rawTok = 0;
        computeScopeTokens(true, mdTok, rawTok);
        const int saved = TokenEstimator::savingsPercent(rawTok, mdTok);
        if (mdTok > 0 && saved >= 5) {
            setStatus(QStringLiteral("Conversion complete · ~%1 LLM tokens (est. %2% token savings vs raw)")
                          .arg(mdTok).arg(saved), "#52BE23");
        } else {
            setStatus(QStringLiteral("Conversion complete (100%) · Ready to copy or export"), "#52BE23");
        }
    }
}

void MainWindow::onFatalError(const QString& error) {
    setStatus(error, "#DC2626");
    QMessageBox::critical(this, QStringLiteral("OCR Engine Error"), error);
}

void MainWindow::onExportSucceeded(const QString& outputPath, const QString& format) {
    setStatus(QStringLiteral("Exported %1 successfully: %2")
                  .arg(format.toUpper(), QFileInfo(outputPath).fileName()), "#52BE23");
}

void MainWindow::onExportFailed(const QString& error) {
    setStatus(QStringLiteral("Export failed: %1").arg(error), "#DC2626");
    QMessageBox::warning(this, QStringLiteral("Export Error"), error);
}
