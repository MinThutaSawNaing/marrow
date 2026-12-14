#pragma once

#include <QString>

namespace Theme {

// Marrow Brand Color System
// Ink    #1D1D1D  (Primary text on light & lime; dark badge fills)
// Lime   #C1FF72  (Primary CTA fill with Ink text 14.3:1 AAA; Lime on Ink highlights; NEVER text on white)
// Lagoon #0097B2  (Gradient start; crisp active/selection borders & progress fill)
// Spring #7ED957  (Gradient midpoint)
// Leaf   #52BE23  (Gradient end; completion state & local engine status)
// Warm Paper #F7F8F4 / Surface #FFFFFF / Borders #E2E5DC
inline QString enterpriseStyleSheet() {
    return R"(
* {
    font-family: "Inter", "Segoe UI", -apple-system, BlinkMacSystemFont, sans-serif;
    outline: none;
}

QMainWindow {
    background-color: #F7F8F4;
}

/* ---- Top Header Bar ---- */
QFrame#TopBar {
    background-color: #FFFFFF;
    border-bottom: 1px solid #E2E5DC;
}

QLabel#BrandTitle {
    color: #1D1D1D;
    font-size: 15px;
    font-weight: 800;
    letter-spacing: -0.35px;
}

QLabel#EnterpriseBadge {
    background-color: #F0F2EC;
    color: #1D1D1D;
    border: 1px solid #D7DBD0;
    border-radius: 4px;
    padding: 0px 7px;
    font-size: 8.5px;
    font-weight: 700;
    letter-spacing: 0.7px;
}

/* ---- Buttons ---- */
QPushButton {
    background-color: #FFFFFF;
    color: #1D1D1D;
    border: 1px solid #CFD4C8;
    border-radius: 6px;
    padding: 0px 12px;
    min-height: 30px;
    font-size: 12px;
    font-weight: 600;
}

QPushButton#ExportButton::menu-indicator {
    image: none;
    width: 0px;
}

QPushButton:hover {
    background-color: #F7F8F4;
    border-color: #9DA496;
}

QPushButton:pressed {
    background-color: #ECEFE7;
}

QPushButton:disabled {
    background-color: #F7F8F4;
    color: #9DA496;
    border-color: #E2E5DC;
}

/* Marrow Signature Primary CTA: Ink (#1D1D1D) on Lime (#C1FF72) — 14.3:1 AAA */
QPushButton#PrimaryButton {
    background-color: #C1FF72;
    color: #1D1D1D;
    border: 1px solid #7ED957;
    padding: 0px 14px;
    min-height: 30px;
    font-weight: 700;
}

QPushButton#PrimaryButton:hover {
    background-color: #B4FA5C;
    border-color: #52BE23;
}

QPushButton#PrimaryButton:pressed {
    background-color: #A5F048;
    border-color: #44A61B;
}

QPushButton#PrimaryButton:disabled {
    background-color: #E8F5D6;
    border-color: #D5E8BC;
    color: #7D8A70;
}

QPushButton#DangerButton {
    background-color: #1D1D1D;
    color: #FFFFFF;
    border: 1px solid #1D1D1D;
    padding: 0px 14px;
    min-height: 30px;
}

QPushButton#DangerButton:hover {
    background-color: #333333;
}

QPushButton#GhostButton {
    background-color: transparent;
    color: #4F534B;
    border: 1px solid transparent;
    padding: 0px 9px;
    min-height: 26px;
    font-size: 11.5px;
    font-weight: 600;
    border-radius: 5px;
}

QPushButton#GhostButton:hover {
    background-color: #F0F2EC;
    color: #1D1D1D;
}

QPushButton#GhostButton:checked {
    background-color: #E6F6F9;
    color: #1D1D1D;
    border: 1px solid #8CD5E2;
}

QPushButton#IconButton {
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: 5px;
    padding: 0px;
    min-width: 26px;
    min-height: 26px;
    max-width: 26px;
    max-height: 26px;
}

QPushButton#IconButton:hover {
    background-color: #F0F2EC;
    border-color: #E2E5DC;
}

QPushButton#IconButton:checked {
    background-color: #E6F6F9;
    border-color: #8CD5E2;
}

/* ---- Segmented Tabs ---- */
QFrame#SegmentBar {
    background-color: #F0F2EC;
    border: 1px solid #E2E5DC;
    border-radius: 6px;
}

