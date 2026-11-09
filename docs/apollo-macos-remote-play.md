# Apollo Remote Play for Mac — local preview

This standalone Mac app uses Apollo's native PS5 registration, control, ECDH,
authenticated streaming and feedback implementation from `cv-native-remote-play`
commit `3c2bd7e4959047c05b86400457b3603359d84cdc`. It adds H.264 video and Opus
audio playback; Windows Apollo previously discarded those streams and used a
capture card for video. It does not launch or link another Remote Play client.
This target contains manual controls, not the Windows CV/script/Titan workspace.

## Use

1. Open **Apollo Remote Play.app**. Put the Mac and PS5 on the same local network,
   or provide an explicit route to a wired PS5 behind another computer. Broadcast
   discovery does not cross subnets. For a routed console, enter its exact IP and
   choose **Find PS5** to send a direct discovery request.
2. Turn the PS5 on and sign into the console user you want to play as. Enable
   **Settings → System → Remote Play → Enable Remote Play**.
3. Click **Pair PS5**, then **Find PS5** (or enter the PS5's local IPv4 address).
4. Choose **Sign in with PlayStation**. Complete sign-in in the native
   PlayStation window; Apollo captures the redirect and verifies the account
   automatically. The window uses an ephemeral WebKit store, standard TLS, and
   reads only navigation URLs—not passwords, page fields, cookies or history.
   **Having trouble?** exposes an external-browser fallback: open sign-in there,
   paste the final redirect address, then click **Finish sign-in**. An existing
   eight-byte PSN account ID encoded as base64 is also supported.
5. On the PS5 choose **Pair Device**, enter its fresh eight-digit code in Apollo,
   and click **Pair PS5**. Pairing material stays in the Mac login Keychain.
   Passwords, redirect addresses, access/refresh tokens and pairing codes are
   not written to settings or logs. The account ID is part of the Keychain record.
6. Connect a controller over USB or Bluetooth, click **Connect**, and release all
   controls once. Click the video to focus input. **Escape** leaves full screen.
   **Disconnect** releases controls and closes the session without powering off
   the PS5. There is no wake-from-rest or internet/PSN relay connection yet.

SDL recognizes compatible gamepads, including DualSense. Physical Mac/controller
acceptance is still pending. Losing video focus or switching apps neutralizes
input. Keyboard fallback: arrows = D-pad, Return = Cross, Backspace = Circle,
J/I = Square/Triangle, WASD = left stick, Q/E = L1/R1, Z/C = L2/R2, O = Options,
P = PS. Use a controller for games requiring the right stick or stick clicks.

## Build and package

Apple Silicon build tested on the owner's Mac with Qt Base 6.12.0, OpenSSL 4.1.0,
SDL 3.4.10, FFmpeg 8.1.2 and Opus 1.6.1. Minimum runtime OS is determined by
the installed libraries and written into the packaged Info.plist; setting an
older CMake deployment target does not make newer Homebrew binaries compatible.
The locally packaged build requires macOS 26.0 or later.

```sh
brew install qtbase openssl sdl3 ffmpeg opus cmake ninja pkgconf
cmake -S macos -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix)" \
  -DOPENSSL_ROOT_DIR="$(brew --prefix openssl)"
cmake --build build-mac --parallel 2
ctest --test-dir build-mac --output-on-failure
build-mac/mac_keychain_tests # unlocked login Keychain; isolated synthetic item
build-mac/mac_psn_browser_tests # actual WebKit callback; synthetic URL, no login
python3 macos/package.py
```

The package script copies runtime libraries/plugins into `dist/Apollo Remote
Play.app`, includes dependency notices/SBOMs, checks for Homebrew load paths,
ad-hoc signs and launches the actual packaged app. It replaces only its selected
generated output bundle after validation. This is a local owner preview, not a
notarized installer or a commercial release. No paid Apple signing identity is
configured. No Windows deployment, backend or owner preview is replaced.

## Implementation and limits

- macOS uses OpenSSL EVP for existing protocol AES/GMAC and secp256k1 ECDH, and
  Security.framework Keychain for opaque pairing records. The Windows target
  continues to use CNG/DPAPI. Playback is optional on the shared connection API.
- Requests 1280×720, 60 fps, AVC/SDR at 10 Mbps and stereo 48 kHz Opus. FFmpeg
  software decoding uses two threads; only the latest decoded frame is retained.
  Audio queues are capped to avoid accumulating latency after scheduling stalls.
  Version 0.1.2 requests a conservative 1200-byte media MTU to fit 1280-byte
  tunnel routes. Automatic path-MTU probing is not implemented.
- Media is authenticated before counters/queues change. Reassembly is bounded
  to three pending frames and a 40 ms deadline, with replay/duplicate handling
  and 16-bit frame/32-bit key-position rollover. Lost video requests a new key
  frame at most four times per second. Audio uses redundant previous units.
- Video parity/FEC reconstruction is not implemented. Lossy Wi-Fi may stutter
  while waiting for key frames. No HDR/HEVC, rumble, adaptive triggers, motion,
  touch gestures, microphone, internet relay, or console login-passcode entry.
- Session setup and disconnect have deadlines. Focus loss, stale input and
  disconnect send neutral controls; a failed network cannot guarantee delivery.
  The app holds a display-sleep assertion only while connecting/streaming.

## Validation checkpoint — November 9, 2026

All twelve local Release CTest suites pass: the ten existing discovery,
receiver, HTTP, crypto, registration, control, datagram, ECDH, stream-crypto and
stream-session suites, plus authenticated-media and Mac playback suites.
Coverage includes independent crypto vectors, a synthetic console handshake,
tampering/replay rejection, out-of-order frames, loss recovery, rollover,
playback profile encoding, real H.264 decode/color conversion, Opus decoding to
an SDL test audio device, and keyboard focus-release behavior. The video fixture
is a generated purple frame, not a user capture. Regenerate it with FFmpeg:

```sh
ffmpeg -f lavfi -i color=c=purple:s=320x180:r=1 -frames:v 1 \
  -c:v libx264 -preset ultrafast -tune zerolatency -f h264 macos/tests/purple.h264 -y
```

The self-contained 103 MB app passed recursive signature verification, a
Homebrew dependency-path audit and an actual startup smoke test. The app was
opened and visually checked on the owner's Mac. An isolated synthetic
Keychain item also passed add/read/update/delete checks. The owner completed
live PlayStation sign-in and Apollo confirmed account verification. Live Mac/PS5
pairing, video/audio streaming, DualSense USB/Bluetooth and gameplay latency
remain unverified. Windows CI and GitHub publication are
separate checks; no local test result implies that they passed.

### Pairing fixes — November 9, 2026

The initial browser-only sign-in did not return automatically. Version 0.1.1
adds a native ephemeral WebKit sign-in sheet that intercepts the exact Sony
redirect and runs the existing state validation and account exchange. A real
WebKit/Qt callback test passes using a synthetic URL; no test logs real codes.
The twelve existing CTest suites still pass. Discovery now binds to each LAN
interface, tries the standard local discovery port range, retries once, reports
send denial, and uses a direct request when an IP is entered. This does not
make an unrouted PS5 network reachable; the wired gateway must provide a route.
The Mac received a real PS5 discovery response over a host-only Tailscale route
through the wired Windows host, and Apollo's Find PS5 showed the console ready
to pair. Live PlayStation account verification also passed. This confirms
discovery and sign-in; pairing and streaming remain separate acceptance checks.
For this routed setup, the gateway PC and Tailscale on both computers must stay
running. Subnet routes require both admin approval and client route acceptance;
enabling client acceptance also accepts future approved routes.

## Protocol provenance

This extends the reference-informed Apollo implementation documented in
`apollo-native-remote-play.md`. The same pinned public protocol reference is
chiaki-ng v1.10.0 commit `0c4a45df0cae2af2ba2daef84e881850b07038a3`:
`lib/src/takion.c` (v12 packet fields/MAC offsets), `audio.c`/`audioreceiver.c`
(audio header/redundancy), `frameprocessor.c` (video fragment padding), and
`remote/rp.proto` (IDR request). Its upstream source carries
`LicenseRef-AGPL-3.0-only-OpenSSL`. No Chiaki library or executable is linked;
this is not represented as a clean-room implementation or a licensing clearance.
See `THIRD_PARTY_NOTICES.md` for runtime dependency provenance. Distribution
licensing and source-delivery obligations remain part of the existing release
review, not a consequence inferred from a successful local build.
