#include "ui/Style.hpp"

#include "ui/SketchIcons.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QStyleFactory>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
Theme currentTheme;

// The application icon looks the same in every theme.
constexpr QColor ICON_TILE(0x19, 0x1e, 0x20);
constexpr QColor ICON_BARS(0xe9, 0xed, 0xec);
constexpr QColor ICON_LINE(0xff, 0x6a, 0xa8);

QString uiFamily   = "Segoe UI";
QString monoFamily = "Consolas";

QString addFont(const QString& file, const QString& fallback)
{
    const int id = QFontDatabase::addApplicationFont(":/fonts/" + file);
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    return families.isEmpty() ? fallback : families.first();
}

QFont face(const QString& family, int pixels, bool bold)
{
    QFont font(family);
    font.setPixelSize(pixels);
    font.setBold(bold);
    return font;
}

const char* const SHEET = R"(
QMainWindow, QWidget#root { background: @ground; }
QDialog { background: @panel; }
QWidget[role="bar"] { background: @chrome; }
QWidget[role="panel"] { background: @panel; }
QWidget[role="view"] { background: @field; }
QScrollArea { background: @panel; border: 0; }
QScrollBar { background: transparent; border: 0; }
QScrollBar:vertical { width: 12px; }
QScrollBar:horizontal { height: 12px; }
QScrollBar::handle { background: @line; border-radius: 3px; margin: 3px; }
QScrollBar::handle:vertical { min-height: 28px; }
QScrollBar::handle:horizontal { min-width: 28px; }
QScrollBar::handle:hover { background: @ink2; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSplitter::handle { background: @ground; }
QSplitter::handle:hover { background: @dye; }
QToolTip { background: @field; color: @ink; border: 1px solid @line; padding: 4px; }

QLabel[role="secondary"] { color: @ink2; }
QLabel[role="bad"] { color: @bad; }
QLabel[role="title"] { font-weight: 700; }
QLabel[role="heading"] { font-size: 19px; font-weight: 700; }

QPushButton { background: @panel; border: 1px solid @line; border-radius: 3px;
              min-height: 26px; padding: 0 11px; }
QPushButton:hover { background: @hover; }
QPushButton:checked { background: @ink; color: @field; border-color: @ink; }
QPushButton:focus { border: 2px solid @dye; padding: 0 10px; }
QPushButton[kind="main"] { background: @ink; border-color: @ink; color: @field; font-weight: 700;
                           min-width: 52px; }
QPushButton[kind="main"]:focus { border: 2px solid @dye; }
QPushButton[kind="main"]:disabled { background: @panel; border-color: @line; color: @ink2; }
QPushButton[kind="small"] { min-height: 22px; padding: 0 8px; }
QPushButton[kind="small"]:focus { padding: 0 7px; }
QPushButton[kind="seg"] { border-radius: 0; min-height: 22px; padding: 0 10px; margin: 0; }
QPushButton[kind="seg"]:focus { padding: 0 9px; }
QPushButton[kind="link"] { background: transparent; border: 1px solid transparent; color: @ink2;
                           text-decoration: underline; padding: 0 2px; }
QPushButton[kind="link"]:hover { color: @ink; }
QPushButton[kind="link"]:focus { border: 2px solid @dye; padding: 0 1px; }
QPushButton[kind="browse"] { background: transparent; border: 0; border-left: 1px solid @line;
                             border-radius: 0; min-height: 22px; min-width: 26px; padding: 0; }
QPushButton[kind="browse"]:hover { background: @hover; }
QPushButton[kind="browse"]:focus { border: 2px solid @dye; padding: 0; }
QPushButton[kind="quiet"] { background: transparent; border: 1px solid transparent; }
QPushButton[kind="quiet"]:hover { background: @hover; }
QPushButton[kind="quiet"]:checked { background: @hover; color: @ink; }
QPushButton[kind="quiet"]:focus { border: 2px solid @dye; }
QPushButton#case { font-size: 16px; font-weight: 700; text-align: left; padding: 0 8px;
                   min-height: 32px; }
