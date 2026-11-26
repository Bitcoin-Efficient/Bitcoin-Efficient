// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2020 The Bitcoin Core developers
// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

/**
 * Money parsing/formatting utilities.
 */
#ifndef BITCOINEFFICIENT_UTIL_MONEYSTR_H
#define BITCOINEFFICIENT_UTIL_MONEYSTR_H

#include <amount.h>
#include <attributes.h>

#include <string>

/** A unit in which amounts are written and read as decimal numbers. */
struct MoneyUnit {
    CAmount coin; //!< satoshis in one unit
    int decimals; //!< decimal places of an amount in the unit
};

/**
 * The unit of decimal amounts everywhere outside the window: in the RPC
 * interface, in options, in bitcoin-efficient-tx and in messages. It is BTCE
 * (BTCE_COIN). -btceunit=0, which exists for the regression tests inherited
 * from Bitcoin Core, selects units of COIN satoshis instead.
 */
MoneyUnit GetMoneyUnit();
/** Select BTCE (true, the default) or units of COIN satoshis. */
void SelectMoneyUnit(bool btce);

/* Do not use these functions to represent or parse monetary amounts to or from
 * JSON but use AmountFromValue and ValueFromAmount for that.
 */
std::string FormatMoney(const CAmount n);
/** Parse an amount denoted in full coins. E.g. "0.0034" supplied on the command line. **/
[[nodiscard]] bool ParseMoney(const std::string& str, CAmount& nRet);
/** A number of satoshis as a decimal number of the given unit, with all its decimal places. */
std::string FormatMoneyFixed(CAmount n, const MoneyUnit& unit);

#endif // BITCOINEFFICIENT_UTIL_MONEYSTR_H
