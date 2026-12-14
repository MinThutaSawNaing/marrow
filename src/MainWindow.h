#pragma once

#include "Models.h"

#include <QMainWindow>
#include <QTemporaryDir>
#include <QVector>

class CursorFieldWidget;
class ImageInspector;
class OcrBridge;
class QFrame;
class QLabel;
class QListWidget;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTextBrowser;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override = default;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void openMode(AppMode mode);
    void returnToMainMenu();

    void onAddFiles();
    void onAddFolder();
    void onClearQueue();
    void onExtractClicked();
    void onQueueSelectionChanged();
    void onRemovePhoto(const QString& photoId);

    void onCopyFormatted();
    void onExportFormat(const QString& format, int forceAll = -1);
    void onViewModeChanged(int mode);
    void onScopeChanged(bool allBatch);
    void onToggleOverlays(bool checked);

    // Bridge callbacks
    void onEngineStatus(const QString& msg);
    void onBatchStarted(int total);
    void onItemStarted(int index, int total, const QString& label);
    void onItemCompleted(int index, int total, const OcrResult& result);
    void onItemFailed(int index, int total, const QString& label, const QString& error);
    void onBatchFinished(bool cancelled);
    void onFatalError(const QString& error);
    void onExportSucceeded(const QString& outputPath, const QString& format);
    void onExportFailed(const QString& error);

private:
    void buildUi();
    QWidget* buildHomePage();
    QWidget* buildEditorPage();
    QFrame* buildTopBar();
    QFrame* buildQueuePanel();
    QFrame* buildInspectorPanel();
    QFrame* buildOutputPanel();
    QFrame* buildStatusBar();

    void applyModeUi();
    void rebuildExportMenu();
    void updateCopyButtonAppearance();

    void addPathsToQueue(const QStringList& rawPaths);
    void rebuildQueueRow(int index);
    void refreshCurrentView();
    void refreshOutputView();
    void refreshTelemetry();
    void updateActionStates();
    void setStatus(const QString& text, const QString& dotColor = "#64748B");

    QString buildCombinedHtml(bool allBatch) const;
    QString buildCombinedMarkdown(bool allBatch) const;
    QString buildCombinedPlainText(bool allBatch) const;
    QJsonArray collectExportDocuments(bool allBatch) const;
    void computeScopeTokens(bool allBatch, int& outMdTokens, int& outRawTokens) const;

    // App state
    AppMode m_mode = AppMode::PhotoToText;
    bool m_hasOpenedModeOnce = false;
    QTemporaryDir m_tempDir;

    // Data
    QVector<PhotoItem> m_photos;
    QVector<int> m_activeBatchIndices;
    int m_selectedIndex = -1;
    int m_viewMode = 0; // 0 = Formatted, 1 = Markdown, 2 = Plain Text
    bool m_allBatchScope = false;

    // Engine
    OcrBridge* m_bridge = nullptr;

    // Root navigation stack (0 = Main Menu, 1 = Editor Workspace)
    QStackedWidget* m_rootStack = nullptr;
    CursorFieldWidget* m_cursorField = nullptr;

    // Top bar controls
    QPushButton* m_btnBackMenu = nullptr;
    QLabel* m_modeBadge = nullptr;
    QPushButton* m_btnAddPhotos = nullptr;
    QPushButton* m_btnAddFolder = nullptr;
    QPushButton* m_btnClear = nullptr;
    QPushButton* m_btnExtract = nullptr;
    QPushButton* m_btnExport = nullptr;
    QMenu* m_exportMenu = nullptr;

    // Left queue panel
    QLabel* m_queueCountPill = nullptr;
    QStackedWidget* m_queueStack = nullptr;
    QLabel* m_queueEmptyIcon = nullptr;
    QLabel* m_queueEmptyTitle = nullptr;
    QLabel* m_queueEmptySub = nullptr;
    QListWidget* m_queueList = nullptr;
    QProgressBar* m_batchProgress = nullptr;
    QLabel* m_queueSummaryLabel = nullptr;
    QLabel* m_progressPctLabel = nullptr;

    // Center inspector panel
    ImageInspector* m_inspector = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QPushButton* m_btnOverlays = nullptr;

    // Right output panel
    QPushButton* m_tabFormatted = nullptr;
    QPushButton* m_tabMarkdown = nullptr;
    QPushButton* m_tabPlain = nullptr;
    QPushButton* m_scopeCurrent = nullptr;
    QPushButton* m_scopeAll = nullptr;
    QLabel* m_tokenPill = nullptr;
    QPushButton* m_btnCopy = nullptr;
    QStackedWidget* m_outputStack = nullptr;
    QTextBrowser* m_formattedViewer = nullptr;
    QPlainTextEdit* m_codeViewer = nullptr;

    // Status bar
    QLabel* m_statusDot = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_telemetryLabel = nullptr;
};
