// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pocp.h>

#include <arith_uint256.h>
#include <btcelaunch.h>
#include <chain.h>
#include <chainparams.h>
#include <crypto/sha256.h>
#include <miner.h>
#include <pow.h>
#include <primitives/block.h>
#include <streams.h>
#include <test/util/setup_common.h>
#include <util/strencodings.h>
#include <util/system.h>
#include <util/time.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <memory>
#include <vector>

// Expected values in this file were produced by the independent Python
// implementation in test/functional/test_framework/pocp.py.

BOOST_FIXTURE_TEST_SUITE(pocp_tests, BasicTestingSetup)

namespace {

uint256 Filled(unsigned char byte)
{
    uint256 value;
    std::fill(value.begin(), value.end(), byte);
    return value;
}

std::string RawHex(const uint256& value)
{
    return HexStr(Span<const unsigned char>(value.begin(), value.end()));
}

pocp::PostCommitment VectorCommitment()
{
    pocp::PostCommitment commitment;
    commitment.hash_type = pocp::POST_HASH_TYPE_SHA256;
    commitment.size_log2 = 6;
    commitment.key = Filled(0x02);
    return commitment;
}

/**
 * Parameters the vectors in this file and in doc/pocp-specification.md were
 * computed with. They are fixed here because the main network's fork block,
 * and with it its initial targets, is set when the network launches.
 */
Consensus::Params VectorParams()
{
    Consensus::Params params;
    params.powLimit = uint256S("00000000ffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    params.postLimit = uint256S("000000ffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
    params.BTCEForkHeight = 976071;
    params.nPoCPInitialBits[pocp::ALGO_HASHCASH] = 0x1d00ffff;
    params.nPoCPInitialBits[pocp::ALGO_POST] = 0x1d03ffff;
    params.nPoCPLaneSpacing = 1200;
    params.nPoCPHalfLife = 86400;
    params.nPoSTMinSizeLog2 = 20;
    params.nPoSTMaxSizeLog2 = 36;
    params.nPoSTEpochLength = 2016;
    params.nPoSTSeedLag = 144;
    return params;
}

} // namespace

BOOST_AUTO_TEST_CASE(version_algo)
{
    BOOST_CHECK_EQUAL(pocp::VersionAlgo(0x20000000), pocp::ALGO_HASHCASH);
    BOOST_CHECK_EQUAL(pocp::VersionAlgo(0x20000100), pocp::ALGO_POST);
    BOOST_CHECK_EQUAL(pocp::VersionAlgo(0x20000f00), 15);
    // Version rolling (bits 13-28) and deployment signalling leave the lane alone.
    BOOST_CHECK_EQUAL(pocp::VersionAlgo(0x3fffe004), pocp::ALGO_HASHCASH);

    const int32_t version = 0x3fffe0ff;
    const int32_t post = pocp::VersionWithAlgo(version, pocp::ALGO_POST);
    BOOST_CHECK_EQUAL(post, 0x3fffe1ff);
    BOOST_CHECK_EQUAL(pocp::VersionAlgo(post), pocp::ALGO_POST);
    BOOST_CHECK_EQUAL(pocp::VersionWithAlgo(post, pocp::ALGO_HASHCASH), version);
}

BOOST_AUTO_TEST_CASE(commitment_script)
{
    pocp::PostCommitment commitment = VectorCommitment();
    commitment.root = uint256(ParseHex("a1d2005fd6d4b2f94b9fb82b079cfdad0010380e296a826ca3c73e273d7ee7e1"));

    const CScript script = pocp::PostCommitmentScript(commitment);
    BOOST_CHECK_EQUAL(HexStr(script), "6a46506f535401060202020202020202020202020202020202020202020202020202020202020202a1d2005fd6d4b2f94b9fb82b079cfdad0010380e296a826ca3c73e273d7ee7e1");

    pocp::PostCommitment parsed;
    BOOST_REQUIRE(pocp::ParsePostCommitment(script, parsed));
    BOOST_CHECK_EQUAL(parsed.hash_type, commitment.hash_type);
    BOOST_CHECK_EQUAL(parsed.size_log2, commitment.size_log2);
    BOOST_CHECK(parsed.key == commitment.key);
    BOOST_CHECK(parsed.root == commitment.root);

    // Anything but the exact layout is not a commitment.
    CScript wrong_magic = script;
    wrong_magic[2] ^= 1;
    BOOST_CHECK(!pocp::ParsePostCommitment(wrong_magic, parsed));
    CScript longer = script;
    longer << OP_0;
    BOOST_CHECK(!pocp::ParsePostCommitment(longer, parsed));
    BOOST_CHECK(!pocp::ParsePostCommitment(CScript(script.begin(), script.end() - 1), parsed));
    BOOST_CHECK(!pocp::ParsePostCommitment(CScript() << OP_TRUE, parsed));

    // The last matching output of the coinbase is used.
    pocp::PostCommitment other = commitment;
    other.size_log2 = 9;
    CMutableTransaction coinbase;
    coinbase.vout.emplace_back(0, CScript() << OP_TRUE);
    BOOST_CHECK(!pocp::FindPostCommitment(CTransaction(coinbase), parsed));
    coinbase.vout.emplace_back(0, script);
    coinbase.vout.emplace_back(0, pocp::PostCommitmentScript(other));
    coinbase.vout.emplace_back(0, CScript() << OP_TRUE);
    BOOST_REQUIRE(pocp::FindPostCommitment(CTransaction(coinbase), parsed));
    BOOST_CHECK_EQUAL(parsed.size_log2, 9);
}

BOOST_AUTO_TEST_CASE(datastore_vectors)
{
    pocp::PostCommitment commitment = VectorCommitment();
    const uint256 seed = pocp::PostSeed(Filled(0x01), commitment);
    BOOST_CHECK_EQUAL(RawHex(seed), "4b324502032adee13052c4b1d5976ed280901ebe4c8662d1dfca8f4cfe2d5c27");

    const pocp::PostDatastore datastore(seed, commitment.size_log2);
    BOOST_CHECK_EQUAL(RawHex(datastore.Entry(0)), "4a5976f605ec994a034535f45d151355478217844111ee2de988930d77fd7e34");
    BOOST_CHECK_EQUAL(RawHex(datastore.Entry(1)), "aedc958b4bd2b092ce7ca3260d6f5d4d754c5682488b4fcbae797340556d1230");
    BOOST_CHECK_EQUAL(RawHex(datastore.Entry(63)), "8961f8cb98a32e34f2da7bd41e367e3523d0e17555f5aa93bf6ab311b08fc7df");
    BOOST_CHECK_EQUAL(pocp::PostRefIndex(1, datastore.Entry(0)), 0U);
    BOOST_CHECK_EQUAL(pocp::PostRefIndex(63, datastore.Entry(62)), 36U);
    BOOST_CHECK_EQUAL(RawHex(datastore.Root()), "a1d2005fd6d4b2f94b9fb82b079cfdad0010380e296a826ca3c73e273d7ee7e1");

    // References stay within the window.
    uint256 prev;
    for (int i = 0; i < 32; ++i) *(prev.begin() + i) = i;
    BOOST_CHECK_EQUAL(pocp::PostRefIndex((uint64_t{1} << 22) + 5, prev), 3277061U);

    const uint256 header_hash = Filled(0x03);
    commitment.root = datastore.Root();
    BOOST_CHECK_EQUAL(pocp::PostChallengeIndex(pocp::PostChallenge(header_hash, datastore.Root()), 6), 42U);
    BOOST_CHECK_EQUAL(RawHex(datastore.Digest(header_hash)), "a79bac4db25c8574852ce695e1bfbc053085887bcbc3b6815ae763ab4915f588");

    const std::vector<unsigned char> proof = datastore.Prove(header_hash);
    BOOST_CHECK_EQUAL(proof.size(), 10752U);
    unsigned char proof_hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(proof.data(), proof.size()).Finalize(proof_hash);
    BOOST_CHECK_EQUAL(HexStr(proof_hash), "6678b8f7ef7c4eb1cea7aecc8b548e5b036d3d5c558cc2e819653d74b838eae0");

    uint256 digest;
    BOOST_CHECK(pocp::VerifyPostProof(header_hash, seed, commitment, proof, digest));
    BOOST_CHECK(digest == datastore.Digest(header_hash));
}

BOOST_AUTO_TEST_CASE(verifiable_compute_proof)
{
    pocp::PostCommitment commitment = VectorCommitment();
    commitment.size_log2 = 8;
    commitment.hash_type = pocp::POST_HASH_TYPE_VC;
    const uint256 seed = pocp::PostSeed(Filled(0x21), commitment);
    const pocp::PostDatastore datastore(seed, commitment.size_log2, pocp::POST_HASH_TYPE_VC);
    commitment.root = datastore.Root();

    const uint256 header_hash = Filled(0x22);
    const std::vector<unsigned char> proof = datastore.Prove(header_hash);
    uint256 digest;
    BOOST_REQUIRE(pocp::VerifyPostProof(header_hash, seed, commitment, proof, digest));
    BOOST_CHECK(digest == datastore.Digest(header_hash));
    BOOST_CHECK(proof.size() > 16 * 32 * (1 + commitment.size_log2));
}

BOOST_AUTO_TEST_CASE(proof_verification)
{
    pocp::PostCommitment commitment = VectorCommitment();
    commitment.size_log2 = 8;
    const uint256 seed = pocp::PostSeed(Filled(0x11), commitment);
    const pocp::PostDatastore datastore(seed, commitment.size_log2);
    commitment.root = datastore.Root();

    uint256 digest;
    for (unsigned char i = 0; i < 40; ++i) {
        const uint256 header_hash = Filled(i);
        const std::vector<unsigned char> proof = datastore.Prove(header_hash);
        BOOST_REQUIRE(pocp::VerifyPostProof(header_hash, seed, commitment, proof, digest));
        BOOST_CHECK(digest == datastore.Digest(header_hash));
        // A proof answers the challenges of one header only.
        BOOST_CHECK(!pocp::VerifyPostProof(Filled(i + 100), seed, commitment, proof, digest));
    }

    const uint256 header_hash = Filled(0x77);
    const std::vector<unsigned char> proof = datastore.Prove(header_hash);
    BOOST_REQUIRE(pocp::VerifyPostProof(header_hash, seed, commitment, proof, digest));

    // Every byte of the proof is checked.
    for (size_t i = 0; i < proof.size(); i += 7) {
        std::vector<unsigned char> mutated = proof;
        mutated[i] ^= 0x01;
        BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, commitment, mutated, digest));
    }
    // The encoding has exactly one valid length.
    std::vector<unsigned char> shorter(proof.begin(), proof.end() - 1);
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, commitment, shorter, digest));
    std::vector<unsigned char> longer = proof;
    longer.push_back(0);
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, commitment, longer, digest));
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, commitment, {}, digest));

    // The proof is bound to the datastore seed, root and size.
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, Filled(0x12), commitment, proof, digest));
    pocp::PostCommitment wrong = commitment;
    wrong.root = Filled(0x13);
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, wrong, proof, digest));
    wrong = commitment;
    wrong.size_log2 = 7;
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, wrong, proof, digest));
    wrong.size_log2 = 0;
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, wrong, proof, digest));
    wrong.size_log2 = 200;
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, wrong, proof, digest));

    // A datastore whose entries were not computed as specified is rejected,
    // even though its Merkle tree is internally consistent.
    const pocp::PostDatastore other(pocp::PostSeed(Filled(0x14), commitment), commitment.size_log2);
    pocp::PostCommitment other_commitment = commitment;
    other_commitment.root = other.Root();
    BOOST_CHECK(!pocp::VerifyPostProof(header_hash, seed, other_commitment, other.Prove(header_hash), digest));
}

