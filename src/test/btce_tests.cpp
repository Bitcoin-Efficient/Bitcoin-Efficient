// Copyright (c) 2021-Present The Bitcoin Efficient developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <amount.h>
#include <chainparams.h>
#include <chainparamsbase.h>
#include <clientversion.h>
#include <consensus/params.h>
#include <core_io.h>
#include <interfaces/node.h>
#include <key.h>
#include <net.h>
#include <netmessagemaker.h>
#include <policy/feerate.h>
#include <policy/policy.h>
#include <primitives/transaction.h>
#include <protocol.h>
#include <rpc/util.h>
#include <script/interpreter.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <script/standard.h>
#include <test/util/setup_common.h>
#include <tinyformat.h>
#include <univalue.h>
#include <util/moneystr.h>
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

/** Write and read amounts in BTCE for the lifetime of the object, as the programs do. The other tests use units of COIN satoshis. */
class AmountsInBTCE
{
public:
    AmountsInBTCE() { SelectMoneyUnit(true); }
    ~AmountsInBTCE() { SelectMoneyUnit(false); }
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
                BOOST_CHECK_EQUAL(SigningScriptVerifyFlags(), STANDARD_SCRIPT_VERIFY_FLAGS | (btce ? SCRIPT_VERIFY_BTCE_SIGHASH | SCRIPT_VERIFY_BTCE_QUANTUM : 0U));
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

BOOST_AUTO_TEST_CASE(v11_creator_output)
{
    const CScript creator = CScript() << OP_2 << std::vector<unsigned char>(32);

    CMutableTransaction one;
    one.vout.emplace_back(100, creator);
    BOOST_CHECK(CheckV11CreatorOutput(CTransaction(one), creator, 100));

    CMutableTransaction split;
    split.vout.emplace_back(60, creator);
    split.vout.emplace_back(40, creator);
    BOOST_CHECK(!CheckV11CreatorOutput(CTransaction(split), creator, 100));

    CMutableTransaction wrong;
    wrong.vout.emplace_back(99, creator);
    BOOST_CHECK(!CheckV11CreatorOutput(CTransaction(wrong), creator, 100));

    CMutableTransaction absent;
    absent.vout.emplace_back(100, CScript());
    BOOST_CHECK(!CheckV11CreatorOutput(CTransaction(absent), creator, 100));
}

BOOST_AUTO_TEST_CASE(v11_creator_output)
{
    const CScript creator = CScript() << OP_2 << std::vector<unsigned char>(32);

    CMutableTransaction one;
    one.vout.emplace_back(100, creator);
    CTransaction coinbase_one(one);
    BOOST_CHECK(CheckV11CreatorOutput(coinbase_one, creator, 100));

    CMutableTransaction split;
    split.vout.emplace_back(60, creator);
    split.vout.emplace_back(40, creator);
    CTransaction coinbase_split(split);
    BOOST_CHECK(!CheckV11CreatorOutput(coinbase_split, creator, 100));

    CMutableTransaction wrong;
    wrong.vout.emplace_back(99, creator);
    CTransaction coinbase_wrong(wrong);
    BOOST_CHECK(!CheckV11CreatorOutput(coinbase_wrong, creator, 100));

    CMutableTransaction absent;
    absent.vout.emplace_back(100, CScript());
    CTransaction coinbase_absent(absent);
    BOOST_CHECK(!CheckV11CreatorOutput(coinbase_absent, creator, 100));
}

BOOST_AUTO_TEST_CASE(bitcoin_history_connections)
{
    // Where the nodes of the Bitcoin network are found and how they are spoken to.
    const CChainParams& params = Params();
    const unsigned char bitcoin_start[4] = {0xf9, 0xbe, 0xb4, 0xd9};
    BOOST_CHECK(memcmp(params.BitcoinHistoryMessageStart(), bitcoin_start, 4) == 0);
    BOOST_CHECK(memcmp(params.MessageStart(), bitcoin_start, 4) != 0);
    BOOST_CHECK_EQUAL(params.BitcoinHistoryPort(), 8333);
    BOOST_CHECK_EQUAL(params.BitcoinHistorySeeds().size(), 10U);
    BOOST_CHECK(CreateChainParams(gArgs, CBaseChainParams::REGTEST)->BitcoinHistorySeeds().empty());
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::BITCOIN_HISTORY), "bitcoin-history");

    // Of all message types, only these are sent to such a node.
    std::set<std::string> requests;
    for (const std::string& type : getAllNetMessageTypes()) {
        if (IsBitcoinHistoryRequest(type)) requests.insert(type);
    }
    BOOST_CHECK(requests == std::set<std::string>({NetMsgType::VERSION, NetMsgType::VERACK, NetMsgType::PING, NetMsgType::PONG, NetMsgType::GETHEADERS, NetMsgType::GETDATA}));

    const CAddress addr{CService{}, NODE_NONE};
    CNode history{0, ServiceFlags(NODE_NETWORK | NODE_WITNESS), INVALID_SOCKET, addr, 0, 0, CAddress(), "", ConnectionType::BITCOIN_HISTORY, false};
    CNode ordinary{1, ServiceFlags(NODE_NETWORK | NODE_WITNESS), INVALID_SOCKET, addr, 0, 0, CAddress(), "", ConnectionType::OUTBOUND_FULL_RELAY, false};

    // No transactions and no addresses are relayed with it, it is not one
    // of our own network's outbound peers, and it must serve blocks.
    BOOST_CHECK(history.IsBitcoinHistoryConn());
    BOOST_CHECK(history.m_tx_relay == nullptr);
    BOOST_CHECK(!history.RelayAddrsWithConn());
    BOOST_CHECK(!history.IsOutboundOrBlockRelayConn());
    BOOST_CHECK(!history.IsBlockOnlyConn());
    BOOST_CHECK(!history.IsFullOutboundConn());
    BOOST_CHECK(history.ExpectServicesFromConn());
    BOOST_CHECK(!ordinary.IsBitcoinHistoryConn());
    BOOST_CHECK(ordinary.m_tx_relay != nullptr);

    // Whatever is pushed, only requests reach it, framed with Bitcoin's
    // message start; our own peers get ours.
    CConnman connman{0x1337, 0x1337};
    const CNetMsgMaker maker{PROTOCOL_VERSION};
    const auto first_header = [](CNode& node) {
        LOCK(node.cs_vSend);
        return node.vSendMsg.empty() ? std::vector<unsigned char>{} : node.vSendMsg.front();
    };
    connman.PushMessage(&history, maker.Make(NetMsgType::SENDHEADERS));
    connman.PushMessage(&history, maker.Make(NetMsgType::INV, std::vector<CInv>{CInv{MSG_BLOCK, uint256S("01")}}));
    connman.PushMessage(&history, maker.Make(NetMsgType::HEADERS, std::vector<CBlock>{}));
    connman.PushMessage(&history, maker.Make(NetMsgType::GETADDR));
    BOOST_CHECK(first_header(history).empty());
    connman.PushMessage(&history, maker.Make(NetMsgType::GETHEADERS, CBlockLocator(), uint256()));
    const std::vector<unsigned char> to_bitcoin{first_header(history)};
    BOOST_REQUIRE_EQUAL(to_bitcoin.size(), size_t{CMessageHeader::HEADER_SIZE});
    BOOST_CHECK(memcmp(to_bitcoin.data(), bitcoin_start, 4) == 0);
    connman.PushMessage(&ordinary, maker.Make(NetMsgType::SENDHEADERS));
    const std::vector<unsigned char> to_ours{first_header(ordinary)};
    BOOST_REQUIRE_EQUAL(to_ours.size(), size_t{CMessageHeader::HEADER_SIZE});
    BOOST_CHECK(memcmp(to_ours.data(), params.MessageStart(), 4) == 0);

    // A connection of one kind does not take messages framed for the other.
    const auto accepts = [](const CMessageHeader::MessageStartChars& start, const std::vector<unsigned char>& header) {
        V1TransportDeserializer deserializer{start, NodeId{0}, SER_NETWORK, INIT_PROTO_VERSION};
        Span<const uint8_t> bytes{header};
        return deserializer.Read(bytes) >= 0;
    };
    BOOST_CHECK(accepts(params.BitcoinHistoryMessageStart(), to_bitcoin));
    BOOST_CHECK(!accepts(params.BitcoinHistoryMessageStart(), to_ours));
    BOOST_CHECK(accepts(params.MessageStart(), to_ours));
    BOOST_CHECK(!accepts(params.MessageStart(), to_bitcoin));
}

