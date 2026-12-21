#include "app/ThemeManager.h"

#include <QApplication>
#include <QHash>
#include <QPalette>

namespace equilorien::desktop {
namespace {

struct Palette {
    QString bg;
    QString surface;
    QString surfaceAlt;
    QString border;
    QString text;
    QString muted;
    QString accent;
    QString accentHover;
    QString accentSoft;
    QString accentBorder;
    QString onAccent;
    QString hover;
    QString scroll;
    QString warningSoft;
    QString warningBorder;
    QString danger;
};

Palette lightPalette()
{
    return {
        QStringLiteral("#F3F4F6"), QStringLiteral("#FFFFFF"), QStringLiteral("#F8F9FB"),
        QStringLiteral("#DDE0E5"), QStringLiteral("#1C1F24"), QStringLiteral("#6B7280"),
        QStringLiteral("#3255A4"), QStringLiteral("#2A488F"), QStringLiteral("#E8EDF8"),
        QStringLiteral("#C3D0EA"), QStringLiteral("#FFFFFF"), QStringLiteral("#EEF1F6"),
        QStringLiteral("#C6CBD4"), QStringLiteral("#FBF3E4"), QStringLiteral("#E8D3AC"),
        QStringLiteral("#A6433B")
    };
}

Palette darkPalette()
{
    return {
        QStringLiteral("#15171C"), QStringLiteral("#1D2026"), QStringLiteral("#22262D"),
        QStringLiteral("#333842"), QStringLiteral("#E7E9EE"), QStringLiteral("#9AA2AE"),
        QStringLiteral("#8CA6E0"), QStringLiteral("#A0B6E8"), QStringLiteral("#253149"),
        QStringLiteral("#3D4F73"), QStringLiteral("#10131A"), QStringLiteral("#262A32"),
        QStringLiteral("#3A404B"), QStringLiteral("#332B1D"), QStringLiteral("#5C4A2A"),
        QStringLiteral("#D98B82")
    };
}

// Maximum-contrast colours: black surfaces, white text, a yellow accent that
// stays distinguishable from both. Status is never carried by colour alone in
// the widgets, so the accent only highlights.
Palette highContrastPalette()
{
    return {
        QStringLiteral("#000000"), QStringLiteral("#000000"), QStringLiteral("#121212"),
        QStringLiteral("#FFFFFF"), QStringLiteral("#FFFFFF"), QStringLiteral("#E6E6E6"),
        QStringLiteral("#FFFF00"), QStringLiteral("#FFFF66"), QStringLiteral("#333300"),
        QStringLiteral("#FFFF00"), QStringLiteral("#000000"), QStringLiteral("#1F1F1F"),
        QStringLiteral("#FFFFFF"), QStringLiteral("#332B00"), QStringLiteral("#FFFF00"),
        QStringLiteral("#FF8080")
    };
}

Palette paletteOf(bool highContrast, bool dark)
{
    if (highContrast) {
        return highContrastPalette();
    }
    return dark ? darkPalette() : lightPalette();
}

QPalette applicationPalette(const Palette &colors, bool dark)
{
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(colors.bg));
    palette.setColor(QPalette::WindowText, QColor(colors.text));
    palette.setColor(QPalette::Base, QColor(colors.surface));
    palette.setColor(QPalette::AlternateBase, QColor(colors.surfaceAlt));
    palette.setColor(QPalette::ToolTipBase, QColor(colors.surface));
    palette.setColor(QPalette::ToolTipText, QColor(colors.text));
    palette.setColor(QPalette::Text, QColor(colors.text));
    palette.setColor(QPalette::PlaceholderText, QColor(colors.muted));
    palette.setColor(QPalette::Button, QColor(colors.surface));
    palette.setColor(QPalette::ButtonText, QColor(colors.text));
    palette.setColor(QPalette::BrightText, QColor(colors.onAccent));
    palette.setColor(QPalette::Highlight, QColor(colors.accent));
    palette.setColor(QPalette::HighlightedText, QColor(colors.onAccent));
    palette.setColor(QPalette::Link, QColor(colors.accent));
    palette.setColor(QPalette::Mid, QColor(colors.border));
    palette.setColor(QPalette::Midlight, QColor(colors.border));
    palette.setColor(QPalette::Dark, QColor(dark ? "#0E1013" : "#C4C8CF"));
    palette.setColor(QPalette::Light, QColor(dark ? "#2B3038" : "#FFFFFF"));
    palette.setColor(QPalette::Shadow, QColor(dark ? "#08090B" : "#B6BBC3"));
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor(colors.muted));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(colors.muted));
    palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(colors.muted));
    return palette;
}

} // namespace

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
{
}

