# EasyPhotoBackup

Direct automatic file back up from your Android device to your computer over your local Wi-Fi network.

No cloud storage, no third-party servers, and no subscription required.  
(also no ads, no tracking, no spying on you)

## How It Works

1. Install the host app on your PC.
1. Pair your phone app with the host app.
1. Choose what folders you want to back up.
1. Every time your phone is in the same Wi-Fi network with your PC, and the PC is on, your files will be backed up to the PC automatically.

<img width="500" alt="connection-diagram-presentation" src="https://github.com/user-attachments/assets/c7e6dc99-685a-4d83-b8f2-59efdbefd695" />

All backup data is end-to-end encrypted, including the file metadata. The information about the used protocols can be found at the bottom of the page.

The file transfer can be safely interrupted and resumed at any point (including mid file), the used storage is crash-proof (thanks to LMDB as the local storage).

## Caution: The Application Is in Development

Even though most of the groundwork is already done (and I already use it for backing up my files), there are many features to add before the app can be considered useful to other people.

What is left until the first beta:

- [x] UI for pairing with MITM protection (6 digit SAS codes)
- [x] Activity log
- [x] Fix issues related to background task lifetime
- [ ] UI for configuring the host application (PC app)
- [ ] UI for selecting folders to back up (right now it automatically backs up a selection of folders)

Before the first beta, neither protocol nor local storage versions are fixed and updating the app may require completely reinstalling it with removing all the configs and storage.

What is left until calling it functional enough for version 1.0:

- Per-host and per-folder backup settings
- The ability to set fixed IP (and with that the opt-in ability to work through internet)
- UI prettifying
- Giving it a name
- Add fuzz-testing
- Make builds reproducible

Version 1.0 is an imaginary milestone for calling the app ready for publishing. The app should already be functional (and stable) from the first beta (from the moment of giving it any version number).

## Building Requirements

Windows/Linux/Mac:

- git
- CMake 3.22.1 or higher
- a compiler supporting C++20

Android:
- Android Studio with NDK installed (SDK versions may change, you'd need to check the latest config)

## Building

Linux/Mac:
- cd build
- cmake ..
- make

Windows with MSVC
- cd build
- cmake ..
- Open the generated project in VS or use MSVC toolchain to build

## Stance on AI

This app is almost entirely "boomer-coded"[^1], AI is used for code-reviewing, extending test suites (writing tests to cover corner cases based on existing tests), helping me with UI Kotlin code (partly writing it, partly recommending how to solve some weird Android UI issues), doing some small mechanical changes, and helping with researching some topics.

Eventually, as models become better (or rather, as good enough models become more available), I will probably use more of it, but that remains to be seen.

I also don't prohibit using AI for code contributions, as long as a human owns the contribution. More details in [CONTRIBUTING.md](https://github.com/gameraccoon/easy-photo-backup/blob/main/CONTRIBUTING.md).

## Security and encryption

A lot of care was put to make the app both secure by design, and secure by default.

The file exchange is end-to-end encrypted, it uses modern encryption[^2] and quantum-resilient algorithms.

You can find more details about the choices of protocols and security considerations can be found in [the design document](https://github.com/gameraccoon/easy-photo-backup/blob/main/DESIGN-DOCUMENT.md#encryption).

[^1]: Meaning, written manually by a human typing with their physical fingers on a physical keyboard to produce code directly, without using generative AI or LLM-autocomplete, and without copying code from AI chatbots.
[^2]: Meaning, uses currently recommended algorithms instead of obsolete encryption algorithms that the cryptography community advises again.
