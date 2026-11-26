#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test Bitcoin Efficient post-quantum outputs and the wallet's support for them.

A post-quantum output is a witness version 2 program of 32 bytes, the SHA-256
of an SLH-DSA-SHA2-256s public key. Above the fork height it is spent with a
signature of that key over the transaction's signature hash, taken through
the layered hashing of the New Field sequences. At and below the fork height,
and on a chain without a fork, the program is an unknown witness program, as
in Bitcoin.

The test signs and verifies with its own implementation
(test_framework/quantum.py) as well as with the node's wallet, so each checks
the other.
"""
import hashlib
import os
import shutil
from decimal import Decimal

from test_framework import quantum
from test_framework.blocktools import add_witness_commitment, create_block, create_coinbase
from test_framework.messages import COIN, COutPoint, CTransaction, CTxIn, CTxInWitness, CTxOut, FromHex, ToHex
from test_framework.script import CScript, SIGHASH_ALL, SIGHASH_ANYONECANPAY, SIGHASH_SINGLE
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_fee_amount, assert_raises_rpc_error

FORK = 110
FEE = 100000
# One input of 41 bytes with a witness of 29,862, one pay-to-witness-public-key-hash output.
SPEND_WEIGHT = 4 * (10 + 41 + 31) + 2 + 29862


class QuantumTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        # Node 0 has a fork block. Node 1 has none, and so no post-quantum outputs.
        self.extra_args = [["-btceforkheight={}".format(FORK), "-keypool=3", "-quantumkeypool=1"], []]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()
        self.skip_if_no_bdb()

    def setup_network(self):
        self.setup_nodes()

    def spend(self, coin, stack=None, value=None):
        """A transaction that spends a post-quantum output given as (txid, index, amount) to the wallet."""
        tx = CTransaction()
        tx.vin = [CTxIn(COutPoint(int(coin[0], 16), coin[1]))]
        tx.vout = [CTxOut(coin[2] - FEE if value is None else value, self.destination_script)]
        if stack is not None:
            self.set_witness(tx, stack)
        return tx

    @staticmethod
    def set_witness(tx, stack):
        tx.wit.vtxinwit = [CTxInWitness()]
        tx.wit.vtxinwit[0].scriptWitness.stack = stack
        tx.rehash()

    def reject_reason(self, tx):
        result = self.node.testmempoolaccept([ToHex(tx)])[0]
        return None if result["allowed"] else result["reject-reason"]

    def submit_block(self, txs):
        """Submit a block with the transactions on the node's tip. Returns None if it is accepted."""
        tip = self.node.getblockheader(self.node.getbestblockhash())
        for tx in txs:
            tx.rehash()
        block = create_block(int(tip["hash"], 16), create_coinbase(tip["height"] + 1), tip["time"] + 1, version=0x20000000, txlist=txs)
        add_witness_commitment(block)
        block.solve()
        return self.node.submitblock(ToHex(block))

    def pay(self, address, amount):
        """Pay from the first wallet; returns the new output as (txid, index, amount in satoshis)."""
        txid = self.wallet.sendtoaddress(address, amount)
        script = self.node.validateaddress(address)["scriptPubKey"]
        outputs = self.node.decoderawtransaction(self.wallet.gettransaction(txid)["hex"])["vout"]
        index = next(out["n"] for out in outputs if out["scriptPubKey"]["hex"] == script)
        return txid, index, int(amount * COIN)

    def mine(self, count=1):
        return self.node.generatetoaddress(count, self.mining_address)

    def run_test(self):
        self.node, plain = self.nodes
        node = self.node
        self.wallet = node.get_wallet_rpc(self.default_wallet_name)
        wallet = self.wallet
        self.mining_address = wallet.getnewaddress()
        self.destination = wallet.getnewaddress("", "bech32")
        self.destination_script = CScript(bytes.fromhex(node.validateaddress(self.destination)["scriptPubKey"]))
        self.mine(101)

        self.log.info("The sequences of the New Field proposal and the hashing built on them")
        assert_equal([quantum.integer_sequence(n) for n in range(5)], [2, 5, 258, 262150, 4294967320])
        assert_equal(str(quantum.rational_sequence(0)), "4")
        assert_equal(str(quantum.rational_sequence(7)), "315/2")
        assert_equal([int(quantum.expanded_sequence(n)) for n in range(1, 8)], [4, 16, 216, 20736, 24300000, 531441000000, 307732862434921875])
        assert_equal(quantum.new_field_digest(bytes(range(32))).hex(), "631119025d69c7ed1678812485856c10147f6a9d8860cd7cf42860fb7bac36b4")

        self.log.info("A chain without a fork block has no post-quantum addresses")
        assert_raises_rpc_error(-12, "no fork block", plain.getnewaddress, "", "quantum")
        assert_raises_rpc_error(-4, "no fork block", plain.setwalletflag, "post_quantum")
        assert_equal(plain.getwalletinfo()["post_quantum"], False)

        self.log.info("Addresses of keys made by the test")
        secret_a, public_a = quantum.keygen(bytes(range(96)))
        secret_b, public_b = quantum.keygen(bytes(range(1, 97)))
        address_a, address_b = quantum.address(public_a), quantum.address(public_b)
        script_a = quantum.script_pubkey(public_a)
        assert address_a.startswith("bcrt1z")
        described = node.validateaddress(address_a)
        assert_equal(described["isvalid"], True)
        assert_equal(described["iswitness"], True)
        assert_equal(described["isquantum"], True)
        assert_equal(described["witness_version"], 2)
        assert_equal(described["witness_program"], quantum.program(public_a).hex())
        assert_equal(described["scriptPubKey"], script_a.hex())
        assert_equal(wallet.getaddressinfo(address_a)["ismine"], False)
        assert_equal(node.decodescript(script_a.hex())["type"], "witness_v2_quantum")

        early = self.pay(address_a, Decimal("1"))
        later = self.pay(address_a, Decimal("1"))
        single = self.pay(address_b, Decimal("1"))
        self.mine()
        anyone = [bytes([1])]

        self.log.info("At and below the fork height the program is unknown, as in Bitcoin: no rule protects it")
        assert node.getblockcount() + 1 <= FORK
        assert self.reject_reason(self.spend(early, anyone)) is not None
        assert_equal(self.submit_block([self.spend(early, anyone)]), None)
        assert_equal(node.gettxout(early[0], early[1]), None)

        self.log.info("Above it a signature of the key is required")
        self.mine(FORK - node.getblockcount())
        assert_equal(node.getblockchaininfo()["blocks"], FORK)
        # Scripts of a block are checked in parallel, which reports no more than that one failed.
        assert "Witness program hash mismatch" in self.reject_reason(self.spend(later, anyone))
        assert_equal(self.submit_block([self.spend(later, anyone)]), "block-validation-failed")
        assert_equal(self.submit_block([self.spend(later, [bytes(quantum.SIGNATURE_SIZE) + bytes([SIGHASH_ALL]), public_a])]), "block-validation-failed")
        assert_equal(node.getblockcount(), FORK)
        assert node.gettxout(later[0], later[1]) is not None

        tx = self.spend(later)
        stack = quantum.sign_input(tx, 0, SIGHASH_ALL, later[2], secret_a)
        assert_equal([len(item) for item in stack], [29793, 64])
        assert quantum.verify_input(tx, 0, later[2], script_a, stack)
        self.set_witness(tx, stack)
        assert_equal(self.reject_reason(tx), None)
        decoded = node.decoderawtransaction(ToHex(tx))
        assert_equal(decoded["weight"], SPEND_WEIGHT)
        assert_equal(decoded["vsize"], 7548)

        self.log.info("The signature commits to the transaction, the amount and the key")
        assert "Invalid post-quantum signature" in self.reject_reason(self.spend(later, stack, value=later[2] - FEE - 1))
        changed = bytearray(stack[0])
        changed[20000] ^= 1
        assert "Invalid post-quantum signature" in self.reject_reason(self.spend(later, [bytes(changed), stack[1]]))
        assert "Invalid post-quantum signature hash type" in self.reject_reason(self.spend(later, [stack[0][:-1] + bytes([4]), stack[1]]))
        assert "Invalid post-quantum signature size" in self.reject_reason(self.spend(later, [stack[0][:-1], stack[1]]))
        assert "Witness program hash mismatch" in self.reject_reason(self.spend(later, [stack[0], public_b]))
        assert "Witness program hash mismatch" in self.reject_reason(self.spend(later, [stack[0]]))
        assert "Witness program hash mismatch" in self.reject_reason(self.spend(later, stack + [b""]))
        assert_equal(self.submit_block([self.spend(later, [bytes(changed), stack[1]])]), "block-validation-failed")

        txid = node.sendrawtransaction(ToHex(tx))
        self.mine()
        assert_equal(wallet.gettransaction(txid)["confirmations"], 1)
        assert_equal(node.gettxout(later[0], later[1]), None)

        self.log.info("A signature for one input and its output leaves the rest of the transaction open")
        tx = self.spend(single)
        hash_type = SIGHASH_SINGLE | SIGHASH_ANYONECANPAY
        self.set_witness(tx, quantum.sign_input(tx, 0, hash_type, single[2], secret_b))
        tx.vout.append(CTxOut(1000, self.destination_script))
        tx.vout[0].nValue -= 1000
        assert "Invalid post-quantum signature" in self.reject_reason(tx)
        tx.vout[0].nValue += 1000
        funding = wallet.listunspent()[0]
        tx.vin.append(CTxIn(COutPoint(int(funding["txid"], 16), funding["vout"])))
        tx.wit.vtxinwit.append(CTxInWitness())
        signed = wallet.signrawtransactionwithwallet(ToHex(tx))
        assert_equal(signed["complete"], True)
        # The wallet signed its own input and left the input of the other key as it was.
        final = FromHex(CTransaction(), signed["hex"])
        assert_equal(final.wit.vtxinwit[0].scriptWitness.stack, tx.wit.vtxinwit[0].scriptWitness.stack)
        assert_equal(node.testmempoolaccept([signed["hex"]], 0)[0]["allowed"], True)

        self.log.info("The wallet makes post-quantum addresses and spends from them")
        address = wallet.getnewaddress("", "quantum")
        assert address.startswith("bcrt1z")
        info = wallet.getaddressinfo(address)
        assert_equal(info["ismine"], True)
        assert_equal(info["solvable"], True)
        assert_equal(info["isquantum"], True)
        assert_equal(info["witness_version"], 2)
        public_key = bytes.fromhex(info["quantum_pubkey"])
        assert_equal(len(public_key), 64)
        assert_equal(hashlib.sha256(public_key).hexdigest(), info["witness_program"])
        # The key it is made from stays unpublished.
        assert "pubkey" not in info
        assert info["hdkeypath"].startswith("m/0'/0'/")
        assert wallet.getnewaddress("", "quantum") != address
        assert wallet.getrawchangeaddress("quantum").startswith("bcrt1z")

        coin = self.pay(address, Decimal("5"))
        self.mine()
        unspent = wallet.listunspent(1, 9999999, [address])
        assert_equal(len(unspent), 1)
        assert_equal(unspent[0]["spendable"], True)
        assert_equal(unspent[0]["solvable"], True)
        raw = node.createrawtransaction([{"txid": coin[0], "vout": coin[1]}], {self.destination: Decimal("4.999")})
        signed = wallet.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        tx = FromHex(CTransaction(), signed["hex"])
        stack = tx.wit.vtxinwit[0].scriptWitness.stack
        assert_equal([len(item) for item in stack], [29793, 64])
        assert_equal(stack[1], public_key)
        # The test's implementation accepts the node's signature.
        assert quantum.verify_input(tx, 0, coin[2], CScript(bytes.fromhex(info["scriptPubKey"])), stack)
        assert_equal(node.decoderawtransaction(signed["hex"])["vsize"], 7548)
        # Signing is deterministic.
        assert_equal(wallet.signrawtransactionwithwallet(raw)["hex"], signed["hex"])
        # A signer without the key leaves the signed input alone.
        assert_equal(node.signrawtransactionwithkey(signed["hex"], [], [{"txid": coin[0], "vout": coin[1], "scriptPubKey": info["scriptPubKey"], "amount": 5}])["hex"], signed["hex"])

        self.log.info("The fee is estimated for the size the signed input will have")
        raw = node.createrawtransaction([{"txid": coin[0], "vout": coin[1]}], {self.destination: 5})
        funded = wallet.fundrawtransaction(raw, {"add_inputs": False, "fee_rate": 2, "subtractFeeFromOutputs": [0]})
        signed = wallet.signrawtransactionwithwallet(funded["hex"])
        assert_equal(signed["complete"], True)
        vsize = node.decoderawtransaction(signed["hex"])["vsize"]
        assert_equal(vsize, 7548)
        assert_fee_amount(funded["fee"], vsize, Decimal("0.00002"))
        assert_equal(node.testmempoolaccept([signed["hex"]])[0]["allowed"], True)
        node.sendrawtransaction(signed["hex"])
        self.mine()
        assert_equal(wallet.listunspent(1, 9999999, [address]), [])

        self.log.info("The owner of a wallet switches it to post-quantum addresses, and back")
        assert_equal(wallet.getwalletinfo()["post_quantum"], False)
        assert wallet.getnewaddress().startswith("bcrt1q")
        result = wallet.setwalletflag("post_quantum")
        assert_equal(result["flag_state"], True)
        assert "post-quantum" in result["warnings"]
        assert_equal(wallet.getwalletinfo()["post_quantum"], True)
        assert_raises_rpc_error(-8, "Wallet flag is already set to true", wallet.setwalletflag, "post_quantum")
        assert wallet.getnewaddress().startswith("bcrt1z")
        assert wallet.getrawchangeaddress().startswith("bcrt1z")
        # The other types can still be asked for.
        assert wallet.getnewaddress("", "bech32").startswith("bcrt1q")
        sent = node.decoderawtransaction(wallet.gettransaction(wallet.sendtoaddress(self.destination, Decimal("1")))["hex"])
        change = [out for out in sent["vout"] if out["scriptPubKey"]["hex"] != self.destination_script.hex()]
        assert_equal(len(change), 1)
        assert_equal(change[0]["scriptPubKey"]["type"], "witness_v2_quantum")
        assert_equal(wallet.getaddressinfo(change[0]["scriptPubKey"]["addresses"][0])["ischange"], True)
        self.mine()
        # The switch survives a restart.
        self.restart_node(0)
        wallet = self.wallet = node.get_wallet_rpc(self.default_wallet_name)
        assert_equal(wallet.getwalletinfo()["post_quantum"], True)
        assert wallet.getnewaddress().startswith("bcrt1z")
        balance = wallet.getbalance()
        assert_equal(wallet.setwalletflag("post_quantum", False)["flag_state"], False)
        assert wallet.getnewaddress().startswith("bcrt1q")
        assert wallet.getrawchangeaddress().startswith("bcrt1q")
        # What was received at post-quantum addresses stays in the wallet.
        assert_equal(wallet.getbalance(), balance)
        assert_equal(wallet.getaddressinfo(address)["ismine"], True)

        self.log.info("A locked wallet gives out the addresses it has keys ready for, and signs when unlocked")
        node.createwallet(wallet_name="locked", passphrase="pass")
        locked = node.get_wallet_rpc("locked")
        assert_raises_rpc_error(-4, "Unlock the wallet first", locked.setwalletflag, "post_quantum")
        assert_raises_rpc_error(-12, "Please enter the wallet passphrase", locked.getnewaddress, "", "quantum")
        locked.walletpassphrase("pass", 60)
        locked.setwalletflag("post_quantum")
        locked.walletlock()
        first = locked.getnewaddress()
        assert first.startswith("bcrt1z")
        # -quantumkeypool is 1: the key of the next address is made when the wallet is unlocked.
        assert_raises_rpc_error(-12, "Please enter the wallet passphrase", locked.getnewaddress)
        assert_equal(locked.getwalletinfo()["keypoolsize"], 2)
        locked.walletpassphrase("pass", 60)
        locked.walletlock()
        second = locked.getnewaddress()
        assert second.startswith("bcrt1z") and second != first
        self.pay(first, Decimal("3"))
        self.mine()
        assert_equal(locked.getbalance(), 3)
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase", locked.sendtoaddress, self.destination, 1)
        locked.walletpassphrase("pass", 60)
        spent = node.decoderawtransaction(locked.gettransaction(locked.sendtoaddress(self.destination, 1))["hex"])
        assert_equal(len(spent["vin"][0]["txinwitness"]), 2)
        locked.walletlock()
        self.mine()

        self.log.info("A backup made before the switch finds what was received at post-quantum addresses afterwards")
        node.createwallet(wallet_name="old")
        old = node.get_wallet_rpc("old")
        backup = os.path.join(self.options.tmpdir, "old-backup.dat")
        old.backupwallet(backup)
        old.setwalletflag("post_quantum")
        received = old.getnewaddress()
        assert received.startswith("bcrt1z")
        self.pay(received, Decimal("2"))
        self.mine()
        assert_equal(old.getbalance(), 2)
        secret = old.dumpprivkey(received)
        node.unloadwallet("old")
        restored_dir = os.path.join(node.datadir, self.chain, "wallets", "restored")
        os.mkdir(restored_dir)
        shutil.copyfile(backup, os.path.join(restored_dir, "wallet.dat"))
        node.loadwallet("restored")
        restored = node.get_wallet_rpc("restored")
        # The backup is a wallet of the other kind: it does not know the address yet.
        assert_equal(restored.getwalletinfo()["post_quantum"], False)
        assert_equal(restored.getaddressinfo(received)["ismine"], False)
        assert_equal(restored.getbalance(), 0)
        restored.setwalletflag("post_quantum")
        assert_equal(restored.getaddressinfo(received)["ismine"], True)
        restored.rescanblockchain()
        assert_equal(restored.getbalance(), 2)
        # The address is not given out a second time.
        assert restored.getnewaddress() != received

        self.log.info("The private key an address is made from can be moved to another wallet")
        node.createwallet(wallet_name="imported")
        imported = node.get_wallet_rpc("imported")
        imported.setwalletflag("post_quantum")
        imported.importprivkey(secret)
        assert_equal(imported.getaddressinfo(received)["ismine"], True)
        assert_equal(imported.getbalance(), 2)

        self.log.info("A partially signed transaction with a post-quantum input")
        psbt = imported.walletcreatefundedpsbt([], [{self.destination: Decimal("0.5")}])["psbt"]
        processed = imported.walletprocesspsbt(psbt)
        assert_equal(processed["complete"], True)
        final = node.finalizepsbt(processed["psbt"])
        assert_equal(final["complete"], True)
        assert_equal(node.testmempoolaccept([final["hex"]])[0]["allowed"], True)
        change = [out for out in node.decoderawtransaction(final["hex"])["vout"] if out["scriptPubKey"]["hex"] != self.destination_script.hex()]
        assert_equal(change[0]["scriptPubKey"]["type"], "witness_v2_quantum")
        node.sendrawtransaction(final["hex"])
        self.mine()
        assert Decimal("1.4") < imported.getbalance() < Decimal("1.5")
        # The other wallet with the key sees the coin spent; the change went to a key it does not have.
        assert_equal(restored.getbalance(), 0)


if __name__ == '__main__':
    QuantumTest().main()
