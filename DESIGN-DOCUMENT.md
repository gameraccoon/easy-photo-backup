### This is a document that describes design decisions taken during the development of EasyPhotoBackup.

## General information

### Why a new app
The application is designed for easy and secure file backup from a mobile phone to PC. The main goal is to be as simple as using Dropbox or Google Drive on the phone, but remain fully local.

This application was developed to serve my personal needs, as while [de-googling](https://en.wikipedia.org/wiki/DeGoogle) my devices I could not find a good alternative to Google Drive.

There are several potential alternatives considered:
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
  - I'm very lazy, and will do it like once or twice a year, which means a lot of my files are going to be lost when I lose my phone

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

Alternatives considered:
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

It uses Noise protocol for encrypted communication.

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



### Data storage
