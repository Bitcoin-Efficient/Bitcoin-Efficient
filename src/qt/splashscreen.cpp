// Copyright (c) 2011-2020 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/bitcoin-efficient-config.h>
#endif

#include <qt/splashscreen.h>

#include <qt/btcetheme.h>

#include <clientversion.h>
#include <interfaces/handler.h>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <qt/guiutil.h>
#include <qt/networkstyle.h>
#include <qt/walletmodel.h>
#include <util/system.h>
#include <util/translation.h>

#include <functional>

#include <QApplication>
#include <QCloseEvent>
#include <QPainter>
#include <QRadialGradient>
#include <QScreen>


SplashScreen::SplashScreen(const NetworkStyle* networkStyle)
    : QWidget(), curAlignment(0)
{
    // Sizes are in device-independent pixels.
    const int width = 480;
    const int height = 320;
    const int margin = 40;
    const qreal devicePixelRatio = static_cast<QGuiApplication*>(QCoreApplication::instance())->devicePixelRatio();

    // define text to place
    QString titleText       = PACKAGE_NAME;
    QString versionText     = QString("Version %1").arg(QString::fromStdString(FormatFullVersion()));
    QString copyrightText   = QString::fromUtf8(CopyrightHolders(strprintf("\xc2\xA9 %u-%u ", 2009, COPYRIGHT_YEAR)).c_str());
    QString titleAddText    = networkStyle->getTitleAddText();

    // create a bitmap according to device pixelratio
    pixmap = QPixmap(QSize(width, height) * devicePixelRatio);
    pixmap.setDevicePixelRatio(devicePixelRatio);

    QPainter pixPaint(&pixmap);
    pixPaint.setRenderHint(QPainter::SmoothPixmapTransform);
    pixPaint.fillRect(QRect(0, 0, width, height), Qt::white);
    // a band in the colour of the logo along the top edge
    pixPaint.fillRect(QRect(0, 0, width, 6), BTCETheme::Accent());

    // the logo with the wordmark, whole and centred
    const QPixmap wordmark = BTCETheme::Wordmark(52, devicePixelRatio);
    const QSize wordmarkSize = wordmark.size() / devicePixelRatio;
    pixPaint.drawPixmap(QRect(QPoint((width - wordmarkSize.width()) / 2, 78), wordmarkSize), wordmark);

    QFont font = QApplication::font();
    font.setBold(true);
    font.setPointSizeF(11);
    pixPaint.setFont(font);
    pixPaint.setPen(BTCETheme::AccentDark());
    pixPaint.drawText(QRect(0, 142, width, 22), Qt::AlignHCenter | Qt::AlignVCenter, "Proof of Computation");

    font.setBold(false);
    font.setPointSizeF(9);
    pixPaint.setFont(font);
    pixPaint.setPen(BTCETheme::Ink());
    // if the version string is too long, reduce size
    if (GUIUtil::TextWidth(pixPaint.fontMetrics(), versionText) > width - 2 * margin) {
        font.setPointSizeF(7);
        pixPaint.setFont(font);
    }
    pixPaint.drawText(QRect(margin, 166, width - 2 * margin, 20), Qt::AlignHCenter | Qt::AlignVCenter, versionText);

    // draw copyright stuff, above the line that shows what the node is doing
    font.setPointSizeF(8);
    pixPaint.setFont(font);
    pixPaint.setPen(QColor(120, 124, 130));
    pixPaint.drawText(QRect(margin, 214, width - 2 * margin, 76), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, copyrightText);

    // draw additional text if special network
    if(!titleAddText.isEmpty()) {
        font.setBold(true);
        font.setPointSizeF(10);
        pixPaint.setFont(font);
        pixPaint.setPen(BTCETheme::Ink());
        pixPaint.drawText(QRect(0, 14, width - 12, 18), Qt::AlignRight | Qt::AlignVCenter, titleAddText);
    }
    pixPaint.end();

    // Set window title
    setWindowTitle(titleText + " " + titleAddText);

    // Resize window and move to center of desktop, disallow resizing
    QRect r(QPoint(), QSize(pixmap.size().width()/devicePixelRatio,pixmap.size().height()/devicePixelRatio));
    resize(r.size());
    setFixedSize(r.size());
    move(QGuiApplication::primaryScreen()->geometry().center() - r.center());

    installEventFilter(this);

    GUIUtil::handleCloseWindowShortcut(this);
}

SplashScreen::~SplashScreen()
{
    if (m_node) unsubscribeFromCoreSignals();
}

void SplashScreen::setNode(interfaces::Node& node)
{
    assert(!m_node);
    m_node = &node;
    subscribeToCoreSignals();
    if (m_shutdown) m_node->startShutdown();
}

void SplashScreen::shutdown()
{
    m_shutdown = true;
    if (m_node) m_node->startShutdown();
}

bool SplashScreen::eventFilter(QObject * obj, QEvent * ev) {
    if (ev->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(ev);
        if (keyEvent->key() == Qt::Key_Q) {
            shutdown();
        }
    }
    return QObject::eventFilter(obj, ev);
}

void SplashScreen::finish()
{
    /* If the window is minimized, hide() will be ignored. */
    /* Make sure we de-minimize the splashscreen window before hiding */
    if (isMinimized())
        showNormal();
    hide();
    deleteLater(); // No more need for this
}

static void InitMessage(SplashScreen *splash, const std::string &message)
{
    bool invoked = QMetaObject::invokeMethod(splash, "showMessage",
        Qt::QueuedConnection,
        Q_ARG(QString, QString::fromStdString(message)),
        Q_ARG(int, Qt::AlignBottom|Qt::AlignHCenter),
        Q_ARG(QColor, QColor(55,55,55)));
    assert(invoked);
}

static void ShowProgress(SplashScreen *splash, const std::string &title, int nProgress, bool resume_possible)
{
    InitMessage(splash, title + std::string("\n") +
            (resume_possible ? _("(press q to shutdown and continue later)").translated
                                : _("press q to shutdown").translated) +
            strprintf("\n%d", nProgress) + "%");
}

void SplashScreen::subscribeToCoreSignals()
{
    // Connect signals to client
    m_handler_init_message = m_node->handleInitMessage(std::bind(InitMessage, this, std::placeholders::_1));
    m_handler_show_progress = m_node->handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
}

void SplashScreen::handleLoadWallet()
{
#ifdef ENABLE_WALLET
    if (!WalletModel::isWalletEnabled()) return;
    m_handler_load_wallet = m_node->walletClient().handleLoadWallet([this](std::unique_ptr<interfaces::Wallet> wallet) {
        m_connected_wallet_handlers.emplace_back(wallet->handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, false)));
        m_connected_wallets.emplace_back(std::move(wallet));
    });
#endif
}

void SplashScreen::unsubscribeFromCoreSignals()
{
    // Disconnect signals from client
    m_handler_init_message->disconnect();
    m_handler_show_progress->disconnect();
    for (const auto& handler : m_connected_wallet_handlers) {
        handler->disconnect();
    }
    m_connected_wallet_handlers.clear();
    m_connected_wallets.clear();
}

void SplashScreen::showMessage(const QString &message, int alignment, const QColor &color)
{
    curMessage = message;
    curAlignment = alignment;
    curColor = color;
    update();
}

void SplashScreen::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, pixmap);
    QRect r = rect().adjusted(5, 5, -5, -5);
    painter.setPen(curColor);
    painter.drawText(r, curAlignment, curMessage);
}

void SplashScreen::closeEvent(QCloseEvent *event)
{
    shutdown(); // allows an "emergency" shutdown during startup
    event->ignore();
}
