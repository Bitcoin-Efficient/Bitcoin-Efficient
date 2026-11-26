// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/slhdsa.h>

#include <crypto/common.h>
#include <crypto/hmac_sha512.h>
#include <crypto/sha256.h>
#include <crypto/sha512.h>

#include <stdint.h>
#include <string.h>

#include <vector>

// The names below follow FIPS 205, whose algorithms are referred to by number.

namespace slhdsa {
namespace {

constexpr unsigned int D = 8;        //!< Layers of the hypertree
constexpr unsigned int HP = 8;       //!< Height of each of its trees (h' = h / d, h = 64)
constexpr unsigned int A = 14;       //!< Height of a FORS tree
constexpr unsigned int K = 22;       //!< Number of FORS trees
constexpr unsigned int W = 16;       //!< Winternitz parameter (lg_w = 4)
constexpr unsigned int LEN1 = 64;    //!< Base-w digits of a message
constexpr unsigned int LEN2 = 3;     //!< Base-w digits of its checksum
constexpr unsigned int LEN = LEN1 + LEN2;
constexpr size_t MD_SIZE = 39;       //!< ceil(k * a / 8)
constexpr size_t TREE_INDEX_SIZE = 7; //!< ceil((h - h') / 8)
constexpr size_t DIGEST_SIZE = MD_SIZE + TREE_INDEX_SIZE + 1; //!< m = 47

constexpr size_t FORS_SIGNATURE_SIZE = K * (A + 1) * N;
constexpr size_t XMSS_SIGNATURE_SIZE = (LEN + HP) * N;
static_assert(SIGNATURE_SIZE == N + FORS_SIGNATURE_SIZE + D * XMSS_SIGNATURE_SIZE, "signature size");

enum AddressType : uint32_t {
    WOTS_HASH = 0,
    WOTS_PK = 1,
    TREE = 2,
    FORS_TREE = 3,
    FORS_ROOTS = 4,
    WOTS_PRF = 5,
    FORS_PRF = 6,
};

/** The address (ADRS) that makes every hash call of a key pair distinct. */
struct Address {
    unsigned char bytes[32] = {0};

    void SetLayer(uint32_t layer) { WriteBE32(bytes, layer); }
    void SetTree(uint64_t tree) { WriteBE32(bytes + 4, 0); WriteBE64(bytes + 8, tree); }
    void SetTypeAndClear(uint32_t type) { WriteBE32(bytes + 16, type); memset(bytes + 20, 0, 12); }
    void SetKeyPair(uint32_t key_pair) { WriteBE32(bytes + 20, key_pair); }
    uint32_t KeyPair() const { return ReadBE32(bytes + 20); }
    void SetChain(uint32_t chain) { WriteBE32(bytes + 24, chain); }
    void SetTreeHeight(uint32_t height) { WriteBE32(bytes + 24, height); }
    void SetHash(uint32_t hash) { WriteBE32(bytes + 28, hash); }
    void SetTreeIndex(uint32_t index) { WriteBE32(bytes + 28, index); }

    /** The 22-byte form used with SHA-2 (ADRSc). */
    void Compress(unsigned char out[22]) const
    {
        out[0] = bytes[3];
        memcpy(out + 1, bytes + 8, 8);
        out[9] = bytes[19];
        memcpy(out + 10, bytes + 20, 12);
    }
};

/** The tweakable hash functions of one key pair (section 11.2.2, category 5). */
class Hasher
{
    CSHA256 m_sha256; //!< State after PK.seed and 32 zero bytes
    CSHA512 m_sha512; //!< State after PK.seed and 96 zero bytes
    const unsigned char* const m_sk_seed;

public:
    Hasher(const unsigned char* pk_seed, const unsigned char* sk_seed) : m_sk_seed(sk_seed)
    {
        static const unsigned char ZERO[128 - N] = {0};
        m_sha256.Write(pk_seed, N).Write(ZERO, 64 - N);
        m_sha512.Write(pk_seed, N).Write(ZERO, 128 - N);
    }

    /** F: one value of N bytes to one. in and out may be the same. */
    void F(const Address& address, const unsigned char* in, unsigned char* out) const
    {
        unsigned char compressed[22];
        address.Compress(compressed);
        CSHA256 hasher = m_sha256;
        hasher.Write(compressed, sizeof(compressed)).Write(in, N).Finalize(out);
    }

    /** PRF: a secret value of the key pair. */
    void PRF(const Address& address, unsigned char* out) const { F(address, m_sk_seed, out); }

