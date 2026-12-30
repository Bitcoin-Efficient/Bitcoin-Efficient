// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2018 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pow.h>

#include <arith_uint256.h>
#include <chain.h>
#include <pocp.h>
#include <primitives/block.h>
#include <uint256.h>

#include <algorithm>

unsigned int GetNextWorkRequired(const CBlockIndex* pindexLast, const CBlockHeader *pblock, const Consensus::Params& params)
{
    assert(pindexLast != nullptr);
    if (params.IsPoCPActive(pindexLast->nHeight + 1)) {
        const int algo = pocp::VersionAlgo(pblock->nVersion) == pocp::ALGO_POST ? pocp::ALGO_POST : pocp::ALGO_HASHCASH;
        return GetNextWorkRequiredForAlgo(pindexLast, algo, pblock->GetBlockTime(), params);
    }

    unsigned int nProofOfWorkLimit = UintToArith256(params.powLimit).GetCompact();

    // Only change once per difficulty adjustment interval
    if ((pindexLast->nHeight+1) % params.DifficultyAdjustmentInterval() != 0)
    {
        if (params.fPowAllowMinDifficultyBlocks)
        {
            // Special difficulty rule for testnet:
            // If the new block's timestamp is more than 2* 10 minutes
            // then allow mining of a min-difficulty block.
            if (pblock->GetBlockTime() > pindexLast->GetBlockTime() + params.nPowTargetSpacing*2)
                return nProofOfWorkLimit;
            else
            {
                // Return the last non-special-min-difficulty-rules-block
                const CBlockIndex* pindex = pindexLast;
                while (pindex->pprev && pindex->nHeight % params.DifficultyAdjustmentInterval() != 0 && pindex->nBits == nProofOfWorkLimit)
                    pindex = pindex->pprev;
                return pindex->nBits;
            }
        }
        return pindexLast->nBits;
    }

    // Go back by what we want to be 14 days worth of blocks
    int nHeightFirst = pindexLast->nHeight - (params.DifficultyAdjustmentInterval()-1);
    assert(nHeightFirst >= 0);
    const CBlockIndex* pindexFirst = pindexLast->GetAncestor(nHeightFirst);
    assert(pindexFirst);

    return CalculateNextWorkRequired(pindexLast, pindexFirst->GetBlockTime(), params);
}

unsigned int CalculateNextWorkRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params& params)
{
    if (params.fPowNoRetargeting)
        return pindexLast->nBits;

    // Limit adjustment step
    int64_t nActualTimespan = pindexLast->GetBlockTime() - nFirstBlockTime;
    if (nActualTimespan < params.nPowTargetTimespan/4)
        nActualTimespan = params.nPowTargetTimespan/4;
    if (nActualTimespan > params.nPowTargetTimespan*4)
        nActualTimespan = params.nPowTargetTimespan*4;

    // Retarget
    const arith_uint256 bnPowLimit = UintToArith256(params.powLimit);
    arith_uint256 bnNew;
    bnNew.SetCompact(pindexLast->nBits);
    bnNew *= nActualTimespan;
    bnNew /= params.nPowTargetTimespan;

    if (bnNew > bnPowLimit)
        bnNew = bnPowLimit;

    return bnNew.GetCompact();
}

bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params& params)
{
    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;

    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);

    // Check range
    if (fNegative || bnTarget == 0 || fOverflow || bnTarget > UintToArith256(params.powLimit))
        return false;

    // Check proof of work matches claimed amount
    if (UintToArith256(hash) > bnTarget)
        return false;

    return true;
}

unsigned int CalculatePoCPBits(unsigned int initial_bits, const uint256& limit, int64_t time_delta, int64_t lane_blocks, const Consensus::Params& params)
{
    static_assert(int64_t(-1) >> 1 == int64_t(-1), "PoCP difficulty needs arithmetic right shift");

    const arith_uint256 limit_target = UintToArith256(limit);
    arith_uint256 target;
    target.SetCompact(initial_bits);
    // The multiplication below needs 17 spare bits.
    if (target.bits() > 239) return target.GetCompact();

    // Distance from schedule in units of 1/65536 of a half-life.
    const int64_t exponent = ((time_delta - params.nPoCPLaneSpacing * lane_blocks) * 65536) / params.nPoCPHalfLife;
    int64_t shifts = exponent >> 16;
    const uint64_t frac = uint16_t(exponent);
    // 65536 * 2^(frac/65536), by cubic approximation.
    const uint32_t factor = 65536 + ((195766423245049ull * frac + 971821376ull * frac * frac + 5127ull * frac * frac * frac + (1ull << 47)) >> 48);

    target *= factor;
    shifts -= 16;
    if (shifts <= 0) {
        target >>= static_cast<unsigned int>(std::min<int64_t>(-shifts, 256));
    } else if (shifts >= 256) {
        target = limit_target;
    } else {
        const arith_uint256 shifted = target << static_cast<unsigned int>(shifts);
        target = (shifted >> static_cast<unsigned int>(shifts)) == target ? shifted : limit_target;
    }

    if (target == 0) {
        target = 1;
    } else if (target > limit_target) {
        target = limit_target;
    }
    return target.GetCompact();
}