BOOST_AUTO_TEST_CASE(post_work)
{
    Consensus::Params params = VectorParams();
    const unsigned int bits = params.nPoCPInitialBits[pocp::ALGO_POST];
    arith_uint256 target;
    target.SetCompact(bits);
    const int min_size = params.nPoSTMinSizeLog2;

    BOOST_CHECK(CheckPostWork(ArithToUint256(target), min_size, bits, params));
    BOOST_CHECK(!CheckPostWork(ArithToUint256(target + 1), min_size, bits, params));
    // Each doubling of the datastore doubles the digests that qualify.
    BOOST_CHECK(CheckPostWork(ArithToUint256((target << 1) + 1), min_size + 1, bits, params));
    BOOST_CHECK(!CheckPostWork(ArithToUint256((target << 1) + 2), min_size + 1, bits, params));
    BOOST_CHECK(CheckPostWork(ArithToUint256(target << 5), min_size + 5, bits, params));
    BOOST_CHECK(!CheckPostWork(ArithToUint256(target << 5), min_size + 4, bits, params));

    // Sizes outside the consensus range and targets above the limit never qualify.
    BOOST_CHECK(!CheckPostWork(uint256(), min_size - 1, bits, params));
    BOOST_CHECK(!CheckPostWork(uint256(), params.nPoSTMaxSizeLog2 + 1, bits, params));
    BOOST_CHECK(CheckPostWork(uint256(), params.nPoSTMaxSizeLog2, bits, params));
    BOOST_CHECK(CheckPostWork(uint256(), min_size, UintToArith256(params.postLimit).GetCompact(), params));
    BOOST_CHECK(!CheckPostWork(uint256(), min_size, 0x1f00ffff, params));
    BOOST_CHECK(!CheckPostWork(uint256(), min_size, 0, params));
}

