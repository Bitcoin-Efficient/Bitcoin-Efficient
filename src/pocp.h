// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_POCP_H
#define BITCOINEFFICIENT_POCP_H

#include <primitives/transaction.h>
#include <script/script.h>
#include <uint256.h>

#include <cstdint>
#include <vector>

/**
 * Proof of Computation (PoCP) primitives. The normative description is
 * doc/pocp-specification.md; section numbers below refer to it.
 */
namespace pocp {

/** algoType is carried in bits 8-11 of the block version after the fork (section 4). */
static constexpr int32_t VERSION_ALGO_SHIFT{8};
static constexpr int32_t VERSION_ALGO_MASK{0xF << VERSION_ALGO_SHIFT};
/** PoCP v1.1 soft-fork signal. It is outside the four algoType bits. */
static constexpr int32_t VERSION_POCP_V11_SHIFT{29};
static constexpr int32_t VERSION_POCP_V11_MASK{int32_t(1) << VERSION_POCP_V11_SHIFT};
/** Maximum per-block target change after PoCP v1.1: easing by 16/15 or tightening by 15/16. */
static constexpr uint32_t POCP_V11_TARGET_NUMERATOR{16};
static constexpr uint32_t POCP_V11_TARGET_DENOMINATOR{15};
static constexpr int ALGO_HASHCASH{0};
static constexpr int ALGO_POST{1};
static constexpr int NUM_ALGOS{2};

inline int VersionAlgo(int32_t version) { return (version & VERSION_ALGO_MASK) >> VERSION_ALGO_SHIFT; }
inline int32_t VersionWithAlgo(int32_t version, int algo) { return (version & ~VERSION_ALGO_MASK) | (algo << VERSION_ALGO_SHIFT); }

/** hashType 1: tagged SHA-256 datastore (section 6.2). */
static constexpr uint8_t POST_HASH_TYPE_SHA256{1};
/** hashType 2: PoCP verifiable-compute datastore (32 mixed storage lookups). */
static constexpr uint8_t POST_HASH_TYPE_VC{2};
/** Datastore entries opened per attempt. */
static constexpr unsigned int POST_CHALLENGES{16};
/** Verifiable-compute lookups after PoCP v1.1 activation. */
static constexpr unsigned int POST_VC_CHALLENGES{32};
/** An entry references one of at most this many preceding entries. */
static constexpr uint64_t POST_WINDOW{uint64_t{1} << 20};
/** Largest size_log2 the index arithmetic supports; consensus limits are lower. */
static constexpr int POST_SIZE_LOG2_BOUND{48};

/** Datastore commitment placed in a coinbase output (section 6.4). */
struct PostCommitment {
    uint8_t hash_type{0};
    uint8_t size_log2{0};
    uint256 key;
    uint256 root;
};

CScript PostCommitmentScript(const PostCommitment& commitment);
bool ParsePostCommitment(const CScript& script, PostCommitment& commitment);
/** The last matching output is the commitment. */
bool FindPostCommitment(const CTransaction& coinbase, PostCommitment& commitment);

uint256 PostSeed(const uint256& epoch_seed, const PostCommitment& commitment);
uint256 PostEntry(const uint256& seed, uint64_t index, const uint256& prev, const uint256& ref);
/** Index of the second parent of entry `index` (index >= 1). */
uint64_t PostRefIndex(uint64_t index, const uint256& prev);
uint256 PostNode(const uint256& left, const uint256& right);
uint256 PostChallenge(const uint256& header_hash, const uint256& root);
uint64_t PostChallengeIndex(const uint256& digest, int size_log2);
uint256 PostMix(const uint256& digest, const uint256& entry);

/**
 * Check a proof against the committed root and return the attempt digest.
 * Returns false if the proof is malformed or any opening is inconsistent.
 */
bool VerifyPostProof(const uint256& header_hash, const uint256& seed, const PostCommitment& commitment, const std::vector<unsigned char>& proof, uint256& digest);

/** In-memory datastore used by the reference miner and tests. */
class PostDatastore
{
    const uint256 m_seed;
    const int m_size_log2;
    const uint8_t m_hash_type;
    //! m_levels[0] holds the entries, m_levels[size_log2] the root.
    std::vector<std::vector<uint256>> m_levels;

    void AppendOpening(std::vector<unsigned char>& proof, uint64_t index) const;

public:
    PostDatastore(const uint256& seed, int size_log2, uint8_t hash_type = POST_HASH_TYPE_SHA256);

    const uint256& Seed() const { return m_seed; }
    int SizeLog2() const { return m_size_log2; }
    uint8_t HashType() const { return m_hash_type; }
    const uint256& Root() const { return m_levels.back()[0]; }
    const uint256& Entry(uint64_t index) const { return m_levels[0][index]; }

    uint256 Digest(const uint256& header_hash) const;
    std::vector<unsigned char> Prove(const uint256& header_hash) const;
};

} // namespace pocp

#endif // BITCOINEFFICIENT_POCP_H