    /** H and T_l: several values of N bytes to one. out may be within in. */
    void T(const Address& address, const unsigned char* in, size_t size, unsigned char* out) const
    {
        unsigned char compressed[22];
        address.Compress(compressed);
        unsigned char hash[CSHA512::OUTPUT_SIZE];
        CSHA512 hasher = m_sha512;
        hasher.Write(compressed, sizeof(compressed)).Write(in, size).Finalize(hash);
        memcpy(out, hash, N);
    }

    /** Algorithm 5 (chain): apply F s times, starting at step i. */
    void Chain(const unsigned char* in, unsigned int i, unsigned int s, Address& address, unsigned char* out) const
    {
        if (out != in) memcpy(out, in, N);
        for (unsigned int j = i; j < i + s; ++j) {
            address.SetHash(j);
            F(address, out, out);
        }
    }

    /** The base-w digits of a message and of its checksum (algorithm 7, lines 1 to 7). */
    static void WotsDigits(const unsigned char* message, unsigned int digits[LEN])
    {
        unsigned int checksum = 0;
        for (unsigned int i = 0; i < N; ++i) {
            digits[2 * i] = message[i] >> 4;
            digits[2 * i + 1] = message[i] & 15;
            checksum += (W - 1 - digits[2 * i]) + (W - 1 - digits[2 * i + 1]);
        }
        digits[LEN1] = (checksum >> 8) & 15;
        digits[LEN1 + 1] = (checksum >> 4) & 15;
        digits[LEN1 + 2] = checksum & 15;
    }

    /** Algorithm 6 (wots_pkGen). address has type WOTS_HASH and its key pair set. */
    void WotsPublicKey(const Address& address, unsigned char* out) const
    {
        Address secret_address = address;
        secret_address.SetTypeAndClear(WOTS_PRF);
        secret_address.SetKeyPair(address.KeyPair());
        Address chain_address = address;
        unsigned char ends[LEN * N];
        for (unsigned int i = 0; i < LEN; ++i) {
            secret_address.SetChain(i);
            PRF(secret_address, ends + i * N);
            chain_address.SetChain(i);
            Chain(ends + i * N, 0, W - 1, chain_address, ends + i * N);
        }
        Compress(address, ends, out);
    }

    /** Algorithm 7 (wots_sign). */
    void WotsSign(const unsigned char* message, const Address& address, unsigned char* signature) const
    {
        unsigned int digits[LEN];
        WotsDigits(message, digits);
        Address secret_address = address;
        secret_address.SetTypeAndClear(WOTS_PRF);
        secret_address.SetKeyPair(address.KeyPair());
        Address chain_address = address;
        for (unsigned int i = 0; i < LEN; ++i) {
            secret_address.SetChain(i);
            PRF(secret_address, signature + i * N);
            chain_address.SetChain(i);
            Chain(signature + i * N, 0, digits[i], chain_address, signature + i * N);
        }
    }

    /** Algorithm 8 (wots_pkFromSig). */
    void WotsPublicKeyFromSignature(const unsigned char* signature, const unsigned char* message, const Address& address, unsigned char* out) const
    {
        unsigned int digits[LEN];
        WotsDigits(message, digits);
        Address chain_address = address;
        unsigned char ends[LEN * N];
        for (unsigned int i = 0; i < LEN; ++i) {
            chain_address.SetChain(i);
            Chain(signature + i * N, digits[i], W - 1 - digits[i], chain_address, ends + i * N);
        }
        Compress(address, ends, out);
    }

    /**
     * The root of one tree of the hypertree (algorithm 9, xmss_node, for the
     * whole tree) and, if wanted, the authentication path of a leaf
     * (algorithm 10, xmss_sign, lines 1 to 4). address has layer and tree set.
     */
    void XmssTree(const Address& address, uint32_t leaf, unsigned char* root, unsigned char* path) const
    {
        std::vector<unsigned char> nodes((size_t{1} << HP) * N);
        Address node_address = address;
        for (uint32_t i = 0; i < (uint32_t{1} << HP); ++i) {
            node_address.SetTypeAndClear(WOTS_HASH);
            node_address.SetKeyPair(i);
            WotsPublicKey(node_address, &nodes[i * N]);
        }
        node_address.SetTypeAndClear(TREE);
        for (unsigned int height = 1; height <= HP; ++height) {
            if (path) memcpy(path + (height - 1) * N, &nodes[((leaf >> (height - 1)) ^ 1) * N], N);
            node_address.SetTreeHeight(height);
            for (uint32_t i = 0; i < (uint32_t{1} << (HP - height)); ++i) {
                node_address.SetTreeIndex(i);
                T(node_address, &nodes[2 * i * N], 2 * N, &nodes[i * N]);
            }
        }
        memcpy(root, nodes.data(), N);
    }