BOOST_AUTO_TEST_CASE(difficulty_vectors)
{
    const Consensus::Params params = VectorParams();
    struct Vector {
        int algo;
        int64_t time_delta;
        int64_t lane_blocks;
        unsigned int bits;
    };
    const Vector vectors[] = {
        {pocp::ALGO_HASHCASH, 0, 0, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 1200, 1, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 0, 1, 0x1d00fd8d},
        {pocp::ALGO_HASHCASH, 0, 72, 0x1c7fff80},
        {pocp::ALGO_HASHCASH, 86400, 0, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 92400, 5, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 940800, 1000, 0x1c1fffe0},
        {pocp::ALGO_HASHCASH, 132345, 100, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 107655, 100, 0x1d00e7e2},
        {pocp::ALGO_HASHCASH, -600, 1, 0x1d00fc56},
        {pocp::ALGO_HASHCASH, 10000000, 3, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 0, 5000, 0x1405e0e2},
        {pocp::ALGO_HASHCASH, 56544000, 50000, 0x1800ffff},
        {pocp::ALGO_HASHCASH, 8401, 7, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 8399, 7, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 25920000, 10, 0x1d00ffff},
        {pocp::ALGO_HASHCASH, 3600, 4000000, 0x01010000},
        {pocp::ALGO_POST, 0, 0, 0x1d03ffff},
        {pocp::ALGO_POST, 1200, 1, 0x1d03ffff},
        {pocp::ALGO_POST, 0, 1, 0x1d03f637},
        {pocp::ALGO_POST, 0, 72, 0x1d01ffff},
        {pocp::ALGO_POST, 86400, 0, 0x1d07fffe},
        {pocp::ALGO_POST, 92400, 5, 0x1d07fffe},
        {pocp::ALGO_POST, 940800, 1000, 0x1c7fffe0},
        {pocp::ALGO_POST, 132345, 100, 0x1d046ab6},
        {pocp::ALGO_POST, 107655, 100, 0x1d039f8d},
        {pocp::ALGO_POST, -600, 1, 0x1d03f15b},
        {pocp::ALGO_POST, 10000000, 3, 0x1e00ffff},
        {pocp::ALGO_POST, 0, 5000, 0x1417839a},
        {pocp::ALGO_POST, 56544000, 50000, 0x1803ffff},
        {pocp::ALGO_POST, 8401, 7, 0x1d03ffff},
        {pocp::ALGO_POST, 8399, 7, 0x1d03ffff},
        {pocp::ALGO_POST, 25920000, 10, 0x1e00ffff},
        {pocp::ALGO_POST, 3600, 4000000, 0x01010000},
    };
    for (const Vector& v : vectors) {
        const uint256& limit = v.algo == pocp::ALGO_POST ? params.postLimit : params.powLimit;
        BOOST_CHECK_MESSAGE(CalculatePoCPBits(params.nPoCPInitialBits[v.algo], limit, v.time_delta, v.lane_blocks, params) == v.bits,
                            strprintf("algo %d time_delta %d lane_blocks %d", v.algo, v.time_delta, v.lane_blocks));
    }
}

