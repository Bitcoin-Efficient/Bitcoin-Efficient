// Copyright (c) 2021-Present Bitcoin Efficient developers
// Copyright (c) 2011-2020 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/overviewpage.h>
#include <qt/forms/ui_overviewpage.h>

#include <qt/bitcoinefficientunits.h>
#include <qt/btcetheme.h>
#include <qt/clientmodel.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/transactionfilterproxy.h>
#include <qt/transactionoverviewwidget.h>
#include <qt/transactiontablemodel.h>
#include <qt/walletmodel.h>

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QDateTime>
#include <QPainter>
#include <QStatusTipEvent>
#include <QTimer>

#include <algorithm>
#include <initializer_list>
#include <map>

#define DECORATION_SIZE 54
#define PATCH_SIZE 38
#define NUM_ITEMS 5

Q_DECLARE_METATYPE(interfaces::WalletBalances)

class TxViewDelegate : public QAbstractItemDelegate
{
    Q_OBJECT
public:
    explicit TxViewDelegate(const PlatformStyle *_platformStyle, QObject *parent=nullptr):
        QAbstractItemDelegate(parent), unit(BitcoinEfficientUnits::BTCE),
        platformStyle(_platformStyle)
    {
        connect(this, &TxViewDelegate::width_changed, this, &TxViewDelegate::sizeHintChanged);
    }

    inline void paint(QPainter *painter, const QStyleOptionViewItem &option,
                      const QModelIndex &index ) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        QIcon icon = qvariant_cast<QIcon>(index.data(TransactionTableModel::RawDecorationRole));
        QRect mainRect = option.rect;
        qint64 amount = index.data(TransactionTableModel::AmountRole).toLongLong();

        // The kind of transaction: a small icon on a round patch, tinted for
        // money that came in and grey for money that went out.
        const QRect patchRect(mainRect.left() + 2, mainRect.top() + (mainRect.height() - PATCH_SIZE) / 2, PATCH_SIZE, PATCH_SIZE);
        painter->setPen(Qt::NoPen);
        painter->setBrush(amount < 0 ? QColor(0xF1, 0xF3, 0xF5) : QColor(0xFF, 0xF1, 0xE3));
        painter->drawEllipse(patchRect);
        icon = platformStyle->SingleColorIcon(icon);
        icon.paint(painter, patchRect.adjusted(9, 9, -9, -9));

        int xspace = PATCH_SIZE + 14;
        int ypad = 7;
        int halfheight = (mainRect.height() - 2*ypad)/2;
        QRect amountRect(mainRect.left() + xspace, mainRect.top()+ypad, mainRect.width() - xspace - 2, halfheight);
        QRect addressRect(mainRect.left() + xspace, mainRect.top()+ypad+halfheight, mainRect.width() - xspace - 2, halfheight);

        QDateTime date = index.data(TransactionTableModel::DateRole).toDateTime();
        QString address = index.data(Qt::DisplayRole).toString();
        bool confirmed = index.data(TransactionTableModel::ConfirmedRole).toBool();
        QVariant value = index.data(Qt::ForegroundRole);
        QColor foreground = option.palette.color(QPalette::Text);
        if(value.canConvert<QBrush>())
        {
            QBrush brush = qvariant_cast<QBrush>(value);
            foreground = brush.color();
        }

        painter->setPen(foreground);
        QRect boundingRect;
        painter->drawText(addressRect, Qt::AlignLeft | Qt::AlignVCenter, address, &boundingRect);
        int address_rect_min_width = boundingRect.width();

        if (index.data(TransactionTableModel::WatchonlyRole).toBool())
        {
            QIcon iconWatchonly = qvariant_cast<QIcon>(index.data(TransactionTableModel::WatchonlyDecorationRole));
            QRect watchonlyRect(boundingRect.right() + 5, mainRect.top()+ypad+halfheight, 16, halfheight);
            iconWatchonly.paint(painter, watchonlyRect);
            address_rect_min_width += 5 + watchonlyRect.width();
        }

