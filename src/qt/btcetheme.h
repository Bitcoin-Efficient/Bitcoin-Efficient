// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_QT_BTCETHEME_H
#define BITCOINEFFICIENT_QT_BTCETHEME_H

#include <QColor>
#include <QPixmap>
#include <QString>

class QApplication;
class QWidget;

/**
 * The look of Bitcoin Efficient: the colours of its logo and wordmark, used
 * for the whole application.
 */
namespace BTCETheme {

//! The orange of the logo.
inline QColor Accent() { return QColor(0xFF, 0x90, 0x3C); }
//! A darker orange, with enough contrast on white for icons and links.
inline QColor AccentDark() { return QColor(0xD9, 0x67, 0x0F); }
//! The grey of the wordmark.
inline QColor Ink() { return QColor(0x4D, 0x4D, 0x4D); }

/**
 * Set the application's widget style, palette and style sheet. Has to run
 * before PlatformStyle::instantiate, which takes its colours from the palette.
 * Does nothing on macOS, where the native style does not take a palette.
 */
void Apply(QApplication& app);

/** The logo with the wordmark, of the given height in device-independent pixels. */
QPixmap Wordmark(int height, qreal device_pixel_ratio);

/** A number such as a difficulty in a short form: 134.8 T, 8234, 0.03125, 4.84e-05. */
QString ShortNumber(double value);

/** Give a card a soft shadow, so that it stands off the window. */
void AddShadow(QWidget* widget);

/** Set a property that the style sheet selects on, and apply the style sheet again. */
void SetStyleProperty(QWidget* widget, const char* name, const QString& value);

} // namespace BTCETheme

#endif // BITCOINEFFICIENT_QT_BTCETHEME_H
