### This is a document that describes design decisions taken during the development of EasyPhotoBackup.

## General information

### Why a new app
The application is designed for easy and secure file backup from a mobile phone to PC. The main goal is to be as simple as using Dropbox or Google Drive on the phone, but remain fully local.

This application was initially developed to serve my personal needs, as while [de-googling](https://en.wikipedia.org/wiki/DeGoogle) my devices I could not find a good alternative to Google Drive for doing daily backups.

##### Alternatives considered
- Another cloud storage
  - Simplest solution
  - Problems with most cloud storages is that most of them store the files unencrypted on their servers, meaning that the files may easily leak, or theoretically be accessed by the employees of those companies (or used to train AI)
  - A problem with encrypted storages, is that loosing keys to them is equal to losing all my files, so I would need to back them up in a different way anyway
- Running a local cloud
  - This is probably the most reasonable solution
  - But it is complex to set up right (without any security issues)
  - It is often an overkill for just one-way file backups
- Existing backup applications
  - Most of them don't have good security that one would expect for an app that manages photos
    - Some of them don't use any encryption at all
    - Others allow to MITM or don't restrict who can upload files to your machines
- Back up with cable
  - Most secure solution
  - I'm very lazy, and will do it once or twice a year, which means a lot of my files are going to be lost when I lose my phone

 ### How does it work

 It works in a very simple way, there are two different apps: Host app and Client app.
 1. The user installs the Host app on their PC and the Client app on their smartphone.
 2. Then the user needs to pair the Host and Client app once, and set up which folders they want to back up.
 3. After that, every time the PC and the smartphone are in the same Wi-Fi network, the Client will back up new files to the PC.

### What are the goals of the development

From most important to least important
 1. The communication between the Client and the Host app should be end-to-end encrypted, and shouldn't be exploitable (more details below)
 2. The process of working with the app should be as seamless as possible
 3. It should not collect or leak any unnecessary information (no AD tracking, no data collection)
 4. The app should eat as less resources as possible (especially the smartphone version)
 5. It should be stable, and if crashing should not corrupt the storage.

 ### What are the non-goals
 1. Two-directional file transfer
 2. Any other file transfer other than backing up files
 3. Smartphone versions of the Host application

## Design decisions

### Language of choice
The core of the application is written in C++, the Android-specific code is written in Kotlin.

### Alternatives considered
- Rust
  - [Initial prototype](https://github.com/gameraccoon/easy-photo-backup-old) of the application was written in Rust, however there were multiple issues with it that made it not a preferable choise
    - Interoperating with Kotlin was a mess, there weren't any good FFI alternatives that worked out of the box and were not convoluted, and the ones I tried were very fragile (uniffi for example only worked on x64 Linux, the only type of machine that I didn't have at home at a time)
    - No support for reproducible builds on Rust (at the time when I tried)
    - Difficult to review because of deep dependency trees
- Pure Kotlin
  - Not the language I really familiar with, or eager to learn in depth
  - May not work well, if I ever want it to work on iOS

### Transport protocols

The app works over Wi-Fi, using both TCP and UDP (for different purposes).

It uses Noise protocols for encrypted communication.

It only allows unencrypted communication when in Pairing mode (enabled manually during pairing process).

These are all the ways it communicates over the network:
- Unencrypted UDP network service discovery (NSD) during pairing, works very similarly to Bonjour Apple protocol, but is much more simple
  - Client broadcasts plaintext packets over the network
  - Host listens to the packets on a predefined port, when receives such a packet it answers with the ID and port of the Host in plaintext
- Unencrypted TCP Messaging during pairing
  - Client sends a pairing request to the Host in plaintext and initiates Noise_XX handshake (details below)
  - Client and Host establish the handshake, which is used to generate a one-time pairing code and shared secret for identification tags (below)
- Encrypted UDP network service discovery (NSD)
  - As a precondition, Client and Host independently generate identification tags, based on their shared secret and current data and time
  - Client broadcasts a randomly-looking tag over the network
  - Host listens on a predefined port, and if receiving a tag, compares with the list of expected tags, if matches, it encrypts the Host port and sends it back encrypted
- Encrypted TCP messaging during file exchange
  - As a precondition, Client and Host independently generate identification tags, based on their shared secret and current data and time (differently from NSD tags, but the same idea)
  - Client initiates a Noise_KK handshake prepended with the tag
  - Host checks if the starting bytes of the TCP message match any of the known tags and proceeds with the handshake in case it does
  - The shared secret from the handshake is used to encrypt the rest of the file exchange communication (Normal Noise protocols operation)
  - During the exchange file data (metadata + file contents) sent in fixed size chunks, the answers back are also sent in fixed sized chunks after the specific number of chunks. All that to make it more difficult to guess how many files, or files of which size are sent

### Encryption

Noise_XX_25519+MLKEM768_ChaChaPoly_BLAKE2b is used for exchanging pairing information.

Noise_KK_25519+MLKEM768_ChaChaPoly_BLAKE2b is used for file exchange.

Primitives from [monocypher](https://monocypher.org/manual/aead) and [mlkem-native](https://github.com/pq-code-package/mlkem-native) libraries are used to implement these hybrid X25519 + MLKEM768 Noise protocols.

X25519 (monocypher) and ML-KEM-768 (mlkem-native) combined for hybrid public key cryptography
BLAKE2b (monocypher) for hashing
XChaCha20/Poly1305 (monocypher) for authenticated symmetrical encryption

#### Important security aspects (general)

1. End-to-end encryption: there should be measures put in place to not allow any non-trusted device to see any unencrypted data or perform man-in-the-middle (MITM) attack on the connection
2. Forward secrecy: collecting network data and then breaking into someone's PC should not allow to decrypt the old data
3. Identity hiding and avoiding fingerprinting: for a device that can observe the network it should be difficult to identify the Client or Host devices reliably
4. DoS protection: it should be difficult-to-impossible to draw the Host or Client devices unresponsive (whether the apps itself, or the devices)
5. Reducing attack surfaces: breaking into one device should not result in disclosing any information than necessary
   - For example, Client device should not be able to probe the filesystem of the Host device beyond the download folder, or Host device can not request Client device to re-send previously sent files without human involvement

#### Noise protocols implementation

The implemented Noise protocols are basically normal [Noise](https://noiseprotocol.org/noise.html#interactive-handshake-patterns-fundamental) and [PQNoise](https://eprint.iacr.org/2022/539.pdf) running at the same time, with combining their handshake hashes and chaining keys.

This is to achieve post-quantum encryption (or post-AI, how it is called today), but not lose security properties of X25519. This however makes the handshakes really heavy (good thing we don't do them often).

This is how it looks, note that `e` and `s` in the hybrid version includes both X25519 and MLKEM768 public keys.

| Noise_XX | Noise_pqXX | resulting Noise_XX | notes |
| --- | --- | --- | --- |
| -> e | -> e | -> e | |
| <- e, ee, s, es | <- ekem, s | <- e, ee, ekem, s, es | ML-KEM-768 public keys sent twice here, to not introduce new sequence token and keep it simpler to review |
| -> s, se | -> skem, s | -> s, se, skem | the order of `skem` and `s` (and `ekem` and `e` below) doesn't matter for the ML-KEM implementation |
| | <- skem | <- skem | this message only exists for the ML-KEM support |

| Noise_KK | Noise_pqKK | resulting Noise_KK |
| --- | --- | --- |
| -> s | -> s | -> s |
| <- s | <- s | <- s |
| ... | ... | ... |
| -> e, es, ss | skem, e | -> e, es, ss, skem |
| <- e, ee, se | ekem, skem | <- e, ee, se, ekem, skem |

#### Alternatives considered

* [TLS](https://en.wikipedia.org/wiki/Transport_Layer_Security)
  * From other protocols only TLS was considered as an alternative because of the security properties it provides.
  * It was very difficult to find a library that can be built for all the platforms without issues, and would not require setting up full certificates
  * Even though the TLS implementation would be mostly implemented on a library side, it may be difficult to set up right (e.g. to not accidentally support some old version of some protocols)
* Things like OpenPGP and similar weren't considered, as they don't provide forward secrecy or identity hiding

### Data storage

[LMDB](https://en.wikipedia.org/wiki/Lightning_Memory-Mapped_Database) is used for persistent data storage. The data storage leaves unencrypted on PC, and unencrypted inside internal app storage on Android.

#### Alternatives considered

* [SQLite](https://en.wikipedia.org/wiki/SQLite)
  * It was a tough choice between LMDB and SQLite as both are crash-resilient (don't corrupt data when crashing), and provide very good speed on benchmarks
  * Was not chosen mainly because the stored data was planned to be very simple, so a non-SQL database sounded like a simpler (and hopefully more efficient) solution
* Custom file formats
  * The Rust version and the first C++ versions had some custom data formats, but those were thrown away as they were not crash-resilient and they did not provide any benefits compared to LMDB