BOOST_AUTO_TEST_CASE(btce_unit)
{
    // One BTCE is 100,000 satoshis, a thousandth of a bitcoin, and the supply
    // limit of 21 million bitcoins is 21 billion BTCE.
    BOOST_CHECK_EQUAL(BTCE_COIN, 100000);
    BOOST_CHECK_EQUAL(BTCE_COIN * 1000, COIN);
    BOOST_CHECK_EQUAL(MAX_MONEY, CAmount{21000000000} * BTCE_COIN);
    BOOST_CHECK_EQUAL(MAX_MONEY, CAmount{2100000000000000});

    // The fixture of the tests inherited from Bitcoin Core counts in bitcoins.
    BOOST_CHECK_EQUAL(GetMoneyUnit().coin, COIN);
    BOOST_CHECK_EQUAL(GetMoneyUnit().decimals, 8);
    BOOST_CHECK_EQUAL(FormatMoney(COIN), "1.00");
    BOOST_CHECK_EQUAL(ValueFromAmount(1).getValStr(), "0.00000001");

    const CAmount subsidy_at_fork{GetBlockSubsidy(4 * 210000, Params().GetConsensus())};
    BOOST_CHECK_EQUAL(subsidy_at_fork, 312500000);
    CAmount parsed{0};
    {
        const AmountsInBTCE btce;
        BOOST_CHECK_EQUAL(GetMoneyUnit().coin, BTCE_COIN);
        BOOST_CHECK_EQUAL(GetMoneyUnit().decimals, 5);

        // Options and messages.
        BOOST_CHECK_EQUAL(FormatMoney(0), "0.00");
        BOOST_CHECK_EQUAL(FormatMoney(1), "0.00001");
        BOOST_CHECK_EQUAL(FormatMoney(BTCE_COIN), "1.00");
        BOOST_CHECK_EQUAL(FormatMoney(COIN), "1000.00");
        BOOST_CHECK_EQUAL(FormatMoney(-COIN - 1), "-1000.00001");
        BOOST_CHECK_EQUAL(FormatMoney(subsidy_at_fork), "3125.00");
        BOOST_CHECK_EQUAL(FormatMoney(50 * COIN), "50000.00");
        BOOST_CHECK_EQUAL(FormatMoney(MAX_MONEY), "21000000000.00");
        BOOST_CHECK(ParseMoney("1", parsed) && parsed == BTCE_COIN);
        BOOST_CHECK(ParseMoney("0.00001", parsed) && parsed == 1);
        BOOST_CHECK(ParseMoney("1000", parsed) && parsed == COIN);
        BOOST_CHECK(ParseMoney("3125.5", parsed) && parsed == 312550000);
        BOOST_CHECK(ParseMoney("21000000000", parsed) && parsed == MAX_MONEY);
        BOOST_CHECK(ParseMoney("9999999999999.99999", parsed) && parsed == CAmount{999999999999999999});
        BOOST_CHECK(!ParseMoney("0.000001", parsed));
        BOOST_CHECK(!ParseMoney("0.00000001", parsed));
        BOOST_CHECK(!ParseMoney("10000000000000", parsed));

        // The RPC interface and JSON output.
        BOOST_CHECK_EQUAL(ValueFromAmount(0).getValStr(), "0.00000");
        BOOST_CHECK_EQUAL(ValueFromAmount(1).getValStr(), "0.00001");
        BOOST_CHECK_EQUAL(ValueFromAmount(-1).getValStr(), "-0.00001");
        BOOST_CHECK_EQUAL(ValueFromAmount(BTCE_COIN).getValStr(), "1.00000");
        BOOST_CHECK_EQUAL(ValueFromAmount(COIN).getValStr(), "1000.00000");
        BOOST_CHECK_EQUAL(ValueFromAmount(subsidy_at_fork).getValStr(), "3125.00000");
        BOOST_CHECK_EQUAL(ValueFromAmount(MAX_MONEY).getValStr(), "21000000000.00000");
        BOOST_CHECK_EQUAL(AmountFromValue(UniValue(UniValue::VNUM, "0.00001")), 1);
        BOOST_CHECK_EQUAL(AmountFromValue(UniValue(UniValue::VNUM, "1")), BTCE_COIN);
        BOOST_CHECK_EQUAL(AmountFromValue(UniValue(UniValue::VSTR, "1000")), COIN);
        BOOST_CHECK_EQUAL(AmountFromValue(UniValue(UniValue::VNUM, "21000000000")), MAX_MONEY);
        BOOST_CHECK_THROW(AmountFromValue(UniValue(UniValue::VNUM, "0.000001")), UniValue);
        BOOST_CHECK_THROW(AmountFromValue(UniValue(UniValue::VNUM, "0.00000001")), UniValue);
        BOOST_CHECK_THROW(AmountFromValue(UniValue(UniValue::VNUM, "21000000000.00001")), UniValue);
        BOOST_CHECK_THROW(AmountFromValue(UniValue(UniValue::VNUM, "-0.00001")), UniValue);
        // A number that is not an amount of coins keeps its own precision.
        BOOST_CHECK_EQUAL(AmountFromValue(UniValue(UniValue::VNUM, "1.234"), 8), 123400000);
        BOOST_CHECK_EQUAL(CFeeRate(AmountFromValue(UniValue(UniValue::VNUM, "1.234"), 8), COIN).GetFeePerK(), 1234);

        // Fee rates and debugging text.
        BOOST_CHECK_EQUAL(CFeeRate(1000).ToString(), "0.01000 BTCE/kvB");
        BOOST_CHECK_EQUAL(CFeeRate(1000).ToString(FeeEstimateMode::SAT_VB), "1.000 sat/vB");
        BOOST_CHECK_EQUAL(CFeeRate(1).ToString(), "0.00001 BTCE/kvB");
        BOOST_CHECK(CTxOut(COIN, CScript() << OP_TRUE).ToString().find("nValue=1000.00000,") != std::string::npos);

        // What is written is read back as the same number of satoshis.
        for (CAmount amount = 0; amount <= MAX_MONEY; amount = amount * 7 + 3) {
            BOOST_CHECK(ParseMoney(FormatMoney(amount), parsed) && parsed == amount);
            BOOST_CHECK_EQUAL(AmountFromValue(ValueFromAmount(amount)), amount);
        }
    }
    // The same satoshis in the other unit are a thousandth of the number.
    BOOST_CHECK_EQUAL(GetMoneyUnit().coin, COIN);
    BOOST_CHECK_EQUAL(FormatMoney(subsidy_at_fork), "3.125");
    BOOST_CHECK_EQUAL(CFeeRate(1000).ToString(), "0.00001000 BTCE/kvB");
    BOOST_CHECK(ParseMoney("0.00000001", parsed) && parsed == 1);
}

BOOST_AUTO_TEST_SUITE_END()
