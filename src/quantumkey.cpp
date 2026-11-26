// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <quantumkey.h>

#include <crypto/hmac_sha512.h>
#include <crypto/slhdsa.h>

#include <string>

static_assert(QuantumPubKey::SIZE == slhdsa::PUBLIC_KEY_SIZE, "public key size");
static_assert(QUANTUM_SIGNATURE_SIZE == slhdsa::SIGNATURE_SIZE, "signature size");
static_assert(QuantumKey::SEED_SIZE == slhdsa::SEED_SIZE, "seed size");

QuantumKey QuantumKey::FromSeed(Span<const unsigned char> seed)
{
    QuantumKey key;
    if (seed.size() != SEED_SIZE) return key;
    key.m_secret.resize(slhdsa::SECRET_KEY_SIZE);
    unsigned char public_key[slhdsa::PUBLIC_KEY_SIZE];
    slhdsa::KeyGen(seed.data(), key.m_secret.data(), public_key);
    return key;
}

QuantumKey QuantumKey::FromKey(const CKey& key)
{
    static const std::string TAG{"BTCE/quantum-key"};
    if (!key.IsValid()) return QuantumKey();
    std::vector<unsigned char, secure_allocator<unsigned char>> seed(2 * CHMAC_SHA512::OUTPUT_SIZE);
    for (unsigned char i = 0; i < 2; ++i) {
        CHMAC_SHA512((const unsigned char*)TAG.data(), TAG.size()).Write(&i, 1).Write(key.begin(), key.size()).Finalize(seed.data() + i * CHMAC_SHA512::OUTPUT_SIZE);
    }
    return FromSeed(Span<const unsigned char>(seed.data(), SEED_SIZE));
}

QuantumPubKey QuantumKey::GetPubKey() const
{
    if (!IsValid()) return QuantumPubKey();
    // The public key is the second half of the secret key.
    return QuantumPubKey(Span<const unsigned char>(m_secret.data() + 2 * slhdsa::N, slhdsa::PUBLIC_KEY_SIZE));
}

bool QuantumKey::Sign(const uint256& message, std::vector<unsigned char>& signature) const
{
    if (!IsValid()) return false;
    signature.resize(slhdsa::SIGNATURE_SIZE);
    return slhdsa::Sign(message.begin(), message.size(), QUANTUM_SIGNATURE_CONTEXT, sizeof(QUANTUM_SIGNATURE_CONTEXT), m_secret.data(), nullptr, signature.data());
}
