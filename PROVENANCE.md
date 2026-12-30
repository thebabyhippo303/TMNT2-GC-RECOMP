# Provenance

## Game input (not in this repository)

- TMNT2, GameCube `GNIEA4`, SHA-256 of `main.dol`: `4c5402560add016ddbf1d0aa73ffd69ca995c5dbac8546a7c8dfc4640722b859`

`build.py` checks the game ID and `main.dol` before it uses a disc.

## Finished programs, version 0.1.1

| System | File | SHA-256 |
| :--- | :--- | :--- |
| Linux x86-64 | `tmnt2-gniea4-linux-x86_64.run` | `9ef4dec104a0b995c4bd02c52c52979de1bcc2867887df0123b5ee126225c1dd` |
| Windows x64 | `tmnt2-gniea4-windows-x86_64.exe` | `855df11170a7706188cd945e59482d09b4b971da019bb0776a1e117ffad519c3` |
| Android arm64 | `tmnt2-gniea4-android-arm64.apk` | `55e46b92822971a12cd0cba24b79fbb292748acc02f83bde286b29e7656702cd` |

These record how the programs were made. They don't say how far the game has been played.

## Parts fetched when building

| Part | Source | Revision |
| :--- | :--- | :--- |
| Host | https://github.com/thebabyhippo303/Kami-No-Shinden | `5edcd97a8040bb4d02544514998df20b15785244` |
| Renderer | https://github.com/thebabyhippo303/eye-of-providence | `v0.1.24` |
| Lifter | https://github.com/thebabyhippo303/Nimbus-Lifter | `66c75eb4c045be1be1324e05ce33ac24fa9ce8c0` |
| SDL 3.4.10 | https://github.com/libsdl-org/SDL | `12b34280415ec8418c864408b93d008a20a6530687ee613d60bfbd20411f2785` (archive SHA-256) |

## Third-party files in this repository

| File | What it is | License |
| :--- | :--- | :--- |
| `launcher/src/stb_truetype.h` | Font drawing, by Sean Barrett | MIT or Unlicense |
| `launcher/src/tnrp_fonts.inc` | The Lato font, by Łukasz Dziedzic | OFL-1.1 |
| `launcher/import/src/launcher/vendor/zstd` | zstd, for compressed discs and the program's own package, by Meta Platforms, Inc. and affiliates | BSD-3-Clause |
| `launcher/import/src/launcher/vendor/lzma` | LZMA SDK, for 7z archives and compressed discs, by Igor Pavlov | LZMA-SDK-9.22 |
| `launcher/import/src/launcher/vendor/bzip2` | bzip2, for compressed discs, by Julian R Seward | bzip2-1.0.6 |
| `launcher/import/src/third_party/unrar` | UnRAR 7.3.2, opens RAR archives. It may not be used to make a RAR archiver, by Alexander Roshal | LicenseRef-UnRAR |

The icons are drawn by a program from the game's name and code. They contain no game art.
