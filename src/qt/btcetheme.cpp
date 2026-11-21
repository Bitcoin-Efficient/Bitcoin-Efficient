// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/btcetheme.h>

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QGraphicsDropShadowEffect>
#include <QPalette>
#include <QStringList>
#include <QStyle>
#include <QStyleFactory>
#include <QVariant>
#include <QWidget>

#include <cmath>

namespace BTCETheme {
namespace {

// Widgets opt in through object names and the properties btceCard, btceTile,
// btceRole and btceState, so that dialogs keep the plain widget style.
const char* const STYLE_SHEET = R"(
QMenuBar { background: #FFFFFF; border: none; border-bottom: 1px solid #EEF0F2; }
QMenuBar::item { background: transparent; padding: 6px 12px; border-radius: 6px; }
QMenuBar::item:selected { background: #FFF1E3; }
QToolTip { background: #22262D; color: #FFFFFF; border: none; padding: 5px 8px; }

/* The navigation at the left edge of the main window. */
QToolBar#btceToolBar { background: #FFFFFF; border: none; border-right: 1px solid #E6E8EB; padding: 18px 12px 12px 12px; spacing: 4px; }
QToolBar#btceToolBar QToolButton { color: #4D4D4D; font-weight: bold; background: transparent; border: none; border-radius: 8px; padding: 10px 12px; min-width: 178px; }
QToolBar#btceToolBar QToolButton:hover { background: #F4F5F7; }
QToolBar#btceToolBar QToolButton:checked { background: #FFF1E3; color: #1B1B1B; }
QToolBar#btceToolBar QToolButton:disabled { color: #B0B4B9; }
QToolBar#btceToolBar QLabel { color: #6B7280; padding: 0px 4px; }
QToolBar#btceToolBar QLabel#btceWordmark { padding: 16px 2px 22px 2px; }

QStatusBar { background: #FFFFFF; border-top: 1px solid #E6E8EB; }
QStatusBar::item { border: none; }
QProgressBar { background: #ECEEF1; border: none; border-radius: 7px; min-height: 14px; text-align: center; color: #1B1B1B; }
QProgressBar::chunk { background: #FF903C; border-radius: 7px; }

/* Controls. */
QPushButton { background: #FFFFFF; color: #2B2B2B; border: 1px solid #D5D9DE; border-radius: 7px; padding: 6px 14px; }
QPushButton:hover { background: #FFF8F1; border-color: #FF903C; }
QPushButton:pressed, QPushButton:checked { background: #FFE3CC; border-color: #FF903C; }
QPushButton:default, QPushButton#sendButton, QPushButton#receiveButton { background: #FF903C; border-color: #F07F28; color: #1B1B1B; }
QPushButton:default:hover, QPushButton#sendButton:hover, QPushButton#receiveButton:hover { background: #FFA25B; }
QPushButton:default:pressed, QPushButton#sendButton:pressed, QPushButton#receiveButton:pressed { background: #F07F28; }
QPushButton:disabled { background: #F4F5F7; color: #A0A6AD; border-color: #E3E5E8; }
QPushButton:flat, QPushButton#labelWalletStatus, QPushButton#labelTransactionsStatus { background: transparent; border: none; padding: 0px; }
QLineEdit { background: #FFFFFF; border: 1px solid #D5D9DE; border-radius: 7px; padding: 5px 8px; selection-background-color: #FF903C; selection-color: #1B1B1B; }
QLineEdit:focus { border-color: #FF903C; }
QLineEdit:disabled, QLineEdit:read-only { background: #F4F5F7; color: #6B7280; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit { background: transparent; border: none; padding: 0px; }
QComboBox, QAbstractSpinBox { background: #FFFFFF; border: 1px solid #D5D9DE; border-radius: 7px; padding: 5px 8px; }
QComboBox:hover, QComboBox:focus, QAbstractSpinBox:focus { border-color: #FF903C; }
QComboBox::drop-down { border: none; width: 26px; }
QComboBox::down-arrow { image: url(:/icons/btce-chevron-down); width: 12px; height: 12px; }
QAbstractSpinBox { padding-right: 24px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { background: transparent; border: none; width: 18px; subcontrol-origin: border; }
QAbstractSpinBox::up-button { subcontrol-position: top right; margin: 4px 5px 0px 0px; }
QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin: 0px 5px 4px 0px; }
QAbstractSpinBox::up-arrow { image: url(:/icons/btce-chevron-up); width: 10px; height: 10px; }
QAbstractSpinBox::down-arrow { image: url(:/icons/btce-chevron-down); width: 10px; height: 10px; }
QComboBox QAbstractItemView { background: #FFFFFF; border: 1px solid #E6E8EB; selection-background-color: #FFE3CC; selection-color: #1B1B1B; outline: none; }

/* The Send and Receive pages: their sections are cards as well. */
SendCoinsDialog QFrame#frameCoinControl, SendCoinsDialog QFrame#frameFee, SendCoinsDialog QScrollArea#scrollArea, ReceiveCoinsDialog > QFrame#frame, ReceiveCoinsDialog > QFrame#frame2 { background: #FFFFFF; border: 1px solid #E9EBEE; border-radius: 12px; }
SendCoinsDialog QScrollArea#scrollArea > QWidget, SendCoinsDialog QScrollArea#scrollArea > QWidget > QWidget { background: transparent; }
QStackedWidget#SendCoinsEntry > QFrame#SendCoins { background: transparent; border: none; }

QTableView, QTreeView { background: #FFFFFF; alternate-background-color: #FAFBFC; border: 1px solid #E6E8EB; border-radius: 8px; gridline-color: #F0F2F4; selection-background-color: #FFE3CC; selection-color: #1B1B1B; }
QHeaderView { background: transparent; }
QHeaderView::section { background: #FFFFFF; color: #4D4D4D; font-weight: bold; border: none; border-bottom: 1px solid #E6E8EB; padding: 8px 10px; }
QScrollBar:vertical { background: transparent; width: 12px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 2px; }
QScrollBar::handle { background: #C9CED6; border-radius: 4px; }
QScrollBar::handle:vertical { min-height: 32px; }
QScrollBar::handle:horizontal { min-width: 32px; }
QScrollBar::handle:hover { background: #A9B0BA; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

/* Cards of the Overview page. */
QFrame[btceCard="true"] { background: #FFFFFF; border: 1px solid #E9EBEE; border-radius: 12px; }
QFrame[btceCard="true"] QLabel { background: transparent; border: none; }
QFrame[btceCard="true"] QListView { background: #FFFFFF; border: none; }
QFrame[btceTile="true"] { background: #F7F8FA; border: 1px solid #ECEEF1; border-radius: 10px; }
QFrame[btceTone="dark"] { background: qlineargradient(x1: 0, y1: 0, x2: 1, y2: 1, stop: 0 #3D434F, stop: 1 #22262D); border: none; }
QFrame[btceTone="dark"] QLabel { color: #D5D9DF; }

QLabel[btceRole="heading"] { font-size: 13pt; font-weight: bold; color: #4D4D4D; }
QLabel[btceRole="caption"] { font-size: 9pt; color: #6B7280; }
QLabel[btceRole="hero"] { font-size: 26pt; font-weight: bold; color: #1B1B1B; }
QLabel[btceRole="value"] { font-size: 15pt; font-weight: bold; color: #1B1B1B; }
QFrame[btceTone="dark"] QLabel[btceRole="heading"], QFrame[btceTone="dark"] QLabel[btceRole="hero"] { color: #FFFFFF; }
QFrame[btceTone="dark"] QLabel[btceRole="caption"] { color: #A3ABB7; }
QFrame[btceCard="true"] QLabel[btceRole="pill"] { border-radius: 10px; min-height: 18px; padding: 1px 12px; font-weight: bold; background: #ECEEF1; color: #5F6670; }
QFrame[btceCard="true"] QLabel[btceRole="pill"][btceState="active"] { background: #E4F5EA; color: #1E7A3C; }
QFrame[btceCard="true"] QLabel[btceRole="pill"][btceState="waiting"] { background: #FFF3E8; color: #9A4A06; }

QProgressBar#barBTCELanes { border: none; border-radius: 5px; background: #5B6470; min-height: 10px; max-height: 10px; }
QProgressBar#barBTCELanes[btceState="empty"] { background: #E3E5E8; }
QProgressBar#barBTCELanes::chunk { background: #FF903C; border-radius: 0px; border-top-left-radius: 5px; border-bottom-left-radius: 5px; }
QProgressBar#barBTCELanes[btceState="full"]::chunk { border-radius: 5px; }
)";
} // namespace

void Apply(QApplication& app)
{
#ifndef Q_OS_MAC
    // One widget style on every platform, so that the colours below hold.
    if (QStyle* fusion = QStyleFactory::create("Fusion")) app.setStyle(fusion);

    const QColor text(0x2B, 0x2B, 0x2B);
    const QColor disabled(0x9A, 0xA0, 0xA6);
    QPalette palette = app.palette();
    palette.setColor(QPalette::Window, QColor(0xF4, 0xF5, 0xF7));
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::AlternateBase, QColor(0xF8, 0xF9, 0xFA));
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, QColor(0xFC, 0xFC, 0xFD));
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::ToolTipBase, Qt::white);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Highlight, Accent());
    palette.setColor(QPalette::HighlightedText, QColor(0x1B, 0x1B, 0x1B));
    palette.setColor(QPalette::Link, AccentDark());
    palette.setColor(QPalette::LinkVisited, AccentDark().darker(130));
    for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        palette.setColor(QPalette::Disabled, role, disabled);
    }
    app.setPalette(palette);

    // The typeface of the wordmark where it is installed, else another plain
    // sans-serif face, else whatever the system uses.
    QFont font = app.font();
    const QStringList installed = QFontDatabase().families();
    for (const char* family : {"Ubuntu", "Inter", "Segoe UI", "Helvetica Neue", "Noto Sans", "Cantarell"}) {
        if (installed.contains(family)) {
            font.setFamily(family);
            break;
        }
    }
    if (font.pointSizeF() > 0 && font.pointSizeF() < 10) font.setPointSizeF(10);
    app.setFont(font);

    app.setStyleSheet(STYLE_SHEET);
#else
    (void)app;
#endif
}

QPixmap Wordmark(int height, qreal device_pixel_ratio)
{
    QPixmap pixmap = QPixmap(":/icons/bitcoin-efficient-banner").scaledToHeight(qRound(height * device_pixel_ratio), Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    return pixmap;
}

QString ShortNumber(double value)
{
    if (!(value > 0) || std::isinf(value)) return QString::number(value);
    if (value < 0.001) return QString::number(value, 'e', 2);
    if (value < 10000) return QString::number(value, 'g', 4);
    static const char* const SUFFIXES[] = {"K", "M", "G", "T", "P", "E"};
    int suffix = -1;
    while (value >= 1000 && suffix < 5) {
        value /= 1000;
        ++suffix;
    }
    return QString("%1 %2").arg(QString::number(value, 'g', 4), SUFFIXES[suffix]);
}

void AddShadow(QWidget* widget)
{
    QGraphicsDropShadowEffect* shadow = new QGraphicsDropShadowEffect(widget);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(16, 24, 40, 30));
    widget->setGraphicsEffect(shadow);
}

void SetStyleProperty(QWidget* widget, const char* name, const QString& value)
{
    if (widget->property(name).toString() == value) return;
    widget->setProperty(name, value);
    // A style sheet is only evaluated again when the widget is polished again.
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

} // namespace BTCETheme
