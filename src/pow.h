// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2018 The Bitcoin Core developers
// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_POW_H
#define BITCOINEFFICIENT_POW_H

#include <consensus/params.h>

#include <stdint.h>

class CBlockHeader;
class CBlockIndex;
class uint256;

unsigned int GetNextWorkRequired(const CBlockIndex* pindexLast, const CBlockHeader *pblock, const Consensus::Params&);
unsigned int CalculateNextWorkRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params&);

/** Check whether a block hash satisfies the proof-of-work requirement specified by nBits */
bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params&);

/**
 * Proof of Computation difficulty (doc/pocp-specification.md, section 7).
 * Each lane (algoType) has its own target, adjusted every block.
 */

/** Target for a lane given its initial target and how far it is from schedule. */
unsigned int CalculatePoCPBits(unsigned int initial_bits, const uint256& limit, int64_t time_delta, int64_t lane_blocks, const Consensus::Params&);

/**
 * Required nBits for a block of the given lane with time block_time built on
 * pindexLast, which must be at or above the fork height.
 */
unsigned int GetNextWorkRequiredForAlgo(const CBlockIndex* pindexLast, int algo, int64_t block_time, const Consensus::Params&);

/** Required nBits under the PoCP v1.1 lane-local schedule. */
unsigned int GetPoCPV11Bits(const CBlockIndex* pindexLast, int algo, int64_t block_time, const Consensus::Params&);

/**
 * Latest block time for which a block built on pindexLast needs the same nBits
 * as at block_time, on chains that retarget.
 */
int64_t GetPoCPBitsMaxTime(const CBlockIndex* pindexLast, int64_t block_time, const Consensus::Params&);

/** Height of the block whose hash seeds PoST datastores for a block at nHeight. */
int GetPostSeedHeight(int nHeight, const Consensus::Params&);

/** Check a PoST attempt digest, for a datastore of 2^size_log2 entries, against nBits. */
bool CheckPostWork(const uint256& digest, int size_log2, unsigned int nBits, const Consensus::Params&);

#endif // BITCOINEFFICIENT_POW_H