QPushButton#SegmentBtn {
    background-color: transparent;
    color: #4F534B;
    border: 1px solid transparent;
    border-radius: 4px;
    padding: 0px 9px;
    min-height: 22px;
    font-size: 11px;
    font-weight: 600;
}

QPushButton#SegmentBtn:hover {
    color: #1D1D1D;
}

QPushButton#SegmentBtn:checked {
    background-color: #FFFFFF;
    color: #1D1D1D;
    border: 1px solid #CFD4C8;
}

/* ---- Panels ---- */
QFrame#QueuePanel, QFrame#InspectorPanel, QFrame#OutputPanel {
    background-color: #FFFFFF;
}

QFrame#QueuePanel {
    border-right: 1px solid #E2E5DC;
}

QFrame#InspectorPanel {
    border-right: 1px solid #E2E5DC;
}

QFrame#SubHeader {
    background-color: #F7F8F4;
    border-bottom: 1px solid #E2E5DC;
}

QLabel#SectionLabel {
    color: #5C6157;
    font-size: 10.5px;
    font-weight: 700;
    letter-spacing: 0.7px;
}

QLabel#CountPill {
    background-color: #E6E9E0;
    color: #1D1D1D;
    border-radius: 10px;
    padding: 0px 7px;
    font-size: 10.5px;
    font-weight: 700;
}

/* ---- Queue List ---- */
QListWidget#PhotoQueue {
    background-color: #FFFFFF;
    border: none;
    padding: 6px;
}

QListWidget#PhotoQueue::item {
    background-color: #FFFFFF;
    border: 1px solid #E2E5DC;
    border-radius: 8px;
    margin-bottom: 6px;
    padding: 0px;
}

QListWidget#PhotoQueue::item:hover {
    background-color: #F7F8F4;
    border-color: #CFD4C8;
}

QListWidget#PhotoQueue::item:selected {
    background-color: #F0F9FA;
    border: 1.5px solid #0097B2;
}

/* ---- Output Paper Canvas ---- */
QFrame#PaperContainer {
    background-color: #F2F4EE;
}

QTextBrowser#FormattedViewer {
    background-color: #FFFFFF;
    color: #1D1D1D;
    border: 1px solid #E2E5DC;
    border-radius: 8px;
    padding: 18px 22px;
    selection-background-color: #C1FF72;
    selection-color: #1D1D1D;
}

QPlainTextEdit#CodeViewer {
    background-color: #FFFFFF;
    color: #1D1D1D;
    border: 1px solid #E2E5DC;
    border-radius: 8px;
    padding: 14px 16px;
    font-family: "Cascadia Code", "Consolas", "Courier New", monospace;
    font-size: 12px;
    selection-background-color: #C1FF72;
    selection-color: #1D1D1D;
}

/* ---- Progress Bar ---- */
QProgressBar {
    background-color: #E2E5DC;
    border: none;
    border-radius: 3px;
    height: 6px;
    text-align: center;
}

QProgressBar::chunk {
    background-color: #0097B2;
    border-radius: 3px;
}

QProgressBar[complete="true"]::chunk {
    background-color: #52BE23;
    border-radius: 3px;
}

/* ---- Bottom Status Bar ---- */
QFrame#StatusBar {
    background-color: #F7F8F4;
    border-top: 1px solid #E2E5DC;
}

QLabel#StatusText {
    color: #363934;
    font-size: 11px;
    font-weight: 500;
}

QLabel#TelemetryText {
    color: #5C6157;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10.5px;
}

/* ---- Menus ---- */
QMenu {
    background-color: #FFFFFF;
    border: 1px solid #CFD4C8;
    border-radius: 8px;
    padding: 4px;
}

QMenu::item {
    padding: 7px 14px;
    border-radius: 5px;
    color: #1D1D1D;
    font-size: 12px;
    font-weight: 500;
}

QMenu::item:selected {
    background-color: #C1FF72;
    color: #1D1D1D;
}

QMenu::separator {
    height: 1px;
    background: #E2E5DC;
    margin: 4px 8px;
}

/* ---- Scrollbars ---- */
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 2px;
}

QScrollBar::handle:vertical {
    background: #CFD4C8;
    border-radius: 4px;
    min-height: 28px;
}

QScrollBar::handle:vertical:hover {
    background: #9DA496;
}

QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}

