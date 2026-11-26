// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_CRYPTO_SLHDSA_H
#define BITCOINEFFICIENT_CRYPTO_SLHDSA_H

#include <stddef.h>

/**
 * SLH-DSA-SHA2-256s, the stateless hash-based signature scheme of FIPS 205 at
 * security category 5: a hypertree of eight layers of Merkle trees over
 * one-time signatures, with SHA-256 and SHA-512 as the only primitives.
 *
 * Signing is deterministic unless additional randomness is given.
 */
namespace slhdsa {

static constexpr size_t N = 32;                   //!< Bytes of a hash value
static constexpr size_t SEED_SIZE = 3 * N;        //!< SK.seed || SK.prf || PK.seed
static constexpr size_t PUBLIC_KEY_SIZE = 2 * N;  //!< PK.seed || PK.root
static constexpr size_t SECRET_KEY_SIZE = 4 * N;  //!< SK.seed || SK.prf || PK.seed || PK.root
static constexpr size_t SIGNATURE_SIZE = 29792;
static constexpr size_t MAX_CONTEXT_SIZE = 255;

/** slh_keygen_internal: the key pair of a seed. */
void KeyGen(const unsigned char seed[SEED_SIZE], unsigned char secret_key[SECRET_KEY_SIZE], unsigned char public_key[PUBLIC_KEY_SIZE]);

/** slh_sign_internal. addrnd is N bytes of additional randomness, or null for the deterministic variant. */
void SignInternal(const unsigned char* message, size_t message_size, const unsigned char secret_key[SECRET_KEY_SIZE], const unsigned char* addrnd, unsigned char signature[SIGNATURE_SIZE]);

/** slh_verify_internal. */
bool VerifyInternal(const unsigned char* message, size_t message_size, const unsigned char* signature, size_t signature_size, const unsigned char public_key[PUBLIC_KEY_SIZE]);

/** slh_sign: sign a message for a context string of at most 255 bytes. Returns false if the context is too long. */
bool Sign(const unsigned char* message, size_t message_size, const unsigned char* context, size_t context_size, const unsigned char secret_key[SECRET_KEY_SIZE], const unsigned char* addrnd, unsigned char signature[SIGNATURE_SIZE]);

/** slh_verify. */
bool Verify(const unsigned char* message, size_t message_size, const unsigned char* context, size_t context_size, const unsigned char* signature, size_t signature_size, const unsigned char public_key[PUBLIC_KEY_SIZE]);

} // namespace slhdsa

#endif // BITCOINEFFICIENT_CRYPTO_SLHDSA_H
