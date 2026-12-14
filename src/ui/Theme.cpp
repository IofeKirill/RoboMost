#include "Theme.h"
#include <QApplication>
#include <QPalette>
#include <QFont>
#include <QSettings>
#include <QStyleHints>

namespace studio { namespace Theme {
namespace {
constexpr auto modeKey = "ui/theme";
constexpr auto accentKey = "ui/accent";

const char *chooseColor(bool light, bool blue, const char *lightGreen, const char *darkGreen,
                        const char *lightBlue, const char *darkBlue) {
    return blue ? (light ? lightBlue : darkBlue) : (light ? lightGreen : darkGreen);
}
}

Mode mode() {
    const auto value = QSettings().value(modeKey).toString();
    if (value == "light") return Mode::Light;
    if (value == "dark") return Mode::Dark;
    return Mode::System;
}

Accent accentPreference() {
    return QSettings().value(accentKey).toString() == "blue" ? Accent::Blue : Accent::Green;
}

void setMode(Mode mode) {
    QSettings().setValue(modeKey, mode == Mode::Light ? "light" : mode == Mode::Dark ? "dark" : "system");
}

void setAccent(Accent accent) {
    QSettings().setValue(accentKey, accent == Accent::Blue ? "blue" : "green");
}

bool systemIsLight() {
    // Remember the original system palette for Qt/platforms without a color scheme hint.
    static const bool paletteIsLight = QApplication::palette().color(QPalette::Window).lightness() >= 128;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) return scheme == Qt::ColorScheme::Light;
#endif
    return paletteIsLight;
}

bool isLight() { return qApp && qApp->property("studioLightTheme").toBool(); }
bool isBlue() { return qApp && qApp->property("studioBlueAccent").toBool(); }
QColor muted() { return QColor(chooseColor(isLight(), isBlue(), "#586b61", "#b5b5c1", "#52677a", "#b5b5c1")); }
QColor accent() { return QColor(chooseColor(isLight(), isBlue(), "#174b42", "#c1e86b", "#185c8d", "#64bdf5")); }

void apply(bool light, Accent choice) {
    const bool blue = choice == Accent::Blue;
    const auto color = [light, blue](const char *lightGreen, const char *darkGreen,
                                    const char *lightBlue, const char *darkBlue) {
        return QString::fromLatin1(chooseColor(light, blue, lightGreen, darkGreen, lightBlue, darkBlue));
    };
    qApp->setProperty("studioBlueAccent", blue);
    qApp->setProperty("studioLightTheme", light);
    qApp->setStyle("Fusion");
    QPalette p;
    const QColor window(color("#d9dde3", "#1b1b1f", "#d9dfe7", "#1b1b1f"));
    const QColor text(color("#20312d", "#ececf0", "#1d3143", "#ececf0"));
    const QColor base(color("#e4e6eb", "#1b1b1f", "#e4e8ed", "#1b1b1f"));
    const QColor alternate(color("#d9dde3", "#252529", "#d9dfe7", "#252529"));
    const QColor button(color("#e4e6eb", "#303036", "#e4e8ed", "#303036"));
    const QColor border(color("#bdc5cf", "#44444e", "#bccad8", "#44444e"));
    const QColor disabled(color("#65756f", "#878792", "#617487", "#878792"));
    const auto surface = color("#e4e6eb", "#252529", "#e4e8ed", "#252529");
    const auto selection = color("#cfdbcf", "#30493b", "#c8def0", "#28465e");
    const auto selectionText = light ? text.name() : QStringLiteral("#ffffff");
    const auto tip = color("#e4e6eb", "#303036", "#e4e8ed", "#303036");
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alternate);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, QColor(selection));
    p.setColor(QPalette::HighlightedText, QColor(selectionText));
    p.setColor(QPalette::Link, accent());
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, accent());
#endif
    p.setColor(QPalette::ToolTipBase, QColor(tip));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Mid, border);
    p.setColor(QPalette::Midlight, border.lighter(115));
    p.setColor(QPalette::Shadow, border);
    p.setColor(QPalette::Dark, border.darker(125));
    p.setColor(QPalette::Light, border.lighter(130));
    p.setColor(QPalette::Disabled, QPalette::Text, disabled);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabled);
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabled);
    p.setColor(QPalette::Disabled, QPalette::Base, alternate);
    qApp->setPalette(p);
    QFont font("Segoe UI", 10);
    qApp->setFont(font);
    QString css = QStringLiteral(R"CSS(
QMainWindow,QDialog {background:@window; color:@text;}
QWidget {color:@text;}
QLabel {background:transparent;}
QMenuBar,QToolBar,QStatusBar {background:@surface; border:0; spacing:6px;}
QMenuBar::item:selected,QMenu::item:selected {background:@hover;}
QMenu {background:@base; border:1px solid @border; padding:4px;}
QPushButton,QToolButton {background:@button; border:1px solid @border; border-radius:6px; padding:7px 11px;}
QPushButton#projectPresentationButton,QPushButton#homeRoboMostOverview {padding:0; min-height:26px;}
/* QFileDialog fixes its navigation buttons near 30px. The general horizontal
   padding would squeeze their icons to a few pixels inside that fixed box. */
QFileDialog QToolButton {padding:4px; min-width:20px; min-height:20px; icon-size:20px;}
QPushButton:hover,QToolButton:hover {background:@hover; border-color:@accent;}
QPushButton:pressed,#workspaceModeControls QPushButton:checked,QToolButton:checked {background:@selected; border-color:@accent;}
QPushButton:disabled,QToolButton:disabled {background:@alternate; color:@disabled; border-color:@border;}
QPushButton[primary="true"] {background:@primary; border-color:@primaryBorder; color:@primaryText;}
QPushButton[primary="true"]:hover {background:@primaryHover;}
QLineEdit,QPlainTextEdit,QTextEdit,QTreeWidget,QListWidget,QTableWidget,QComboBox,QSpinBox,QDoubleSpinBox {
 background:@base; color:@text; border:1px solid @border; border-radius:4px;
 selection-background-color:@selection; selection-color:@selectionText;}
QComboBox,QSpinBox,QDoubleSpinBox,QLineEdit {padding:5px;}
QComboBox:disabled,QLineEdit:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {background:@alternate; color:@disabled;}
QComboBox QAbstractItemView {background:@base; color:@text; selection-background-color:@selection; selection-color:@selectionText;}
QAbstractItemView::item {padding:2px;}
QTabWidget::pane {border:1px solid @border;}
QTabBar::tab {background:@surface; color:@muted; padding:9px 17px; border-right:1px solid @divider;}
QTabBar::tab:selected {background:@selected; color:@tabText; border-top:2px solid @accent;}
QDockWidget::title {background:@surface; padding:7px;}
QHeaderView::section {background:@surface; color:@text; border:0; padding:6px;}
QTableCornerButton::section {background:@surface; border:0;}
QGroupBox {border:1px solid @border; border-radius:6px; margin-top:15px; padding:10px 5px 5px;}
QGroupBox::title {subcontrol-origin:margin; left:10px; color:@accent;}
QSplitter::handle {background:@divider;}
QScrollBar:vertical {background:@window; width:11px; border:0;}
QScrollBar:horizontal {background:@window; height:11px; border:0;}
QScrollBar::handle:vertical,QScrollBar::handle:horizontal {background:@scroll; border-radius:4px; min-height:24px; min-width:24px;}
QScrollBar::add-line,QScrollBar::sub-line {width:0; height:0;}
QToolTip {background:@tip; color:@text; border:1px solid @border; padding:5px;}
QProgressBar {background:@alternate; border:1px solid @border; text-align:center;}
QProgressBar::chunk {background:@primary; @progressStripe}
QLabel[role="muted"] {color:@muted;}
QLabel[role="eyebrow"] {color:@accent; font-size:12px; font-weight:600;}
QLabel[role="homeTitle"] {font-size:43px; font-weight:650;}
QLabel[role="homeSubtitle"] {font-size:17px; color:@muted;}
QFrame[role="hero"] {background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 @hero1,stop:1 @hero2); border:1px solid @border; border-radius:16px;}
QFrame[role="hero"] QLabel {border:0; background:transparent;}
QPushButton[homeAction="true"] {text-align:left; border-radius:12px; padding:0;}
QPushButton[homeAction="true"] QLabel {border:0; background:transparent;}
QLabel[role="actionTitle"] {font-size:16px; font-weight:600;}
QLabel[role="actionDetail"] {font-size:12px; color:@muted;}
QPushButton[recentProject="true"] {text-align:left; padding:0; border-radius:9px;}
QPushButton[recentProject="true"] QLabel {background:transparent; border:0;}
QLabel[role="projectTitle"] {font-size:14px; font-weight:600;}
QLabel[role="fileTag"] {font-size:11px; color:@accent;}
QScrollArea#homeScroll {background:transparent; border:0;}
)CSS");
    const QList<QPair<QString, QString>> values = {
        {"@window", window.name()}, {"@text", text.name()}, {"@base", base.name()},
        {"@surface", surface}, {"@button", button.name()},
        {"@border", border.name()}, {"@alternate", alternate.name()},
        {"@disabled", disabled.name()}, {"@hover", color("#d7dde4", "#3b3b45", "#d8e1eb", "#3b3b45")},
        {"@selected", color("#cfdbcf", "#303036", "#c8def0", "#303036")}, {"@accent", accent().name()},
        {"@muted", muted().name()}, {"@scroll", color("#bbc4ce", "#54545e", "#adbfce", "#54545e")},
        {"@tip", tip},
        {"@hero1", color("#e4e6eb", "#303036", "#e4e8ed", "#303036")},
        {"@hero2", color("#d9dde3", "#252529", "#d9dfe7", "#252529")},
        {"@divider", color("#bbc4ce", "#44444e", "#bccad8", "#44444e")},
        {"@selectionText", selectionText}, {"@selection", selection},
        {"@primaryBorder", color("#174b42", "#607f5b", "#185c8d", "#40779f")},
        {"@primaryText", "#ffffff"},
        {"@primaryHover", color("#205e53", "#3d5845", "#216e9e", "#335773")},
        {"@primary", color("#174b42", "#30493b", "#185c8d", "#28465e")},
        {"@progressStripe", light ? QString() : QStringLiteral("border-top:2px solid %1;").arg(accent().name())},
        {"@tabText", light ? accent().name() : text.name()}};
    for (const auto &entry : values)
        css.replace(entry.first, entry.second);
    qApp->setStyleSheet(css);
}
}}