BOOST_AUTO_TEST_CASE(pocp_v11_activation)
{
    Consensus::Params params = VectorParams();
    params.BTCEForkHeight = 10;
    params.nPoCPV11ActivationHeight = 20;
    params.nPoCPInitialBits[pocp::ALGO_HASHCASH] = 0x17021673;

    BOOST_CHECK(params.IsPoCPV11Active(20));
    BOOST_CHECK(params.IsPoCPV11Active(21));

    std::unique_ptr<CBlockIndex> before_activation = std::make_unique<CBlockIndex>();
    before_activation->nHeight = 19;
    before_activation->nTime = 99900;
    before_activation->nVersion = pocp::VersionWithAlgo(0x20000000, pocp::ALGO_HASHCASH);
    before_activation->nPostBlocks = 0;

    std::unique_ptr<CBlockIndex> activation = std::make_unique<CBlockIndex>();
    activation->nHeight = 20;
    activation->nTime = 100000;
    activation->nVersion = pocp::VersionWithAlgo(0x20000000, pocp::ALGO_HASHCASH);
    activation->nPostBlocks = 0;
    activation->pprev = before_activation.get();
    activation->nBits = 0x17021673;

    std::unique_ptr<CBlockIndex> parent = std::make_unique<CBlockIndex>();
    parent->nHeight = 21;
    parent->nTime = 100100;
    parent->nVersion = pocp::VersionWithAlgo(0x20000000, pocp::ALGO_HASHCASH);
    parent->nPostBlocks = 0;
    parent->pprev = activation.get();
    parent->nBits = 0x17021673;

    const uint256 activation_hash = uint256S("01");
    activation->phashBlock = &activation_hash;
    const unsigned int first = GetPoCPV11Bits(parent.get(), pocp::ALGO_HASHCASH, 100100, params);
    BOOST_CHECK(first != 0);
    arith_uint256 parent_target;
    parent_target.SetCompact(parent->nBits);
    arith_uint256 target;
    target.SetCompact(first);
    BOOST_CHECK(target <= parent_target * pocp::POCP_V11_TARGET_NUMERATOR / pocp::POCP_V11_TARGET_DENOMINATOR);
    BOOST_CHECK(target >= parent_target * pocp::POCP_V11_TARGET_DENOMINATOR / pocp::POCP_V11_TARGET_NUMERATOR);

    // PoCP v1.1 preserves the PoST lane and gives it a lane-local target.
    const unsigned int post = GetNextWorkRequiredForAlgo(parent.get(), pocp::ALGO_POST, 100100, params);
    BOOST_CHECK(post != 0);
    BOOST_CHECK(post != params.nPoCPInitialBits[pocp::ALGO_POST] || params.nPoCPInitialBits[pocp::ALGO_POST] == 0x17021673);
}

