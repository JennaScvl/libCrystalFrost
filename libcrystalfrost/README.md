# libcrystalfrost

Firestorm's protocol and client code as a native Windows library with a flat
C API, built for P/Invoke from Unity. Licensed under the GNU LGPL 2.1, like
the Firestorm code it is derived from.

## Layout

This repository is a fork of Firestorm. Upstream files stay untouched; everything
of ours lives in this folder:

| Path | What it is |
|---|---|
| `CMakeLists.txt` | Builds the upstream modules we need, plus our two DLLs and `cftest` |
| `cmake/` | Stand-ins for upstream's `Prebuilt.cmake` and `Copy3rdPartyLibs.cmake` |
| `include/libcrystalfrost.h` | The public C API |
| `client/` | Headless client layer (login, caps, circuit, event queue, C API) |
| `tools/cftest/` | Console test app |
| `unity/` | The C# runtime package for Unity (`com.crystalfrost.crystalfrost-runtime`) |
| `shaders/` | HLSL ports of Firestorm's shaders, a Unity package (`com.crystalfrost.crystalfrost-shaders`); renderers on other engines can ignore it |
| `data/` | Runtime data of our own (the bundled `grids.xml`) |

Upstream modules currently built: `llcommon`, `llmath`, `llmeshoptimizer`,
`llfilesystem`, `llxml`, `llcorehttp`, `llmessage` (plus `llprecompiled`).

## Build

Requires Visual Studio 2022 (MSVC x64), CMake 3.21+ and Python 3.

```bash
cmake -S libcrystalfrost -B build-libcrystalfrost -G "Visual Studio 17 2022" -A x64
cmake --build build-libcrystalfrost --config RelWithDebInfo --target cftest
```

Output goes to `build-libcrystalfrost/RelWithDebInfo/`. Ship all of these together:

- `libcrystalfrost.dll` is the DLL Unity P/Invokes.
- `libcrystalfrost_core.dll` contains all Firestorm code. `libcrystalfrost.dll` loads it at runtime.
- `message_template.msg`, `message.xml` and `ca-bundle.crt` are runtime data, loaded from beside the DLLs or from `cf_config.data_dir`.

### Dependencies

Configuring reads each package's URL and SHA1 from upstream `autobuild.xml`,
then downloads and verifies the same prebuilt package the viewer uses (see
`cmake/Prebuilt.cmake`). You don't need autobuild or vcpkg. When upstream bumps
a dependency, the bump arrives with the merge.

## Taking upstream changes

```bash
git fetch firestorm
git merge firestorm/master
```

Files under `libcrystalfrost/` never conflict. Review upstream changes to these
`indra/newview` files by hand, because `client/` is adapted from them:
`llstartup.cpp`, `lllogininstance.cpp`, `llxmlrpctransaction.cpp`,
`llviewerregion.cpp`, `lleventpoll.cpp`, `llviewermessage.cpp`,
`llappcorehttp.cpp` and `llappviewer.cpp`.

## Design notes

- **There are two DLLs because of static initialization.** Firestorm's static
  initializers (e.g. `message_prehash.cpp`) touch singletons. llcommon treats
  the first thread to do that as "the main thread". `libcrystalfrost.dll` starts
  a network thread, and that thread loads `libcrystalfrost_core.dll`. As a result
  the network thread owns all Firestorm state.
- **There is a headless `LLApp`.** Without an `LLApp` instance, the app status
  reads "stopped" and `LLCoros` kills every coroutine.
- **The renderer's main thread never waits on the library.** This is a hard
  rule for every crossing between the two:
  - The renderer pulls. It polls events and reads the latest published state
    when it wants them. If something isn't ready yet, it carries on and looks
    again next frame.
  - The library notifies, it never feeds under a lock. Data goes out through
    lock-free hand-offs only (`cf::MpscList`, `cf::LatestValue`, atomics).
    The library never takes a lock that the main thread also takes, and never
    makes the main thread wait while it finishes producing something.
  - Calls from the renderer never block. Commands go into a lock-free queue,
    and results come back as events.
  - If anyone has to wait, it is the library side: its own threads may wait
    on each other, or skip work until the renderer has read what it needs.
  - The only exceptions are `cf_init` and `cf_shutdown`.
- **`LL_ERRS` throws instead of crashing.** The failure surfaces as
  `CF_EVENT_FATAL`, so Unity keeps running.

## cftest

Credentials are read from environment variables, so they never appear in shell history:

```powershell
$env:CF_FIRST = "YourName"; $env:CF_LAST = "Resident"
$env:CF_PASSWORD = Read-Host -MaskInput "Password"
.\build-libcrystalfrost\RelWithDebInfo\cftest.exe
```

Optional variables:

- `CF_START`: `last`, `home` or `uri:Region&x&y&z`.
- `CF_LOGIN_URI`: login server.
- `CF_STAY_SECONDS`: how long to stay connected (default 30).
- `CF_LOG_LEVEL`: 0 to 3.
- `CF_LOG_MESSAGES=1`: print every inbound UDP message name.

Ctrl+C logs out early.