QScrollBar:horizontal {
    background: transparent;
    height: 8px;
    margin: 2px;
}

QScrollBar::handle:horizontal {
    background: #CFD4C8;
    border-radius: 4px;
    min-width: 28px;
}

QScrollBar::handle:horizontal:hover {
    background: #9DA496;
}

QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}

/* ---- Main Menu: Marrow Split Launcher ---- */
QWidget#HomePage {
    background-color: #F7F8F4;
}

QFrame#HomeLeftPane {
    background-color: #FFFFFF;
    border-right: 1px solid #E2E5DC;
}

QWidget#HomeRightPane {
    background-color: #F7F8F4;
}

QLabel#VersionTag {
    color: #6D7268;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10.5px;
    font-weight: 600;
}

QLabel#HeroTitle {
    color: #1D1D1D;
    font-size: 31px;
    font-weight: 800;
    letter-spacing: -0.9px;
}

QLabel#HeroSubtitle {
    color: #4F534B;
    font-size: 13px;
    font-weight: 400;
}

QFrame#TokenSpecCard {
    background-color: #F7F8F4;
    border: 1px solid #E2E5DC;
    border-radius: 10px;
}

QLabel#SpecHeader {
    color: #6D7268;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 9.5px;
    font-weight: 700;
    letter-spacing: 0.8px;
}

QLabel#SpecRowLabel {
    color: #3D403A;
    font-size: 11.5px;
    font-weight: 500;
}

QLabel#SpecRowLabelAccent {
    color: #1D1D1D;
    font-size: 11.5px;
    font-weight: 700;
}

QLabel#SpecMonoVal {
    color: #6D7268;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 11px;
    font-weight: 600;
}

/* High-contrast Lime on Ink badge (14.3:1 AAA) */
QLabel#SpecMonoBadge {
    background-color: #1D1D1D;
    color: #C1FF72;
    border-radius: 4px;
    padding: 1px 7px;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10.5px;
    font-weight: 700;
}

QLabel#SpecFooter {
    color: #5C6157;
    font-size: 11px;
    font-weight: 500;
}

QLabel#WorkflowSectionLabel {
    color: #5C6157;
    font-size: 10.5px;
    font-weight: 700;
    letter-spacing: 0.9px;
}

QFrame#WorkflowRow {
    background-color: #FFFFFF;
    border: 1px solid #E2E5DC;
    border-radius: 10px;
}

QFrame#WorkflowRow:hover {
    background-color: #FAFCF7;
    border: 1.5px solid #0097B2;
}

QLabel#RowIconWell {
    background-color: #F0F2EC;
    border: 1px solid #E2E5DC;
    border-radius: 9px;
}

QLabel#RowTitle {
    color: #1D1D1D;
    font-size: 14.5px;
    font-weight: 700;
    letter-spacing: -0.2px;
}

QLabel#RowFormats {
    color: #6D7268;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10px;
    font-weight: 600;
}

QLabel#RowDesc {
    color: #4F534B;
    font-size: 12px;
    font-weight: 400;
}

QLabel#Keycap {
    background-color: #F7F8F4;
    color: #4F534B;
    border: 1px solid #CFD4C8;
    border-radius: 5px;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10.5px;
    font-weight: 700;
}

QFrame#HomeDropStrip {
    background-color: #FFFFFF;
    border: 1px dashed #C7CDC0;
    border-radius: 10px;
}

QFrame#HomeDropStrip:hover {
    border-color: #0097B2;
    background-color: #FAFCF7;
}

QPushButton#BackMenuButton {
    background-color: #F7F8F4;
    color: #1D1D1D;
    border: 1px solid #D7DBD0;
    border-radius: 6px;
    padding: 0px 10px;
    min-height: 30px;
    font-size: 11.5px;
    font-weight: 600;
}

QPushButton#BackMenuButton:hover {
    background-color: #ECEFE7;
    border-color: #B4BBA9;
    color: #1D1D1D;
}

/* Live LLM Token Savings Pill: Lime on Ink (14.3:1 AAA) */
QLabel#TokenPill {
    background-color: #1D1D1D;
    color: #C1FF72;
    border-radius: 5px;
    padding: 0px 8px;
    font-family: "Cascadia Code", "Consolas", monospace;
    font-size: 10.5px;
    font-weight: 700;
}
)";
}

} // namespace Theme
