// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pocp.h>

#include <hash.h>

#include <algorithm>
#include <cassert>
#include <cstring>

namespace pocp {

namespace {

const CHashWriter HASHER_SEED = TaggedHash("BTCE/PoST/seed");
const CHashWriter HASHER_ENTRY = TaggedHash("BTCE/PoST/entry");
const CHashWriter HASHER_NODE = TaggedHash("BTCE/PoST/node");
const CHashWriter HASHER_CHALLENGE = TaggedHash("BTCE/PoST/challenge");
const CHashWriter HASHER_MIX = TaggedHash("BTCE/PoST/mix");

const unsigned char COMMITMENT_MAGIC[4] = {'P', 'o', 'S', 'T'};
constexpr size_t COMMITMENT_PAYLOAD_SIZE{4 + 1 + 1 + 32 + 32};
constexpr size_t COMMITMENT_SCRIPT_SIZE{2 + COMMITMENT_PAYLOAD_SIZE};

uint256 RootFromPath(uint256 node, uint64_t index, const unsigned char* path, int size_log2)
{
    for (int level = 0; level < size_log2; ++level) {
        uint256 sibling;
        std::memcpy(sibling.begin(), path + 32 * level, 32);
        node = ((index >> level) & 1) ? PostNode(sibling, node) : PostNode(node, sibling);
    }
    return node;
}

/** Sequential reader for the fixed-layout proof. */
class ProofReader
{
    const std::vector<unsigned char>& m_proof;
    const int m_size_log2;
    size_t m_pos{0};

public:
    ProofReader(const std::vector<unsigned char>& proof, int size_log2) : m_proof(proof), m_size_log2(size_log2) {}

    /** Read one opening and check it against the root. */
    bool Opening(uint64_t index, const uint256& root, uint256& entry)
    {
        const size_t size = 32 * (1 + static_cast<size_t>(m_size_log2));
        if (m_proof.size() - m_pos < size) return false;
        std::memcpy(entry.begin(), m_proof.data() + m_pos, 32);
        const uint256 computed = RootFromPath(entry, index, m_proof.data() + m_pos + 32, m_size_log2);
        m_pos += size;
        return computed == root;
    }

