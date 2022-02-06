<p align="left">
    <img src="https://github.com/Lonero-Team/Bitcoin-Efficient/blob/master/.Media/Banner.png" width="700" alt="banner">
  </a>
</p>

Welcome to Bitcoin Efficient!
=====================================

**Bitcoin Efficient** is a hard fork implementation of Bitcoin inspired by [this proposal](https://github.com/Mentors4EDU/bip-amkn-posthyb/blob/main/bip-draft.mediawiki), that focuses on limitations regarding mining and scalability.

What is Bitcoin Efficient?
----------------------------
[Bitcoin Efficient](https://lonero.org/pocp.html) is a Proof of Computation **(PoCP)** hard fork of Bitcoin that aims to implement upgrades in relation to speed, scalability, environmental-friendliness, network efficiency and even security.

Installation
-------------
The installation process is **as follows**:

License
-------
Copyright (c) 2021-Current The Bitcoin Efficient Developers \
Copyright (c) 2009-2021 The Bitcoin Core developers **(Since this is a hardfork)** \
Copyright (c) 2009-2021 Bitcoin Developers **(Since this is a hardfork)** \
The orginal license for Bitcoin Core was [MIT](https://github.com/bitcoin/bitcoin/blob/master/COPYING). \
Bitcoin Efficient is licensed under [MIT](https://opensource.org/licenses/MIT) | [zlib](https://www.zlib.net/zlib_license.html) | [OPNL-2](https://github.com/StarkDrones/OPNL/blob/main/Version%202/LICENSE.md) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). 

Regarding Progress
--------------------
So far progress has been made in the following areas:
1. Test
2. Test
3. Test

---
Bitcoin Core integration/staging tree
=====================================

https://bitcoin-core.org

For an immediately usable, binary version of the Bitcoin Core software, see
https://bitcoin-core.org/en/download/.

Further information about Bitcoin Core is available in the [doc folder](/doc).

What is Bitcoin?
----------------

Bitcoin is an experimental digital currency that enables instant payments to
anyone, anywhere in the world. Bitcoin uses peer-to-peer technology to operate
with no central authority: managing transactions and issuing money are carried
out collectively by the network. Bitcoin Core is the name of open source
software which enables the use of this currency.

For more information read the original Bitcoin whitepaper.

License
-------

Bitcoin Core is released under the terms of the MIT license. See [COPYING](COPYING) for more
information or see https://opensource.org/licenses/MIT.

Development Process
-------------------

The `master` branch is regularly built (see `doc/build-*.md` for instructions) and tested, but it is not guaranteed to be
completely stable. [Tags](https://github.com/bitcoin-efficient/bitcoin-efficient/tags) are created
regularly from release branches to indicate new official, stable release versions of Bitcoin Core.

The https://github.com/bitcoin-core/gui repository is used exclusively for the
development of the GUI. Its master branch is identical in all monotree
repositories. Release branches and tags do not exist, so please do not fork
that repository unless it is for development reasons.

The contribution workflow is described in [CONTRIBUTING.md](CONTRIBUTING.md)
and useful hints for developers can be found in [doc/developer-notes.md](doc/developer-notes.md).

Testing
-------

Testing and code review is the bottleneck for development; we get more pull
requests than we can review and test on short notice. Please be patient and help out by testing
other people's pull requests, and remember this is a security-critical project where any mistake might cost people
lots of money.

### Automated Testing

Developers are strongly encouraged to write [unit tests](src/test/README.md) for new code, and to
submit new unit tests for old code. Unit tests can be compiled and run
(assuming they weren't disabled in configure) with: `make check`. Further details on running
and extending unit tests can be found in [/src/test/README.md](/src/test/README.md).

There are also [regression and integration tests](/test), written
in Python.
These tests can be run (if the [test dependencies](/test) are installed) with: `test/functional/test_runner.py`

The CI (Continuous Integration) systems make sure that every pull request is built for Windows, Linux, and macOS,
and that unit/sanity tests are run automatically.

### Manual Quality Assurance (QA) Testing

Changes should be tested by somebody other than the developer who wrote the
code. This is especially important for large or high-risk changes. It is useful
to add a test plan to the pull request description if testing the changes is
not straightforward.

Translations
------------

Changes to translations as well as new translations can be submitted to
[Bitcoin Core's Transifex page](https://www.transifex.com/bitcoin/bitcoin).

Translations are periodically pulled from Transifex and merged into the git repository. See the
[translation process](doc/translation_process.md) for details on how this works.

**Important**: We do not accept translation changes as GitHub pull requests because the next
pull from Transifex would automatically overwrite them again.
