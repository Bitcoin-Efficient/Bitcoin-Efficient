// Copyright (c) 2021-Present Bitcoin Efficient developers
// Copyright (c) 2011-2020 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_QT_BITCOINEFFICIENTADDRESSVALIDATOR_H
#define BITCOINEFFICIENT_QT_BITCOINEFFICIENTADDRESSVALIDATOR_H

#include <QValidator>

/** Base58 entry widget validator, checks for valid characters and
 * removes some whitespace.
 */
class BitcoinEfficientAddressEntryValidator : public QValidator
{
    Q_OBJECT

public:
    explicit BitcoinEfficientAddressEntryValidator(QObject *parent);

    State validate(QString &input, int &pos) const override;
};

/** Bitcoin Efficient address widget validator, checks for a valid bitcoin efficient address.
 */
class BitcoinEfficientAddressCheckValidator : public QValidator
{
    Q_OBJECT

public:
    explicit BitcoinEfficientAddressCheckValidator(QObject *parent);

    State validate(QString &input, int &pos) const override;
};

#endif // BITCOINEFFICIENT_QT_BITCOINEFFICIENTADDRESSVALIDATOR_H
