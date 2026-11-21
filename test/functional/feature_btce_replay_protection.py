#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test replay protection between Bitcoin Efficient and Bitcoin.

Node 0 follows Bitcoin Efficient rules above a fork height. Node 1 has no fork
and stands in for Bitcoin. Both share the chain up to the fork block and hold
the same key, so they own the same coins there. A transaction signed for one
chain must be invalid on the other, in the mempool and in blocks, for legacy,
segwit and taproot spends.
"""
from decimal import Decimal

from test_framework import pocp
from test_framework.address import key_to_p2sh_p2wpkh, key_to_p2wpkh
from test_framework.blocktools import add_witness_commitment, create_block, create_coinbase
from test_framework.key import compute_xonly_pubkey, generate_privkey, sign_schnorr, tweak_add_privkey
from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxInWitness, CTxOut, FromHex, ToHex
from test_framework.script import CScript, TaprootSignatureHash, taproot_construct
from test_framework.test_framework import BitcoinTestFramework, SkipTest
from test_framework.util import assert_equal

FORK = 120
SCRIPT_FAILURES = ("mandatory-script-verify-flag-failed", "non-mandatory-script-verify-flag", "block-validation-failed")


def is_script_failure(reason):
    return reason is not None and reason.startswith(SCRIPT_FAILURES)


class ReplayProtectionTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        self.extra_args = [["-btceforkheight={}".format(FORK)], []]

    def spend(self, node, coin):
        """Have a node's wallet sign a transaction that spends the coin."""
        raw = node.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {self.destination: coin["amount"] - Decimal("0.001")})
        signed = node.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        return signed["hex"]

    def spend_taproot(self, outpoint, btce):
        """Sign a taproot key path spend of the given output for one of the two chains."""
        tx = CTransaction()
        tx.vin = [CTxIn(outpoint)]
        tx.vout = [CTxOut(COIN - 100000, self.destination_script)]
        sighash = TaprootSignatureHash(tx, [CTxOut(COIN, self.taproot.scriptPubKey)], 0, 0)
        message = pocp.btce_sighash(sighash) if btce else sighash
        tx.wit.vtxinwit = [CTxInWitness()]
        tx.wit.vtxinwit[0].scriptWitness.stack = [sign_schnorr(self.taproot_key, message)]
        return ToHex(tx)

    def accepts(self, node, tx_hex):
        result = node.testmempoolaccept([tx_hex])[0]
        if not result["allowed"]:
            assert is_script_failure(result["reject-reason"]), result
        return result["allowed"]

    def submit_block(self, node, tx_hexes):
        """Submit a block with the given transactions on top of the node's tip."""
        tip = node.getblockheader(node.getbestblockhash())
        txs = [FromHex(CTransaction(), tx_hex) for tx_hex in tx_hexes]
        for tx in txs:
            tx.rehash()
        block = create_block(int(tip["hash"], 16), create_coinbase(tip["height"] + 1), tip["time"] + 1, version=0x20000000, txlist=txs)
        add_witness_commitment(block)
        block.solve()
        return node.submitblock(ToHex(block))

    def run_test(self):
        if not (self.is_wallet_compiled() and self.is_bdb_compiled()):
            raise SkipTest("needs a legacy wallet")
        btce, btc = self.nodes
        key = btce.get_deterministic_priv_key()
        for node in self.nodes:
            node.createwallet(wallet_name="w")
            node.importprivkey(key.key)
        pubkey = btce.getaddressinfo(key.address)["pubkey"]
        addresses = {"legacy": key.address, "p2sh-segwit": key_to_p2sh_p2wpkh(pubkey), "bech32": key_to_p2wpkh(pubkey)}
        self.destination = addresses["bech32"]
        self.destination_script = CScript(bytes.fromhex(btce.validateaddress(self.destination)["scriptPubKey"]))

        self.log.info("Create coins of every kind on the shared chain")
        btce.generatetoaddress(101, key.address)
        self.taproot_key = generate_privkey()
        self.taproot = taproot_construct(compute_xonly_pubkey(self.taproot_key)[0])
        self.taproot_key = tweak_add_privkey(self.taproot_key, self.taproot.tweak)
        for _ in range(2):
            btce.sendmany("", {address: 1 for address in addresses.values()})
        funding = CTransaction()
        funding.vout = [CTxOut(COIN, self.taproot.scriptPubKey), CTxOut(COIN, self.taproot.scriptPubKey)]
        funding_hex = btce.signrawtransactionwithwallet(btce.fundrawtransaction(ToHex(funding))["hex"])["hex"]
        funding_txid = btce.sendrawtransaction(funding_hex)
        taproot_coins = [COutPoint(int(funding_txid, 16), n) for n, out in enumerate(btce.decoderawtransaction(funding_hex)["vout"])
                         if out["scriptPubKey"]["hex"] == self.taproot.scriptPubKey.hex()]
        assert_equal(len(taproot_coins), 2)
        btce.generatetoaddress(FORK - 1 - btce.getblockcount(), key.address)
        self.sync_blocks()
        assert_equal(btc.getblockcount(), FORK - 1)

        # Two coins of each kind: one to spend before the fork, one after.
        coins = {}
        for kind, address in addresses.items():
            coins[kind] = [coin for coin in btce.listunspent(1, 9999999, [address]) if coin["amount"] == 1]
            assert_equal(len(coins[kind]), 2)

        self.log.info("Before the fork both nodes sign and accept the same transactions")
        early = []
        for kind in addresses:
            tx_hex = self.spend(btce, coins[kind][0])
            assert_equal(tx_hex, self.spend(btc, coins[kind][0]))
            early.append(tx_hex)
        early.append(self.spend_taproot(taproot_coins[0], btce=False))
        for tx_hex in early:
            assert self.accepts(btce, tx_hex)
            assert self.accepts(btc, tx_hex)
        assert not self.accepts(btce, self.spend_taproot(taproot_coins[0], btce=True))
        early_txids = [btce.sendrawtransaction(tx_hex) for tx_hex in early]
        self.sync_mempools()

        self.log.info("Connecting the fork block empties the Bitcoin Efficient mempool")
        fork_block = btce.generateblock(key.address, [])["hash"]
        assert_equal(btce.getblockcount(), FORK)
        self.sync_blocks()
        assert_equal(btc.getbestblockhash(), fork_block)
        assert_equal(btce.getrawmempool(), [])
        assert_equal(sorted(btc.getrawmempool()), sorted(early_txids))
        self.disconnect_nodes(0, 1)
        # Those transactions were signed for Bitcoin and are no longer valid here.
        for tx_hex in early:
            assert not self.accepts(btce, tx_hex)
        for txid in early_txids[:3]:
            btce.abandontransaction(txid)

        self.log.info("After the fork a transaction is valid on exactly one chain")
        for_btce = []
        for_btc = []
        for kind in addresses:
            for_btce.append(self.spend(btce, coins[kind][1]))
            for_btc.append(self.spend(btc, coins[kind][1]))
        for_btce.append(self.spend_taproot(taproot_coins[1], btce=True))
        for_btc.append(self.spend_taproot(taproot_coins[1], btce=False))
        for mine, theirs in zip(for_btce, for_btc):
            assert mine != theirs
            assert self.accepts(btce, mine)
            assert not self.accepts(btce, theirs)
            assert self.accepts(btc, theirs)
            assert not self.accepts(btc, mine)

        self.log.info("The same holds in blocks")
        for tx_hex in for_btc:
            assert is_script_failure(self.submit_block(btce, [tx_hex]))
        for tx_hex in for_btce:
            assert is_script_failure(self.submit_block(btc, [tx_hex]))
        assert_equal(btce.getblockcount(), FORK)
        assert_equal(btc.getblockcount(), FORK)
        assert_equal(self.submit_block(btce, for_btce), None)
        assert_equal(self.submit_block(btc, for_btc + early), None)
        assert_equal(btce.getblockcount(), FORK + 1)
        assert_equal(btc.getblockcount(), FORK + 1)
        assert btce.getbestblockhash() != btc.getbestblockhash()
        for kind in addresses:
            spent = coins[kind][1]
            assert btce.gettxout(spent["txid"], spent["vout"]) is None
            assert btc.gettxout(spent["txid"], spent["vout"]) is None
        # The coins spent before the fork on Bitcoin's side are still unspent here.
        for kind in addresses:
            unspent = coins[kind][0]
            assert btce.gettxout(unspent["txid"], unspent["vout"]) is not None
            assert btc.gettxout(unspent["txid"], unspent["vout"]) is None

        self.log.info("The wallet keeps working above the fork height")
        reserved = coins["bech32"][0]
        btce.lockunspent(False, [{"txid": reserved["txid"], "vout": reserved["vout"]}])
        txid = btce.sendtoaddress(self.destination, Decimal("0.5"))
        block_hash = btce.generatetoaddress(1, key.address)[0]
        assert_equal(btce.gettransaction(txid)["blockhash"], block_hash)
        # Signing follows the tip across a restart.
        self.restart_node(0, self.extra_args[0])
        btce.loadwallet("w")
        late = self.spend(btce, reserved)
        assert self.accepts(btce, late)
        assert_equal(self.submit_block(btce, [late]), None)


if __name__ == '__main__':
    ReplayProtectionTest().main()
