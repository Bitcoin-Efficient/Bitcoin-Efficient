// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/btcetests.h>

#if defined(HAVE_CONFIG_H)
#include <config/bitcoin-efficient-config.h>
#endif

#include <amount.h>
#include <chainparamsbase.h>
#include <interfaces/node.h>
#include <qt/bitcoinefficientunits.h>
#include <qt/btcetheme.h>
#include <qt/networkstyle.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/splashscreen.h>
#include <qt/utilitydialog.h>
#include <util/system.h>

#ifdef ENABLE_WALLET
#include <qt/overviewpage.h>
#endif

#include <QApplication>
#include <QImage>
#include <QLabel>
#include <QPalette>
#include <QPixmap>
#include <QProgressBar>
#include <QSettings>
#include <QTest>
#include <QVariant>
#include <QWidget>

#include <memory>
#include <string>

namespace {
const char* const RIEMANN_COPYRIGHT = "2021-Present: Riemann Computing Inc. (Formerly known as the Stark Drones Corporation)";
const QString COPYRIGHT_SIGN = QString::fromUtf8("\xc2\xa9");

//! Save a picture of the widget if BTCE_GUI_SCREENSHOTS names a directory.
void Screenshot(QWidget& widget, const QString& name)
{
    const QByteArray directory = qgetenv("BTCE_GUI_SCREENSHOTS");
    if (directory.isEmpty()) return;
    QVERIFY(widget.grab().save(QString::fromLocal8Bit(directory) + "/" + name + ".png"));
}
} // namespace

void BTCETests::unitsTests()
{
    QCOMPARE(BitcoinEfficientUnits::longName(BitcoinEfficientUnits::BTCE), QString("BTCE"));
    QCOMPARE(BitcoinEfficientUnits::longName(BitcoinEfficientUnits::mBTCE), QString("mBTCE"));
    QCOMPARE(BitcoinEfficientUnits::getAmountColumnTitle(BitcoinEfficientUnits::BTCE), QString("Amount (BTCE)"));

    // One BTCE is 100,000 satoshis, so a bitcoin's worth of satoshis is 1,000 BTCE.
    QCOMPARE(BitcoinEfficientUnits::factor(BitcoinEfficientUnits::BTCE), qint64(100000));
    QCOMPARE(BitcoinEfficientUnits::decimals(BitcoinEfficientUnits::BTCE), 5);
    QCOMPARE(BitcoinEfficientUnits::factor(BitcoinEfficientUnits::mBTCE), qint64(100));
    QCOMPARE(BitcoinEfficientUnits::decimals(BitcoinEfficientUnits::mBTCE), 2);
    QCOMPARE(BitcoinEfficientUnits::factor(BitcoinEfficientUnits::SAT), qint64(1));
    const auto never = BitcoinEfficientUnits::SeparatorStyle::NEVER;
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::BTCE, 100000), QString("1.00000 BTCE"));
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::BTCE, 1), QString("0.00001 BTCE"));
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::BTCE, COIN, false, never), QString("1000.00000 BTCE"));
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::BTCE, 312500000, false, never), QString("3125.00000 BTCE"));
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::mBTCE, 100000, false, never), QString("1000.00 mBTCE"));
    QCOMPARE(BitcoinEfficientUnits::formatWithUnit(BitcoinEfficientUnits::SAT, 100000, false, never), QString("100000 sat"));
    // The supply limit is 21 billion BTCE.
    QCOMPARE(BitcoinEfficientUnits::maxMoney(), CAmount(21000000000) * 100000);
    QCOMPARE(BitcoinEfficientUnits::format(BitcoinEfficientUnits::BTCE, BitcoinEfficientUnits::maxMoney(), false, never), QString("21000000000.00000"));

    // There are three units; the millionth of a coin would be less than a satoshi.
    QCOMPARE(BitcoinEfficientUnits::availableUnits().size(), 3);
    QVERIFY(!BitcoinEfficientUnits::valid(2));
    for (const auto unit : BitcoinEfficientUnits::availableUnits()) {
        QVERIFY(BitcoinEfficientUnits::valid(unit));
        for (const CAmount amount : {CAmount(1), CAmount(100000), COIN, BitcoinEfficientUnits::maxMoney()}) {
            CAmount parsed{0};
            QVERIFY(BitcoinEfficientUnits::parse(unit, BitcoinEfficientUnits::format(unit, amount), &parsed));
            QCOMPARE(parsed, amount);
        }
    }

    CAmount parsed{0};
    QVERIFY(BitcoinEfficientUnits::parse(BitcoinEfficientUnits::BTCE, "0.00001", &parsed));
    QCOMPARE(parsed, CAmount(1));
    QVERIFY(BitcoinEfficientUnits::parse(BitcoinEfficientUnits::BTCE, "1000", &parsed));
    QCOMPARE(parsed, COIN);
    QVERIFY(!BitcoinEfficientUnits::parse(BitcoinEfficientUnits::BTCE, "0.000001", &parsed));
    QVERIFY(!BitcoinEfficientUnits::parse(BitcoinEfficientUnits::mBTCE, "0.001", &parsed));

    // Settings that name a display unit this version does not have, such as the
    // millionth of a coin, are brought back to BTCE; the other units are kept.
    QSettings settings;
    const QVariant stored_unit = settings.value("nDisplayUnit");
    for (const int unit : {2, 7, -1}) {
        settings.setValue("nDisplayUnit", unit);
        const OptionsModel options;
        QCOMPARE(options.getDisplayUnit(), int(BitcoinEfficientUnits::BTCE));
        QCOMPARE(settings.value("nDisplayUnit").toInt(), int(BitcoinEfficientUnits::BTCE));
    }
    for (const int unit : {int(BitcoinEfficientUnits::mBTCE), int(BitcoinEfficientUnits::SAT)}) {
        settings.setValue("nDisplayUnit", unit);
        const OptionsModel options;
        QCOMPARE(options.getDisplayUnit(), unit);
    }
    if (stored_unit.isValid()) {
        settings.setValue("nDisplayUnit", stored_unit);
    } else {
        settings.remove("nDisplayUnit");
    }
}