    /** Algorithm 11 (xmss_pkFromSig). */
    void XmssRootFromSignature(uint32_t leaf, const unsigned char* signature, const unsigned char* message, const Address& address, unsigned char* root) const
    {
        Address node_address = address;
        node_address.SetTypeAndClear(WOTS_HASH);
        node_address.SetKeyPair(leaf);
        unsigned char pair[2 * N];
        unsigned char node[N];
        WotsPublicKeyFromSignature(signature, message, node_address, node);
        const unsigned char* path = signature + LEN * N;
        node_address.SetTypeAndClear(TREE);
        for (unsigned int k = 0; k < HP; ++k) {
            const bool right = (leaf >> k) & 1;
            memcpy(pair + (right ? N : 0), node, N);
            memcpy(pair + (right ? 0 : N), path + k * N, N);
            node_address.SetTreeHeight(k + 1);
            node_address.SetTreeIndex(leaf >> (k + 1));
            T(node_address, pair, 2 * N, node);
        }
        memcpy(root, node, N);
    }

    /** Algorithm 12 (ht_sign). */
    void HypertreeSign(const unsigned char* message, uint64_t tree, uint32_t leaf, unsigned char* signature) const
    {
        unsigned char root[N];
        memcpy(root, message, N);
        for (unsigned int layer = 0; layer < D; ++layer) {
            if (layer > 0) {
                leaf = tree & ((uint32_t{1} << HP) - 1);
                tree >>= HP;
            }
            Address address;
            address.SetLayer(layer);
            address.SetTree(tree);
            Address leaf_address = address;
            leaf_address.SetTypeAndClear(WOTS_HASH);
            leaf_address.SetKeyPair(leaf);
            WotsSign(root, leaf_address, signature);
            // The root of the tree is what xmss_pkFromSig gives for this signature.
            XmssTree(address, leaf, root, signature + LEN * N);
            signature += XMSS_SIGNATURE_SIZE;
        }
    }

    /** Algorithm 13 (ht_verify). */
    bool HypertreeVerify(const unsigned char* message, const unsigned char* signature, uint64_t tree, uint32_t leaf, const unsigned char* pk_root) const
    {
        unsigned char node[N];
        memcpy(node, message, N);
        for (unsigned int layer = 0; layer < D; ++layer) {
            if (layer > 0) {
                leaf = tree & ((uint32_t{1} << HP) - 1);
                tree >>= HP;
            }
            Address address;
            address.SetLayer(layer);
            address.SetTree(tree);
            XmssRootFromSignature(leaf, signature, node, address, node);
            signature += XMSS_SIGNATURE_SIZE;
        }
        unsigned char difference = 0;
        for (size_t i = 0; i < N; ++i) difference |= node[i] ^ pk_root[i];
        return difference == 0;
    }

    /** The indices into the FORS trees that a message digest selects (algorithm 4, base_2b, with b = a). */
    static void ForsIndices(const unsigned char* md, uint32_t indices[K])
    {
        size_t in = 0;
        unsigned int bits = 0;
        uint32_t total = 0;
        for (unsigned int out = 0; out < K; ++out) {
            while (bits < A) {
                total = (total << 8) | md[in++];
                bits += 8;
            }
            bits -= A;
            indices[out] = (total >> bits) & ((uint32_t{1} << A) - 1);
        }
    }

    /** Algorithm 16 (fors_sign). address has type FORS_TREE and its key pair set. */
    void ForsSign(const unsigned char* md, const Address& address, unsigned char* signature) const
    {
        uint32_t indices[K];
        ForsIndices(md, indices);
        Address secret_address = address;
        secret_address.SetTypeAndClear(FORS_PRF);
        secret_address.SetKeyPair(address.KeyPair());
        Address node_address = address;
        std::vector<unsigned char> nodes((size_t{1} << A) * N);
        for (uint32_t tree = 0; tree < K; ++tree) {
            node_address.SetTreeHeight(0);
            for (uint32_t i = 0; i < (uint32_t{1} << A); ++i) {
                unsigned char secret[N];
                secret_address.SetTreeIndex((tree << A) + i);
                PRF(secret_address, secret);
                if (i == indices[tree]) memcpy(signature, secret, N);
                node_address.SetTreeIndex((tree << A) + i);
                F(node_address, secret, &nodes[i * N]);
            }
            signature += N;
            for (unsigned int height = 1; height <= A; ++height) {
                memcpy(signature, &nodes[((indices[tree] >> (height - 1)) ^ 1) * N], N);
                signature += N;
                node_address.SetTreeHeight(height);
                for (uint32_t i = 0; i < (uint32_t{1} << (A - height)); ++i) {
                    node_address.SetTreeIndex((tree << (A - height)) + i);
                    T(node_address, &nodes[2 * i * N], 2 * N, &nodes[i * N]);
                }
            }
        }
    }

