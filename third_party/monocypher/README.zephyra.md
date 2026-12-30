# Monocypher

Unmodified `src/monocypher.c`, `src/monocypher.h` and `LICENCE.md` from upstream
tag **4.0.2**: https://github.com/LoupVaillant/Monocypher/tree/4.0.2.

Zephyra uses the incremental AEAD API and secure wipe. Platform random-byte
generation and package I/O live in `engine/src/package_protection.c`; no upstream
cryptographic implementation is changed. Distribution notices include the
upstream dual BSD-2-Clause/CC0 license.
