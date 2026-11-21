// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_QT_TEST_BTCETESTS_H
#define BITCOINEFFICIENT_QT_TEST_BTCETESTS_H

#include <QObject>
#include <QTest>

class BTCETests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void unitsTests();
    void brandingTests();
    void copyrightTests();
    void themeTests();
    void overviewTests();
};

#endif // BITCOINEFFICIENT_QT_TEST_BTCETESTS_H
