# Security Review: PoCP and Wallet Hardening

This document records the findings from the 2026-12-14 referee review and
the repository changes made in response.

| # | Severity | Status | Finding |
|---|----------|--------|---------|
| 1 | High | Documented/soft-forked | Lane indexing is now explicitly zero-based in v1.0; PoCP v1.1 uses an activation origin and first lane block as index 1. |
| 2 | Low | No code change | Rational New Field values encode numerator and denominator explicitly, including denominator 1 for integer values. |
| 3 | Low | Documented | History coverage now explicitly identifies blocks 977553-977571 as rehearsal-loaded. |
| 4 | Low | No code change | PoST integer and 72-byte commitment encodings are little-endian and already normative. |
| 5 | Low | No code change | Taproot is backported and always active for inherited mainnet blocks with the BIP341 exception. |
| 6 | High | Implemented | New wallet addresses use an independent encrypted ordinary-key seed; legacy mappings remain loadable for migration. |
| 7 | Low | No code change | First-index grinding is not a complete lookup-cost result; the broader storage-computation result remains a limitation. |
| 8 | Low | Documented | Monte Carlo sample and variance details remain test-documentation work, not a consensus rule. |
| 9 | Low | No code change | Witness-v2 signature hashing uses the spent scriptPubKey and the BTCE signature-hash envelope. |
| 10 | Critical | Soft-forked | PoST is rejected after the PoCP v1.1 activation height. It remains unchanged before activation. |
| 11 | Medium | Soft-forked/hardened | PoST direct fetch is skipped after activation and PoST blocks are rejected by header/full-block validation. |
| 12 | High | Soft-forked | PoST is disabled after activation; no new PoST target is claimed to be safely calibrated until a proven replacement exists. |
| 13 | High | Soft-forked | PoCP v1.1 uses lane-local monotonic timestamps and the activation origin. |
| 14 | Low | Documented | Duplicate of finding 3; continuous history coverage is stated explicitly. |
| 15 | Medium | Soft-forked | PoCP v1.1 uses lane-local parents rather than cross-lane parent timestamps. |
| 16 | High | Soft-forked | PoCP v1.1 schedule changes cannot reset a lane target backward after a future-timestamped drought breaker. |

## Mainnet safety

The live fork block and v1.0 rules are unchanged. `nPoCPV11ActivationHeight`
defaults to the maximum height on mainnet and can only become active with an
explicit configuration and reviewed activation height. Before activation:

- existing PoST and hashcash blocks validate exactly under v1.0;
- stratum continues to serve hashcash work;
- live block 979220 and existing chain state are not modified.

After activation:

- bit 29 of `nVersion` is required as the PoCP v1.1 signal;
- PoST lane blocks are rejected;
- hashcash uses the lane-local activation schedule;
- a new PoST lane requires a separate proof construction and activation, not
  a parameter change to v1.0.