BOOST_AUTO_TEST_CASE(lane_difficulty)
{
    Consensus::Params params = VectorParams();
    params.BTCEForkHeight = 10;
    // Both lanes start at the target of a Bitcoin block, as on the main network.
    params.nPoCPInitialBits[pocp::ALGO_HASHCASH] = 0x17021673;
    params.nPoCPInitialBits[pocp::ALGO_POST] = 0x17021673;
    const unsigned int initial_bits = 0x17021673;
    const int64_t grace = params.nPoCPStallGrace;
    BOOST_CHECK_EQUAL(grace, 7200);
    const auto limit = [&](int algo) { return algo == pocp::ALGO_POST ? params.postLimit : params.powLimit; };

    // Heights 0-10 are before the fork.
    std::vector<std::unique_ptr<CBlockIndex>> chain;
    const auto add = [&](int algo, uint32_t time) {
        auto index = std::make_unique<CBlockIndex>();
        index->nHeight = chain.size();
        index->pprev = chain.empty() ? nullptr : chain.back().get();
        index->nTime = time;
        index->nVersion = pocp::VersionWithAlgo(0x20000000, algo);
        const bool counted = index->nHeight > params.BTCEForkHeight && algo == pocp::ALGO_POST;
        index->nPostBlocks = (index->pprev ? index->pprev->nPostBlocks : 0) + (counted ? 1 : 0);
        index->BuildSkip();
        chain.push_back(std::move(index));
        return chain.back().get();
    };
    for (int i = 0; i <= 10; ++i) add(pocp::ALGO_HASHCASH, 1000 + i * 600);
    const CBlockIndex* fork_block = chain.back().get();
    const int64_t fork_time = fork_block->GetBlockTime();

    for (int algo : {pocp::ALGO_HASHCASH, pocp::ALGO_POST}) {
        // Up to the grace period after the fork block, the first block of a
        // lane needs the initial target.
        for (int64_t gap : {int64_t{-500}, int64_t{0}, int64_t{1}, grace}) {
            BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, algo, fork_time + gap, params), initial_bits);
        }
        // After that the target follows the block's own time, doubling for
        // every half-life, until it reaches the lane's limit.
        BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, algo, fork_time + grace + 3600, params),
                          CalculatePoCPBits(initial_bits, limit(algo), 3600, 0, params));
        arith_uint256 initial_target, previous;
        initial_target.SetCompact(initial_bits);
        previous = initial_target;
        for (int days = 1; days <= 60; ++days) {
            const unsigned int bits = GetNextWorkRequiredForAlgo(fork_block, algo, fork_time + grace + days * 86400, params);
            arith_uint256 target;
            target.SetCompact(bits);
            const arith_uint256 doubled = initial_target << days;
            if (doubled <= UintToArith256(limit(algo))) {
                BOOST_CHECK_EQUAL(bits, doubled.GetCompact());
                BOOST_CHECK(target > previous);
            } else {
                BOOST_CHECK_EQUAL(bits, UintToArith256(limit(algo)).GetCompact());
            }
            previous = target;
        }
        BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, algo, fork_time + grace + 60 * 86400, params), UintToArith256(limit(algo)).GetCompact());
    }
    // The hashcash limit is reached after 47 days, the PoST limit after 55.
    BOOST_CHECK(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, fork_time + grace + 46 * 86400, params) != UintToArith256(params.powLimit).GetCompact());
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, fork_time + grace + 47 * 86400, params), UintToArith256(params.powLimit).GetCompact());
    BOOST_CHECK(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_POST, fork_time + grace + 54 * 86400, params) != UintToArith256(params.postLimit).GetCompact());
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_POST, fork_time + grace + 55 * 86400, params), UintToArith256(params.postLimit).GetCompact());

    // The header's own lane and time select the target.
    CBlockHeader header;
    header.nTime = fork_time + grace + 3 * 86400;
    header.nVersion = 0x20000100;
    BOOST_CHECK_EQUAL(GetNextWorkRequired(fork_block, &header, params), CalculatePoCPBits(initial_bits, params.postLimit, 3 * 86400, 0, params));
    header.nVersion = 0x20000000;
    BOOST_CHECK_EQUAL(GetNextWorkRequired(fork_block, &header, params), CalculatePoCPBits(initial_bits, params.powLimit, 3 * 86400, 0, params));
    header.nTime = fork_time + 600;
    BOOST_CHECK_EQUAL(GetNextWorkRequired(fork_block, &header, params), initial_bits);

    // Targets hold up to the grace period after the parent, or only for the
    // block time they were computed for once that has passed.
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, fork_time + 600, params), fork_time + grace);
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, fork_time + grace, params), fork_time + grace);
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, fork_time + grace + 1, params), fork_time + grace + 1);

    // The first block comes two weeks after the fork block. Above it the
    // lanes alternate, 600 seconds apart.
    const uint32_t first_time = fork_time + 14 * 86400;
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, first_time + grace, params), 0x1900859cU);
    const CBlockIndex* first_block = add(pocp::ALGO_HASHCASH, first_time);

    // Vectors of the specification, computed by test_framework/pocp.py:
    // parent, time of parent and of the block after the fork block, lane, nBits.
    struct Vector {
        const CBlockIndex* parent;
        int64_t block_time;
        int algo;
        unsigned int bits;
    };
    const Vector vectors[] = {
        {fork_block, 600, pocp::ALGO_HASHCASH, 0x17021673},
        {fork_block, 7200, pocp::ALGO_HASHCASH, 0x17021673},
        {fork_block, 10800, pocp::ALGO_HASHCASH, 0x17022625},
        {fork_block, 93600, pocp::ALGO_HASHCASH, 0x17042ce6},
        {fork_block, 1216800, pocp::ALGO_HASHCASH, 0x1900859c},
        {fork_block, 4067200, pocp::ALGO_HASHCASH, 0x1d00ffff},
        {fork_block, 10800, pocp::ALGO_POST, 0x17022625},
        {fork_block, 4067200, pocp::ALGO_POST, 0x1d010985},
        {fork_block, 4759200, pocp::ALGO_POST, 0x1e00ffff},
        {first_block, 1210200, pocp::ALGO_HASHCASH, 0x19008455},
        {first_block, 1216800, pocp::ALGO_HASHCASH, 0x19008455},
        {first_block, 1220400, pocp::ALGO_HASHCASH, 0x19008837},
        {first_block, 1210200, pocp::ALGO_POST, 0x1900859c},
    };
    for (const Vector& v : vectors) {
        BOOST_CHECK_MESSAGE(GetNextWorkRequiredForAlgo(v.parent, v.algo, fork_time + v.block_time, params) == v.bits,
                            strprintf("lane %d block time %d: %08x, expected %08x", v.algo, v.block_time, GetNextWorkRequiredForAlgo(v.parent, v.algo, fork_time + v.block_time, params), v.bits));
    }

    for (int i = 1; i <= 40; ++i) {
        const CBlockIndex* tip = add(i % 2 ? pocp::ALGO_POST : pocp::ALGO_HASHCASH, first_time + i * 600);
        const int64_t lane_blocks[2] = {1 + i / 2, (i + 1) / 2};
        BOOST_CHECK_EQUAL(tip->nPostBlocks, lane_blocks[pocp::ALGO_POST]);
        const int64_t time_delta = tip->GetBlockTime() - fork_time;
        for (int algo : {pocp::ALGO_HASHCASH, pocp::ALGO_POST}) {
            // A block within the grace period is scheduled by its parent's time,
            for (int64_t gap : {int64_t{-3000}, int64_t{0}, int64_t{600}, grace}) {
                BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(tip, algo, tip->GetBlockTime() + gap, params),
                                  CalculatePoCPBits(initial_bits, limit(algo), time_delta, lane_blocks[algo], params));
            }
            // and a later one by its own.
            BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(tip, algo, tip->GetBlockTime() + grace + 5000, params),
                              CalculatePoCPBits(initial_bits, limit(algo), time_delta + 5000, lane_blocks[algo], params));
        }
    }
    // The stall made both lanes about 2^14 times easier.
    {
        arith_uint256 initial_target, target;
        initial_target.SetCompact(initial_bits);
        target.SetCompact(GetNextWorkRequiredForAlgo(chain.back().get(), pocp::ALGO_POST, chain.back()->GetBlockTime(), params));
        BOOST_CHECK(target > (initial_target << 13) && target < (initial_target << 15));
    }

    // A lane that stops producing blocks gets easier while the other carries
    // the chain; the active lane is unaffected by the idle one.
    const CBlockIndex* before = chain.back().get();
    const unsigned int post_before = GetNextWorkRequiredForAlgo(before, pocp::ALGO_POST, before->GetBlockTime(), params);
    const unsigned int hashcash_before = GetNextWorkRequiredForAlgo(before, pocp::ALGO_HASHCASH, before->GetBlockTime(), params);
    const uint32_t start = before->nTime;
    for (int i = 1; i <= 144; ++i) add(pocp::ALGO_HASHCASH, start + i * 1200);
    const CBlockIndex* after = chain.back().get();
    arith_uint256 target_before, target_after;
    target_before.SetCompact(post_before);
    target_after.SetCompact(GetNextWorkRequiredForAlgo(after, pocp::ALGO_POST, after->GetBlockTime(), params));
    // 144 * 1200 seconds without a PoST block is two half-lives.
    BOOST_CHECK(target_after * 10 > target_before * 39 && target_after * 10 < target_before * 41);
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(after, pocp::ALGO_HASHCASH, after->GetBlockTime(), params), hashcash_before);

    // Chains that do not retarget keep the initial targets.
    params.fPoCPNoRetargeting = true;
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(after, pocp::ALGO_POST, after->GetBlockTime() + 30 * 86400, params), initial_bits);
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(after, pocp::ALGO_HASHCASH, after->GetBlockTime() + 30 * 86400, params), initial_bits);
}
BOOST_AUTO_TEST_CASE(time_window)
{
    // From the time-window height on, the schedule sees the start of the
    // ten-minute window a block time falls in, so one nBits holds for the
    // whole window and mining hardware may advance nTime within it.
    Consensus::Params params = VectorParams();
    params.BTCEForkHeight = 10;
    params.nPoCPInitialBits[pocp::ALGO_HASHCASH] = 0x17021673;
    params.nPoCPInitialBits[pocp::ALGO_POST] = 0x17021673;
    const unsigned int initial_bits = 0x17021673;
    const int64_t grace = params.nPoCPStallGrace;
    const int64_t window = params.nPoCPTimeWindow;
    BOOST_CHECK_EQUAL(window, 600);

    std::vector<std::unique_ptr<CBlockIndex>> chain;
    for (int i = 0; i <= 10; ++i) {
        auto index = std::make_unique<CBlockIndex>();
        index->nHeight = i;
        index->pprev = chain.empty() ? nullptr : chain.back().get();
        // 7000 is not a multiple of the window, so windows and block times differ.
        index->nTime = 1000 + i * 600;
        index->nVersion = 0x20000000;
        index->BuildSkip();
        chain.push_back(std::move(index));
    }
    const CBlockIndex* fork_block = chain.back().get();
    const int64_t fork_time = fork_block->GetBlockTime();
    BOOST_CHECK_EQUAL(fork_time % window, 400);
    const int64_t late = fork_time + grace + 3600; // 17800, in the window 17400..17999
    const int64_t late_start = late - late % window;
    BOOST_CHECK_EQUAL(late_start, 17400);

    // Not active: every second has its own target.
    params.nPoCPTimeWindowHeight = 12;
    BOOST_CHECK(!params.IsPoCPTimeWindowActive(11));
    BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, late, params),
                      CalculatePoCPBits(initial_bits, params.powLimit, 3600, 0, params));
    BOOST_CHECK(GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, late, params) !=
                GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, late + 1, params));
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, late, params), late);
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, fork_time + 600, params), fork_time + grace);

    // Active: the window's start sets the target for all of the window.
    params.nPoCPTimeWindowHeight = 11;
    BOOST_CHECK(params.IsPoCPTimeWindowActive(11));
    for (int algo : {pocp::ALGO_HASHCASH, pocp::ALGO_POST}) {
        const uint256& limit = algo == pocp::ALGO_POST ? params.postLimit : params.powLimit;
        // Within the grace period the parent's time still schedules the block.
        for (int64_t gap : {int64_t{0}, int64_t{1}, int64_t{600}, grace, grace + (window - 1 - (fork_time + grace) % window)}) {
            BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, algo, fork_time + gap, params), initial_bits);
        }
        const unsigned int windowed = CalculatePoCPBits(initial_bits, limit, late_start - grace - fork_time, 0, params);
        BOOST_CHECK(windowed != CalculatePoCPBits(initial_bits, limit, 3600, 0, params));
        for (int64_t t : {late_start, late, late_start + window - 1}) {
            BOOST_CHECK_EQUAL(GetNextWorkRequiredForAlgo(fork_block, algo, t, params), windowed);
        }
        BOOST_CHECK(GetNextWorkRequiredForAlgo(fork_block, algo, late_start - 1, params) != windowed);
        BOOST_CHECK(GetNextWorkRequiredForAlgo(fork_block, algo, late_start + window, params) != windowed);
    }
    // The bits hold to the end of the window, also for the grace period's.
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, late, params), late_start + window - 1);
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, late_start, params), late_start + window - 1);
    const int64_t grace_end = fork_time + grace;
    BOOST_CHECK_EQUAL(GetPoCPBitsMaxTime(fork_block, fork_time + 600, params), grace_end - grace_end % window + window - 1);

    // The header's time selects the window.
    CBlockHeader header;
    header.nVersion = 0x20000000;
    header.nTime = late_start + window - 1;
    BOOST_CHECK_EQUAL(GetNextWorkRequired(fork_block, &header, params), GetNextWorkRequiredForAlgo(fork_block, pocp::ALGO_HASHCASH, late_start, params));
}