QMenu { background: @panel; border: 1px solid @ink2; padding: 5px; }
QMenu::item { padding: 6px 26px 6px 28px; border-radius: 3px; }
QMenu::item:selected { background: @hover; color: @ink; }
QMenu::item:disabled { color: @ink2; }
QMenu::separator { height: 1px; background: @soft; margin: 5px 0; }
QMenu::indicator { width: 10px; height: 10px; left: 9px; border: 1px solid @ink2;
                   border-radius: 2px; }
QMenu::indicator:exclusive { border-radius: 5px; }
QMenu::indicator:checked { background: @ink; border-color: @ink; }
QPushButton[kind="icon"] { background: transparent; border: 1px solid transparent; padding: 0;
                           min-width: 26px; max-width: 26px; }
QPushButton[kind="icon"]:hover:enabled { background: @hover; }
QPushButton[kind="icon"]:focus { border: 2px solid @dye; padding: 0; }
QPushButton[kind="tool"] { background: transparent; border: 1px solid transparent; padding: 0;
    min-width: 30px; max-width: 30px; min-height: 28px; max-height: 28px; }
QPushButton[kind="tool"]:hover { background: @hover; }
QPushButton[kind="tool"]:checked { background: @dyeWash; border-color: @dye; }
QPushButton[kind="tool"]:focus { border: 2px solid @dye; }
QLabel[role="refused"] { background: @badWash; color: @bad; padding: 6px 12px; }
QPushButton[kind="reset"] { min-width: 9px; max-width: 9px; min-height: 9px; max-height: 9px;
                            padding: 0; border: 2px solid @ink; border-radius: 6px;
                            background: transparent; }
QPushButton[kind="reset"]:hover { background: @ink; }
QPushButton[kind="reset"]:focus { border-color: @dye; padding: 0; }

QCheckBox { spacing: 6px; border: 2px solid transparent; border-radius: 3px; padding: 1px 4px; }
QCheckBox:focus { border-color: @dye; }
QCheckBox::indicator { width: 10px; height: 10px; border: 1px solid @ink2; border-radius: 2px;
                       background: transparent; }
QCheckBox::indicator:checked { background: @ink; border-color: @ink; }

QLineEdit { background: @field; border: 1px solid @line; border-radius: 3px; min-height: 24px;
            padding: 0 7px; selection-background-color: @ink; selection-color: @field; }
QLineEdit:focus { border: 2px solid @dye; padding: 0 6px; }
QFrame[role="input"] { background: @field; border: 1px solid @line; border-radius: 3px; }
QFrame[role="input"][focused="true"] { border: 2px solid @dye; }
QFrame[role="input"][invalid="true"] { border-color: @bad; background: @badWash; }
QFrame[role="input"] QLineEdit { border: 0; background: transparent; padding: 0 6px;
                                 min-height: 22px; }
QFrame[role="derived"] QLineEdit { border: 0; background: transparent; padding: 0 6px; }
QFrame[role="derived"] QLabel { color: @ink2; padding-right: 6px; }
QFrame[role="input"] QLabel { color: @ink2; padding-right: 6px; background: transparent; }

QComboBox { background: @field; border: 1px solid @line; border-radius: 3px; min-height: 24px;
            padding: 0 7px; }
QComboBox:focus { border: 2px solid @dye; padding: 0 6px; }
QComboBox[invalid="true"] { border-color: @bad; background: @badWash; }
QComboBox::drop-down { border: 0; width: 20px; }
QComboBox::down-arrow { image: none; }
QComboBox QAbstractItemView { background: @field; border: 1px solid @line;
                              selection-background-color: @dyeWash; selection-color: @ink; }

QWidget#palettePanel { background: @panel; border: 1px solid @ink2; border-radius: 4px; }
QLineEdit#paletteInput { border: 0; border-bottom: 2px solid @dye; border-radius: 0;
                         background: @field; font-size: 18px; min-height: 46px; padding: 0 15px; }
