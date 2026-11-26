// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_QUANTUMKEY_H
#define BITCOINEFFICIENT_QUANTUMKEY_H

#include <key.h>
#include <script/interpreter.h>
#include <serialize.h>
#include <span.h>
#include <support/allocators/secure.h>
#include <uint256.h>

#include <array>
#include <cstring>
#include <vector>

/** The public key of a Bitcoin Efficient post-quantum output: an SLH-DSA-SHA2-256s public key. */
class QuantumPubKey
{
public:
    static constexpr size_t SIZE = QUANTUM_PUBKEY_SIZE;

private:
    std::array<unsigned char, SIZE> m_data{};
    bool m_valid{false};

public:
    QuantumPubKey() = default;
    explicit QuantumPubKey(Span<const unsigned char> bytes)
    {
        if (bytes.size() == SIZE) {
            std::memcpy(m_data.data(), bytes.data(), SIZE);
            m_valid = true;
        }
    }

    bool IsValid() const { return m_valid; }
    const unsigned char* data() const { return m_data.data(); }
    size_t size() const { return SIZE; }
    const unsigned char* begin() const { return m_data.data(); }
    const unsigned char* end() const { return m_data.data() + SIZE; }

    /** The witness program of the outputs this key spends: the SHA-256 of the key. */
    uint256 GetProgram() const { return QuantumProgram(Span<const unsigned char>(m_data.data(), SIZE)); }

    /** Check a signature, without hash type, over a message of QuantumSignatureMessage. */
    bool Verify(const uint256& message, Span<const unsigned char> signature) const { return m_valid && VerifyQuantumSignatureMessage(signature, Span<const unsigned char>(m_data.data(), SIZE), message); }

    friend bool operator==(const QuantumPubKey& a, const QuantumPubKey& b) { return a.m_valid == b.m_valid && a.m_data == b.m_data; }
    friend bool operator!=(const QuantumPubKey& a, const QuantumPubKey& b) { return !(a == b); }
    friend bool operator<(const QuantumPubKey& a, const QuantumPubKey& b) { return a.m_data < b.m_data; }

    template <typename Stream>
    void Serialize(Stream& s) const
    {
        s.write((const char*)m_data.data(), SIZE);
    }
    template <typename Stream>
    void Unserialize(Stream& s)
    {
        s.read((char*)m_data.data(), SIZE);
        m_valid = true;
    }
};

/** The secret key of a Bitcoin Efficient post-quantum output. */
class QuantumKey
{
public:
    /** Bytes a key is made from: SK.seed, SK.prf and PK.seed of 32 bytes each. */
    static constexpr size_t SEED_SIZE = 96;

private:
    //! SK.seed || SK.prf || PK.seed || PK.root, or empty
    std::vector<unsigned char, secure_allocator<unsigned char>> m_secret;

public:
    /** The key of a seed. Building it takes some hundredths of a second. */
    static QuantumKey FromSeed(Span<const unsigned char> seed);

    /**
     * The post-quantum key that belongs to a private key: its seed is
     * HMAC-SHA512("BTCE/quantum-key", 0x00 || key) followed by the first 32
     * bytes of HMAC-SHA512("BTCE/quantum-key", 0x01 || key). The public key
     * of the private key must stay unpublished for the result to be safe
     * from a quantum computer.
     */
    static QuantumKey FromKey(const CKey& key);

    bool IsValid() const { return !m_secret.empty(); }
    QuantumPubKey GetPubKey() const;

    /** Sign a message of QuantumSignatureMessage. The signature is deterministic and has no hash type. */
    bool Sign(const uint256& message, std::vector<unsigned char>& signature) const;
};

#endif // BITCOINEFFICIENT_QUANTUMKEY_H
