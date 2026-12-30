Release Process
===============

This is how a Bitcoin Efficient release is made. It is much shorter than
Bitcoin Core's process, because several of that process's steps do not exist
here yet. Those are listed at the end.

## Before the first release only

The main network cannot start until its launch parameters are final in
`src/btcelaunch.h`: the fork block, the launch script and the DNS seeds. Every
node on the network must be built with the same values, so they have to be set
before the first release is built and must not change afterwards. The launch
script receives five percent of every block's payout for as long as the chain
runs (specification, 9.1).

A DNS seed is a host name that resolves to the addresses of nodes that stay
online. Nodes look up the name with the prefix `x9.` (for a seed
`seed.example.org`, they resolve `x9.seed.example.org`) and expect the nodes
on port 8633. See [dnsseed-policy.md](dnsseed-policy.md).

## Before every release

* Update the version in `configure.ac` (`_CLIENT_VERSION_MAJOR`,
  `_CLIENT_VERSION_MINOR`, `_CLIENT_VERSION_BUILD`, `_CLIENT_VERSION_RC` and
  `_CLIENT_VERSION_IS_RELEASE`) and in `build_msvc/bitcoinefficient_config.h`.
* Regenerate the English translation source with `make translate` in `src`
  and commit it ([translation_process.md](translation_process.md)).
* Regenerate the manual pages with `contrib/devtools/gen-manpages.sh` and
  commit them.
* Write the [release notes](release-notes.md).
* For a release that follows 1.0, consider updating the chain parameters in
  `src/chainparams.cpp` that speed up the initial synchronisation:
  `nMinimumChainWork`, `defaultAssumeValid` and `chainTxData`. Version 1.0
  uses Bitcoin Core's values for the shared history.

## Test

Build from a clean checkout and run all the tests:

```sh
./autogen.sh
./configure --with-incompatible-bdb --with-gui=qt5
make -j"$(nproc)"
make check
test/functional/test_runner.py
```

Then check by hand what the tests cannot: start the GUI, and on regtest mine a
block in each lane and make a payment
(`-regtest -btceforkheight=<n>`, see the [README](/README.md)).

## Build the release

The programs are built by GitHub Actions, with the workflow in
`.github/workflows/release.yml`. It runs when a release is published, and it
can be started by hand to try it beforehand: on the repository's Actions page,
choose "Release builds", then "Run workflow". A run started by hand keeps its
results as artifacts of the run and does not touch any release.

The workflow:

1. Checks the release. The tag has to be `v` followed by the version in
   `configure.ac` (`v1.0` for version 1.0), and the launch parameters in
   `src/btcelaunch.h` have to be final. A pre-release may be built with launch
   parameters that are not final; its programs only start the main network
   offline, with `-prelaunch`.
2. Builds the Linux and the Windows programs from the `depends` directory in
   an Ubuntu 22.04 container, and the macOS programs on an Apple silicon
   machine.
3. Runs the unit tests on Linux, on macOS and, with the cross-compiled test
   program, on Windows.
4. Starts the packaged programs on each system: a regtest node that creates a
   wallet and mines a block and, on Windows and macOS, the GUI. On Windows it
   also runs the installer and tries the installed programs.
5. Writes `SHA256SUMS`, attests the provenance of all files (below), and
   attaches the files to the release.

If a job fails, nothing is attached. A job that failed for a passing reason,
such as a download, can be run again from the run's page. A release always
builds the commit of its tag, so a fix in the source needs a new tag and a
new release.

The workflow does not run the functional tests. Run them as described under
"Test" before publishing the release.

| File | Contents | Needs |
|------|----------|-------|
| `bitcoin-efficient-<version>-x86_64-linux-gnu.tar.gz` | all programs | 64-bit Linux with glibc 2.34 or later, such as Ubuntu 22.04, Debian 12 or RHEL 9. The GUI also needs the fontconfig, FreeType, xcb and xkbcommon libraries that desktop systems have. |
| `bitcoin-efficient-<version>-win64-setup.exe` | installer | 64-bit Windows |
| `bitcoin-efficient-<version>-win64.zip` | all programs, without installer | 64-bit Windows |
| `bitcoin-efficient-<version>-arm64-apple-darwin.dmg` | the GUI application | a Mac with Apple silicon and macOS 15 or later |
| `bitcoin-efficient-<version>-arm64-apple-darwin.tar.gz` | the command-line programs | the same |
| `SHA256SUMS` | checksums of the files above | |

The archives and the zip file also contain the GPU miner and the stratum
server, `miner/btce-miner.py` and `miner/btce-stratum.py`.

All three builds use Berkeley DB 4.8 for wallets, so a wallet file can be
moved between them. A build made from source on Ubuntu with
`--with-incompatible-bdb` uses a newer Berkeley DB; the release programs
cannot open a wallet that such a build has written.

Things to know about the macOS build:

* It is for Apple silicon only. There is no build for Macs with Intel
  processors.
* Qt comes from Homebrew's `qt@5`, which Homebrew plans to stop providing in
  May 2027. Boost 1.84 and Berkeley DB 4.8 are built by
  `.github/scripts/macos-libs.sh`.
* It has no UPnP, NAT-PMP or ZeroMQ support.
* The application is not signed by a registered developer, so macOS refuses
  to open it at first. The user has to allow it under System Settings,
  Privacy & Security.

## Tag and publish

* Tag the commit to release, for example `git tag v1.0`, and push the tag.
* Create a release on GitHub from the tag, paste in the release notes and
  publish it. The workflow starts by itself and attaches the files when it
  has finished.
* Say in the release that the programs are not code-signed and that the
  builds are not reproducible, so that users know what the checksums and the
  attestations do and do not prove: they show that a download is the file
  the workflow built from the tagged commit, not that the file is what an
  independent build of the published source would produce.

## Provenance attestations

For every file it attaches, the workflow has GitHub record a signed
[artifact attestation](https://docs.github.com/actions/security-for-github-actions/using-artifact-attestations):
an in-toto statement, signed with a short-lived Sigstore certificate issued
to the workflow run, that binds the file's SHA-256 to the repository, the
workflow file, the commit and the run that produced it. GitHub keeps the
attestations; they are listed at
`https://github.com/Bitcoin-Efficient/Bitcoin-Efficient/attestations`.

A user checks a download with the GitHub CLI:

```
gh attestation verify bitcoin-efficient-1.0.12-win64-setup.exe --repo Bitcoin-Efficient/Bitcoin-Efficient
```

This succeeds only if the file is byte for byte one that `release.yml` in
this repository produced, and it prints the commit it was built from. It
proves more than `SHA256SUMS` alone, which can only be compared with itself:
an attacker who replaced a release file would also have to make GitHub sign
for it. It does not prove that the workflow compiled the file faithfully
from the source; that needs reproducible builds, which the project does not
have.

Manual runs of the workflow attest their files too, so a program taken from
a run's artifacts can be verified the same way.
## After the release

* Set `_CLIENT_VERSION_IS_RELEASE` back to `false` on `master` and raise the
  version number for the next release.
* Start the next release notes.

## What this process does not have

Bitcoin Core's release process includes the following steps. Bitcoin Efficient
does not have them yet, and a release should not claim them:

* Reproducible builds with Gitian or Guix, verified by several independent
  builders who sign the results.
* Code signing for Windows and macOS, and a macOS build for Intel processors.
* Release candidates, release branches and backports.
* Signed tags and a signed `SHA256SUMS.asc`.
* Announcement channels such as a mailing list or a website with downloads.