QListWidget#paletteList { background: @panel; border: 0; outline: 0; }
QTabWidget#dock { background: @chrome; }
QTabWidget#dock::pane { border: 0; }
QTabWidget#dock QTabBar { background: @chrome; }
QTabWidget#dock > QWidget { background: @field; }
QTabWidget#dock QTabBar::tab { background: @chrome; color: @ink2; border: 0;
    border-right: 1px solid @soft; border-bottom: 3px solid transparent; padding: 5px 9px 3px; }
QTabWidget#dock QTabBar::tab:selected { background: @panel; color: @ink; font-weight: 700;
    border-bottom: 3px solid @ink; }
QTabWidget#dock QTabBar::tab:focus { border-bottom: 3px solid @dye; }
QPlainTextEdit#console { background: @field; border: 2px solid @field; font-family: "@mono";
    font-size: 13px; padding: 2px 8px; }
QPlainTextEdit#console:focus { border-color: @dye; }
QTreeWidget#forces, QTreeWidget#runs, QListWidget#problems { background: @field; border: 2px solid @field;
    outline: 0; font-family: "@ui"; }
QTreeWidget#forces:focus, QTreeWidget#runs:focus, QListWidget#problems:focus { border-color: @dye; }
QTreeWidget#forces::item, QTreeWidget#runs::item, QListWidget#problems::item { min-height: 25px; padding: 0 8px;
    border-bottom: 1px solid @soft; }
QTreeWidget#forces::item:selected, QTreeWidget#runs::item:selected, QListWidget#problems::item:selected { background: @dyeWash;
    color: @ink; }
QTreeWidget#runs::indicator { width: 10px; height: 10px; border: 1px solid @ink2;
    border-radius: 2px; }
QTreeWidget#runs::indicator:checked { background: @ink; border-color: @ink; }
QHeaderView { background: @field; }
QHeaderView::section { background: @field; color: @ink2; border: 0;
    border-bottom: 1px solid @soft; padding: 3px 8px; }
QPushButton#find { background: @field; color: @ink2; text-align: left; }
QPushButton#find:focus { border: 2px solid @dye; }

QWidget#banner { background: @badWash; }
QWidget#note { background: @dyeWash; }
QWidget#banner QLabel { color: @ink; }
QProgressBar { background: @soft; border: 0; max-height: 6px; min-height: 6px; }
QProgressBar::chunk { background: @ink; }
QPushButton[kind="card"] { min-width: 268px; min-height: 130px; padding: 0; }
QPushButton[kind="card"]:checked { background: @panel; color: @ink; border: 3px solid @ink; }
QPushButton[kind="card"]:focus { border: 3px solid @dye; padding: 0; }
)";
}  // namespace

void Style::initialize()
{
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    uiFamily = addFont("AtkinsonHyperlegibleNext-Regular.ttf", uiFamily);
    addFont("AtkinsonHyperlegibleNext-Bold.ttf", uiFamily);
    monoFamily = addFont("AtkinsonHyperlegibleMono-Regular.ttf", monoFamily);
    addFont("AtkinsonHyperlegibleMono-Bold.ttf", monoFamily);
    QApplication::setFont(uiFont());
}

