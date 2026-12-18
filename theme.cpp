#include "theme.h"

#include <QApplication>
#include <QSettings>
#include <QVector>
#include <QPair>

// ---------------------------------------------------------------------------
// Palettes
// ---------------------------------------------------------------------------

static Palette makeLightPalette()
{
    Palette p;

    p.surface        = QColor("#f5f7fa");
    p.surfaceAlt     = QColor("#eef1f6");
    p.card           = QColor("#ffffff");
    p.cardHover      = QColor("#f3f6fb");
    p.border         = QColor("#dfe4ec");
    p.borderStrong   = QColor("#c7cfdb");

    p.text           = QColor("#101828");
    p.textMuted      = QColor("#667085");

    p.accent         = QColor("#2f6feb");
    p.accentText     = QColor("#ffffff");
    p.accentSoft     = QColor("#e8f0fe");

    p.up             = QColor("#16a34a");
    p.upSoft         = QColor("#dcfce7");
    p.down           = QColor("#dc2626");
    p.downSoft       = QColor("#fee2e2");
    p.warn           = QColor("#d97706");

    p.tabStrip       = QColor("#dee1e6");
    p.tabActive      = p.surface;          // must match, so tabs join the page
    p.tabHover       = QColor("#e8eaed");
    p.tabTextActive  = p.text;
    p.tabTextInactive= QColor("#5f6368");
    p.tabSeparator   = QColor("#bdc1c6");

    p.menuBg         = QColor("#ffffff");
    p.menuBorder     = QColor("#dfe4ec");
    p.menuHover      = QColor("#eef2fb");

    p.heartbeatEmpty = QColor("#e6e9ef");

    return p;
}

static Palette makeDarkPalette()
{
    Palette p;

    // Desaturated navy-slate rather than near-black: keeps UP/DOWN readable
    // for hours without the harsh contrast of pure black behind bright dots.
    p.surface        = QColor("#131a24");
    p.surfaceAlt     = QColor("#172030");
    p.card           = QColor("#1a2230");
    p.cardHover      = QColor("#212b3b");
    p.border         = QColor("#2a3547");
    p.borderStrong   = QColor("#3b485e");

    p.text           = QColor("#e6ecf5");
    p.textMuted      = QColor("#8fa0b8");

    p.accent         = QColor("#5b8cff");
    p.accentText     = QColor("#0b1220");
    p.accentSoft     = QColor("#1e2a44");

    p.up             = QColor("#34d399");
    p.upSoft         = QColor("#10331f");
    p.down           = QColor("#f87171");
    p.downSoft       = QColor("#3a1414");
    p.warn           = QColor("#fbbf24");

    p.tabStrip       = QColor("#0f151e");
    p.tabActive      = p.surface;          // must match, so tabs join the page
    p.tabHover       = QColor("#1b2432");
    p.tabTextActive  = p.text;
    p.tabTextInactive= QColor("#8fa0b8");
    p.tabSeparator   = QColor("#33405a");

    p.menuBg         = QColor("#1a2230");
    p.menuBorder     = QColor("#2a3547");
    p.menuHover      = QColor("#24314a");

    p.heartbeatEmpty = QColor("#253044");

    return p;
}

static const Palette &lightPalette()
{
    static const Palette p = makeLightPalette();
    return p;
}

static const Palette &darkPalette()
{
    static const Palette p = makeDarkPalette();
    return p;
}

// ---------------------------------------------------------------------------
// ThemeManager
// ---------------------------------------------------------------------------

ThemeManager *ThemeManager::instance()
{
    static ThemeManager manager;
    return &manager;
}

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
{
    // main.cpp sets the organisation/application name before touching the
    // theme, so this lands in the same place as ips.txt's settings scope.
    QSettings settings;
    m_dark = settings.value("ui/darkMode", false).toBool();
}

const Palette &ThemeManager::palette() const
{
    return m_dark ? darkPalette() : lightPalette();
}

void ThemeManager::setDark(bool dark)
{
    if (m_dark == dark)
        return;

    m_dark = dark;

    QSettings settings;
    settings.setValue("ui/darkMode", m_dark);

    apply();
    emit changed();
}