QString ThemeManager::themeName(Theme theme)
{
    switch (theme) {
    case Theme::Dark:
        return QStringLiteral("dark");
    case Theme::HighContrast:
        return QStringLiteral("high-contrast");
    case Theme::Light:
        break;
    }
    return QStringLiteral("light");
}

ThemeManager::Theme ThemeManager::themeFromName(const QString &name)
{
    if (name == QLatin1String("dark")) {
        return Theme::Dark;
    }
    if (name == QLatin1String("high-contrast")) {
        return Theme::HighContrast;
    }
    return Theme::Light;
}

ThemeManager::Theme ThemeManager::theme() const
{
    return m_theme;
}

ThemeManager::Density ThemeManager::density() const
{
    return m_density;
}

void ThemeManager::setTheme(Theme theme)
{
    if (m_theme == theme) {
        return;
    }
    m_theme = theme;
    apply();
    emit themeChanged(theme);
}

void ThemeManager::setDensity(Density density)
{
    if (m_density == density) {
        return;
    }
    m_density = density;
    apply();
    emit densityChanged(density);
}

void ThemeManager::apply()
{
    if (qApp == nullptr) {
        return;
    }
    const bool highContrast = m_theme == Theme::HighContrast;
    const bool dark = m_theme != Theme::Light;
    const Palette colors = paletteOf(highContrast, dark);
    qApp->setPalette(applicationPalette(colors, dark));
    qApp->setStyleSheet(styleSheet());
}