/**
 * The block time the schedule sees. From the time-window height on, it is the
 * start of the window the block time falls in, so that every block time in the
 * window needs the same nBits and a miner may advance nTime within it.
 */
static int64_t PoCPWindowedTime(const CBlockIndex* pindexLast, int64_t block_time, const Consensus::Params& params)
{
    if (!params.IsPoCPTimeWindowActive(pindexLast->nHeight + 1) || params.nPoCPTimeWindow <= 1) return block_time;
    // Block times are never negative; floor division for the record.
    const int64_t window = params.nPoCPTimeWindow;
    int64_t start = block_time - block_time % window;
    if (start > block_time) start -= window;
    return start;
}

/**
 * Time a block is scheduled by: its parent's, or its own once it is more than
 * the grace period after its parent.
 */
static int64_t PoCPScheduleTime(const CBlockIndex* pindexLast, int64_t block_time, const Consensus::Params& params)
{
    return std::max<int64_t>(pindexLast->GetBlockTime(), PoCPWindowedTime(pindexLast, block_time, params) - params.nPoCPStallGrace);
}

int64_t GetPoCPBitsMaxTime(const CBlockIndex* pindexLast, int64_t block_time, const Consensus::Params& params)
{
    const int64_t latest = std::max<int64_t>(pindexLast->GetBlockTime() + params.nPoCPStallGrace, block_time);
    if (!params.IsPoCPTimeWindowActive(pindexLast->nHeight + 1) || params.nPoCPTimeWindow <= 1) return latest;
    // The bits hold to the end of the window that `latest` falls in.
    return PoCPWindowedTime(pindexLast, latest, params) + params.nPoCPTimeWindow - 1;
}

/** Find the parent block for one lane in the PoCP v1.1 schedule. */
static const CBlockIndex* PoCPV11LaneParent(const CBlockIndex* pindexLast, int algo, const Consensus::Params& params)
{
    for (const CBlockIndex* pindex = pindexLast;
         pindex && pindex->nHeight >= params.nPoCPV11ActivationHeight;
         pindex = pindex->pprev) {
        if (pindex->nHeight > params.BTCEForkHeight &&
            pocp::VersionAlgo(pindex->nVersion) == algo) {
            return pindex;
        }
    }
    for (const CBlockIndex* pindex = pindexLast; pindex; pindex = pindex->pprev) {
        if (pindex->nHeight == params.nPoCPV11ActivationHeight) return pindex;
    }
    return nullptr;
}

/** Count lane blocks since the PoCP v1.1 activation height, including none for the first block. */
static int64_t PoCPV11LaneBlocks(const CBlockIndex* pindexLast, int algo, const Consensus::Params& params)
{
    int64_t count = 0;
    for (const CBlockIndex* pindex = pindexLast;
         pindex && pindex->nHeight > params.nPoCPV11ActivationHeight;
         pindex = pindex->pprev) {
        if (pocp::VersionAlgo(pindex->nVersion) == algo) ++count;
    }
    return count;
}

/**
 * PoCP v1.1 schedule. This is deliberately separate from v1.0:
 *  * the activation block is the schedule origin;
 *  * the first post-activation lane block is the 1st lane block, not the 0th;
 *  * timestamp easing uses the last block in that lane, never the other lane;
 *  * a future-timestamped drought-breaker cannot make the next lane target easier.
 */