void ThemeManager::apply()
{
    if (qApp)
        qApp->setStyleSheet(styleSheet());
}

// ---------------------------------------------------------------------------
// The application-wide stylesheet
//
// Tokens are written as %name% - the closing '%' matters, because it stops
// "%text%" from also matching the start of "%textMuted%" during replacement.
// ---------------------------------------------------------------------------

QString ThemeManager::styleSheet() const
{
    const Palette &p = palette();

    QString css = QStringLiteral(R"CSS(
* { outline: 0; }

QWidget {
    font-family: "Segoe UI", "Inter", "Helvetica Neue", sans-serif;
    font-size: 10pt;
    color: %text%;
}

QMainWindow, QDialog, QMessageBox { background: %surface%; }
QLabel { background: transparent; }

/* ---------- header ---------- */
QFrame#frameHeader {
    background: %card%;
    border: 1px solid %border%;
    border-radius: 12px;
}
QLabel#lblTitle {
    font-size: 17pt;
    font-weight: 600;
    color: %text%;
}
QLabel#lblSubtitle {
    font-size: 9pt;
    color: %textMuted%;
}

/* ---------- stat cards ---------- */
QFrame#frameUpCard, QFrame#frameDownCard, QFrame#frameTotalCard {
    background: %surfaceAlt%;
    border: 1px solid %border%;
    border-radius: 10px;
}
QLabel#lblUpText, QLabel#lblDownText, QLabel#lblTotalText {
    font-size: 9pt;
    font-weight: 600;
    color: %textMuted%;
}
QLabel#lblUpCount, QLabel#lblDownCount, QLabel#lblTotalCount {
    font-size: 22pt;
    font-weight: 600;
}
QLabel#lblUpCount    { color: %up%; }
QLabel#lblDownCount  { color: %down%; }
QLabel#lblTotalCount { color: %text%; }

/* ---------- toolbars ---------- */
QFrame#frameSearch, QFrame#frameButtons {
    background: transparent;
    border: none;
}

/* ---------- inputs ---------- */
QLineEdit {
    background: %card%;
    border: 1px solid %border%;
    border-radius: 8px;
    padding: 8px 12px;
    selection-background-color: %accent%;
    selection-color: %accentText%;
}
QLineEdit:focus { border: 1px solid %accent%; }
QLineEdit:disabled { background: %surfaceAlt%; color: %textMuted%; }

QComboBox {
    background: %card%;
    border: 1px solid %border%;
    border-radius: 8px;
    padding: 7px 12px;
}
QComboBox:hover { border: 1px solid %borderStrong%; }
QComboBox:focus { border: 1px solid %accent%; }
QComboBox QAbstractItemView {
    background: %menuBg%;
    border: 1px solid %menuBorder%;
    padding: 4px;
    selection-background-color: %accentSoft%;
    selection-color: %text%;
}

QCheckBox { spacing: 8px; }
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border: 1px solid %borderStrong%;
    border-radius: 4px;
    background: %card%;
}
QCheckBox::indicator:hover  { border: 1px solid %accent%; }
QCheckBox::indicator:checked {
    background: %accent%;
    border: 1px solid %accent%;
}

/* ---------- buttons ---------- */
QPushButton {
    background: %card%;
    border: 1px solid %border%;
    border-radius: 8px;
    padding: 8px 16px;
    min-height: 22px;
    font-weight: 500;
    color: %text%;
}
QPushButton:hover   { background: %cardHover%; border: 1px solid %borderStrong%; }
QPushButton:pressed { background: %surfaceAlt%; }
QPushButton:disabled { background: %surfaceAlt%; color: %textMuted%; }

QPushButton#btnStartMonitoring, QPushButton#btnSave {
    background: %accent%;
    border: 1px solid %accent%;
    color: %accentText%;
    font-weight: 600;
}
QPushButton#btnStartMonitoring:hover, QPushButton#btnSave:hover {
    background: %accentHover%;
    border: 1px solid %accentHover%;
}

QPushButton#btnStopMonitoring { color: %down%; }
QPushButton#btnStopMonitoring:hover {
    background: %downSoft%;
    border: 1px solid %down%;
}

