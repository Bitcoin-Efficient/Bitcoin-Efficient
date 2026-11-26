// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/sha256.h>
#include <crypto/slhdsa.h>
#include <test/data/slhdsa_sha2_256s.json.h>
#include <test/util/setup_common.h>
#include <tinyformat.h>
#include <util/strencodings.h>

#include <boost/test/unit_test.hpp>
#include <univalue.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

extern UniValue read_json(const std::string& jsondata);

namespace {
using Bytes = std::vector<unsigned char>;

struct Counts {
    int keygen{0};
    int siggen{0};
    int sigver_valid{0};
    int sigver_invalid{0};
};

/**
 * Run vectors of NIST's ACVP server for SLH-DSA-SHA2-256s:
 *   ["keygen", id, SK.seed || SK.prf || PK.seed, secret key, public key]
 *   ["siggen", id, secret key, message, context or null, additional randomness or null, SHA-256 of the signature]
 *   ["sigver", id, public key, message, context or null, signature, valid, reason]
 * A null context means the internal interface, which signs the message as it is.
 */
Counts RunVectors(const UniValue& tests)
{
    Counts counts;
    for (unsigned int i = 0; i < tests.size(); ++i) {
        const UniValue& test = tests[i];
        const std::string kind = test[0].get_str();
        const std::string name = strprintf("%s %d", kind, test[1].get_int());
        if (kind == "keygen") {
            const Bytes seed = ParseHex(test[2].get_str());
            BOOST_REQUIRE_EQUAL(seed.size(), slhdsa::SEED_SIZE);
            Bytes secret_key(slhdsa::SECRET_KEY_SIZE), public_key(slhdsa::PUBLIC_KEY_SIZE);
            slhdsa::KeyGen(seed.data(), secret_key.data(), public_key.data());
            BOOST_CHECK_MESSAGE(HexStr(secret_key) == test[3].get_str(), name);
            BOOST_CHECK_MESSAGE(HexStr(public_key) == test[4].get_str(), name);
            ++counts.keygen;
        } else if (kind == "siggen") {
            const Bytes secret_key = ParseHex(test[2].get_str());
            const Bytes message = ParseHex(test[3].get_str());
            const Bytes addrnd = test[5].isNull() ? Bytes{} : ParseHex(test[5].get_str());
            BOOST_REQUIRE_EQUAL(secret_key.size(), slhdsa::SECRET_KEY_SIZE);
            BOOST_REQUIRE(addrnd.empty() || addrnd.size() == slhdsa::N);
            Bytes signature(slhdsa::SIGNATURE_SIZE);
            Bytes context;
            if (test[4].isNull()) {
                slhdsa::SignInternal(message.data(), message.size(), secret_key.data(), addrnd.empty() ? nullptr : addrnd.data(), signature.data());
            } else {
                context = ParseHex(test[4].get_str());
                BOOST_REQUIRE(slhdsa::Sign(message.data(), message.size(), context.data(), context.size(), secret_key.data(), addrnd.empty() ? nullptr : addrnd.data(), signature.data()));
            }
            unsigned char hash[CSHA256::OUTPUT_SIZE];
            CSHA256().Write(signature.data(), signature.size()).Finalize(hash);
            BOOST_CHECK_MESSAGE(HexStr(hash) == test[6].get_str(), name);
            // The signature verifies under the public key, which is the second half of the secret key.
            const unsigned char* public_key = secret_key.data() + 2 * slhdsa::N;
            if (test[4].isNull()) {
                BOOST_CHECK_MESSAGE(slhdsa::VerifyInternal(message.data(), message.size(), signature.data(), signature.size(), public_key), name);
            } else {
                BOOST_CHECK_MESSAGE(slhdsa::Verify(message.data(), message.size(), context.data(), context.size(), signature.data(), signature.size(), public_key), name);
            }
            ++counts.siggen;
        } else if (kind == "sigver") {
            const Bytes public_key = ParseHex(test[2].get_str());
            const Bytes message = ParseHex(test[3].get_str());
            const Bytes signature = ParseHex(test[5].get_str());
            const bool valid = test[6].get_bool();
            BOOST_REQUIRE_EQUAL(public_key.size(), slhdsa::PUBLIC_KEY_SIZE);
            bool result;
            if (test[4].isNull()) {
                result = slhdsa::VerifyInternal(message.data(), message.size(), signature.data(), signature.size(), public_key.data());
            } else {
                const Bytes context = ParseHex(test[4].get_str());
                result = slhdsa::Verify(message.data(), message.size(), context.data(), context.size(), signature.data(), signature.size(), public_key.data());
            }
            BOOST_CHECK_MESSAGE(result == valid, name + ": " + test[7].get_str());
            ++(valid ? counts.sigver_valid : counts.sigver_invalid);
        } else {
            BOOST_ERROR("unknown vector " + name);
        }
    }
    return counts;
}
} // namespace