void BTCETests::brandingTests()
{
    Q_INIT_RESOURCE(bitcoinefficient);

    const QPixmap logo(":/icons/bitcoin-efficient");
    QVERIFY(!logo.isNull());
    // The upstream alias still used by forms must resolve to the same artwork
    QCOMPARE(QPixmap(":/icons/bitcoin").toImage(), logo.toImage());

    for (const std::string& network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::SIGNET, CBaseChainParams::REGTEST}) {
        const std::unique_ptr<const NetworkStyle> style{NetworkStyle::instantiate(network)};
        QVERIFY(style != nullptr);
        QVERIFY(style->getAppName().startsWith("BitcoinEfficient-Qt"));
        QVERIFY(!style->getAppIcon().isNull());
        QVERIFY(!style->getTrayAndWindowIcon().isNull());
    }
}

void BTCETests::copyrightTests()
{
    // The notice follows the developers' lines wherever the copyright is shown.
    const QString holders = QString::fromStdString(CopyrightHolders("(c) "));
    const QStringList lines = holders.split("\n");
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines[0], QString("(c) The Bitcoin Efficient developers"));
    QCOMPARE(lines[1], QString("(c) The Bitcoin Core developers"));
    QCOMPARE(lines[2], QString("Copyright (C) ") + RIEMANN_COPYRIGHT);
    // With the copyright sign where the other lines have it.
    const QStringList signed_lines = QString::fromStdString(CopyrightHolders("\xc2\xa9 2009-2021 ")).split("\n");
    QCOMPARE(signed_lines.size(), 3);
    QCOMPARE(signed_lines[2], COPYRIGHT_SIGN + " " + RIEMANN_COPYRIGHT);

    HelpMessageDialog about(nullptr, /* about */ true);
    QVERIFY(about.windowTitle().contains("Bitcoin Efficient"));
    const QLabel* message = about.findChild<QLabel*>("aboutMessage");
    QVERIFY(message != nullptr);
    const int core = message->text().indexOf("The Bitcoin Core developers");
    const int riemann = message->text().indexOf("Copyright " + COPYRIGHT_SIGN + " " + RIEMANN_COPYRIGHT);
    QVERIFY(!message->text().contains("(C)"));
    QVERIFY(core >= 0);
    QVERIFY(riemann > core);
    about.resize(780, 420);
    Screenshot(about, "about");

    const std::unique_ptr<const NetworkStyle> style{NetworkStyle::instantiate(CBaseChainParams::MAIN)};
    SplashScreen splash(style.get());
    QVERIFY(splash.windowTitle().startsWith("Bitcoin Efficient"));
    Screenshot(splash, "splash");
}