void Style::apply(const Theme& theme)
{
    currentTheme = theme;

    QPalette palette;
    palette.setColor(QPalette::Window, theme.panel);
    palette.setColor(QPalette::WindowText, theme.ink);
    palette.setColor(QPalette::Base, theme.field);
    palette.setColor(QPalette::AlternateBase, theme.panel);
    palette.setColor(QPalette::Text, theme.ink);
    palette.setColor(QPalette::Button, theme.panel);
    palette.setColor(QPalette::ButtonText, theme.ink);
    palette.setColor(QPalette::Highlight, theme.dyeWash);
    palette.setColor(QPalette::HighlightedText, theme.ink);
    palette.setColor(QPalette::ToolTipBase, theme.field);
    palette.setColor(QPalette::ToolTipText, theme.ink);
    palette.setColor(QPalette::PlaceholderText, theme.ink2);
    palette.setColor(QPalette::Disabled, QPalette::Text, theme.ink2);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, theme.ink2);
    palette.setColor(QPalette::Disabled, QPalette::WindowText, theme.ink2);
    QApplication::setPalette(palette);

    // Longest token first, so that "@ink2" is not read as "@ink".
    QString sheet = QString::fromLatin1(SHEET);
    const std::pair<const char*, QColor> tokens[] = {
        {"@dyeWash", theme.dyeWash}, {"@badWash", theme.badWash}, {"@ground", theme.ground},
        {"@chrome", theme.chrome},   {"@panel", theme.panel},     {"@field", theme.field},
        {"@hover", theme.hover},     {"@line", theme.line},       {"@soft", theme.soft},
        {"@ink2", theme.ink2},       {"@ink", theme.ink},         {"@dye", theme.dye},
        {"@bad", theme.bad}};
    for (const auto& [token, colour] : tokens)
        sheet.replace(QLatin1String(token), colour.name());
    sheet.replace("@mono", monoFamily);
    sheet.replace("@ui", uiFamily);
    qApp->setStyleSheet(sheet);
}

const Theme& Style::theme() { return currentTheme; }

QFont Style::uiFont(int pixels, bool bold) { return face(uiFamily, pixels, bold); }

QFont Style::monoFont(int pixels, bool bold) { return face(monoFamily, pixels, bold); }