    /** Algorithm 17 (fors_pkFromSig). */
    void ForsPublicKeyFromSignature(const unsigned char* signature, const unsigned char* md, const Address& address, unsigned char* out) const
    {
        uint32_t indices[K];
        ForsIndices(md, indices);
        Address node_address = address;
        unsigned char roots[K * N];
        unsigned char pair[2 * N];
        for (uint32_t tree = 0; tree < K; ++tree) {
            unsigned char* node = roots + tree * N;
            node_address.SetTreeHeight(0);
            node_address.SetTreeIndex((tree << A) + indices[tree]);
            F(node_address, signature, node);
            signature += N;
            for (unsigned int j = 0; j < A; ++j) {
                const bool right = (indices[tree] >> j) & 1;
                memcpy(pair + (right ? N : 0), node, N);
                memcpy(pair + (right ? 0 : N), signature, N);
                signature += N;
                node_address.SetTreeHeight(j + 1);
                node_address.SetTreeIndex((tree << (A - j - 1)) + (indices[tree] >> (j + 1)));
                T(node_address, pair, 2 * N, node);
            }
        }
        Address roots_address = address;
        roots_address.SetTypeAndClear(FORS_ROOTS);
        roots_address.SetKeyPair(address.KeyPair());
        T(roots_address, roots, sizeof(roots), out);
    }

private:
    /** The public key of a one-time signature from the ends of its chains. */
    void Compress(const Address& address, const unsigned char* ends, unsigned char* out) const
    {
        Address public_key_address = address;
        public_key_address.SetTypeAndClear(WOTS_PK);
        public_key_address.SetKeyPair(address.KeyPair());
        T(public_key_address, ends, LEN * N, out);
    }
};

/** What a message digest selects: the FORS message, and a tree and a leaf of the hypertree. */
struct Digest {
    unsigned char md[MD_SIZE];
    uint64_t tree;
    uint32_t leaf;
};

/** H_msg, and the split of its output (algorithm 19, lines 6 to 11). The message is given in two parts. */
Digest MessageDigest(const unsigned char* randomizer, const unsigned char* public_key, const unsigned char* prefix, size_t prefix_size, const unsigned char* message, size_t message_size)
{
    unsigned char inner[CSHA512::OUTPUT_SIZE];
    CSHA512().Write(randomizer, N).Write(public_key, PUBLIC_KEY_SIZE).Write(prefix, prefix_size).Write(message, message_size).Finalize(inner);
    // MGF1 with SHA-512; its first block gives the 47 bytes needed.
    static const unsigned char COUNTER[4] = {0, 0, 0, 0};
    unsigned char mask[CSHA512::OUTPUT_SIZE];
    CSHA512().Write(randomizer, N).Write(public_key, N).Write(inner, sizeof(inner)).Write(COUNTER, sizeof(COUNTER)).Finalize(mask);
    static_assert(DIGEST_SIZE <= CSHA512::OUTPUT_SIZE, "one block of MGF1 is enough");

    Digest digest;
    memcpy(digest.md, mask, MD_SIZE);
    digest.tree = 0;
    for (size_t i = 0; i < TREE_INDEX_SIZE; ++i) digest.tree = (digest.tree << 8) | mask[MD_SIZE + i];
    digest.leaf = mask[MD_SIZE + TREE_INDEX_SIZE];
    return digest;
}

void SignParts(const unsigned char* prefix, size_t prefix_size, const unsigned char* message, size_t message_size, const unsigned char* secret_key, const unsigned char* addrnd, unsigned char* signature)
{
    const unsigned char* sk_seed = secret_key;
    const unsigned char* sk_prf = secret_key + N;
    const unsigned char* public_key = secret_key + 2 * N;

    // PRF_msg; the deterministic variant uses PK.seed in place of randomness.
    unsigned char mac[CHMAC_SHA512::OUTPUT_SIZE];
    CHMAC_SHA512(sk_prf, N).Write(addrnd ? addrnd : public_key, N).Write(prefix, prefix_size).Write(message, message_size).Finalize(mac);
    memcpy(signature, mac, N);

    const Digest digest = MessageDigest(signature, public_key, prefix, prefix_size, message, message_size);
    const Hasher hasher(public_key, sk_seed);
    Address address;
    address.SetTree(digest.tree);
    address.SetTypeAndClear(FORS_TREE);
    address.SetKeyPair(digest.leaf);
    unsigned char* fors_signature = signature + N;
    hasher.ForsSign(digest.md, address, fors_signature);
    unsigned char fors_public_key[N];
    hasher.ForsPublicKeyFromSignature(fors_signature, digest.md, address, fors_public_key);
    hasher.HypertreeSign(fors_public_key, digest.tree, digest.leaf, fors_signature + FORS_SIGNATURE_SIZE);
}

bool VerifyParts(const unsigned char* prefix, size_t prefix_size, const unsigned char* message, size_t message_size, const unsigned char* signature, size_t signature_size, const unsigned char* public_key)
{
    if (signature_size != SIGNATURE_SIZE) return false;
    const Digest digest = MessageDigest(signature, public_key, prefix, prefix_size, message, message_size);
    const Hasher hasher(public_key, nullptr);
    Address address;
    address.SetTree(digest.tree);
    address.SetTypeAndClear(FORS_TREE);
    address.SetKeyPair(digest.leaf);
    const unsigned char* fors_signature = signature + N;
    unsigned char fors_public_key[N];
    hasher.ForsPublicKeyFromSignature(fors_signature, digest.md, address, fors_public_key);
    return hasher.HypertreeVerify(fors_public_key, fors_signature + FORS_SIGNATURE_SIZE, digest.tree, digest.leaf, public_key + N);
}

} // namespace

void KeyGen(const unsigned char seed[SEED_SIZE], unsigned char secret_key[SECRET_KEY_SIZE], unsigned char public_key[PUBLIC_KEY_SIZE])
{
    const unsigned char* sk_seed = seed;
    const unsigned char* pk_seed = seed + 2 * N;
    const Hasher hasher(pk_seed, sk_seed);
    Address address;
    address.SetLayer(D - 1);
    unsigned char root[N];
    hasher.XmssTree(address, 0, root, nullptr);
    memcpy(public_key, pk_seed, N);
    memcpy(public_key + N, root, N);
    memmove(secret_key, seed, SEED_SIZE);
    memcpy(secret_key + SEED_SIZE, root, N);
}

void SignInternal(const unsigned char* message, size_t message_size, const unsigned char secret_key[SECRET_KEY_SIZE], const unsigned char* addrnd, unsigned char signature[SIGNATURE_SIZE])
{
    SignParts(nullptr, 0, message, message_size, secret_key, addrnd, signature);
}

bool VerifyInternal(const unsigned char* message, size_t message_size, const unsigned char* signature, size_t signature_size, const unsigned char public_key[PUBLIC_KEY_SIZE])
{
    return VerifyParts(nullptr, 0, message, message_size, signature, signature_size, public_key);
}

bool Sign(const unsigned char* message, size_t message_size, const unsigned char* context, size_t context_size, const unsigned char secret_key[SECRET_KEY_SIZE], const unsigned char* addrnd, unsigned char signature[SIGNATURE_SIZE])
{
    if (context_size > MAX_CONTEXT_SIZE) return false;
    // M' = 0 || |ctx| || ctx || M (algorithm 22, line 8)
    unsigned char prefix[2 + MAX_CONTEXT_SIZE] = {0, static_cast<unsigned char>(context_size)};
    if (context_size > 0) memcpy(prefix + 2, context, context_size);
    SignParts(prefix, 2 + context_size, message, message_size, secret_key, addrnd, signature);
    return true;
}

bool Verify(const unsigned char* message, size_t message_size, const unsigned char* context, size_t context_size, const unsigned char* signature, size_t signature_size, const unsigned char public_key[PUBLIC_KEY_SIZE])
{
    if (context_size > MAX_CONTEXT_SIZE) return false;
    unsigned char prefix[2 + MAX_CONTEXT_SIZE] = {0, static_cast<unsigned char>(context_size)};
    if (context_size > 0) memcpy(prefix + 2, context, context_size);
    return VerifyParts(prefix, 2 + context_size, message, message_size, signature, signature_size, public_key);
}

} // namespace slhdsa