    bool Done() const { return m_pos == m_proof.size(); }
};

} // namespace

CScript PostCommitmentScript(const PostCommitment& commitment)
{
    std::vector<unsigned char> payload(COMMITMENT_MAGIC, COMMITMENT_MAGIC + 4);
    payload.push_back(commitment.hash_type);
    payload.push_back(commitment.size_log2);
    payload.insert(payload.end(), commitment.key.begin(), commitment.key.end());
    payload.insert(payload.end(), commitment.root.begin(), commitment.root.end());
    assert(payload.size() == COMMITMENT_PAYLOAD_SIZE);
    return CScript() << OP_RETURN << payload;
}

bool ParsePostCommitment(const CScript& script, PostCommitment& commitment)
{
    if (script.size() != COMMITMENT_SCRIPT_SIZE || script[0] != OP_RETURN || script[1] != COMMITMENT_PAYLOAD_SIZE) return false;
    if (!std::equal(COMMITMENT_MAGIC, COMMITMENT_MAGIC + 4, script.begin() + 2)) return false;
    commitment.hash_type = script[6];
    commitment.size_log2 = script[7];
    std::copy(script.begin() + 8, script.begin() + 40, commitment.key.begin());
    std::copy(script.begin() + 40, script.begin() + 72, commitment.root.begin());
    return true;
}

bool FindPostCommitment(const CTransaction& coinbase, PostCommitment& commitment)
{
    for (size_t i = coinbase.vout.size(); i > 0; --i) {
        if (ParsePostCommitment(coinbase.vout[i - 1].scriptPubKey, commitment)) return true;
    }
    return false;
}

uint256 PostSeed(const uint256& epoch_seed, const PostCommitment& commitment)
{
    return (CHashWriter(HASHER_SEED) << epoch_seed << commitment.key << commitment.hash_type << commitment.size_log2).GetSHA256();
}

uint256 PostEntry(const uint256& seed, uint64_t index, const uint256& prev, const uint256& ref)
{
    return (CHashWriter(HASHER_ENTRY) << seed << index << prev << ref).GetSHA256();
}

uint64_t PostRefIndex(uint64_t index, const uint256& prev)
{
    assert(index >= 1);
    const uint64_t lower = index > POST_WINDOW ? index - POST_WINDOW : 0;
    return lower + prev.GetUint64(0) % (index - lower);
}

uint256 PostNode(const uint256& left, const uint256& right)
{
    return (CHashWriter(HASHER_NODE) << left << right).GetSHA256();
}

uint256 PostChallenge(const uint256& header_hash, const uint256& root)
{
    return (CHashWriter(HASHER_CHALLENGE) << header_hash << root).GetSHA256();
}

uint64_t PostChallengeIndex(const uint256& digest, int size_log2)
{
    return digest.GetUint64(0) & ((uint64_t{1} << size_log2) - 1);
}

uint256 PostMix(const uint256& digest, const uint256& entry)
{
    return (CHashWriter(HASHER_MIX) << digest << entry).GetSHA256();
}

bool VerifyPostProof(const uint256& header_hash, const uint256& seed, const PostCommitment& commitment, const std::vector<unsigned char>& proof, uint256& digest)
{
    const int size_log2 = commitment.size_log2;
    if (size_log2 < 1 || size_log2 > POST_SIZE_LOG2_BOUND) return false;
    if (commitment.hash_type != POST_HASH_TYPE_SHA256 && commitment.hash_type != POST_HASH_TYPE_VC) return false;
    const unsigned int challenges = commitment.hash_type == POST_HASH_TYPE_VC ? POST_VC_CHALLENGES : POST_CHALLENGES;

    ProofReader reader(proof, size_log2);
    digest = PostChallenge(header_hash, commitment.root);
    for (unsigned int j = 0; j < challenges; ++j) {
        const uint64_t index = PostChallengeIndex(digest, size_log2);
        uint256 entry;
        if (!reader.Opening(index, commitment.root, entry)) return false;

        // The opened entry must be the one the datastore definition produces.
        uint256 prev, ref;
        if (index > 0) {
            if (!reader.Opening(index - 1, commitment.root, prev)) return false;
            if (!reader.Opening(PostRefIndex(index, prev), commitment.root, ref)) return false;
        }
        if (entry != PostEntry(seed, index, prev, ref)) return false;

        digest = PostMix(digest, entry);
    }
    return reader.Done();
}

PostDatastore::PostDatastore(const uint256& seed, int size_log2, uint8_t hash_type) : m_seed(seed), m_size_log2(size_log2), m_hash_type(hash_type)
{
    assert(size_log2 >= 1 && size_log2 <= POST_SIZE_LOG2_BOUND);
    assert(hash_type == POST_HASH_TYPE_SHA256 || hash_type == POST_HASH_TYPE_VC);
    const uint64_t size = uint64_t{1} << size_log2;

    m_levels.resize(size_log2 + 1);
    std::vector<uint256>& entries = m_levels[0];
    entries.resize(size);
    entries[0] = PostEntry(seed, 0, uint256(), uint256());
    for (uint64_t i = 1; i < size; ++i) {
        entries[i] = PostEntry(seed, i, entries[i - 1], entries[PostRefIndex(i, entries[i - 1])]);
    }

    for (int level = 1; level <= size_log2; ++level) {
        const std::vector<uint256>& below = m_levels[level - 1];
        std::vector<uint256>& nodes = m_levels[level];
        nodes.resize(below.size() / 2);
        for (size_t i = 0; i < nodes.size(); ++i) {
            nodes[i] = PostNode(below[2 * i], below[2 * i + 1]);
        }
    }
}

uint256 PostDatastore::Digest(const uint256& header_hash) const
{
    uint256 digest = PostChallenge(header_hash, Root());
    const unsigned int challenges = m_hash_type == POST_HASH_TYPE_VC ? POST_VC_CHALLENGES : POST_CHALLENGES;
    for (unsigned int j = 0; j < challenges; ++j) {
        digest = PostMix(digest, Entry(PostChallengeIndex(digest, m_size_log2)));
    }
    return digest;
}

void PostDatastore::AppendOpening(std::vector<unsigned char>& proof, uint64_t index) const
{
    proof.insert(proof.end(), Entry(index).begin(), Entry(index).end());
    for (int level = 0; level < m_size_log2; ++level) {
        const uint256& sibling = m_levels[level][(index >> level) ^ 1];
        proof.insert(proof.end(), sibling.begin(), sibling.end());
    }
}

std::vector<unsigned char> PostDatastore::Prove(const uint256& header_hash) const
{
    std::vector<unsigned char> proof;
    uint256 digest = PostChallenge(header_hash, Root());
    const unsigned int challenges = m_hash_type == POST_HASH_TYPE_VC ? POST_VC_CHALLENGES : POST_CHALLENGES;
    for (unsigned int j = 0; j < challenges; ++j) {
        const uint64_t index = PostChallengeIndex(digest, m_size_log2);
        AppendOpening(proof, index);
        if (index > 0) {
            AppendOpening(proof, index - 1);
            AppendOpening(proof, PostRefIndex(index, Entry(index - 1)));
        }
        digest = PostMix(digest, Entry(index));
    }
    return proof;
}

} // namespace pocp