BOOST_AUTO_TEST_CASE(miner_update_time)
{
    // A block template that waits follows the clock in nTime and in nBits,
    // also on a network without the test networks' difficulty exception.
    Consensus::Params params = VectorParams();
    params.BTCEForkHeight = 10;
    params.fPowAllowMinDifficultyBlocks = false;
    params.nPoCPInitialBits[pocp::ALGO_HASHCASH] = 0x17021673;
    std::vector<std::unique_ptr<CBlockIndex>> chain;
    for (int i = 0; i <= 10; ++i) {
        auto index = std::make_unique<CBlockIndex>();
        index->nHeight = i;
        index->pprev = chain.empty() ? nullptr : chain.back().get();
        index->nTime = 1000 + i * 600;
        index->BuildSkip();
        chain.push_back(std::move(index));
    }
    const CBlockIndex* fork_block = chain.back().get();
    const int64_t fork_time = fork_block->GetBlockTime();

    CBlockHeader header;
    header.nVersion = 0x20000000;
    SetMockTime(fork_time + 600);
    UpdateTime(&header, params, fork_block);
    BOOST_CHECK_EQUAL(header.nTime, fork_time + 600);
    BOOST_CHECK_EQUAL(header.nBits, 0x17021673U);
    SetMockTime(fork_time + 93600);
    UpdateTime(&header, params, fork_block);
    BOOST_CHECK_EQUAL(header.nTime, fork_time + 93600);
    BOOST_CHECK_EQUAL(header.nBits, 0x17042ce6U);
    SetMockTime(0);
}