BOOST_FIXTURE_TEST_SUITE(slhdsa_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(nist_vectors)
{
    const Counts counts = RunVectors(read_json(std::string(json_tests::slhdsa_sha2_256s, json_tests::slhdsa_sha2_256s + sizeof(json_tests::slhdsa_sha2_256s))));
    BOOST_CHECK_EQUAL(counts.keygen, 10);
    BOOST_CHECK_EQUAL(counts.siggen, 6);
    BOOST_CHECK_EQUAL(counts.sigver_valid, 2);
    BOOST_CHECK_EQUAL(counts.sigver_invalid, 7); // one of each kind of change NIST makes, and one more
}

/** All of NIST's vectors for the parameter set, if BTCE_SLHDSA_VECTORS names a file with them. */
BOOST_AUTO_TEST_CASE(nist_vectors_from_file)
{
    const char* path = std::getenv("BTCE_SLHDSA_VECTORS");
    if (path == nullptr) return;
    std::ifstream file(path);
    BOOST_REQUIRE_MESSAGE(file.good(), path);
    std::stringstream content;
    content << file.rdbuf();
    const Counts counts = RunVectors(read_json(content.str()));
    BOOST_TEST_MESSAGE(strprintf("vectors from %s: %d keygen, %d siggen, %d valid and %d invalid sigver", path, counts.keygen, counts.siggen, counts.sigver_valid, counts.sigver_invalid));
    BOOST_CHECK(counts.keygen > 0 && counts.siggen > 0 && counts.sigver_valid > 0 && counts.sigver_invalid > 0);
}

BOOST_AUTO_TEST_CASE(sign_and_verify)
{
    BOOST_CHECK_EQUAL(slhdsa::PUBLIC_KEY_SIZE, 64U);
    BOOST_CHECK_EQUAL(slhdsa::SECRET_KEY_SIZE, 128U);
    BOOST_CHECK_EQUAL(slhdsa::SIGNATURE_SIZE, 29792U);

    Bytes seed(slhdsa::SEED_SIZE);
    for (size_t i = 0; i < seed.size(); ++i) seed[i] = static_cast<unsigned char>(i * 7 + 1);
    Bytes secret_key(slhdsa::SECRET_KEY_SIZE), public_key(slhdsa::PUBLIC_KEY_SIZE);
    slhdsa::KeyGen(seed.data(), secret_key.data(), public_key.data());
    // SK = SK.seed || SK.prf || PK.seed || PK.root and PK = PK.seed || PK.root.
    BOOST_CHECK(std::equal(seed.begin(), seed.end(), secret_key.begin()));
    BOOST_CHECK(std::equal(public_key.begin(), public_key.end(), secret_key.begin() + 2 * slhdsa::N));

    const Bytes message{'B', 'T', 'C', 'E'};
    const Bytes context{'c', 't', 'x'};
    Bytes signature(slhdsa::SIGNATURE_SIZE);
    BOOST_REQUIRE(slhdsa::Sign(message.data(), message.size(), context.data(), context.size(), secret_key.data(), nullptr, signature.data()));
    const auto verify = [&](const Bytes& msg, const Bytes& ctx, const Bytes& sig, const Bytes& key) {
        return slhdsa::Verify(msg.data(), msg.size(), ctx.data(), ctx.size(), sig.data(), sig.size(), key.data());
    };
    BOOST_CHECK(verify(message, context, signature, public_key));

    // Signing is deterministic, and randomness changes the signature but not its validity.
    Bytes again(slhdsa::SIGNATURE_SIZE);
    BOOST_REQUIRE(slhdsa::Sign(message.data(), message.size(), context.data(), context.size(), secret_key.data(), nullptr, again.data()));
    BOOST_CHECK(again == signature);
    const Bytes randomness(slhdsa::N, 0x5a);
    BOOST_REQUIRE(slhdsa::Sign(message.data(), message.size(), context.data(), context.size(), secret_key.data(), randomness.data(), again.data()));
    BOOST_CHECK(again != signature);
    BOOST_CHECK(verify(message, context, again, public_key));

    // Another message, context or key.
    BOOST_CHECK(!verify({'B', 'T', 'C', 'F'}, context, signature, public_key));
    BOOST_CHECK(!verify({}, context, signature, public_key));
    BOOST_CHECK(!verify(message, {}, signature, public_key));
    BOOST_CHECK(!verify(message, {'c', 't', 'y'}, signature, public_key));
    BOOST_CHECK(!slhdsa::VerifyInternal(message.data(), message.size(), signature.data(), signature.size(), public_key.data()));
    for (const size_t position : {size_t{0}, slhdsa::N - 1, slhdsa::N, slhdsa::PUBLIC_KEY_SIZE - 1}) {
        Bytes other_key = public_key;
        other_key[position] ^= 1;
        BOOST_CHECK(!verify(message, context, signature, other_key));
    }

    // A changed bit anywhere in the signature: the randomizer, the FORS
    // signature, and the one-time signature and path of each of the 8 layers.
    std::vector<size_t> positions{0, 31, 32, 63, 5000, 10591};
    for (size_t layer = 0; layer < 8; ++layer) {
        const size_t start = 32 + 10560 + layer * 2400;
        for (const size_t offset : {size_t{0}, size_t{1000}, size_t{2143}, size_t{2144}, size_t{2399}}) positions.push_back(start + offset);
    }
    BOOST_CHECK_EQUAL(positions.back(), slhdsa::SIGNATURE_SIZE - 1);
    for (const size_t position : positions) {
        for (const unsigned char bit : {0x01, 0x80}) {
            Bytes changed = signature;
            changed[position] ^= bit;
            BOOST_CHECK_MESSAGE(!verify(message, context, changed, public_key), position);
        }
    }

    // Another length.
    Bytes shorter(signature.begin(), signature.end() - 1);
    Bytes longer = signature;
    longer.push_back(0);
    BOOST_CHECK(!verify(message, context, shorter, public_key));
    BOOST_CHECK(!verify(message, context, longer, public_key));
    BOOST_CHECK(!verify(message, context, {}, public_key));

    // A context of the greatest length, and one too long.
    const Bytes long_context(slhdsa::MAX_CONTEXT_SIZE, 0x11), too_long(slhdsa::MAX_CONTEXT_SIZE + 1, 0x11);
    BOOST_REQUIRE(slhdsa::Sign(message.data(), message.size(), long_context.data(), long_context.size(), secret_key.data(), nullptr, signature.data()));
    BOOST_CHECK(verify(message, long_context, signature, public_key));
    BOOST_CHECK(!slhdsa::Sign(message.data(), message.size(), too_long.data(), too_long.size(), secret_key.data(), nullptr, again.data()));
    BOOST_CHECK(!verify(message, too_long, signature, public_key));
}

BOOST_AUTO_TEST_SUITE_END()
