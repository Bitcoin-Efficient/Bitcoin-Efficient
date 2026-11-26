// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2018 The Bitcoin Core developers
// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_AMOUNT_H
#define BITCOINEFFICIENT_AMOUNT_H

#include <stdint.h>

/** Amount in satoshis (Can be negative) */
typedef int64_t CAmount;

/** Satoshis in one bitcoin. Amounts on the chain are counted in satoshis, as
 *  in Bitcoin, and the consensus constants shared with Bitcoin, such as the
 *  block subsidy, are written with this. It is not Bitcoin Efficient's unit. */
static const CAmount COIN = 100000000;

/** Satoshis in one BTCE, the unit in which amounts are shown and entered: a
 *  thousandth of a bitcoin. A balance of 1 bitcoin at the fork block is
 *  1,000 BTCE. */
static const CAmount BTCE_COIN = 100000;
/** Decimal places of an amount in BTCE. */
static const int BTCE_DECIMALS = 5;

/** No amount larger than this (in satoshi) is valid: 21 billion BTCE, the
 *  same number of satoshis as Bitcoin's 21 million bitcoins.
 *
 * Note that this constant is *not* the total money supply, which in Bitcoin Efficient
 * currently happens to be less than 21,000,000,000 BTCE for various reasons, but
 * rather a sanity check. As this sanity check is used by consensus-critical
 * validation code, the exact value of the MAX_MONEY constant is consensus
 * critical; in unusual circumstances like a(nother) overflow bug that allowed
 * for the creation of coins out of thin air modification could lead to a fork.
 * */
static const CAmount MAX_MONEY = 21000000 * COIN;
static_assert(MAX_MONEY == 21000000000 * BTCE_COIN, "21 billion BTCE");
inline bool MoneyRange(const CAmount& nValue) { return (nValue >= 0 && nValue <= MAX_MONEY); }

#endif //  BITCOINEFFICIENT_AMOUNT_H