BOOST_AUTO_TEST_CASE(chain_work)
{
    // A PoST block counts the work recorded in nWorkBits, not its own target.
    CBlockIndex index;
    index.nBits = 0x1d03ffff;
    const arith_uint256 own = GetBlockProof(index);
    index.nWorkBits = 0x1c7fff80;
    CBlockIndex hashcash;
    hashcash.nBits = 0x1c7fff80;
    BOOST_CHECK(GetBlockProof(index) == GetBlockProof(hashcash));
    BOOST_CHECK(GetBlockProof(index) != own);
}

BOOST_AUTO_TEST_CASE(seed_height)
{
    const Consensus::Params params = VectorParams();
    const int fork = params.BTCEForkHeight;
    // The first epoch is seeded by the fork block; later ones by a block
    // nPoSTSeedLag before the epoch starts.
    BOOST_CHECK_EQUAL(GetPostSeedHeight(fork + 1, params), fork);
    BOOST_CHECK_EQUAL(GetPostSeedHeight(fork + 2016, params), fork);
    BOOST_CHECK_EQUAL(GetPostSeedHeight(fork + 2017, params), fork + 2016 - 144);
    BOOST_CHECK_EQUAL(GetPostSeedHeight(fork + 4032, params), fork + 2016 - 144);
    BOOST_CHECK_EQUAL(GetPostSeedHeight(fork + 4033, params), fork + 4032 - 144);
    BOOST_CHECK_EQUAL(GetPostSeedHeight(996731, params), 996087);
    for (int height = fork + 1; height < fork + 3 * 2016; height += 97) {
        BOOST_CHECK(GetPostSeedHeight(height, params) < height);
        BOOST_CHECK(GetPostSeedHeight(height, params) >= fork);
    }
}