        if(amount < 0)
        {
            foreground = COLOR_NEGATIVE;
        }
        else if(!confirmed)
        {
            foreground = COLOR_UNCONFIRMED;
        }
        else
        {
            foreground = amount > 0 ? QColor(0x1E, 0x7A, 0x3C) : option.palette.color(QPalette::Text);
        }
        painter->setPen(foreground);
        QFont amountFont = option.font;
        amountFont.setBold(true);
        painter->setFont(amountFont);
        QString amountText = BitcoinEfficientUnits::formatWithUnit(unit, amount, true, BitcoinEfficientUnits::SeparatorStyle::ALWAYS);
        if(!confirmed)
        {
            amountText = QString("[") + amountText + QString("]");
        }

        QRect amount_bounding_rect;
        painter->drawText(amountRect, Qt::AlignRight | Qt::AlignVCenter, amountText, &amount_bounding_rect);

        painter->setFont(option.font);
        painter->setPen(option.palette.color(QPalette::Text));
        QRect date_bounding_rect;
        painter->drawText(amountRect, Qt::AlignLeft | Qt::AlignVCenter, GUIUtil::dateTimeStr(date), &date_bounding_rect);

        const int minimum_width = std::max(address_rect_min_width, amount_bounding_rect.width() + date_bounding_rect.width());
        const auto search = m_minimum_width.find(index.row());
        if (search == m_minimum_width.end() || search->second != minimum_width) {
            m_minimum_width[index.row()] = minimum_width;
            Q_EMIT width_changed(index);
        }

        // a hairline between this transaction and the next
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setPen(QColor(0xEE, 0xF0, 0xF2));
        painter->drawLine(mainRect.left() + xspace, mainRect.bottom(), mainRect.right(), mainRect.bottom());

        painter->restore();
    }

    inline QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto search = m_minimum_width.find(index.row());
        const int minimum_text_width = search == m_minimum_width.end() ? 0 : search->second;
        return {PATCH_SIZE + 16 + minimum_text_width, DECORATION_SIZE};
    }

    int unit;

Q_SIGNALS:
    //! An intermediate signal for emitting from the `paint() const` member function.
    void width_changed(const QModelIndex& index) const;

private:
    const PlatformStyle* platformStyle;
    mutable std::map<int, int> m_minimum_width;
};

#include <qt/overviewpage.moc>

OverviewPage::OverviewPage(const PlatformStyle *platformStyle, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::OverviewPage),
    clientModel(nullptr),
    walletModel(nullptr),
    txdelegate(new TxViewDelegate(platformStyle, this))
{
    ui->setupUi(this);

    m_balances.balance = -1;

    // use a SingleColorIcon for the "out of sync warning" icon
    QIcon icon = platformStyle->SingleColorIcon(":/icons/warning");
    ui->labelTransactionsStatus->setIcon(icon);
    ui->labelWalletStatus->setIcon(icon);

    // Recent transactions
    ui->listTransactions->setItemDelegate(txdelegate);
    ui->listTransactions->setIconSize(QSize(DECORATION_SIZE, DECORATION_SIZE));
    ui->listTransactions->setMinimumHeight(NUM_ITEMS * (DECORATION_SIZE + 2));
    ui->listTransactions->setAttribute(Qt::WA_MacShowFocusRect, false);

    connect(ui->listTransactions, &TransactionOverviewWidget::clicked, this, &OverviewPage::handleTransactionClicked);

    // start with displaying the "out of sync" warnings
    showOutOfSyncWarning(true);
    connect(ui->labelWalletStatus, &QPushButton::clicked, this, &OverviewPage::handleOutOfSyncWarningClicks);
    connect(ui->labelTransactionsStatus, &QPushButton::clicked, this, &OverviewPage::handleOutOfSyncWarningClicks);

    // Room around and inside the cards, and a soft shadow under each.
    ui->topLayout->setContentsMargins(26, 22, 26, 22);
    ui->topLayout->setSpacing(18);
    ui->horizontalLayout->setSpacing(18);
    ui->verticalLayout_2->setSpacing(18);
    for (QLayout* inside : std::initializer_list<QLayout*>{ui->verticalLayout_4, ui->verticalLayout, ui->verticalLayoutBTCE}) {
        inside->setContentsMargins(22, 20, 22, 20);
    }
    for (QWidget* card : std::initializer_list<QWidget*>{ui->frame, ui->frame_2, ui->frameBTCE}) {
        BTCETheme::AddShadow(card);
    }

    updateWatchOnlyLabels(false);
    setBTCEStatus(interfaces::BTCEStatus{});
    // Targets ease with time while no block arrives, so refresh without one too.
    QTimer* btce_timer = new QTimer(this);
    connect(btce_timer, &QTimer::timeout, this, &OverviewPage::updateBTCEStatus);
    btce_timer->start(60 * 1000);
}

