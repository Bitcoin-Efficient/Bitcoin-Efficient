Bitcoin Efficient Core
=============

Setup
---------------------
Bitcoin Efficient Core is the original Bitcoin Efficient client and it builds the backbone of the network. It downloads and, by default, stores the entire history of Bitcoin Efficient transactions, which requires a few hundred gigabytes of disk space. Depending on the speed of your computer and network connection, the synchronization process can take anywhere from a few hours to a day or more.

To download Bitcoin Efficient Core, visit [lonero.org](https://lonero.org/pocp.html).

Running
---------------------
The following are some helpful notes on how to run Bitcoin Efficient Core on your native platform.

### Unix

Unpack the files into a directory and run:

- `bin/bitcoin-efficient-qt` (GUI) or
- `bin/bitcoin-efficientd` (headless)

### Windows

Unpack the files into a directory, and then run bitcoin-efficient-qt.exe.

### macOS

Drag Bitcoin Core to your applications folder, and then run Bitcoin Core.

### Need Help?

* See the documentation at the [Bitcoin Efficient Wiki](https://en.bitcoin-efficient.it/wiki/Main_Page)
for help and more information.
* Ask for help on [#bitcoin-efficient](https://webchat.freenode.net/#bitcoin-efficient) on Freenode. If you don't have an IRC client, use [webchat here](https://webchat.freenode.net/#bitcoin-efficient).
* Ask for help on the [BitcoinTalk](https://bitcoin-efficienttalk.org/) forums, in the [Technical Support board](https://bitcoin-efficienttalk.org/index.php?board=4.0).

Building
---------------------
The following are developer notes on how to build Bitcoin Core on your native platform. They are not complete guides, but include notes on the necessary libraries, compile flags, etc.

- [Dependencies](dependencies.md)
- [macOS Build Notes](build-osx.md)
- [Unix Build Notes](build-unix.md)
- [Windows Build Notes](build-windows.md)
- [FreeBSD Build Notes](build-freebsd.md)
- [OpenBSD Build Notes](build-openbsd.md)
- [NetBSD Build Notes](build-netbsd.md)
- [Gitian Building Guide (External Link)](https://github.com/bitcoin-efficient-core/docs/blob/master/gitian-building.md)

Development
---------------------
The Bitcoin repo's [root README](/README.md) contains relevant information on the development process and automated testing.

- [Developer Notes](developer-notes.md)
- [Productivity Notes](productivity.md)
- [Release Notes](release-notes.md)
- [Release Process](release-process.md)
- [Source Code Documentation (External Link)](https://doxygen.bitcoin-efficientcore.org/)
- [Translation Process](translation_process.md)
- [Translation Strings Policy](translation_strings_policy.md)
- [JSON-RPC Interface](JSON-RPC-interface.md)
- [Unauthenticated REST Interface](REST-interface.md)
- [Shared Libraries](shared-libraries.md)
- [BIPS](bips.md)
- [Proof of Computation specification](pocp-specification.md)
- [Running a node and mining](btce-node.md)
- [Dnsseed Policy](dnsseed-policy.md)
- [Benchmarking](benchmarking.md)

### Resources
* Discuss on the [BitcoinTalk](https://bitcoin-efficienttalk.org/) forums, in the [Development & Technical Discussion board](https://bitcoin-efficienttalk.org/index.php?board=6.0).
* Discuss project-specific development on #bitcoin-efficient-core-dev on Freenode. If you don't have an IRC client, use [webchat here](https://webchat.freenode.net/#bitcoin-efficient-core-dev).
* Discuss general Bitcoin development on #bitcoin-efficient-dev on Freenode. If you don't have an IRC client, use [webchat here](https://webchat.freenode.net/#bitcoin-efficient-dev).

### Miscellaneous
- [Assets Attribution](assets-attribution.md)
- [bitcoin-efficient.conf Configuration File](bitcoin-efficient-conf.md)
- [Files](files.md)
- [Fuzz-testing](fuzzing.md)
- [Reduce Memory](reduce-memory.md)
- [Reduce Traffic](reduce-traffic.md)
- [Tor Support](tor.md)
- [Init Scripts (systemd/upstart/openrc)](init.md)
- [ZMQ](zmq.md)
- [PSBT support](psbt.md)

License
---------------------
Distributed under the [MIT software license](/COPYING).
