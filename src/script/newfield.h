// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOINEFFICIENT_SCRIPT_NEWFIELD_H
#define BITCOINEFFICIENT_SCRIPT_NEWFIELD_H

#include <arith_uint256.h>
#include <uint256.h>

#include <optional>

/**
 * The sequences of the New Field proposal ("Quantum Cryptography and its
 * subset Quantum Recursiveness") and the multi-path layered recursive hashing
 * built on them. Every value is computed exactly, from the formula.
 *
 * The hashing fixes which message a post-quantum signature commits to. It is
 * a composition of SHA-256 with public constants: it is as collision
 * resistant as SHA-256 and adds no secret. The security of the signature is
 * that of SLH-DSA.
 */
namespace newfield {

/** Layers of the recursion, n = 0 .. LAYERS - 1: one for each layer of the hypertree of the signature. */
static constexpr int LAYERS = 8;
/** The offset below the first layer, where the recursion starts and the integer sequence has no finite value. */
static constexpr int LOWEST_OFFSET = -1;
/** The largest n the sequences are computed for; 4^(n^2) needs 2 n^2 bits. */
static constexpr int MAX_N = 11;

/** An exact fraction in lowest terms. */
struct Fraction {
    arith_uint256 numerator;
    arith_uint256 denominator;
};

/**
 * n! for 0 <= n <= MAX_N. No value for n < 0: by n! = (n + 1)! / (n + 1) the
 * factorial of -1 is 1 / 0, a pole, which the proposal takes as minus
 * infinity, the limit from below.
 */
std::optional<arith_uint256> Factorial(int n);

/**
 * The integer sequence a(n) = 4^(n^2) + n! (OEIS A309675): 2, 5, 258, 262150,
 * 4294967320, ... No value at n = LOWEST_OFFSET or below, where the factorial
 * has none: at n = -1 the sequence is minus infinity, its lowest value, so
 * there is no layer below the first one.
 */
std::optional<arith_uint256> IntegerSequence(int n);

/**
 * The first sequence of the proposal, 4 n! / (2!)^n: 4, 2, 2, 3, 6, 15, 45,
 * 315/2, ... It is 4 at n = 0, is not an integer from n = 7 on, and grows
 * without bound.
 */
Fraction RationalSequence(int n);

/**
 * The expansion (4 n! / (2!)^n * 2)^n = (2^(3 - n) n!)^n: 1, 4, 16, 216,
 * 20736, 24300000, 531441000000, 307732862434921875, ...
 */
Fraction ExpandedSequence(int n);

/** A number as 32 bytes, most significant first. */
uint256 BigEndian(const arith_uint256& value);

/**
 * Multi-path layered recursive hashing. With h(-1) = hash, each layer
 * n = 0 .. LAYERS - 1 hashes h(n - 1) along three paths, one for each sequence
 * at n, and joins them:
 *   A = SHA256(Ta || Ta || a(n) || h(n-1))                  Ta = SHA256("BTCE/NewField/a")
 *   B = SHA256(Tb || Tb || num b(n) || den b(n) || h(n-1))  Tb = SHA256("BTCE/NewField/b")
 *   C = SHA256(Tc || Tc || num c(n) || den c(n) || h(n-1))  Tc = SHA256("BTCE/NewField/c")
 *   h(n) = SHA256(T || T || n || A || B || C)               T  = SHA256("BTCE/NewField")
 * where numbers are 32 bytes, most significant first, and n is one byte.
 * The result is h(LAYERS - 1).
 */
uint256 Digest(const uint256& hash);

} // namespace newfield

#endif // BITCOINEFFICIENT_SCRIPT_NEWFIELD_H
