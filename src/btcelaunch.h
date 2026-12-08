// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_BTCELAUNCH_H
#define BITCOINEFFICIENT_BTCELAUNCH_H

/**
 * Bitcoin Efficient main network launch parameters.
 *
 * The fork block is set once, when the network is launched; the creator script
 * and the seeds may be recorded before that. Until FINAL is true the fork
 * block is a placeholder, and the node only starts on the main network with
 * -prelaunch, which keeps it offline.
 */
namespace btce_launch {
//! Whether the values below are the ones the network launched with.
static constexpr bool FINAL{true};
//! Height of the last block shared with Bitcoin.
static constexpr int FORK_HEIGHT{979220};
//! The 80-byte header of that block.
static constexpr const char* FORK_HEADER_HEX{"0060ce26a3cb865008edbc1288c657d73f8597d8a83307595d0f00000000000000000000b3382385977305ec7a130417d00139ec4bf78632a76cc482ced04f841fbf7f058450176ba3f001174a14b8e2"};
//! scriptPubKey that receives the creator share, five percent of the coinbase
//! outputs of every block above the fork height. Empty means no creator share.
static constexpr const char* CREATOR_SCRIPT_HEX{"522061dec7a93fc8de13bac028644374ce206feea9b2a0e03398673871dfffa5bf19"};
//! Host names that resolve to Bitcoin Efficient nodes, separated by commas.
static constexpr const char* DNS_SEEDS{"seed.bitcoinefficient.com"};
} // namespace btce_launch

#endif // BITCOINEFFICIENT_BTCELAUNCH_H
