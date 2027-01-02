# WebRTC

`RTCPeerConnection` is implemented over the external
[libdatachannel](https://github.com/paullouisageneau/libdatachannel)
library, which supplies ICE, DTLS, SRTP and the SCTP data channels. Call
audio is Opus, encoded and decoded by the system
[libopus](https://opus-codec.org/) and call video is VP8, encoded and
decoded by the system [libvpx](https://www.webmproject.org/code/). All
three are system dependencies: never vendored and never committed.

## Build

The feature is optional and auto-detected (`-Dwebrtc`). Meson looks for
libdatachannel through pkg-config, then through its CMake package, and
last under `-Ddatachannel_root=<prefix>` (a prefix holding
`include/rtc/rtc.h` and `lib/`), and for libopus through pkg-config
(`libopus-dev`, `opus-devel`, MSYS2 `mingw-w64-ucrt-x86_64-opus`). Both
must be present. libvpx (`libvpx-dev`, `libvpx-devel`, MSYS2
`mingw-w64-ucrt-x86_64-libvpx`) is optional: without it calls carry
audio only. The summary line
`WebRTC (libdatachannel)` reports the outcome. A build without it keeps
the inert `RTCPeerConnection` placeholder, as before.

Windows has no MSYS2 package, so build the library once into a prefix:

```sh
git clone --recursive https://github.com/paullouisageneau/libdatachannel
cmake -S libdatachannel -B libdatachannel/build -G Ninja \
    -DCMAKE_INSTALL_PREFIX=$PWD/prefix -DCMAKE_BUILD_TYPE=Release \
    -DUSE_GNUTLS=0 -DUSE_NICE=0 -DNO_WEBSOCKET=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON
cmake --build libdatachannel/build && cmake --install libdatachannel/build
meson setup builddir -Ddatachannel_root=$PWD/prefix
```

`libdatachannel.dll` must be on `PATH` (or next to the executables) at
run time.

## Structure

- `src/webrtc.c` is the native layer. It exposes a small private object
  to the engine script and owns every libdatachannel handle. The library
  calls back on its own threads; each callback only queues an event and
  wakes the JavaScript thread, which delivers the events as one task.
  Handles are validated against the owning page before use, a page may
  hold at most 16 peer connections, and closing the page deletes them.
- `src/webrtc_media.c` carries the call audio of one peer connection. It
  reads incoming RTP straight from the library, decodes Opus and plays
  each remote source through its own SDL playback stream (60 ms of
  buffering, loss concealment for short gaps). A send thread reads the
  microphone capture of `src/mic.c`, encodes 20 ms Opus frames and sends
  them with the audio-level header extension and RTCP sender reports.
  Without SDL the module compiles to stubs and calls carry no audio.
- `src/webrtc_video.c` carries the call video. Incoming VP8 packets are
  put back in order, assembled into frames, decoded and published as
  textures under an unguessable token; `src/video.c` paints a `<video>`
  whose stream holds the matching remote track from that token. A lost
  packet drops the frame and asks the sender for a key frame (PLI);
  receiver reports and a REMB estimate go out once a second. For
  sending, a timer on the engine thread takes the current camera frame
  and an encoder thread turns it into VP8 packets, answering key-frame
  requests and following the receiver's bitrate estimate up to 800 kbit/s.
- `data/js/webrtc.js` is the engine script that implements the web API
  on top: `RTCPeerConnection`, `RTCSessionDescription`, `RTCIceCandidate`,
  `RTCDataChannel`, transceivers, senders and receivers, the transport
  objects and the event classes.

## What works

- Offer/answer negotiation in both directions, trickle ICE with STUN and
  TURN servers, `iceTransportPolicy: 'relay'`.
- Data channels: reliable and unreliable, ordered and unordered,
  negotiated ids, text and binary messages, `bufferedAmount` and the
  low-water event.
- Audio and video transceivers are negotiated (Opus, VP8 with RTX), so a
  conferencing service completes its handshake and the call connects.
- Call audio in both directions. The microphone is sent while a live,
  enabled `getUserMedia` audio track sits on a sender and the page holds
  the microphone permission; `replaceTrack(null)` and `track.enabled =
  false` stop it. Remote audio plays while a media element that is not
  muted has the remote stream as its `srcObject`. `getStats()` reports
  `inbound-rtp` and `outbound-rtp` audio entries.

- Call video in both directions, VP8 at the camera's 640x480. The
  camera is sent while a live, enabled `getUserMedia` video track sits
  on a sender and the page holds the camera permission. A remote video
  track shows in any `<video>` whose `srcObject` stream contains it,
  with `videoWidth`, `videoHeight` and the loading events following the
  decoded frames, also while the element is `display: none`. A clone of
  a remote track shows the same video. `getStats()` reports video
  `inbound-rtp` and `outbound-rtp` entries; every RTP entry names its
  `ssrc` and `mid`, and inbound ones their `trackIdentifier`.

- `track` fires each time a receive slot starts receiving, including
  when a later description reactivates a slot that went inactive, and
  the track mutes when the slot stops. Tracks that share a stream id in
  the remote description share one `MediaStream`.

Not there yet: retransmission (NACK/RTX) and simulcast, codecs other
than VP8 and Opus, echo cancellation and noise suppression (use a
headset), and media that a page routes through Web Audio, canvas
capture or insertable streams instead of a media element.

A session description the page edits before `setLocalDescription` is
kept as `localDescription`, but the transport parameters are always the
ones the library generated.

## Privacy

Host ICE candidates carry the machine's local addresses, as in every
browser without mDNS candidate obfuscation. A page can therefore learn
them by creating a peer connection.

WebRTC traffic does not use the configured proxy: STUN, TURN and media
packets go straight to the network, so a page and the servers it names
can learn the address the proxy would hide.