void BTCETests::themeTests()
{
    // The colours of the logo and the wordmark.
    QCOMPARE(BTCETheme::Accent().name(), QString("#ff903c"));
    QCOMPARE(BTCETheme::Ink().name(), QString("#4d4d4d"));
    QCOMPARE(QImage(":/icons/bitcoin-efficient").pixelColor(256, 40).name(), BTCETheme::Accent().name());

    const QPixmap wordmark = BTCETheme::Wordmark(28, 2.0);
    QVERIFY(!wordmark.isNull());
    QCOMPARE(wordmark.height(), 56);
    QVERIFY(wordmark.width() > 5 * wordmark.height());

#ifndef Q_OS_MAC
    QCOMPARE(QApplication::palette().color(QPalette::Highlight).name(), BTCETheme::Accent().name());
    QVERIFY(!qApp->styleSheet().isEmpty());
    const std::unique_ptr<const PlatformStyle> platform_style{PlatformStyle::instantiate("other")};
    QCOMPARE(platform_style->SingleColor().name(), BTCETheme::AccentDark().name());
#endif

    QCOMPARE(BTCETheme::ShortNumber(134823837323272.66), QString("134.8 T"));
    QCOMPARE(BTCETheme::ShortNumber(21000000), QString("21 M"));
    QCOMPARE(BTCETheme::ShortNumber(10000), QString("10 K"));
    QCOMPARE(BTCETheme::ShortNumber(8234.25), QString("8234"));
    QCOMPARE(BTCETheme::ShortNumber(1), QString("1"));
    QCOMPARE(BTCETheme::ShortNumber(0.03125), QString("0.03125"));
    QCOMPARE(BTCETheme::ShortNumber(4.84366e-05), QString("4.84e-05"));
    QCOMPARE(BTCETheme::ShortNumber(0), QString("0"));
}

