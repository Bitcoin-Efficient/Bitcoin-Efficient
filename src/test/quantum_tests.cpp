// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <amount.h>
#include <chainparams.h>
#include <key_io.h>
#include <policy/policy.h>
#include <primitives/transaction.h>
#include <quantumkey.h>
#include <script/interpreter.h>
#include <script/newfield.h>
#include <script/script_error.h>
#include <script/sigcache.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <script/standard.h>
#include <serialize.h>
#include <test/util/setup_common.h>
#include <util/strencodings.h>
#include <version.h>

#include <boost/test/unit_test.hpp>

#include <functional>
#include <string>
#include <vector>

namespace {
using valtype = std::vector<unsigned char>;

/** Sign as a node whose chain tip is above the fork height does. */
class BTCESigning
{
    const bool m_previous;

public:
    BTCESigning() : m_previous(BTCESigHashSigning()) { SetBTCESigHashSigning(true); }
    ~BTCESigning() { SetBTCESigHashSigning(m_previous); }
};

QuantumKey KeyOfSeed(unsigned char first)
{
    std::vector<unsigned char> seed(QuantumKey::SEED_SIZE);
    for (size_t i = 0; i < seed.size(); ++i) seed[i] = static_cast<unsigned char>(first + i * 3);
    return QuantumKey::FromSeed(seed);
}

const unsigned int BITCOIN_CONSENSUS_FLAGS = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT;
const unsigned int BTCE_CONSENSUS_FLAGS = BITCOIN_CONSENSUS_FLAGS | SCRIPT_VERIFY_BTCE_SIGHASH | SCRIPT_VERIFY_BTCE_QUANTUM;
const unsigned int BTCE_STANDARD_FLAGS = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_BTCE_SIGHASH | SCRIPT_VERIFY_BTCE_QUANTUM;

/** The script error of an input, SCRIPT_ERR_OK if it is valid. */
ScriptError Check(const CMutableTransaction& tx, const CScript& script_pubkey, CAmount amount, unsigned int flags)
{
    const CTransaction final_tx(tx);
    ScriptError error = SCRIPT_ERR_UNKNOWN_ERROR;
    const bool valid = VerifyScript(tx.vin[0].scriptSig, script_pubkey, &tx.vin[0].scriptWitness, flags, TransactionSignatureChecker(&final_tx, 0, amount), &error);
    BOOST_CHECK_EQUAL(valid, error == SCRIPT_ERR_OK);
    return error;
}
} // namespace

