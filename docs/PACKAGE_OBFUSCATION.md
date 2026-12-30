# Optional archive obfuscation

Authenticated encryption is a separate optional mode, documented in
[package protection workflows](CONSOLE_GRAPH_AND_PACKAGE_WORKFLOWS.md#encrypted-packages).
The exclusions below apply to legacy obfuscation, not encrypted envelopes.

In Project Settings → Build, enable Pack Assets and enter a nonzero unsigned
32-bit Obfuscation key. Save before building. Zero keeps the original ZPAK
version 1 encoding. A nonzero setting requires packed output and produces
version 2. Rebuild all player SDKs with a version 2 reader before using this
option. Current readers also mount version 1 archives.

The reversible mask covers names in the index and regular packed file contents,
including packaged graph assets and localization tables. Offsets, lengths and
the seed remain readable. Direct streams (.wav, .ogg, .mp3, .flac and .zscene)
retain their original payload bytes. Loose assets, game.zproject, generated C,
native code and build intermediates are outside this format. Keep the generated
directory out of distribution archives.

The seed is stored with the client and in the project. This feature provides
neither encryption nor authentication. Do not use a password or any secret.
