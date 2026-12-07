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
static constexpr bool FINAL{false};
//! Height of the last block shared with Bitcoin.
static constexpr int FORK_HEIGHT{976071};
//! The 80-byte header of that block.
static constexpr const char* FORK_HEADER_HEX{"00000020c9f2fb180168cdea1f02f16df654c4198d6a236a3d5c01000000000000000000a3e566d09a11fe648313e7b5cf7111e0ed0ab5db30b3a5718fcd60e6dfa060877e86fa6a731602172f530347"};
//! scriptPubKey that receives the creator share, five percent of the coinbase
//! outputs of every block above the fork height. Empty means no creator share.
static constexpr const char* CREATOR_SCRIPT_HEX{"522061dec7a93fc8de13bac028644374ce206feea9b2a0e03398673871dfffa5bf19"};
//! Host names that resolve to Bitcoin Efficient nodes, separated by commas.
static constexpr const char* DNS_SEEDS{"seed.bitcoinefficient.com"};
} // namespace btce_launch

#endif // BITCOINEFFICIENT_BTCELAUNCH_H