BOOST_FIXTURE_TEST_SUITE(quantum_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(new_field_sequences)
{
    using newfield::Fraction;
    const auto decimal = [](const arith_uint256& value) {
        // arith_uint256 prints in hexadecimal; convert by repeated division.
        arith_uint256 rest = value;
        std::string digits;
        do {
            const arith_uint256 quotient = rest / 10;
            digits.insert(digits.begin(), static_cast<char>('0' + (rest - quotient * 10).GetLow64()));
            rest = quotient;
        } while (rest != 0);
        return digits;
    };
    const auto fraction = [&](const Fraction& value) {
        return value.denominator == 1 ? decimal(value.numerator) : decimal(value.numerator) + "/" + decimal(value.denominator);
    };

    // a(n) = 4^(n^2) + n!, the terms of OEIS A309675.
    const std::vector<std::string> integer_sequence{
        "2", "5", "258", "262150", "4294967320", "1125899906842744", "4722366482869645214416",
        "316912650057057350374175806384", "340282366920938463463374607431768251776",
        "5846006549323611672814739330865132078623730534784",
        "1606938044258990275541962092341162602522202993782792838930176",
        "7067388259113537318333190002971674063309935587502475832486424805210395904",
    };
    // 4 n! / (2!)^n: 4 at n = 0, and not an integer at n = 7.
    const std::vector<std::string> rational_sequence{"4", "2", "2", "3", "6", "15", "45", "315/2", "630", "2835", "14175", "155925/2"};
    // (4 n! / (2!)^n * 2)^n = (2^(3 - n) n!)^n, the table of the proposal.
    const std::vector<std::string> expanded_sequence{
        "1", "4", "16", "216", "20736", "24300000", "531441000000", "307732862434921875",
        "6352787974848537600000000", "6056859925583430808179447000000000",
        "335374958770098170726342426660156250000000000",
        "1324565014607862267179815739325787997632534503936767578125",
    };
    BOOST_REQUIRE_EQUAL(integer_sequence.size(), size_t(newfield::MAX_N + 1));
    for (int n = 0; n <= newfield::MAX_N; ++n) {
        BOOST_REQUIRE(newfield::IntegerSequence(n));
        BOOST_CHECK_EQUAL(decimal(*newfield::IntegerSequence(n)), integer_sequence[n]);
        BOOST_CHECK_EQUAL(fraction(newfield::RationalSequence(n)), rational_sequence[n]);
        BOOST_CHECK_EQUAL(fraction(newfield::ExpandedSequence(n)), expanded_sequence[n]);
        // The expansion is the n-th power of twice the rational sequence, and the rational sequence grows by (n + 1) / 2.
        const Fraction rational = newfield::RationalSequence(n);
        if (n < newfield::MAX_N) {
            const Fraction next = newfield::RationalSequence(n + 1);
            BOOST_CHECK(next.numerator * rational.denominator * 2 == rational.numerator * next.denominator * (n + 1));
        }
    }

    // At n = -1 the factorial is 1 / 0, the sequence has no finite value (the
    // proposal's minus infinity, its lowest value), and so there is no layer
    // below the first: the recursion starts at offset -1 and has 8 layers,
    // as many as the hypertree of the signature.
    BOOST_CHECK_EQUAL(newfield::LOWEST_OFFSET, -1);
    BOOST_CHECK(!newfield::Factorial(-1));
    BOOST_CHECK(!newfield::IntegerSequence(-1));
    BOOST_CHECK(!newfield::IntegerSequence(-2));
    BOOST_CHECK(*newfield::Factorial(0) == 1);
    BOOST_CHECK_EQUAL(newfield::LAYERS, 8);

    // Numbers enter the hashes as 32 bytes, most significant first.
    BOOST_CHECK_EQUAL(HexStr(newfield::BigEndian(*newfield::IntegerSequence(3))), "0000000000000000000000000000000000000000000000000000000000040006");

    // The recursion over eight layers and three paths, computed independently.
    uint256 hash;
    for (int i = 0; i < 32; ++i) *(hash.begin() + i) = i;
    const uint256 digest = newfield::Digest(hash);
    BOOST_CHECK_EQUAL(HexStr(digest), "631119025d69c7ed1678812485856c10147f6a9d8860cd7cf42860fb7bac36b4");
    BOOST_CHECK(newfield::Digest(hash) == digest);
    BOOST_CHECK(newfield::Digest(digest) != digest);
    *hash.begin() ^= 1;
    BOOST_CHECK(newfield::Digest(hash) != digest);
}
BOOST_AUTO_TEST_CASE(keys_and_addresses)
{
    BOOST_CHECK(!QuantumKey().IsValid());
    BOOST_CHECK(!QuantumKey().GetPubKey().IsValid());
    BOOST_CHECK(!QuantumKey::FromSeed(std::vector<unsigned char>(QuantumKey::SEED_SIZE - 1)).IsValid());
    BOOST_CHECK(!QuantumPubKey(std::vector<unsigned char>(QuantumPubKey::SIZE + 1)).IsValid());

    const QuantumKey key = KeyOfSeed(1);
    const QuantumPubKey pubkey = key.GetPubKey();
    BOOST_REQUIRE(key.IsValid() && pubkey.IsValid());
    BOOST_CHECK(KeyOfSeed(1).GetPubKey() == pubkey);
    BOOST_CHECK(KeyOfSeed(2).GetPubKey() != pubkey);

    // A signature of the key over a message, and nothing else, verifies.
    const uint256 message = uint256S("11");
    std::vector<unsigned char> signature;
    BOOST_REQUIRE(key.Sign(message, signature));
    BOOST_CHECK_EQUAL(signature.size(), QUANTUM_SIGNATURE_SIZE);
    BOOST_CHECK(pubkey.Verify(message, signature));
    BOOST_CHECK(!pubkey.Verify(uint256S("12"), signature));
    BOOST_CHECK(!KeyOfSeed(2).GetPubKey().Verify(message, signature));
    BOOST_CHECK(!QuantumKey().Sign(message, signature));

    // The key the wallet makes from a private key: its seed is two outputs
    // of HMAC-SHA512("BTCE/quantum-key", i || key). Computed independently.
    {
        std::vector<unsigned char> secret(32);
        for (size_t i = 0; i < secret.size(); ++i) secret[i] = static_cast<unsigned char>(i + 1);
        CKey wallet_key;
        wallet_key.Set(secret.begin(), secret.end(), true);
        BOOST_REQUIRE(wallet_key.IsValid());
        const QuantumPubKey derived = QuantumKey::FromKey(wallet_key).GetPubKey();
        BOOST_CHECK_EQUAL(HexStr(Span<const unsigned char>(derived.data(), derived.size())),
                          "8f674b85220bfe51708448736a05b731d36c4d93f62c73bfc985ff9fa549c686df4ee7aac61a6848faec2e75c78f7a7c6996c66e51b1c50d7fdce10a12fac1aa");
        BOOST_CHECK_EQUAL(HexStr(derived.GetProgram()), "48308a6b9bbb5db7068113decc4f075f3952227099f648ba9961816f63f915a1");
        // The same key whether its public key is written compressed or not.
        CKey uncompressed;
        uncompressed.Set(secret.begin(), secret.end(), false);
        BOOST_CHECK(QuantumKey::FromKey(uncompressed).GetPubKey() == derived);
        BOOST_CHECK(!QuantumKey::FromKey(CKey()).IsValid());
    }

    // New wallet addresses use independent derivation keys rather than the
    // ordinary key that may be exposed by a secp256k1 on-chain spend.
    CKey source_key;
    source_key.MakeNewKey(true);
    CKey independent_key_a;
    independent_key_a.MakeNewKey(true);
    CKey independent_key_b;
    independent_key_b.MakeNewKey(true);
    BOOST_CHECK(QuantumKey::FromKey(independent_key_a).GetPubKey() !=
                QuantumKey::FromKey(independent_key_b).GetPubKey());
    BOOST_CHECK(QuantumKey::FromKey(independent_key_a).GetPubKey() !=
                QuantumKey::FromKey(source_key).GetPubKey());

    // The output: witness version 2 with the SHA-256 of the public key.
    const uint256 program = pubkey.GetProgram();
    const CTxDestination destination{WitnessV2Quantum(program)};
    const CScript script = GetScriptForDestination(destination);
    BOOST_CHECK(script == (CScript() << OP_2 << valtype(program.begin(), program.end())));
    BOOST_CHECK_EQUAL(script.size(), 34U);
    std::vector<valtype> solutions;
    BOOST_CHECK(Solver(script, solutions) == TxoutType::WITNESS_V2_QUANTUM);
    BOOST_REQUIRE_EQUAL(solutions.size(), 1U);
    BOOST_CHECK(solutions[0] == valtype(program.begin(), program.end()));
    BOOST_CHECK_EQUAL(GetTxnOutputType(TxoutType::WITNESS_V2_QUANTUM), "witness_v2_quantum");
    CTxDestination extracted;
    BOOST_REQUIRE(ExtractDestination(script, extracted));
    BOOST_CHECK(extracted == destination);
    TxoutType type;
    BOOST_CHECK(IsStandard(script, type));

    // Other witness version 2 programs and other versions are not this type.
    BOOST_CHECK(Solver(CScript() << OP_2 << valtype(20, 1), solutions) == TxoutType::WITNESS_UNKNOWN);
    BOOST_CHECK(Solver(CScript() << OP_3 << valtype(32, 1), solutions) == TxoutType::WITNESS_UNKNOWN);
    BOOST_CHECK(Solver(CScript() << OP_1 << valtype(32, 1), solutions) == TxoutType::WITNESS_V1_TAPROOT);

    // The address: Bech32m, so the letter after the separator is z for version 2.
    const std::string address = EncodeDestination(destination);
    BOOST_CHECK_EQUAL(address.substr(0, 6), "btce1z");
    BOOST_CHECK_EQUAL(address.size(), 64U);
    BOOST_CHECK(DecodeDestination(address) == destination);
    BOOST_CHECK(IsValidDestinationString(address));
    std::string changed = address;
    changed.back() = changed.back() == 'q' ? 'p' : 'q';
    BOOST_CHECK(!IsValidDestinationString(changed));
    // A version 2 program of another size stays an unknown witness program.
    WitnessUnknown unknown;
    unknown.version = 2;
    unknown.length = 20;
    std::fill(unknown.program, unknown.program + 20, 7);
    BOOST_CHECK(DecodeDestination(EncodeDestination(CTxDestination{unknown})) == CTxDestination{unknown});

    // An output to such an address is dust below the cost of the 7.5 kvB it takes to spend it.
    const CFeeRate dust_rate(DUST_RELAY_TX_FEE);
    const CAmount threshold = GetDustThreshold(CTxOut(0, script), dust_rate);
    BOOST_CHECK_EQUAL(threshold, dust_rate.GetFee(43 + 41 + QUANTUM_INPUT_WITNESS_SIZE / 4));
    BOOST_CHECK(threshold > 22000 && threshold < 23000);
    BOOST_CHECK_EQUAL(GetDustThreshold(CTxOut(0, CScript() << OP_1 << valtype(32, 1)), dust_rate), 330);
}

BOOST_AUTO_TEST_CASE(spending)
{
    const QuantumKey key = KeyOfSeed(1);
    const QuantumPubKey pubkey = key.GetPubKey();
    const uint256 program = pubkey.GetProgram();
    const CScript script_pubkey = GetScriptForDestination(WitnessV2Quantum(program));
    const CAmount amount = 5 * COIN;
    FlatSigningProvider keystore;
    keystore.quantum_keys.emplace(program, key);

    CMutableTransaction credit;
    credit.vout.emplace_back(amount, script_pubkey);
    CMutableTransaction unsigned_tx;
    unsigned_tx.vin.emplace_back(COutPoint(credit.GetHash(), 0));
    unsigned_tx.vin.emplace_back(COutPoint(credit.GetHash(), 1));
    unsigned_tx.vout.emplace_back(amount - 100000, CScript() << OP_TRUE);
    unsigned_tx.vout.emplace_back(1000, CScript() << OP_TRUE);

    // A node that is not above the fork height cannot complete the input:
    // without the rule the output is an unknown witness program.
    CMutableTransaction tx = unsigned_tx;
    BOOST_CHECK(!SignSignature(keystore, script_pubkey, tx, 0, amount, SIGHASH_ALL));

    const BTCESigning signing;
    tx = unsigned_tx;
    BOOST_REQUIRE(SignSignature(keystore, script_pubkey, tx, 0, amount, SIGHASH_ALL));
    BOOST_CHECK(tx.vin[0].scriptSig.empty());
    const std::vector<valtype>& witness = tx.vin[0].scriptWitness.stack;
    BOOST_REQUIRE_EQUAL(witness.size(), 2U);
    BOOST_CHECK_EQUAL(witness[0].size(), QUANTUM_SIGNATURE_SIZE + 1);
    BOOST_CHECK_EQUAL(witness[0].back(), SIGHASH_ALL);
    BOOST_CHECK(witness[1] == valtype(pubkey.begin(), pubkey.end()));
    BOOST_CHECK_EQUAL(GetSerializeSize(witness, PROTOCOL_VERSION), QUANTUM_INPUT_WITNESS_SIZE);

    // Valid under Bitcoin Efficient's rules, by consensus and by policy.
    BOOST_CHECK_EQUAL(Check(tx, script_pubkey, amount, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(Check(tx, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_OK);
    // Without the rule, as below the fork height and on Bitcoin, the program is unknown: anyone can spend it, and policy does not relay it.
    BOOST_CHECK_EQUAL(Check(tx, script_pubkey, amount, BITCOIN_CONSENSUS_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(Check(tx, script_pubkey, amount, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM);
    {
        CMutableTransaction unsigned_spend = tx;
        unsigned_spend.vin[0].scriptWitness.stack = {valtype{1}};
        BOOST_CHECK_EQUAL(Check(unsigned_spend, script_pubkey, amount, BITCOIN_CONSENSUS_FLAGS), SCRIPT_ERR_OK);
        BOOST_CHECK_EQUAL(Check(unsigned_spend, script_pubkey, amount, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    }

    // The signature cache gives the same answers.
    {
        const CTransaction final_tx(tx);
        PrecomputedTransactionData txdata(final_tx);
        for (int i = 0; i < 3; ++i) {
            ScriptError error;
            BOOST_CHECK(VerifyScript(tx.vin[0].scriptSig, script_pubkey, &tx.vin[0].scriptWitness, BTCE_STANDARD_FLAGS, CachingTransactionSignatureChecker(&final_tx, 0, amount, i < 2, txdata), &error));
            BOOST_CHECK(!VerifyScript(tx.vin[0].scriptSig, script_pubkey, &tx.vin[0].scriptWitness, BTCE_STANDARD_FLAGS, CachingTransactionSignatureChecker(&final_tx, 0, amount + 1, i < 2, txdata), &error));
            BOOST_CHECK_EQUAL(error, SCRIPT_ERR_QUANTUM_SIG);
        }
    }

    // What the signature commits to: the amount, the outputs, the inputs, the input's position.
    BOOST_CHECK_EQUAL(Check(tx, script_pubkey, amount + 1, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_QUANTUM_SIG);
    for (const auto& change : std::vector<std::function<void(CMutableTransaction&)>>{
             [](CMutableTransaction& t) { t.vout[0].nValue -= 1; },
             [](CMutableTransaction& t) { t.vout[1].scriptPubKey << OP_NOP; },
             [](CMutableTransaction& t) { t.vout.pop_back(); },
             [](CMutableTransaction& t) { t.vin[1].prevout.n = 2; },
             [](CMutableTransaction& t) { t.vin[0].nSequence -= 1; },
             [](CMutableTransaction& t) { t.vin[1].nSequence -= 1; },
             [](CMutableTransaction& t) { t.nLockTime = 1; },
             [](CMutableTransaction& t) { t.nVersion = 1; },
             [](CMutableTransaction& t) { t.vin[0].scriptWitness.stack[0][0] ^= 1; },
             [](CMutableTransaction& t) { t.vin[0].scriptWitness.stack[0][QUANTUM_SIGNATURE_SIZE - 1] ^= 0x80; },
             [](CMutableTransaction& t) { t.vin[0].scriptWitness.stack[0].back() = SIGHASH_ALL | SIGHASH_ANYONECANPAY; },
             [](CMutableTransaction& t) { t.vin[0].scriptWitness.stack[0].back() = SIGHASH_NONE; },
         }) {
        CMutableTransaction changed = tx;
        change(changed);
        BOOST_CHECK_EQUAL(Check(changed, script_pubkey, amount, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_QUANTUM_SIG);
    }
    // The script of another output with the same key signs something else.
    {
        const CScript other_script = CScript() << OP_2 << valtype(program.begin(), program.end()) << OP_NOP;
        CMutableTransaction changed = tx;
        BOOST_CHECK(Check(changed, other_script, amount, BTCE_CONSENSUS_FLAGS) != SCRIPT_ERR_OK);
    }

    // The form of the witness.
    const auto with_witness = [&](std::vector<valtype> stack) {
        CMutableTransaction changed = tx;
        changed.vin[0].scriptWitness.stack = std::move(stack);
        return Check(changed, script_pubkey, amount, BTCE_CONSENSUS_FLAGS);
    };
    valtype shorter(witness[0].begin() + 1, witness[0].end());
    valtype longer = witness[0];
    longer.insert(longer.begin(), 0);
    valtype no_type(witness[0].begin(), witness[0].end() - 1);
    BOOST_CHECK_EQUAL(with_witness({shorter, witness[1]}), SCRIPT_ERR_QUANTUM_SIG_SIZE);
    BOOST_CHECK_EQUAL(with_witness({longer, witness[1]}), SCRIPT_ERR_QUANTUM_SIG_SIZE);
    BOOST_CHECK_EQUAL(with_witness({no_type, witness[1]}), SCRIPT_ERR_QUANTUM_SIG_SIZE);
    BOOST_CHECK_EQUAL(with_witness({valtype{}, witness[1]}), SCRIPT_ERR_QUANTUM_SIG_SIZE);
    for (const unsigned char hash_type : {0x00, 0x04, 0x41, 0x80, 0x84, 0xff}) {
        valtype typed = witness[0];
        typed.back() = hash_type;
        BOOST_CHECK_EQUAL(with_witness({typed, witness[1]}), SCRIPT_ERR_QUANTUM_SIG_HASHTYPE);
    }
    BOOST_CHECK_EQUAL(with_witness({}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    BOOST_CHECK_EQUAL(with_witness({witness[0]}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    BOOST_CHECK_EQUAL(with_witness({witness[1], witness[0]}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    BOOST_CHECK_EQUAL(with_witness({witness[0], witness[1], valtype{}}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    BOOST_CHECK_EQUAL(with_witness({valtype{}, witness[0], witness[1]}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    BOOST_CHECK_EQUAL(with_witness({witness[0], valtype(witness[1].begin(), witness[1].end() - 1)}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    // Another key, even with a valid signature of its own.
    {
        const QuantumKey other = KeyOfSeed(2);
        const QuantumPubKey other_pubkey = other.GetPubKey();
        BOOST_CHECK_EQUAL(with_witness({witness[0], valtype(other_pubkey.begin(), other_pubkey.end())}), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
        FlatSigningProvider other_keystore;
        other_keystore.quantum_keys.emplace(other_pubkey.GetProgram(), other);
        CMutableTransaction other_tx = unsigned_tx;
        BOOST_REQUIRE(SignSignature(other_keystore, GetScriptForDestination(WitnessV2Quantum(other_pubkey.GetProgram())), other_tx, 0, amount, SIGHASH_ALL));
        BOOST_CHECK_EQUAL(with_witness(other_tx.vin[0].scriptWitness.stack), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    }
    // Nothing may be in the scriptSig.
    {
        CMutableTransaction changed = tx;
        changed.vin[0].scriptSig = CScript() << OP_0;
        BOOST_CHECK_EQUAL(Check(changed, script_pubkey, amount, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_WITNESS_MALLEATED);
    }
    // Inside pay-to-script-hash the program is not a post-quantum output.
    {
        const CScript p2sh = GetScriptForDestination(ScriptHash(script_pubkey));
        CMutableTransaction changed = tx;
        changed.vin[0].scriptSig = CScript() << valtype(script_pubkey.begin(), script_pubkey.end());
        changed.vin[0].scriptWitness.stack = {valtype{1}};
        BOOST_CHECK_EQUAL(Check(changed, p2sh, amount, BTCE_CONSENSUS_FLAGS), SCRIPT_ERR_OK);
        BOOST_CHECK_EQUAL(Check(changed, p2sh, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM);
        CMutableTransaction signed_p2sh = unsigned_tx;
        BOOST_CHECK(!SignSignature(keystore, p2sh, signed_p2sh, 0, amount, SIGHASH_ALL));
    }

    // The other hash types leave what they leave in Bitcoin's witness version 0.
    {
        CMutableTransaction single = unsigned_tx;
        BOOST_REQUIRE(SignSignature(keystore, script_pubkey, single, 0, amount, SIGHASH_SINGLE | SIGHASH_ANYONECANPAY));
        BOOST_CHECK_EQUAL(single.vin[0].scriptWitness.stack[0].back(), SIGHASH_SINGLE | SIGHASH_ANYONECANPAY);
        BOOST_CHECK_EQUAL(Check(single, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_OK);
        single.vout[1].nValue += 1;
        single.vin[1].prevout.n = 7;
        single.vin.emplace_back(COutPoint(credit.GetHash(), 3));
        BOOST_CHECK_EQUAL(Check(single, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_OK);
        single.vout[0].nValue += 1;
        BOOST_CHECK_EQUAL(Check(single, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_QUANTUM_SIG);

        CMutableTransaction none = unsigned_tx;
        BOOST_REQUIRE(SignSignature(keystore, script_pubkey, none, 0, amount, SIGHASH_NONE));
        none.vout.clear();
        BOOST_CHECK_EQUAL(Check(none, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_OK);
        none.vin[1].prevout.n = 7;
        BOOST_CHECK_EQUAL(Check(none, script_pubkey, amount, BTCE_STANDARD_FLAGS), SCRIPT_ERR_QUANTUM_SIG);

        CMutableTransaction invalid_type = unsigned_tx;
        BOOST_CHECK(!SignSignature(keystore, script_pubkey, invalid_type, 0, amount, 0));
    }

    // Without the key nothing is signed; with the public key alone the size of the input is known.
    {
        CMutableTransaction unsignable = unsigned_tx;
        BOOST_CHECK(!SignSignature(FlatSigningProvider(), script_pubkey, unsignable, 0, amount, SIGHASH_ALL));
        BOOST_CHECK(unsignable.vin[0].scriptWitness.IsNull());
        SignatureData dummy;
        BOOST_CHECK(ProduceSignature(keystore, DUMMY_MAXIMUM_SIGNATURE_CREATOR, script_pubkey, dummy));
        BOOST_CHECK_EQUAL(GetSerializeSize(dummy.scriptWitness.stack, PROTOCOL_VERSION), QUANTUM_INPUT_WITNESS_SIZE);
        BOOST_CHECK(IsSolvable(keystore, script_pubkey));
        BOOST_CHECK(!IsSolvable(FlatSigningProvider(), script_pubkey));
        BOOST_CHECK(IsSegWitOutput(keystore, script_pubkey));
    }

    // An input that is already signed is left as it is by a signer without the key.
    {
        SignatureData existing = DataFromTransaction(tx, 0, CTxOut(amount, script_pubkey));
        BOOST_CHECK(existing.complete);
        BOOST_CHECK(existing.scriptWitness.stack == witness);
    }
}

BOOST_AUTO_TEST_SUITE_END()