void OverviewPage::updateBTCEStatus()
{
    if (clientModel) setBTCEStatus(clientModel->node().getBTCEStatus());
}

void OverviewPage::setBTCEStatus(const interfaces::BTCEStatus& status)
{
    ui->tileBTCEFork->setVisible(status.has_fork);
    ui->tileBTCEBlocks->setVisible(status.active);
    ui->tileBTCEHashcash->setVisible(status.active);
    ui->tileBTCEPost->setVisible(status.active);
    ui->barBTCELanes->setVisible(status.active);
    ui->labelBTCELanes->setVisible(status.active);
    ui->labelBTCELastBlock->setVisible(status.has_fork);
    if (!status.has_fork) {
        ui->labelBTCEState->setText(tr("No fork on this network"));
        BTCETheme::SetStyleProperty(ui->labelBTCEState, "btceState", "none");
        return;
    }

    ui->labelBTCEFork->setText(QString::number(status.fork_height));
    if (status.active) {
        ui->labelBTCEState->setText(tr("Proof of Computation active"));
        BTCETheme::SetStyleProperty(ui->labelBTCEState, "btceState", "active");
    } else {
        ui->labelBTCEState->setText(tr("Blocks until Proof of Computation: %1").arg(status.fork_height - status.tip_height));
        BTCETheme::SetStyleProperty(ui->labelBTCEState, "btceState", "waiting");
    }
    if (status.tip_height > status.fork_height) {
        ui->labelBTCELastBlock->setText(status.tip_is_post ? tr("Last block: PoST lane") : tr("Last block: hashcash lane"));
    } else if (status.tip_height == status.fork_height) {
        ui->labelBTCELastBlock->setText(tr("Last block: the fork block"));
    } else {
        ui->labelBTCELastBlock->setText(tr("Last block: Bitcoin history"));
    }
    if (!status.active) return;

    const int blocks = status.tip_height - status.fork_height;
    const int hashcash_blocks = blocks - status.post_blocks;
    ui->labelBTCEBlocks->setText(QString::number(blocks));
    ui->labelBTCEHashcash->setText(BTCETheme::ShortNumber(status.hashcash_difficulty));
    ui->labelBTCEPost->setText(BTCETheme::ShortNumber(status.post_difficulty));
    // The bar is orange for the hashcash lane's share and grey for the PoST lane's.
    ui->barBTCELanes->setRange(0, std::max(1, blocks));
    ui->barBTCELanes->setValue(hashcash_blocks);
    BTCETheme::SetStyleProperty(ui->barBTCELanes, "btceState", blocks == 0 ? "empty" : hashcash_blocks == blocks ? "full" : "mixed");
    if (blocks == 0) {
        ui->labelBTCELanes->setText(tr("No blocks since the fork yet"));
    } else {
        ui->labelBTCELanes->setText(QString("<span style=\"color:%1\">&#9679;</span> %2 &nbsp;&nbsp;&nbsp; <span style=\"color:#5B6470\">&#9679;</span> %3")
            .arg(BTCETheme::Accent().name(), tr("Hashcash: %1").arg(hashcash_blocks), tr("PoST: %1").arg(status.post_blocks)));
    }
}
void OverviewPage::handleTransactionClicked(const QModelIndex &index)
{
    if(filter)
        Q_EMIT transactionClicked(filter->mapToSource(index));
}