unsigned int GetPoCPV11Bits(const CBlockIndex* pindexLast, int algo, int64_t block_time, const Consensus::Params& params)
{
    assert(pindexLast->nHeight >= params.nPoCPV11ActivationHeight);
    const CBlockIndex* activation = nullptr;
    for (const CBlockIndex* pindex = pindexLast; pindex; pindex = pindex->pprev) {
        if (pindex->nHeight == params.nPoCPV11ActivationHeight) {
            activation = pindex;
            break;
        }
    }
    assert(activation != nullptr);

    const CBlockIndex* lane_parent = PoCPV11LaneParent(pindexLast, algo, params);
    assert(lane_parent != nullptr);
    const int64_t lane_time = std::max(lane_parent->GetBlockTime(),
        PoCPWindowedTime(pindexLast, block_time, params) - params.nPoCPStallGrace);
    const int64_t time_delta = lane_time - activation->GetBlockTime();
    const int64_t lane_blocks = PoCPV11LaneBlocks(pindexLast, algo, params) + 1;
    const unsigned int initial_bits = params.nPoCPInitialBits[algo];
    const uint256& limit = algo == pocp::ALGO_POST ? params.postLimit : params.powLimit;
    unsigned int target_bits = CalculatePoCPBits(initial_bits, limit, time_delta, lane_blocks, params);

    // Bound every v1.1 lane target change to prevent a high-speed entrant
    // from buying thousands of blocks of subsidy in one easing burst.
    arith_uint256 parent_target;
    parent_target.SetCompact(lane_parent->nBits);
    arith_uint256 max_eased = parent_target * pocp::POCP_V11_TARGET_NUMERATOR;
    max_eased /= pocp::POCP_V11_TARGET_DENOMINATOR;
    arith_uint256 min_tightened = parent_target * pocp::POCP_V11_TARGET_DENOMINATOR;
    min_tightened /= pocp::POCP_V11_TARGET_NUMERATOR;

    arith_uint256 target;
    target.SetCompact(target_bits);
    if (target > max_eased) target = max_eased;
    if (target < min_tightened) target = min_tightened;
    if (target == 0) target = 1;
    if (target > UintToArith256(limit)) target = UintToArith256(limit);
    return target.GetCompact();
}

unsigned int GetNextWorkRequiredForAlgo(const CBlockIndex* pindexLast, int algo, int64_t block_time, const Consensus::Params& params)
{
    assert(pindexLast != nullptr);
    assert(algo == pocp::ALGO_HASHCASH || algo == pocp::ALGO_POST);
    const int fork_height = params.BTCEForkHeight;
    assert(pindexLast->nHeight >= fork_height);

    if (params.IsPoCPV11Active(pindexLast->nHeight + 1) &&
        pindexLast->nHeight >= params.nPoCPV11ActivationHeight) {
        if (params.fPoCPNoRetargeting) return params.nPoCPInitialBits[algo];
        return GetPoCPV11Bits(pindexLast, algo, block_time, params);
    }

    const unsigned int initial_bits = params.nPoCPInitialBits[algo];
    if (params.fPoCPNoRetargeting) return initial_bits;

    // Both lanes are scheduled from the fork block.
    const CBlockIndex* fork_block = pindexLast->GetAncestor(fork_height);
    assert(fork_block != nullptr);
    const int64_t time_delta = PoCPScheduleTime(pindexLast, block_time, params) - fork_block->GetBlockTime();
    const int64_t post_blocks = pindexLast->nPostBlocks;
    const int64_t lane_blocks = algo == pocp::ALGO_POST ? post_blocks : pindexLast->nHeight - fork_height - post_blocks;
    return CalculatePoCPBits(initial_bits, algo == pocp::ALGO_POST ? params.postLimit : params.powLimit, time_delta, lane_blocks, params);
}

int GetPostSeedHeight(int nHeight, const Consensus::Params& params)
{
    assert(params.IsPoCPActive(nHeight));
    const int epoch = (nHeight - params.BTCEForkHeight - 1) / params.nPoSTEpochLength;
    if (epoch == 0) return params.BTCEForkHeight;
    return params.BTCEForkHeight + epoch * params.nPoSTEpochLength - params.nPoSTSeedLag;
}

bool CheckPostWork(const uint256& digest, int size_log2, unsigned int nBits, const Consensus::Params& params)
{
    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;
    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);

    if (fNegative || bnTarget == 0 || fOverflow || bnTarget > UintToArith256(params.postLimit))
        return false;
    if (size_log2 < params.nPoSTMinSizeLog2 || size_log2 > params.nPoSTMaxSizeLog2)
        return false;

    // A datastore twice the minimum size is credited with twice the work.
    return (UintToArith256(digest) >> (size_log2 - params.nPoSTMinSizeLog2)) <= bnTarget;
}
