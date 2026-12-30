// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2020 The Bitcoin Core developers
// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_CONSENSUS_PARAMS_H
#define BITCOINEFFICIENT_CONSENSUS_PARAMS_H

#include <uint256.h>
#include <limits>
#include <vector>

namespace Consensus {

enum DeploymentPos
{
    DEPLOYMENT_TESTDUMMY,
    DEPLOYMENT_TAPROOT, // Deployment of Schnorr/Taproot (BIPs 340-342)
    // NOTE: Also add new deployments to VersionBitsDeploymentInfo in versionbits.cpp
    MAX_VERSION_BITS_DEPLOYMENTS
};

/**
 * Struct for each individual consensus rule change using BIP9.
 */
struct BIP9Deployment {
    /** Bit position to select the particular bit in nVersion. */
    int bit;
    /** Start MedianTime for version bits miner confirmation. Can be a date in the past */
    int64_t nStartTime;
    /** Timeout/expiry MedianTime for the deployment attempt. */
    int64_t nTimeout;

    /** Constant for nTimeout very far in the future. */
    static constexpr int64_t NO_TIMEOUT = std::numeric_limits<int64_t>::max();

    /** Special value for nStartTime indicating that the deployment is always active.
     *  This is useful for testing, as it means tests don't need to deal with the activation
     *  process (which takes at least 3 BIP9 intervals). Only tests that specifically test the
     *  behaviour during activation cannot use this. */
    static constexpr int64_t ALWAYS_ACTIVE = -1;
};

/**
 * Parameters that influence chain consensus.
 */
struct Params {
    uint256 hashGenesisBlock;
    int nSubsidyHalvingInterval;
    /* Block hash that is excepted from BIP16 enforcement */
    uint256 BIP16Exception;
    /** Block height and hash at which BIP34 becomes active */
    int BIP34Height;
    uint256 BIP34Hash;
    /** Block height at which BIP65 becomes active */
    int BIP65Height;
    /** Block height at which BIP66 becomes active */
    int BIP66Height;
    /** Block height at which CSV (BIP68, BIP112 and BIP113) becomes active */
    int CSVHeight;
    /** Block height at which Segwit (BIP141, BIP143 and BIP147) becomes active.
     * Note that segwit v0 script rules are enforced on all blocks except the
     * BIP 16 exception blocks. */
    int SegwitHeight;
    /** Don't warn about unknown BIP 9 activations below this height.
     * This prevents us from warning about the CSV and segwit activations. */
    int MinBIP9WarningHeight;
    /**
     * Minimum blocks including miner confirmation of the total of 2016 blocks in a retargeting period,
     * (nPowTargetTimespan / nPowTargetSpacing) which is also used for BIP9 deployments.
     * Examples: 1916 for 95%, 1512 for testchains.
     */
    uint32_t nRuleChangeActivationThreshold;
    uint32_t nMinerConfirmationWindow;
    BIP9Deployment vDeployments[MAX_VERSION_BITS_DEPLOYMENTS];
    /** Proof of work parameters */
    uint256 powLimit;
    bool fPowAllowMinDifficultyBlocks;
    bool fPowNoRetargeting;
    int64_t nPowTargetSpacing;
    int64_t nPowTargetTimespan;
    int64_t DifficultyAdjustmentInterval() const { return nPowTargetTimespan / nPowTargetSpacing; }
    /** The best chain should have at least this much work */
    uint256 nMinimumChainWork;
    /** By default assume that the signatures in ancestors of this block are valid */
    uint256 defaultAssumeValid;

    /**
     * If true, witness commitments contain a payload equal to a Bitcoin Script solution
     * to the signet challenge. See BIP325.
     */
    bool signet_blocks{false};
    std::vector<uint8_t> signet_challenge;

    /** Block excepted from Taproot enforcement (it spends a witness v1 output before activation). */
    uint256 TaprootException;

    /**
     * Height and hash of the last block Bitcoin Efficient shares with Bitcoin.
     * Proof of Computation rules (doc/pocp-specification.md) apply to every
     * block above this height. A null hash leaves the fork block unpinned,
     * which is only meaningful on regtest.
     */
    int BTCEForkHeight{std::numeric_limits<int>::max()};
    uint256 BTCEForkBlockHash;
    bool IsPoCPActive(int nHeight) const { return nHeight > BTCEForkHeight; }

    /**
     * Height at which the PoCP v1.1 soft-fork activates. Mainnet sets this to
     * 979225, five blocks after the 979220 fork. Before activation the v1.0
     * rules remain byte-for-byte unchanged.
     */
    int nPoCPV11ActivationHeight{std::numeric_limits<int>::max()};
    bool IsPoCPV11Active(int nHeight) const
    {
        return IsPoCPActive(nHeight) && nHeight >= nPoCPV11ActivationHeight;
    }

    /** Easiest allowed PoST target, for a datastore of minimum size. */
    uint256 postLimit;
    /** Compact targets of the first block of each lane, indexed by algoType. */
    uint32_t nPoCPInitialBits[2]{0, 0};
    /** Target spacing between blocks of the same lane, in seconds. */
    int64_t nPoCPLaneSpacing{2 * 10 * 60};
    /** Time for a lane's target to double or halve when it is off schedule, in seconds. */
    int64_t nPoCPHalfLife{24 * 60 * 60};
    /**
     * A block this many seconds or more after its parent is scheduled by its
     * own time instead, so that targets keep easing while no block is found.
     * Equal to the furthest a block time may lie in the future.
     */
    int64_t nPoCPStallGrace{2 * 60 * 60};
    /**
     * From nPoCPTimeWindowHeight on, the block time the schedule uses is rounded
     * down to a multiple of this many seconds before the grace period is
     * applied, so that nBits holds for a whole window of block times and a
     * miner may advance nTime within it without recomputing nBits. Mainnet
     * activates this at 979224, the block after the last one mined under the
     * exact rule. A height of INT_MAX leaves the exact rule in force.
     */
    int64_t nPoCPTimeWindow{10 * 60};
    int nPoCPTimeWindowHeight{std::numeric_limits<int>::max()};
    bool IsPoCPTimeWindowActive(int nHeight) const
    {
        return IsPoCPActive(nHeight) && nHeight >= nPoCPTimeWindowHeight;
    }
    /** Keep every lane at its initial target (regtest). */
    bool fPoCPNoRetargeting{false};
    /** Allowed PoST datastore sizes, as log2 of the entry count. */
    int nPoSTMinSizeLog2{20};
    int nPoSTMaxSizeLog2{36};
    /** Blocks per PoST epoch, and how far before an epoch its seed block lies. */
    int nPoSTEpochLength{2016};
    int nPoSTSeedLag{144};
    /** Longest permitted run of PoST blocks. */
    int nPoSTMaxConsecutive{3};

    /**
     * scriptPubKey that must receive nBTCECreatorSharePercent of the total
     * value of the coinbase outputs of every block above the fork height.
     * Empty means there is no creator share.
     */
    std::vector<unsigned char> BTCECreatorScript;
    int nBTCECreatorSharePercent{5};
};
} // namespace Consensus

#endif // BITCOINEFFICIENT_CONSENSUS_PARAMS_H