void OverviewPage::handleOutOfSyncWarningClicks()
{
    Q_EMIT outOfSyncWarningClicked();
}

void OverviewPage::setPrivacy(bool privacy)
{
    m_privacy = privacy;
    if (m_balances.balance != -1) {
        setBalance(m_balances);
    }

    ui->listTransactions->setVisible(!m_privacy);

    const QString status_tip = m_privacy ? tr("Privacy mode activated for the Overview tab. To unmask the values, uncheck Settings->Mask values.") : "";
    setStatusTip(status_tip);
    QStatusTipEvent event(status_tip);
    QApplication::sendEvent(this, &event);
}

OverviewPage::~OverviewPage()
{
    delete ui;
}

void OverviewPage::setBalance(const interfaces::WalletBalances& balances)
{
    int unit = walletModel->getOptionsModel()->getDisplayUnit();
    m_balances = balances;
    if (walletModel->wallet().isLegacy()) {
        if (walletModel->wallet().privateKeysDisabled()) {
            ui->labelBalance->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelUnconfirmed->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.unconfirmed_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelImmature->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.immature_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelTotal->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.watch_only_balance + balances.unconfirmed_watch_only_balance + balances.immature_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
        } else {
            ui->labelBalance->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelUnconfirmed->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.unconfirmed_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelImmature->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.immature_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelTotal->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchAvailable->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchPending->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.unconfirmed_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchImmature->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.immature_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchTotal->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.watch_only_balance + balances.unconfirmed_watch_only_balance + balances.immature_watch_only_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
        }
    } else {
        ui->labelBalance->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelUnconfirmed->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.unconfirmed_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelImmature->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.immature_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelTotal->setText(BitcoinEfficientUnits::formatWithPrivacy(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance, BitcoinEfficientUnits::SeparatorStyle::ALWAYS, m_privacy));
    }
    // The table pads its amounts to line them up; the headline stands alone,
    // with the unit in the colour of the logo.
    const QString total = ui->labelTotal->text().trimmed();
    const int unit_at = total.lastIndexOf(' ');
    if (unit_at > 0) {
        ui->labelHeroTotal->setText(QString("%1 <span style=\"color:%2\">%3</span>").arg(total.left(unit_at).toHtmlEscaped(), BTCETheme::Accent().name(), total.mid(unit_at + 1).toHtmlEscaped()));
    } else {
        ui->labelHeroTotal->setText(total.toHtmlEscaped());
    }

    // only show immature (newly mined) balance if it's non-zero, so as not to complicate things
    // for the non-mining users
    bool showImmature = balances.immature_balance != 0;
    bool showWatchOnlyImmature = balances.immature_watch_only_balance != 0;

    // for symmetry reasons also show immature label when the watch-only one is shown
    ui->labelImmature->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelImmatureText->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelWatchImmature->setVisible(!walletModel->wallet().privateKeysDisabled() && showWatchOnlyImmature); // show watch-only immature balance
}

// show/hide watch-only labels
void OverviewPage::updateWatchOnlyLabels(bool showWatchOnly)
{
    ui->labelSpendable->setVisible(showWatchOnly);      // show spendable label (only when watch-only is active)
    ui->labelWatchonly->setVisible(showWatchOnly);      // show watch-only label
    ui->lineWatchBalance->setVisible(showWatchOnly);    // show watch-only balance separator line
    ui->labelWatchAvailable->setVisible(showWatchOnly); // show watch-only available balance
    ui->labelWatchPending->setVisible(showWatchOnly);   // show watch-only pending balance
    ui->labelWatchTotal->setVisible(showWatchOnly);     // show watch-only total balance
    // Without watch-only balances the headline above the table is the only total.
    ui->line->setVisible(showWatchOnly);
    ui->labelTotalText->setVisible(showWatchOnly);
    ui->labelTotal->setVisible(showWatchOnly);

    if (!showWatchOnly)
        ui->labelWatchImmature->hide();
}

