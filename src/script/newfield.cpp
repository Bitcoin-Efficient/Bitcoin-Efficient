// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <script/newfield.h>

#include <hash.h>

#include <array>
#include <cassert>

namespace newfield {
namespace {

/** Divide numerator and denominator, the power of two 2^denominator_bits, by their common power of two. */
void Reduce(arith_uint256& numerator, unsigned int& denominator_bits)
{
    while (denominator_bits > 0 && (numerator.GetLow64() & 1) == 0) {
        numerator >>= 1;
        --denominator_bits;
    }
}

/** What one layer mixes in: the three sequences at its n. */
struct LayerConstants {
    uint256 integer;
    uint256 rational_numerator, rational_denominator;
    uint256 expanded_numerator, expanded_denominator;
};

std::array<LayerConstants, LAYERS> ComputeLayerConstants()
{
    std::array<LayerConstants, LAYERS> layers;
    // The sequence has no value at the lowest offset: the recursion starts there.
    assert(!IntegerSequence(LOWEST_OFFSET));
    for (int n = 0; n < LAYERS; ++n) {
        const Fraction rational = RationalSequence(n);
        const Fraction expanded = ExpandedSequence(n);
        layers[n] = LayerConstants{BigEndian(*IntegerSequence(n)), BigEndian(rational.numerator), BigEndian(rational.denominator), BigEndian(expanded.numerator), BigEndian(expanded.denominator)};
    }
    return layers;
}

} // namespace

std::optional<arith_uint256> Factorial(int n)
{
    assert(n <= MAX_N);
    // (n + 1)! / (n + 1) divides by zero at n = -1, and has nothing to divide below it.
    if (n < 0) return std::nullopt;
    arith_uint256 result{1};
    for (int i = 2; i <= n; ++i) result *= i;
    return result;
}

std::optional<arith_uint256> IntegerSequence(int n)
{
    assert(n <= MAX_N);
    const std::optional<arith_uint256> factorial = Factorial(n);
    if (!factorial) return std::nullopt;
    // 4^(n^2) = 2^(2 n^2)
    return (arith_uint256(1) << (2 * n * n)) + *factorial;
}

Fraction RationalSequence(int n)
{
    assert(n >= 0 && n <= MAX_N);
    // (2!)^n = 2^n
    arith_uint256 numerator = *Factorial(n) * 4;
    unsigned int denominator_bits = n;
    Reduce(numerator, denominator_bits);
    return Fraction{numerator, arith_uint256(1) << denominator_bits};
}

Fraction ExpandedSequence(int n)
{
    assert(n >= 0 && n <= MAX_N);
    // The base 4 n! / 2^n * 2 = 8 n! / 2^n in lowest terms, then its n-th power, which is in lowest terms too.
    arith_uint256 base = *Factorial(n) * 8;
    unsigned int denominator_bits = n;
    Reduce(base, denominator_bits);
    arith_uint256 power{1};
    for (int i = 0; i < n; ++i) power *= base;
    return Fraction{power, arith_uint256(1) << (denominator_bits * n)};
}

uint256 BigEndian(const arith_uint256& value)
{
    uint256 result;
    for (int i = 0; i < 32; ++i) {
        *(result.begin() + 31 - i) = (value >> (8 * i)).GetLow64() & 0xff;
    }
    return result;
}

uint256 Digest(const uint256& hash)
{
    static const std::array<LayerConstants, LAYERS> LAYER_CONSTANTS = ComputeLayerConstants();
    static const CHashWriter HASHER_INTEGER = TaggedHash("BTCE/NewField/a");
    static const CHashWriter HASHER_RATIONAL = TaggedHash("BTCE/NewField/b");
    static const CHashWriter HASHER_EXPANDED = TaggedHash("BTCE/NewField/c");
    static const CHashWriter HASHER_LAYER = TaggedHash("BTCE/NewField");

    uint256 result = hash;
    for (int n = 0; n < LAYERS; ++n) {
        const LayerConstants& constants = LAYER_CONSTANTS[n];
        const uint256 integer_path = (CHashWriter(HASHER_INTEGER) << constants.integer << result).GetSHA256();
        const uint256 rational_path = (CHashWriter(HASHER_RATIONAL) << constants.rational_numerator << constants.rational_denominator << result).GetSHA256();
        const uint256 expanded_path = (CHashWriter(HASHER_EXPANDED) << constants.expanded_numerator << constants.expanded_denominator << result).GetSHA256();
        result = (CHashWriter(HASHER_LAYER) << static_cast<uint8_t>(n) << integer_path << rational_path << expanded_path).GetSHA256();
    }
    return result;
}

} // namespace newfield
