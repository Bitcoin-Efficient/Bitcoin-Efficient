// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <amount.h>
#include <chainparamsbase.h>
#include <clientversion.h>
#include <consensus/params.h>
#include <interfaces/node.h>
#include <key.h>
#include <policy/policy.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <script/standard.h>
#include <test/util/setup_common.h>
#include <tinyformat.h>
#include <util/strencodings.h>
#include <util/time.h>
#include <validation.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(btce_tests, BasicTestingSetup)

namespace {

/** Select the message transactions are signed with for the lifetime of the object. */
class SigningMode
{
    const bool m_previous;

public:
    explicit SigningMode(bool btce) : m_previous(BTCESigHashSigning()) { SetBTCESigHashSigning(btce); }
    ~SigningMode() { SetBTCESigHashSigning(m_previous); }
};

/** A regtest chain whose genesis block is the fork block. */
struct ForkAtGenesisSetup : public TestingSetup {
    ForkAtGenesisSetup() : TestingSetup(CBaseChainParams::REGTEST, {"-btceforkheight=0", "-pocpretarget"}) {}
};

} // namespace

BOOST_FIXTURE_TEST_CASE(node_status, ForkAtGenesisSetup)
{
    // What the GUI shows about the fork comes from the node interface.
    const std::unique_ptr<interfaces::Node> node = interfaces::MakeNode(&m_node);
    const int64_t fork_time = Params().GenesisBlock().GetBlockTime();

    SetMockTime(fork_time + 600);
    interfaces::BTCEStatus status = node->getBTCEStatus();
    BOOST_CHECK(status.has_fork);
    BOOST_CHECK_EQUAL(status.fork_height, 0);
    BOOST_CHECK_EQUAL(status.tip_height, 0);
    BOOST_CHECK(status.active);
    BOOST_CHECK(!status.tip_is_post);
    BOOST_CHECK_EQUAL(status.post_blocks, 0);
    // Both lanes at their initial target, 0x1e7fffff.
    const double initial = 65535.0 / 8388607.0 / 256.0;
    BOOST_CHECK_CLOSE(status.hashcash_difficulty, initial, 0.0001);
    BOOST_CHECK_CLOSE(status.post_difficulty, initial, 0.0001);

    // A day past the grace period without a block, both are half as hard.
    SetMockTime(fork_time + 7200 + 86400);
    status = node->getBTCEStatus();
    BOOST_CHECK_CLOSE(status.hashcash_difficulty, initial / 2, 0.01);
    BOOST_CHECK_CLOSE(status.post_difficulty, initial / 2, 0.01);
    SetMockTime(0);
}

BOOST_FIXTURE_TEST_CASE(node_status_without_fork, RegTestingSetup)
{
    const std::unique_ptr<interfaces::Node> node = interfaces::MakeNode(&m_node);
    const interfaces::BTCEStatus status = node->getBTCEStatus();
    BOOST_CHECK(!status.has_fork);
    BOOST_CHECK(!status.active);
}

BOOST_AUTO_TEST_CASE(versions)
{
    // What the programs, peers and RPC clients are shown is Bitcoin Efficient's own version.
    BOOST_CHECK_EQUAL(BTCE_VERSION, 10000 * CLIENT_VERSION_MAJOR + 100 * CLIENT_VERSION_MINOR + CLIENT_VERSION_BUILD);
    BOOST_CHECK_EQUAL(FormatFullVersion().rfind("v" PACKAGE_VERSION, 0), 0U);
    if (CLIENT_VERSION_IS_RELEASE) BOOST_CHECK_EQUAL(FormatFullVersion(), "v" PACKAGE_VERSION);
    BOOST_CHECK_EQUAL(FormatSubVersion(CLIENT_NAME, BTCE_VERSION, {}),
                      strprintf("/BitcoinEfficient:%d.%d.%d/", CLIENT_VERSION_MAJOR, CLIENT_VERSION_MINOR, CLIENT_VERSION_BUILD));
    // Files on disk keep the numbering of the code their formats come from.
    // Inherited code compares it with these versions of that history.
    BOOST_CHECK_EQUAL(CLIENT_VERSION, 219900);
    BOOST_CHECK(CLIENT_VERSION >= 149900); // format of the fee estimates file
    BOOST_CHECK(CLIENT_VERSION != 40000 && CLIENT_VERSION != 50000); // wallets that need a rewrite
}

