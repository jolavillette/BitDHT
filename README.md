# BitDHT

The library RetroShare uses to find its friends on the Internet. It joins the
BitTorrent distributed hash table (DHT): a node announces its address there under
a hash, and its friends look that hash up. No central server is involved.

This repository is a fork of [RetroShare/BitDHT](https://github.com/RetroShare/BitDHT).
Its branch `bleeding-edge` holds the changes of
[RetroShare Bleeding Edge](https://github.com/jolavillette/RetroShare), whose build
downloads the library by itself: you only need this repository to work on it.

## Branches

| Branch | Content |
|---|---|
| `bleeding-edge` | the official code with our branches merged |
| `combo-ncs` | `bleeding-edge` and the bootstrap list built into the library: what Bleeding Edge compiles |
| `fix/...`, `feature/...` | one branch per change |
| `master` | the official code |

## What it does

- Joins the DHT from a list of known nodes, then remembers the good ones.
- Looks up and announces hashes, and reports the addresses it finds.
- Connects two nodes behind firewalls through a third one, or relays them.
- Leaves out nodes that misbehave, and banned addresses.
- Estimates the number of RetroShare nodes on the DHT.

## Files

| Folder | Content |
|---|---|
| `src/bitdht` | the DHT: messages, peers, queries, stores |
| `src/udp` | the UDP layer it works on |
| `src/util` | files, threads, network helpers |
| `src/example` | a small program that uses the library |
| `src/tests` | the tests |

## Build

You need git, CMake 3.15 or newer and a C++ compiler:

    git clone -b bleeding-edge https://github.com/jolavillette/BitDHT.git
    cd BitDHT
    cmake -S . -B build
    cmake --build build

The result is the static library `build/libbitdht.a`.

To build RetroShare with your copy, add
`-DFETCHCONTENT_SOURCE_DIR_BITDHT=<path of your copy>` to the first `cmake`
command of [its guide](https://github.com/jolavillette/RetroShare/blob/bleeding-edge/BUILD-cmake.md).

## Licence

LGPL-3.0-or-later for most of the library; each file names its licence, and the
texts are in [LICENSES](LICENSES).

## Credits

BitDHT was written by [drbob](https://github.com/drbob), the founder of RetroShare, with [Cyril Soler](https://github.com/csoler) and the
RetroShare contributors. Its CMake build, and the bootstrap list built into the
library, are the work of [David Bears](https://github.com/dbear496).