void OverviewPage::setClientModel(ClientModel *model)
{
    this->clientModel = model;
    if (model) {
        // Show warning, for example if this is a prerelease version
        connect(model, &ClientModel::alertsChanged, this, &OverviewPage::updateAlerts);
        updateAlerts(model->getStatusBarWarnings());

        connect(model->getOptionsModel(), &OptionsModel::useEmbeddedMonospacedFontChanged, this, &OverviewPage::setMonospacedFont);
        setMonospacedFont(model->getOptionsModel()->getUseEmbeddedMonospacedFont());

        connect(model, &ClientModel::numBlocksChanged, this, &OverviewPage::updateBTCEStatus);
        updateBTCEStatus();
    }
}

void OverviewPage::setWalletModel(WalletModel *model)
{
    this->walletModel = model;
    if(model && model->getOptionsModel())
    {
        // Set up transaction list
        filter.reset(new TransactionFilterProxy());
        filter->setSourceModel(model->getTransactionTableModel());
        filter->setLimit(NUM_ITEMS);
        filter->setDynamicSortFilter(true);
        filter->setSortRole(Qt::EditRole);
        filter->setShowInactive(false);
        filter->sort(TransactionTableModel::Date, Qt::DescendingOrder);

        ui->listTransactions->setModel(filter.get());
        ui->listTransactions->setModelColumn(TransactionTableModel::ToAddress);

        // Keep up to date with wallet
        interfaces::Wallet& wallet = model->wallet();
        interfaces::WalletBalances balances = wallet.getBalances();
        setBalance(balances);
        connect(model, &WalletModel::balanceChanged, this, &OverviewPage::setBalance);

        connect(model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &OverviewPage::updateDisplayUnit);

        updateWatchOnlyLabels(wallet.haveWatchOnly() && !model->wallet().privateKeysDisabled());
        connect(model, &WalletModel::notifyWatchonlyChanged, [this](bool showWatchOnly) {
            updateWatchOnlyLabels(showWatchOnly && !walletModel->wallet().privateKeysDisabled());
        });
    }

    // update the display unit, to not use the default ("BTCE")
    updateDisplayUnit();
}

void OverviewPage::updateDisplayUnit()
{
    if(walletModel && walletModel->getOptionsModel())
    {
        if (m_balances.balance != -1) {
            setBalance(m_balances);
        }

        // Update txdelegate->unit with the current unit
        txdelegate->unit = walletModel->getOptionsModel()->getDisplayUnit();

        ui->listTransactions->update();
    }
}

void OverviewPage::updateAlerts(const QString &warnings)
{
    this->ui->labelAlerts->setVisible(!warnings.isEmpty());
    this->ui->labelAlerts->setText(warnings);
}

void OverviewPage::showOutOfSyncWarning(bool fShow)
{
    ui->labelWalletStatus->setVisible(fShow);
    ui->labelTransactionsStatus->setVisible(fShow);
}

void OverviewPage::setMonospacedFont(bool use_embedded_font)
{
    QFont f = GUIUtil::fixedPitchFont(use_embedded_font);
    f.setWeight(QFont::Bold);
    ui->labelBalance->setFont(f);
    ui->labelUnconfirmed->setFont(f);
    ui->labelImmature->setFont(f);
    ui->labelTotal->setFont(f);
    ui->labelHeroTotal->setFont(f);
    ui->labelWatchAvailable->setFont(f);
    ui->labelWatchPending->setFont(f);
    ui->labelWatchImmature->setFont(f);
    ui->labelWatchTotal->setFont(f);
}