QPushButton#btnTheme {
    padding: 8px 12px;
    font-size: 12pt;
}

/* ---------- table ---------- */
QTableWidget, QTableView {
    background: %card%;
    alternate-background-color: %surfaceAlt%;
    border: 1px solid %border%;
    border-radius: 10px;
    gridline-color: transparent;
    selection-background-color: %accentSoft%;
    selection-color: %text%;
}
QTableView::item {
    border: none;
    border-bottom: 1px solid %border%;
    padding: 4px 8px;
}
QTableView::item:selected { background: %accentSoft%; color: %text%; }

QHeaderView { background: transparent; border: none; }
QHeaderView::section {
    background: %surfaceAlt%;
    color: %textMuted%;
    border: none;
    border-bottom: 1px solid %border%;
    padding: 10px 8px;
    font-weight: 600;
    font-size: 9pt;
}
QHeaderView::section:hover { color: %text%; }
QTableCornerButton::section { background: %surfaceAlt%; border: none; }

/* ---------- trees (History tab) ---------- */
QTreeView, QTreeWidget {
    background: %card%;
    border: none;
    selection-background-color: %accentSoft%;
    selection-color: %text%;
}
QTreeView::item { padding: 6px 4px; }
QTreeView::item:hover    { background: %cardHover%; }
QTreeView::item:selected { background: %accentSoft%; color: %text%; }

/* ---------- scrollbars ---------- */
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: %borderStrong%;
    border-radius: 5px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover { background: %textMuted%; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }

QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: %borderStrong%;
    border-radius: 5px;
    min-width: 28px;
}
QScrollBar::handle:horizontal:hover { background: %textMuted%; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }

/* ---------- context menu (right-click on a host row) ---------- */
QMenu {
    background: %menuBg%;
    border: 1px solid %menuBorder%;
    border-radius: 10px;
    padding: 6px;
}
QMenu::item {
    padding: 8px 32px 8px 14px;
    border-radius: 7px;
    color: %text%;
}
QMenu::item:selected { background: %menuHover%; }
QMenu::item:disabled { color: %textMuted%; }
QMenu::separator {
    height: 1px;
    background: %menuBorder%;
    margin: 6px 8px;
}

QMenuBar { background: %surface%; color: %text%; }
QMenuBar::item:selected { background: %menuHover%; }

QToolTip {
    background: %menuBg%;
    color: %text%;
    border: 1px solid %menuBorder%;
    padding: 6px 8px;
}

/* ---------- misc ---------- */
QFrame#frameFooter {
    background: transparent;
    border: none;
    border-top: 1px solid %border%;
}
QLabel#lblLastUpdated, QLabel#lblMonitoringStatus {
    color: %textMuted%;
    font-size: 9pt;
}
QStatusBar { background: transparent; color: %textMuted%; }
QSplitter::handle { background: %border%; }
QSplitter::handle:horizontal { width: 1px; }
)CSS");

    const QVector<QPair<QString, QColor>> tokens = {
        { "%surface%",         p.surface },
        { "%surfaceAlt%",      p.surfaceAlt },
        { "%card%",            p.card },
        { "%cardHover%",       p.cardHover },
        { "%border%",          p.border },
        { "%borderStrong%",    p.borderStrong },
        { "%text%",            p.text },
        { "%textMuted%",       p.textMuted },
        { "%accent%",          p.accent },
        { "%accentHover%",     m_dark ? p.accent.lighter(112) : p.accent.darker(112) },
        { "%accentText%",      p.accentText },
        { "%accentSoft%",      p.accentSoft },
        { "%up%",              p.up },
        { "%upSoft%",          p.upSoft },
        { "%down%",            p.down },
        { "%downSoft%",        p.downSoft },
        { "%warn%",            p.warn },
        { "%menuBg%",          p.menuBg },
        { "%menuBorder%",      p.menuBorder },
        { "%menuHover%",       p.menuHover },
    };

    for (const auto &token : tokens)
        css.replace(token.first, token.second.name(QColor::HexRgb));

    return css;
}