void BTCETests::overviewTests()
{
#ifdef ENABLE_WALLET
    const std::unique_ptr<const PlatformStyle> platform_style{PlatformStyle::instantiate("other")};
    OverviewPage page(platform_style.get());
    page.resize(900, 520);
    const auto text = [&](const char* name) {
        const QLabel* label = page.findChild<QLabel*>(name);
        return label ? label->text() : QString("<missing>");
    };
    const auto hidden = [&](const char* name) {
        const QWidget* widget = page.findChild<QWidget*>(name);
        return widget && widget->isHidden();
    };
    const auto state = [&](const char* name) {
        const QWidget* widget = page.findChild<QWidget*>(name);
        return widget ? widget->property("btceState").toString() : QString("<missing>");
    };
    QCOMPARE(text("labelBTCETitle"), QString("Bitcoin Efficient network"));
    QCOMPARE(text("labelHeroText"), QString("Total balance"));
    // The creator share is not part of the window.
    for (const QLabel* label : page.findChildren<QLabel*>()) {
        QVERIFY2(!label->objectName().contains("creator", Qt::CaseInsensitive), qPrintable(label->objectName()));
        QVERIFY2(!label->text().contains("creator", Qt::CaseInsensitive), qPrintable(label->text()));
    }
    // A wallet without watch-only balances shows its total once, as the headline.
    QVERIFY(hidden("labelTotal") && hidden("labelTotalText") && !hidden("labelHeroTotal"));

    // A network without a fork block, like regtest by default.
    page.setBTCEStatus(interfaces::BTCEStatus{});
    QCOMPARE(text("labelBTCEState"), QString("No fork on this network"));
    QCOMPARE(state("labelBTCEState"), QString("none"));
    QVERIFY(hidden("tileBTCEFork") && hidden("tileBTCEBlocks") && hidden("tileBTCEHashcash") && hidden("tileBTCEPost"));
    QVERIFY(hidden("barBTCELanes") && hidden("labelBTCELanes") && hidden("labelBTCELastBlock"));

    // Still synchronising Bitcoin's history.
    interfaces::BTCEStatus status;
    status.has_fork = true;
    status.fork_height = 976071;
    status.tip_height = 975000;
    page.setBTCEStatus(status);
    QCOMPARE(text("labelBTCEFork"), QString("976071"));
    QCOMPARE(text("labelBTCEState"), QString("Blocks until Proof of Computation: 1071"));
    QCOMPARE(state("labelBTCEState"), QString("waiting"));
    QCOMPARE(text("labelBTCELastBlock"), QString("Last block: Bitcoin history"));
    QVERIFY(!hidden("tileBTCEFork") && !hidden("labelBTCELastBlock"));
    QVERIFY(hidden("tileBTCEBlocks") && hidden("tileBTCEHashcash") && hidden("tileBTCEPost") && hidden("barBTCELanes"));

    // At the fork block, waiting for the first block.
    status.tip_height = 976071;
    status.active = true;
    status.hashcash_difficulty = 134823837323272.66;
    status.post_difficulty = 134823837323272.66;
    page.setBTCEStatus(status);
    QCOMPARE(text("labelBTCEState"), QString("Proof of Computation active"));
    QCOMPARE(state("labelBTCEState"), QString("active"));
    QCOMPARE(text("labelBTCEBlocks"), QString("0"));
    QCOMPARE(text("labelBTCELastBlock"), QString("Last block: the fork block"));
    QCOMPARE(text("labelBTCEHashcash"), QString("134.8 T"));
    QCOMPARE(text("labelBTCELanes"), QString("No blocks since the fork yet"));
    QCOMPARE(state("barBTCELanes"), QString("empty"));
    QVERIFY(!hidden("tileBTCEBlocks") && !hidden("tileBTCEHashcash") && !hidden("tileBTCEPost") && !hidden("barBTCELanes"));

    // Running.
    status.tip_height = 976071 + 250;
    status.post_blocks = 97;
    status.tip_is_post = true;
    status.hashcash_difficulty = 8234.25;
    status.post_difficulty = 0.03125;
    page.setBTCEStatus(status);
    QCOMPARE(text("labelBTCEBlocks"), QString("250"));
    QCOMPARE(text("labelBTCELastBlock"), QString("Last block: PoST lane"));
    QCOMPARE(text("labelBTCEHashcash"), QString("8234"));
    QCOMPARE(text("labelBTCEPost"), QString("0.03125"));
    QVERIFY(text("labelBTCELanes").contains("Hashcash: 153") && text("labelBTCELanes").contains("PoST: 97"));
    const QProgressBar* lanes = page.findChild<QProgressBar*>("barBTCELanes");
    QVERIFY(lanes != nullptr);
    QCOMPARE(lanes->maximum(), 250);
    QCOMPARE(lanes->value(), 153);
    QCOMPARE(state("barBTCELanes"), QString("mixed"));
    status.tip_is_post = false;
    page.setBTCEStatus(status);
    QCOMPARE(text("labelBTCELastBlock"), QString("Last block: hashcash lane"));
    Screenshot(page, "overview");
#endif
}