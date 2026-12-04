# RezTopAntiCrash

Native C++ Source2Mod plugin for diagnosing suspicious incoming CS2 voice messages.

## Current stage: monitor-only

- Hooks incoming `clc_VoiceData` messages before the server processes them.
- Reads the nested `audio` protobuf fields without copying the voice payload.
- Aggregates per-slot message count, voice-data bytes, maximum message payload, sequence bytes, packet count and packet-offset count in 10-second windows.
- Logs summaries to the Source2Mod log.
- Does **not** block, mute, kick or ban anyone. No guessed size/rate thresholds are enforced.

This first stage is intentionally passive. Ordinary voice messages may legitimately have similar sizes or repeated values. Detection thresholds must be established from real server measurements and protocol validation before enabling any blocking.

## Build (Linux server)

Requirements: Git, Python 3, CMake 3.18+, GCC/Clang with C++20.

Clone with the SDK submodule:

```bash
git clone --recurse-submodules https://github.com/JekProGamer/RezTopAntiCrash.git
cd RezTopAntiCrash
python3 vendor/source2mod-sdk/tools/deps.py init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The output is:

```
build/addons/source2mod/plugins/reztop_anticrash.smx
```

## Install

Copy `reztop_anticrash.smx` to:

```
game/csgo/addons/source2mod/plugins/
```

Then restart the server or load it from the server console:

```
s2m load reztop_anticrash
```

Check:

```
s2m list
s2m info <plugin-id>
```

## Log interpretation

A summary is emitted per active player slot after approximately 10 seconds of voice traffic. It includes:
- `messages`: number of voice messages seen in the window;
- `bytes_total`: sum of the nested `audio.voice_data` lengths;
- `bytes_max`: largest `voice_data` field observed in the window;
- `sequence_max`: largest `sequence_bytes` value observed;
- `num_packets_max`: largest `num_packets` value observed;
- `offsets_max`: largest repeated `packet_offsets` count observed.

Slot numbers are Source 2 player slots (0-63), not Steam IDs.

## Safety

This plugin is an observation tool, not a complete anti-crash fix. It cannot prove that a voice message caused a client-side crash, and it does not inspect raw UDP datagrams before the engine's network layer. Do not deploy experimental blocking rules on a live server without controlled testing.
