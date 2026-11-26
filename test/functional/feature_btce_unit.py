#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the unit amounts are written in.

One BTCE is 100,000 satoshis, so amounts have five decimal places and the limit
of 2,100,000,000,000,000 satoshis is 21 billion BTCE. Blocks and transactions
hold satoshis and are untouched: a balance carried over from Bitcoin is the same
number of satoshis and reads as a thousand times the number of bitcoins.

Node 0 counts in BTCE, as every node on the main network does. Node 1 runs with
-btceunit=0, as the tests inherited from Bitcoin Core do, and counts the same
satoshis in units of 100,000,000. Both follow one chain.
"""
import os
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.test_node import ErrorMatch
from test_framework.util import (
    assert_equal,
    assert_fee_amount,
    assert_raises_rpc_error,
)

BTCE_COIN = 100000
BITCOIN_COIN = 100000000
SUPPLY_LIMIT_SATOSHIS = 2100000000000000
RELAY = ["-whitelist=noban@127.0.0.1"]
BTCE_UNIT = ["-btceunit=1"] + RELAY


def written(amount):
    """An amount as the node wrote it: Decimal keeps the digits, and str() would give 1E-8."""
    return "{:f}".format(amount)


def places(amount):
    """The number of decimal places an amount was written with."""
    return -amount.as_tuple().exponent


def satoshis(amount, coin):
    value = amount * coin
    assert_equal(value, value.to_integral_value())
    return int(value)


class BTCEUnitTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        # Transactions are relayed at once to peers that are not banned for misbehaviour.
        self.extra_args = [BTCE_UNIT, RELAY]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def same_satoshis(self, btce_amount, bitcoin_amount):
        """Check an amount of node 0 and one of node 1 are written in their units and are the same satoshis."""
        assert_equal(places(btce_amount), 5)
        assert_equal(places(bitcoin_amount), 8)
        assert_equal(satoshis(btce_amount, BTCE_COIN), satoshis(bitcoin_amount, BITCOIN_COIN))
        assert_equal(btce_amount, bitcoin_amount * 1000)

    def mempool_fee(self, txid):
        """The fee of a transaction in satoshis and its virtual size, as both nodes have it."""
        self.sync_mempools()
        entries = [node.getmempoolentry(txid) for node in self.nodes]
        self.same_satoshis(entries[0]["fees"]["base"], entries[1]["fees"]["base"])
        assert_equal(entries[0]["vsize"], entries[1]["vsize"])
        return entries[1]["fees"]["base"], entries[1]["vsize"]

    def run_test(self):
        btce, bitcoin = self.nodes
        btce_address = btce.getnewaddress()
        bitcoin_address = bitcoin.getnewaddress()

        self.log.info("A block reward of 5,000,000,000 satoshis is 50000 BTCE")
        blocks = btce.generatetoaddress(101, btce_address)
        self.sync_all()
        assert_equal(btce.getblockstats(1)["subsidy"], 5000000000)
        assert_equal(bitcoin.getblockstats(1)["subsidy"], 5000000000)
        assert_equal(btce.getblocktemplate({"rules": ["segwit"]})["coinbasevalue"], 5000000000)
        assert_equal(bitcoin.getblocktemplate({"rules": ["segwit"]})["coinbasevalue"], 5000000000)

        balance = btce.getbalance()
        assert_equal(written(balance), "50000.00000")
        assert_equal(written(btce.getbalances()["mine"]["trusted"]), "50000.00000")
        assert_equal(written(btce.getbalances()["mine"]["immature"]), "5000000.00000")
        assert_equal(written(btce.getwalletinfo()["balance"]), "50000.00000")
        assert_equal(written(btce.listunspent()[0]["amount"]), "50000.00000")

        coinbase_txid = btce.getblock(blocks[0])["tx"][0]
        values = [node.gettxout(coinbase_txid, 0)["value"] for node in self.nodes]
        assert_equal(written(values[0]), "50000.00000")
        assert_equal(written(values[1]), "50.00000000")
        self.same_satoshis(*values)
        self.same_satoshis(*[node.getblock(blocks[0], 2)["tx"][0]["vout"][0]["value"] for node in self.nodes])
        self.same_satoshis(*[node.getrawtransaction(coinbase_txid, True, blocks[0])["vout"][0]["value"] for node in self.nodes])
        raw_coinbase = btce.getrawtransaction(coinbase_txid, False, blocks[0])
        self.same_satoshis(*[node.decoderawtransaction(raw_coinbase)["vout"][0]["value"] for node in self.nodes])

        totals = [node.gettxoutsetinfo()["total_amount"] for node in self.nodes]
        assert_equal(written(totals[0]), "5050000.00000")
        assert_equal(written(totals[1]), "5050.00000000")
        self.same_satoshis(*totals)

        self.log.info("The blocks and transactions themselves are the same on both nodes")
        assert_equal(btce.getbestblockhash(), bitcoin.getbestblockhash())
        assert_equal(btce.getblock(blocks[0], 0), bitcoin.getblock(blocks[0], 0))
        assert_equal(btce.gettxoutsetinfo()["hash_serialized_2"], bitcoin.gettxoutsetinfo()["hash_serialized_2"])

        self.log.info("Fee rates per kilobyte are in the unit too; the relay minimum of 1000 satoshis is 0.01 BTCE")
        self.same_satoshis(*[node.getnetworkinfo()["relayfee"] for node in self.nodes])
        assert_equal(written(btce.getnetworkinfo()["relayfee"]), "0.01000")
        assert_equal(written(bitcoin.getnetworkinfo()["relayfee"]), "0.00001000")
        self.same_satoshis(*[node.getnetworkinfo()["incrementalfee"] for node in self.nodes])
        self.same_satoshis(*[node.getmempoolinfo()["minrelaytxfee"] for node in self.nodes])
        self.same_satoshis(*[node.getmempoolinfo()["mempoolminfee"] for node in self.nodes])

        self.log.info("An amount sent in BTCE arrives as the same satoshis")
        txid = btce.sendtoaddress(bitcoin_address, "1234.56789")
        self.mempool_fee(txid)
        assert_equal(written(bitcoin.gettransaction(txid)["amount"]), "1.23456789")
        sent = btce.gettransaction(txid)
        assert_equal(written(sent["amount"]), "-1234.56789")
        assert_equal(places(sent["fee"]), 5)
        assert_equal(written(sent["details"][0]["amount"]), "-1234.56789")
        assert_equal(written(btce.listtransactions("*", 1)[0]["amount"]), "-1234.56789")
        assert_equal(written(bitcoin.getbalances()["mine"]["untrusted_pending"]), "1.23456789")
        self.same_satoshis(btce.gettransaction(txid)["fee"], -bitcoin.getmempoolentry(txid)["fees"]["base"])
        outputs = [sorted(output["value"] for output in node.getrawtransaction(txid, True)["vout"]) for node in self.nodes]
        for values in zip(*outputs):
            self.same_satoshis(*values)
        assert Decimal("1234.56789") in outputs[0]
        assert Decimal("1.23456789") in outputs[1]

        self.log.info("The other way round")
        btce.generatetoaddress(1, btce_address)
        self.sync_all()
        txid = bitcoin.sendtoaddress(btce_address, "0.5")
        self.sync_mempools()
        assert_equal(written(btce.gettransaction(txid)["amount"]), "500.00000")
        assert_equal(written(btce.gettransaction(txid)["details"][0]["amount"]), "500.00000")
        assert_equal(written(btce.getreceivedbyaddress(btce_address, 0)), "500.00000")

        self.log.info("Amounts have five decimal places, and no more")
        assert_raises_rpc_error(-3, "Invalid amount", btce.sendtoaddress, bitcoin_address, "0.000001")
        assert_raises_rpc_error(-3, "Invalid amount", btce.sendtoaddress, bitcoin_address, "1.00000001")
        assert_raises_rpc_error(-3, "Invalid amount", btce.createrawtransaction, [], {bitcoin_address: "0.123456"})
        one_satoshi = btce.createrawtransaction([], {bitcoin_address: "0.00001"})
        assert_equal(one_satoshi, bitcoin.createrawtransaction([], {bitcoin_address: "0.00000001"}))
        assert_equal(written(btce.decoderawtransaction(one_satoshi)["vout"][0]["value"]), "0.00001")
        assert_equal(written(bitcoin.decoderawtransaction(one_satoshi)["vout"][0]["value"]), "0.00000001")
        assert_raises_rpc_error(-3, "Invalid amount", bitcoin.createrawtransaction, [], {bitcoin_address: "0.000000001"})

        self.log.info("The limit of 2,100,000,000,000,000 satoshis is 21 billion BTCE")
        everything = btce.createrawtransaction([], {bitcoin_address: "21000000000"})
        assert_equal(everything, bitcoin.createrawtransaction([], {bitcoin_address: "21000000"}))
        value = btce.decoderawtransaction(everything)["vout"][0]["value"]
        assert_equal(written(value), "21000000000.00000")
        assert_equal(satoshis(value, BTCE_COIN), SUPPLY_LIMIT_SATOSHIS)
        assert_equal(written(bitcoin.decoderawtransaction(everything)["vout"][0]["value"]), "21000000.00000000")
        assert_raises_rpc_error(-3, "Amount out of range", btce.createrawtransaction, [], {bitcoin_address: "21000000000.00001"})
        assert_raises_rpc_error(-3, "Amount out of range", bitcoin.createrawtransaction, [], {bitcoin_address: "21000000.00000001"})
        # 21 billion of the larger unit is beyond the limit; 21 million BTCE is well within it.
        assert_raises_rpc_error(-3, "Invalid amount", bitcoin.createrawtransaction, [], {bitcoin_address: "21000000000"})
        assert_equal(satoshis(btce.decoderawtransaction(btce.createrawtransaction([], {bitcoin_address: "21000000"}))["vout"][0]["value"], BTCE_COIN), SUPPLY_LIMIT_SATOSHIS // 1000)

        self.log.info("A fee rate in satoshis per virtual byte does not depend on the unit")
        btce.generatetoaddress(1, btce_address)
        self.sync_all()
        txid = btce.sendtoaddress(address=bitcoin_address, amount="10", fee_rate=3)
        assert_fee_amount(*self.mempool_fee(txid), Decimal("0.00003"))
        txid = btce.sendtoaddress(address=bitcoin_address, amount="10", fee_rate="2.5")
        assert_fee_amount(*self.mempool_fee(txid), Decimal("0.000025"))

        self.log.info("A fee rate per kilobyte is in BTCE: 0.02 BTCE/kvB is 2 satoshis per virtual byte")
        raw = btce.createrawtransaction([], {bitcoin_address: "20"})
        per_kilobyte = btce.fundrawtransaction(raw, {"feeRate": "0.02"})
        per_byte = btce.fundrawtransaction(raw, {"fee_rate": 2})
        assert_equal(places(per_kilobyte["fee"]), 5)
        assert_equal(per_kilobyte["fee"], per_byte["fee"])
        signed = btce.signrawtransactionwithwallet(per_kilobyte["hex"])["hex"]
        vsize = btce.decoderawtransaction(signed)["vsize"]
        assert_fee_amount(per_kilobyte["fee"] / 1000, vsize, Decimal("0.00002"))
        accepted = [node.testmempoolaccept([signed])[0] for node in self.nodes]
        assert accepted[0]["allowed"] and accepted[1]["allowed"]
        self.same_satoshis(accepted[0]["fees"]["base"], accepted[1]["fees"]["base"])
        assert_equal(accepted[0]["fees"]["base"], per_kilobyte["fee"])
        # The limit on the fee rate of a raw transaction is per kilobyte as well.
        assert_equal(btce.testmempoolaccept([signed], "0.01")[0]["reject-reason"], "max-fee-exceeded")
        assert btce.testmempoolaccept([signed], "0.03")[0]["allowed"]

        assert btce.settxfee("0.05")
        assert_equal(written(btce.getwalletinfo()["paytxfee"]), "0.05000")
        txid = btce.sendtoaddress(bitcoin_address, "10")
        assert_fee_amount(*self.mempool_fee(txid), Decimal("0.00005"))
        assert_raises_rpc_error(-8, "txfee cannot be less than min relay tx fee (0.01000 BTCE/kvB)", btce.settxfee, "0.00999")
        assert_raises_rpc_error(-3, "Invalid amount", btce.settxfee, "0.050001")
        assert btce.settxfee("0")

        self.log.info("Options that take amounts take them in BTCE")
        self.restart_node(0, BTCE_UNIT + ["-fallbackfee=0.2", "-minrelaytxfee=0.02", "-mintxfee=0.03", "-maxtxfee=500"])
        self.connect_nodes(0, 1)
        assert_equal(written(btce.getnetworkinfo()["relayfee"]), "0.02000")
        assert_equal(written(btce.getmempoolinfo()["minrelaytxfee"]), "0.02000")
        txid = btce.sendtoaddress(bitcoin_address, "10")
        assert_fee_amount(*self.mempool_fee(txid), Decimal("0.0002"))
        assert_raises_rpc_error(-8, "txfee cannot be less than wallet min fee (0.03000 BTCE/kvB)", btce.settxfee, "0.025")
        assert_raises_rpc_error(-8, "txfee cannot be more than wallet max tx fee (500.00000 BTCE/kvB)", btce.settxfee, "500.00001")

        self.stop_node(0)
        btce.assert_start_raises_init_error(
            extra_args=["-btceunit=1", "-fallbackfee=0.000001"],
            expected_msg="Error: Invalid amount for -fallbackfee=<amount>: '0.000001'",
        )
        btce.assert_start_raises_init_error(
            extra_args=["-btceunit=1", "-minrelaytxfee=0.00000001"],
            expected_msg="Error: Invalid amount for -minrelaytxfee=<amount>: '0.00000001'",
        )
        btce.assert_start_raises_init_error(
            extra_args=["-btceunit=1", "-maxtxfee=0.00001"],
            expected_msg="Error: Invalid amount for -maxtxfee=<amount>: '0.00001' (must be at least the minrelay fee of 0.01000 BTCE/kvB to prevent stuck transactions)",
        )

        self.log.info("Only a regression test network can count in the other unit")
        datadir = os.path.join(self.options.tmpdir, "main")
        os.mkdir(datadir)
        btce.assert_start_raises_init_error(
            extra_args=["-datadir=" + datadir, "-chain=main", "-prelaunch", "-btceunit=0"],
            expected_msg="Error: -btceunit=0 is for regression tests and is only available with -regtest.",
            match=ErrorMatch.FULL_TEXT,
        )
        assert not os.path.exists(os.path.join(datadir, "blocks"))

        self.log.info("BTCE is the unit of a node that is given no option, and after a restart the wallet reads the same")
        with open(btce.bitcoinconf, encoding="utf8") as f:
            conf = f.read()
        assert_equal(conf.count("btceunit=0\n"), 1)
        with open(btce.bitcoinconf, "w", encoding="utf8") as f:
            f.write(conf.replace("btceunit=0\n", ""))
        self.start_node(0, RELAY)
        assert_equal(written(btce.getnetworkinfo()["relayfee"]), "0.01000")
        self.connect_nodes(0, 1)
        btce.generatetoaddress(1, btce_address)
        self.sync_all()
        assert_equal(places(btce.getbalance()), 5)
        assert_equal(btce.getbalance(), sum(output["amount"] for output in btce.listunspent()))
        assert_equal(written(btce.gettransaction(txid)["amount"]), "-10.00000")
        assert_equal(written(bitcoin.gettransaction(txid)["amount"]), "0.01000000")
        self.same_satoshis(*[node.gettxoutsetinfo()["total_amount"] for node in self.nodes])
        assert_equal(btce.gettxoutsetinfo()["hash_serialized_2"], bitcoin.gettxoutsetinfo()["hash_serialized_2"])


if __name__ == '__main__':
    BTCEUnitTest().main()