BOOST_AUTO_TEST_CASE(mainnet_parameters)
{
    const auto chain = CreateChainParams(gArgs, CBaseChainParams::MAIN);
    const Consensus::Params& params = chain->GetConsensus();

    // The fork block comes from the launch parameters. Its header hashes to
    // the pinned value and satisfies its own target.
    const std::vector<unsigned char> raw = ParseHex(btce_launch::FORK_HEADER_HEX);
    BOOST_REQUIRE_EQUAL(raw.size(), 80U);
    CBlockHeader fork_block;
    CDataStream(raw, SER_NETWORK, PROTOCOL_VERSION) >> fork_block;
    const int fork = btce_launch::FORK_HEIGHT;
    BOOST_CHECK_EQUAL(params.BTCEForkHeight, fork);
    BOOST_CHECK(fork_block.GetHash() == params.BTCEForkBlockHash);
    BOOST_CHECK(CheckProofOfWork(fork_block.GetHash(), fork_block.nBits, params));
    BOOST_CHECK(chain->Checkpoints().mapCheckpoints.at(fork) == params.BTCEForkBlockHash);
    // It is not older than the block whose ancestors are assumed valid.
    BOOST_CHECK(fork > 966143);
    BOOST_CHECK(!params.IsPoCPActive(fork));
    BOOST_CHECK(params.IsPoCPActive(fork + 1));
    BOOST_CHECK_EQUAL(params.nPoCPV11ActivationHeight, 979225);
    BOOST_CHECK(!params.IsPoCPV11Active(fork));
    BOOST_CHECK(!params.IsPoCPV11Active(fork + 4));
    BOOST_CHECK(params.IsPoCPV11Active(fork + 5));
    // One nBits per ten-minute window of block times from block 979224 on;
    // the three blocks mined before it keep the exact rule.
    BOOST_CHECK_EQUAL(params.nPoCPTimeWindowHeight, 979224);
    BOOST_CHECK_EQUAL(params.nPoCPTimeWindow, params.nPowTargetSpacing);
    BOOST_CHECK(!params.IsPoCPTimeWindowActive(fork + 3));
    BOOST_CHECK(params.IsPoCPTimeWindowActive(fork + 4));

    // Both lanes start at the fork block's difficulty.
    BOOST_CHECK_EQUAL(params.nPoCPInitialBits[pocp::ALGO_HASHCASH], fork_block.nBits);
    BOOST_CHECK_EQUAL(params.nPoCPInitialBits[pocp::ALGO_POST], fork_block.nBits);
    arith_uint256 target;
    target.SetCompact(fork_block.nBits);
    BOOST_CHECK(target <= UintToArith256(params.powLimit));
    BOOST_CHECK(target <= UintToArith256(params.postLimit));
    BOOST_CHECK(UintToArith256(params.powLimit).bits() <= 239);
    BOOST_CHECK(UintToArith256(params.postLimit).bits() <= 239);
    BOOST_CHECK_EQUAL(params.nPoCPLaneSpacing, 2 * params.nPowTargetSpacing);
    BOOST_CHECK(params.nPoSTSeedLag < params.nPoSTEpochLength);
    BOOST_CHECK(params.nPoSTMinSizeLog2 >= 1 && params.nPoSTMaxSizeLog2 <= pocp::POST_SIZE_LOG2_BOUND);

    // The creator share is five percent, paid to the launch script.
    BOOST_CHECK(params.BTCECreatorScript == ParseHex(btce_launch::CREATOR_SCRIPT_HEX));
    BOOST_CHECK_EQUAL(params.nBTCECreatorSharePercent, 5);
    if (btce_launch::FINAL) BOOST_CHECK(!params.BTCECreatorScript.empty());

    // Taproot protects outputs inherited from Bitcoin.
    BOOST_CHECK_EQUAL(params.vDeployments[Consensus::DEPLOYMENT_TAPROOT].nStartTime, Consensus::BIP9Deployment::ALWAYS_ACTIVE);
    BOOST_CHECK(!params.TaprootException.IsNull());

    // Network identity differs from Bitcoin's; block files and key
    // encodings do not.
    BOOST_CHECK_EQUAL(HexStr(chain->MessageStart()), "b184dffc");
    BOOST_CHECK_EQUAL(HexStr(chain->DiskMagic()), "f9beb4d9");
    BOOST_CHECK_EQUAL(chain->GetDefaultPort(), 8633);
    BOOST_CHECK_EQUAL(chain->Bech32HRP(), "btce");
    BOOST_CHECK(chain->Base58Prefix(CChainParams::PUBKEY_ADDRESS) == std::vector<unsigned char>{33});
    BOOST_CHECK(chain->Base58Prefix(CChainParams::SCRIPT_ADDRESS) == std::vector<unsigned char>{92});
    BOOST_CHECK(chain->Base58Prefix(CChainParams::SECRET_KEY) == std::vector<unsigned char>{128});
    BOOST_CHECK(chain->FixedSeeds().empty());
    // Bitcoin's seeds are used to find the shared history, never as seeds of
    // this network.
    BOOST_CHECK(!chain->BitcoinHistorySeeds().empty());
    for (const std::string& seed : chain->DNSSeeds()) {
        BOOST_CHECK(std::count(chain->BitcoinHistorySeeds().begin(), chain->BitcoinHistorySeeds().end(), seed) == 0);
    }

    // Other chains keep one magic for the network and for files, and
    // regtest has no fork unless one is requested.
    const auto regtest = CreateChainParams(gArgs, CBaseChainParams::REGTEST);
    BOOST_CHECK_EQUAL(HexStr(regtest->DiskMagic()), HexStr(regtest->MessageStart()));
    BOOST_CHECK(!regtest->GetConsensus().IsPoCPActive(1000000));
    BOOST_CHECK(regtest->GetConsensus().BTCECreatorScript.empty());
}

BOOST_AUTO_TEST_SUITE_END()