void Style::paintLogo(QPainter& painter, const QRectF& square)
{
    painter.save();
    painter.translate(square.topLeft());
    painter.scale(square.width() / 24.0, square.height() / 24.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(currentTheme.ink);
    for (const QRectF& bar : {QRectF(2, 2, 7, 3), QRectF(2, 6.25, 15, 3), QRectF(2, 14.75, 15, 3),
                              QRectF(2, 19, 7, 3)})
        painter.drawRect(bar);
    painter.setBrush(currentTheme.dye);
    painter.drawRect(QRectF(2, 10.5, 20, 3));
    painter.restore();
}

void Style::paintIcon(QPainter& painter, const QString& name, const QRectF& square)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(square.topLeft());
    painter.scale(square.width() / 16.0, square.height() / 16.0);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(currentTheme.ink, 1.4));

    QPainterPath path;
    const auto line = [&path](double x1, double y1, double x2, double y2) {
        path.moveTo(x1, y1);
        path.lineTo(x2, y2);
    };

    if (name.startsWith("sketch:") || name.startsWith("rule:"))
    {
        QString icon = name;
        if (icon.endsWith(":chosen"))  // a selected mark, on the colour of the selection
        {
            painter.setPen(QPen(currentTheme.onDye, 1.6));
            icon.chop(7);
        }
        else if (icon.endsWith(":on") && icon != "rule:on")
            icon.chop(3);
        painter.drawPath(SketchIcons::path(icon));
        painter.restore();
        return;
    }
    const bool boundary = name == "top" || name == "bottom" || name == "left" || name == "right";
    if (name == "domain" || name == "mesh" || name == "table")
    {
        path.addRect(2.5, 2.5, 11, 11);
        if (name == "mesh")
        {
            line(6, 2.5, 6, 13.5);
            line(10, 2.5, 10, 13.5);
            line(2.5, 6, 13.5, 6);
            line(2.5, 10, 13.5, 10);
        }
        if (name == "table")
        {
            line(2.5, 6.5, 13.5, 6.5);
            line(7, 3, 7, 13);
        }
    }
    else if (name == "shape")
    {
        path.addRect(2.5, 2.5, 11, 11);
        path.addEllipse(5, 5.5, 5, 5);
    }
    else if (name == "heat")
    {
        path.addEllipse(5, 9, 6, 5);  // a thermometer
        path.moveTo(6.5, 9);
        path.lineTo(6.5, 3);
        path.quadTo(8, 1, 9.5, 3);
        path.lineTo(9.5, 9);
    }
    else if (name == "rotor")
    {
        path.addEllipse(6.3, 6.3, 3.4, 3.4);  // a hub with blades
        for (int k = 0; k < 6; ++k)
        {
            const double angle = k * std::numbers::pi / 3.0;
            const double c = std::cos(angle), s = std::sin(angle);
            line(8 + 1.7 * c, 8 + 1.7 * s, 8 + 6 * c, 8 + 6 * s);
        }
    }
    else if (name == "turbulence")
    {
        // An eddy.
        path.moveTo(13.8, 8);
        path.cubicTo(13.8, 1.2, 2.2, 1.2, 2.2, 8);
        path.cubicTo(2.2, 14.2, 11, 14.2, 11, 8.4);
        path.cubicTo(11, 4, 5, 4, 5, 8.2);
        path.cubicTo(5, 11, 8.4, 11, 8.4, 8.4);
    }
    else if (name == "fluid")
    {
        path.moveTo(8, 1.8);
        path.cubicTo(11, 5.8, 12.3, 7.8, 12.3, 9.8);
        path.cubicTo(12.3, 15.6, 3.7, 15.6, 3.7, 9.8);
        path.cubicTo(3.7, 7.8, 5, 5.8, 8, 1.8);
    }
    else if (boundary)
    {
        painter.setOpacity(0.45);
        painter.drawRect(QRectF(2.5, 2.5, 11, 11));
        painter.setOpacity(1.0);
        painter.setPen(QPen(currentTheme.ink, 3));
        if (name == "top")
            line(1.5, 3, 14.5, 3);
        else if (name == "bottom")
            line(1.5, 13, 14.5, 13);
        else if (name == "left")
            line(3, 1.5, 3, 14.5);
        else
            line(13, 1.5, 13, 14.5);
    }
    else if (name == "back" || name == "front")
    {
        // Two squares, one behind the other.
        const QRectF front(2, 5.5, 8.5, 8.5), back(5.5, 2, 8.5, 8.5);
        painter.setOpacity(0.45);
        painter.drawRect(name == "back" ? front : back);
        painter.setOpacity(1.0);
        painter.setPen(QPen(currentTheme.ink, 2));
        painter.drawRect(name == "back" ? back : front);
    }
    else if (name == "section")
    {
        line(8, 2, 8, 14);
        path.moveTo(2.5, 13.5);
        path.cubicTo(6.5, 12.5, 9.5, 9.5, 13.5, 2.5);
    }
    else if (name == "colours")
    {
        for (int k = 0; k < 4; ++k)
        {
            painter.setOpacity(1.0 - 0.25 * k);
            painter.fillRect(QRectF(3.5, 2.0 + 3.0 * k, 5.0, 3.0), currentTheme.ink);
            painter.setOpacity(1.0);
            line(11, 3.5 + 3.0 * k, 13, 3.5 + 3.0 * k);
        }
        painter.drawRect(QRectF(3.5, 2.0, 5.0, 12.0));
    }
    else if (name == "undo" || name == "redo")
    {
        if (name == "redo")
        {
            painter.translate(16, 0);
            painter.scale(-1, 1);
        }
        path.moveTo(6, 2.5);
        path.lineTo(2.8, 5.7);
        path.lineTo(6, 8.9);
        path.moveTo(2.8, 5.7);
        path.lineTo(9.6, 5.7);
        path.cubicTo(14.4, 5.7, 14.4, 12.9, 9.6, 12.9);
        path.lineTo(5.5, 12.9);
    }
    else if (name.startsWith("panel"))
    {
        // The window with one pane marked off, filled while it is shown.
        path.addRoundedRect(1.5, 2.5, 13, 11, 1.5, 1.5);
        const bool shown = name.endsWith(":on");
        QRectF pane(2, 3, 4, 10);
        if (name.startsWith("panel-right"))
            pane = QRectF(10, 3, 4, 10);
        else if (name.startsWith("panel-bottom"))
            pane = QRectF(2, 9, 12, 4);
        if (shown)
            painter.fillRect(pane, currentTheme.ink);
        else if (name.startsWith("panel-bottom"))
            line(1.5, 9, 14.5, 9);
        else
            line(name.startsWith("panel-right") ? 10 : 6, 2.5,
                 name.startsWith("panel-right") ? 10 : 6, 13.5);
    }
    else if (name == "preferences")
    {
        // Three sliders.
        const double knobs[] = {10.5, 5.0, 8.5};
        for (int k = 0; k < 3; ++k)
        {
            const double y = 3.5 + 4.5 * k;
            line(1.5, y, knobs[k] - 1.8, y);
            line(knobs[k] + 1.8, y, 14.5, y);
            path.addEllipse(QPointF(knobs[k], y), 1.8, 1.8);
        }
    }
    else if (name == "schemes")
    {
        // A cell with its four neighbours.
        for (const QPointF& p : {QPointF(8, 2.8), QPointF(8, 13.2), QPointF(2.8, 8),
                                 QPointF(13.2, 8)})
            path.addEllipse(p, 1.4, 1.4);
        path.addRect(6.2, 6.2, 3.6, 3.6);
        line(8, 4.2, 8, 6.2);
        line(8, 9.8, 8, 11.8);
        line(4.2, 8, 6.2, 8);
        line(9.8, 8, 11.8, 8);
    }
    else if (name == "play")
    {
        path.moveTo(4.5, 2.5);
        path.lineTo(13, 8);
        path.lineTo(4.5, 13.5);
        path.closeSubpath();
        painter.fillPath(path, currentTheme.ink);
    }
    else if (name == "play:on")  // shows a pause
    {
        painter.fillRect(QRectF(3.8, 2.8, 2.8, 10.4), currentTheme.ink);
        painter.fillRect(QRectF(9.4, 2.8, 2.8, 10.4), currentTheme.ink);
    }
    else if (name == "relaxation")
    {
        // An oscillation dying out.
        path.moveTo(1.5, 8);
        path.cubicTo(3, -1, 5, -1, 6, 8);
        path.cubicTo(6.8, 14.5, 8.8, 14.5, 9.6, 8);
        path.cubicTo(10.2, 4.8, 11.6, 4.8, 12.2, 8);
        path.cubicTo(12.6, 9.4, 13.6, 9.4, 14.5, 8);
    }
    else if (name == "timestep")
    {
        path.addEllipse(QPointF(8, 8), 6, 6);
        path.moveTo(8, 4.2);
        path.lineTo(8, 8);
        path.lineTo(10.8, 9.8);
    }
    else if (name == "stopping")
    {
        // A residual falling to its limit.
        path.moveTo(2, 2.5);
        path.cubicTo(3.5, 9, 7, 11, 14, 11);
        painter.drawPath(path);
        path = QPainterPath();
        QPen dashed(currentTheme.ink, 1.4);
        dashed.setDashPattern({2.0, 1.6});
        painter.setPen(dashed);
        line(2, 13.8, 14, 13.8);
    }
    painter.drawPath(path);
    painter.restore();
}

QIcon Style::logoIcon()
{
    // The bars on a dark tile, as in lgflow.ico, readable on any taskbar.
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ICON_TILE);
        const double corner = size * 0.18;
        painter.drawRoundedRect(QRectF(0, 0, size, size), corner, corner);
        painter.setRenderHint(QPainter::Antialiasing, false);
        const double unit = size / 16.0;
        const double widths[] = {5, 9, 12, 9, 5};
        for (int k = 0; k < 5; ++k)
            painter.fillRect(QRect(qRound(2 * unit), qRound((2 + 2.5 * k) * unit),
                                   qRound(widths[k] * unit), std::max(1, qRound(1.75 * unit))),
                             k == 2 ? ICON_LINE : ICON_BARS);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}