BOOST_AUTO_TEST_CASE(sighash_message)
{
    uint256 sighash;
    for (int i = 0; i < 32; ++i) *(sighash.begin() + i) = i;
    const uint256 message = BTCESignatureHash(sighash);
    // SHA256(SHA256("BTCE/sighash") || SHA256("BTCE/sighash") || sighash), computed independently.
    BOOST_CHECK_EQUAL(HexStr(Span<const unsigned char>(message.begin(), message.end())), "96c1cfab674e62bc10fee37924d9ca8428b594e8ea55a6298e32104eab8911a2");
    BOOST_CHECK(BTCESignatureHash(message) != message);
}

BOOST_AUTO_TEST_CASE(replay_protection)
{
    CKey key;
    key.MakeNewKey(true);
    FillableSigningProvider keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CAmount amount = 1 * COIN;

    // Signing is off unless a chain tip above the fork height turned it on.
    BOOST_CHECK(!BTCESigHashSigning());
    BOOST_CHECK_EQUAL(SigningScriptVerifyFlags(), STANDARD_SCRIPT_VERIFY_FLAGS);

    // Legacy and witness v0 signatures each verify under exactly one rule set.
    for (const CScript& script_pubkey : {GetScriptForDestination(PKHash(key.GetPubKey())), GetScriptForDestination(WitnessV0KeyHash(key.GetPubKey()))}) {
        CMutableTransaction credit;
        credit.vout.emplace_back(amount, script_pubkey);
        CMutableTransaction spend;
        spend.vin.emplace_back(COutPoint(credit.GetHash(), 0));
        spend.vout.emplace_back(amount - 1000, CScript() << OP_TRUE);

        for (const bool btce : {false, true}) {
            CMutableTransaction tx = spend;
            {
                const SigningMode mode(btce);
                BOOST_CHECK_EQUAL(SigningScriptVerifyFlags(), STANDARD_SCRIPT_VERIFY_FLAGS | (btce ? SCRIPT_VERIFY_BTCE_SIGHASH : 0U));
                BOOST_REQUIRE(SignSignature(keystore, script_pubkey, tx, 0, amount, SIGHASH_ALL));
            }
            const CTransaction signed_tx(tx);
            const TransactionSignatureChecker checker(&signed_tx, 0, amount);
            const unsigned int bitcoin_flags = STANDARD_SCRIPT_VERIFY_FLAGS;
            const unsigned int btce_flags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_BTCE_SIGHASH;
            BOOST_CHECK_EQUAL(VerifyScript(tx.vin[0].scriptSig, script_pubkey, &tx.vin[0].scriptWitness, bitcoin_flags, checker), !btce);
            BOOST_CHECK_EQUAL(VerifyScript(tx.vin[0].scriptSig, script_pubkey, &tx.vin[0].scriptWitness, btce_flags, checker), btce);
        }
    }
    BOOST_CHECK(!BTCESigHashSigning());
}

BOOST_AUTO_TEST_CASE(creator_share)
{
    Consensus::Params params;
    params.BTCEForkHeight = 100;

    // No creator script, no share.
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(50 * COIN, 101, params), 0);

    params.BTCECreatorScript = {OP_TRUE};
    // Only blocks above the fork height pay it.
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(50 * COIN, 99, params), 0);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(50 * COIN, 100, params), 0);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(50 * COIN, 101, params), 250000000);

    // Five percent of the reward, rounded down.
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(312500000, 101, params), 15625000);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(312500000 + 123456, 101, params), 15631172);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(100, 101, params), 5);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(99, 101, params), 4);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(20, 101, params), 1);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(19, 101, params), 0);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(0, 101, params), 0);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(-1, 101, params), 0);
    BOOST_CHECK_EQUAL(GetBTCECreatorShare(MAX_MONEY, 101, params), MAX_MONEY / 20);
    for (CAmount reward = 1; reward < MAX_MONEY; reward = reward * 7 + 3) {
        BOOST_CHECK_EQUAL(GetBTCECreatorShare(reward, 101, params), reward * 5 / 100);
    }
}

BOOST_AUTO_TEST_SUITE_END()