QString ThemeManager::styleSheet() const
{
    const bool highContrast = m_theme == Theme::HighContrast;
    const bool dark = m_theme != Theme::Light;
    const Palette c = paletteOf(highContrast, dark);
    const bool compact = m_density == Density::Compact;

    QHash<QString, QString> tokens;
    tokens.insert(QStringLiteral("bg"), c.bg);
    tokens.insert(QStringLiteral("surface"), c.surface);
    tokens.insert(QStringLiteral("surfaceAlt"), c.surfaceAlt);
    tokens.insert(QStringLiteral("border"), c.border);
    tokens.insert(QStringLiteral("text"), c.text);
    tokens.insert(QStringLiteral("muted"), c.muted);
    tokens.insert(QStringLiteral("accent"), c.accent);
    tokens.insert(QStringLiteral("accentHover"), c.accentHover);
    tokens.insert(QStringLiteral("accentSoft"), c.accentSoft);
    tokens.insert(QStringLiteral("accentBorder"), c.accentBorder);
    tokens.insert(QStringLiteral("onAccent"), c.onAccent);
    tokens.insert(QStringLiteral("hover"), c.hover);
    tokens.insert(QStringLiteral("scroll"), c.scroll);
    tokens.insert(QStringLiteral("warningSoft"), c.warningSoft);
    tokens.insert(QStringLiteral("warningBorder"), c.warningBorder);
    tokens.insert(QStringLiteral("danger"), c.danger);
    tokens.insert(QStringLiteral("padButton"), compact ? QStringLiteral("4px 10px") : QStringLiteral("6px 12px"));
    tokens.insert(QStringLiteral("padInput"), compact ? QStringLiteral("4px 8px") : QStringLiteral("6px 8px"));
    tokens.insert(QStringLiteral("padNav"), compact ? QStringLiteral("5px 10px") : QStringLiteral("8px 12px"));

    QString sheet = QStringLiteral(R"(
QWidget {
    color: @{text};
}
QMainWindow, QDialog {
    background: @{bg};
}
QScrollArea {
    background: transparent;
    border: none;
}
QScrollArea > QWidget > QWidget {
    background: transparent;
}
QWidget#pageContent {
    background: transparent;
}
QLabel {
    background: transparent;
}
QWidget:disabled {
    color: @{muted};
}
#sidebar {
    background: @{surface};
    border-right: 1px solid @{border};
}
#wordmark {
    font-size: 17pt;
    font-weight: 600;
}
#wordmarkSub {
    color: @{muted};
    font-size: 8pt;
}
#workspaceStatus {
    background: @{surfaceAlt};
    border: 1px solid @{border};
    border-radius: 8px;
}
#workspaceDot {
    color: @{muted};
    font-size: 10pt;
}
#workspaceDot[open="true"] {
    color: @{accent};
}
#workspaceStatusText {
    color: @{muted};
    font-size: 9pt;
}
#versionLabel {
    color: @{muted};
    font-size: 8pt;
}
#workspaceNav {
    background: transparent;
    border: none;
    outline: 0;
}
#workspaceNav::item {
    color: @{text};
    padding: @{padNav};
    border-radius: 6px;
    margin: 1px 0;
}
#workspaceNav::item:hover {
    background: @{hover};
}
#workspaceNav::item:selected {
    background: @{accentSoft};
    color: @{accent};
    font-weight: 600;
}
#pageTitle {
    font-size: 20pt;
    font-weight: 600;
}
#pageSubtitle {
    color: @{muted};
    font-size: 10pt;
}
#card, #metric, #emptyState {
    background: @{surface};
    border: 1px solid @{border};
    border-radius: 8px;
}
#metric {
    background: @{surfaceAlt};
}
#metricCaption {
    color: @{muted};
    font-size: 9pt;
}
#metricValue {
    font-size: 16pt;
    font-weight: 600;
}
#metricValue[available="false"] {
    color: @{muted};
    font-weight: 400;
}
#metricDetail {
    color: @{muted};
    font-size: 9pt;
}
#cardTitle {
    font-size: 11pt;
    font-weight: 600;
}
#cardSubtitle {
    color: @{muted};
    font-size: 9pt;
}
#emptyState {
    background: @{surfaceAlt};
    border: 1px dashed @{border};
}
#emptyTitle {
    font-weight: 600;
}
#emptyDescription {
    color: @{muted};
}
#tableEmpty {
    color: @{muted};
    padding: 10px;
}
#banner {
    border-radius: 6px;
    border: 1px solid @{border};
    background: @{surfaceAlt};
}
#banner[tone="info"] {
    background: @{accentSoft};
    border-color: @{accentBorder};
}
#banner[tone="warning"] {
    background: @{warningSoft};
    border-color: @{warningBorder};
}
#bannerText {
    font-size: 9pt;
}
QTableView, QTreeView, QListView, QListWidget {
    background: @{surface};
    alternate-background-color: @{surfaceAlt};
    border: 1px solid @{border};
    border-radius: 8px;
    selection-background-color: @{accentSoft};
    selection-color: @{text};
    gridline-color: @{border};
    outline: 0;
}
QTableView::item, QTreeView::item, QListView::item, QListWidget::item {
    padding: 3px 4px;
}
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected, QListWidget::item:selected {
    background: @{accentSoft};
    color: @{text};
}
QHeaderView::section {
    background: @{surfaceAlt};
    color: @{muted};
    border: none;
    border-bottom: 1px solid @{border};
    padding: 6px 8px;
    font-weight: 600;
}
QTableCornerButton::section {
    background: @{surfaceAlt};
    border: none;
}
QLineEdit, QComboBox, QDateEdit, QSpinBox, QDoubleSpinBox, QPlainTextEdit, QTextEdit {
    background: @{surface};
    border: 1px solid @{border};
    border-radius: 6px;
    padding: @{padInput};
    selection-background-color: @{accent};
    selection-color: @{onAccent};
}
QLineEdit:focus, QComboBox:focus, QDateEdit:focus, QSpinBox:focus,
QDoubleSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus {
    border-color: @{accent};
}
QComboBox::drop-down {
    border: none;
    width: 20px;
}
QComboBox QAbstractItemView {
    background: @{surface};
    border: 1px solid @{border};
    selection-background-color: @{accentSoft};
    selection-color: @{text};
}
QPushButton {
    background: @{surface};
    border: 1px solid @{border};
    border-radius: 6px;
    padding: @{padButton};
}
QPushButton:hover {
    background: @{hover};
}
QPushButton:pressed {
    background: @{surfaceAlt};
}
QPushButton:disabled {
    color: @{muted};
    background: @{surfaceAlt};
    border-color: @{border};
}
QPushButton[primary="true"] {
    background: @{accent};
    color: @{onAccent};
    border-color: @{accent};
}
QPushButton[primary="true"]:hover {
    background: @{accentHover};
}
QPushButton[primary="true"]:disabled {
    background: @{accentSoft};
    color: @{muted};
    border-color: @{border};
}
QToolButton {
    background: transparent;
    border: none;
    border-radius: 6px;
    padding: 3px 6px;
}
QToolButton:hover {
    background: @{hover};
}
QCheckBox, QRadioButton {
    spacing: 6px;
}
QTabWidget::pane {
    border: 1px solid @{border};
    border-radius: 8px;
    background: @{surface};
    top: -1px;
}
QTabBar::tab {
    background: transparent;
    color: @{muted};
    padding: 7px 12px;
    border-bottom: 2px solid transparent;
}
QTabBar::tab:selected {
    color: @{accent};
    border-bottom: 2px solid @{accent};
}
QTabBar::tab:hover {
    color: @{text};
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: @{scroll};
    border-radius: 4px;
    min-height: 30px;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: @{scroll};
    border-radius: 4px;
    min-width: 30px;
}
QScrollBar::add-line, QScrollBar::sub-line {
    width: 0;
    height: 0;
}
QScrollBar::add-page, QScrollBar::sub-page {
    background: transparent;
}
QToolTip {
    background: @{surface};
    color: @{text};
    border: 1px solid @{border};
    padding: 4px 6px;
}
QSplitter::handle {
    background: transparent;
}
QSplitter::handle:horizontal {
    width: 8px;
}
QSplitter::handle:vertical {
    height: 8px;
}
QProgressBar {
    border: 1px solid @{border};
    border-radius: 5px;
    background: @{surfaceAlt};
    text-align: center;
    min-height: 14px;
}
QProgressBar::chunk {
    background: @{accent};
    border-radius: 4px;
}
QMenu {
    background: @{surface};
    border: 1px solid @{border};
    padding: 4px;
}
QMenu::item {
    padding: 6px 18px;
    border-radius: 4px;
}
QMenu::item:selected {
    background: @{accentSoft};
    color: @{text};
}
QMenu::separator {
    height: 1px;
    background: @{border};
    margin: 4px 6px;
}
QCalendarWidget QWidget#qt_calendar_navigationbar {
    background: @{surfaceAlt};
}
QCalendarWidget QAbstractItemView {
    background: @{surface};
    selection-background-color: @{accent};
    selection-color: @{onAccent};
}
)");

    for (auto it = tokens.cbegin(); it != tokens.cend(); ++it) {
        sheet.replace(QStringLiteral("@{") + it.key() + QLatin1Char('}'), it.value());
    }
    return sheet;
}

} // namespace equilorien::desktop
