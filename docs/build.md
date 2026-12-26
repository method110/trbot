# Build TRBot

Choose one build method. Both produce a Windows x64 package. To install it, follow the [README](../README.md#install-and-run).

## Windows without Docker

Install Git, Visual Studio with Desktop development with C++ and the Windows SDK, LLVM with clang-cl, Ninja, CMake 3.29 or newer, the Geode CLI and Geode SDK 6.1.0.

Open **Developer PowerShell for Visual Studio** with the x64 toolchain in the repository root. Set `GEODE_SDK` to your SDK directory. Keep `geode`, `clang-cl`, `cmake` and `ninja` on PATH. The first configuration downloads dependencies. Set `GEODE_BINDINGS_REPO_PATH` only to use a local bindings checkout.

```powershell
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
```

The package is `build/windows/method110.trbot.geode`. The tests run without launching the game. They cover macro formats, playback timing, the editor, CPS, bookmarks, ImGui controls, trajectory prediction and render timing.

## Docker on Windows

Start Docker Desktop with Linux containers. In PowerShell, run the following command from the repository root.

```powershell
.\build.ps1
```

The script runs the macro tests and builds `out/method110.trbot.geode`. Use `.\build.ps1 -TestsOnly` to skip packaging. The container supplies the SDK and compiler.

## Optional checks

- To check the export schedule without encoding, run `.\build\windows\trbot_render_test.exe --replay "path\to\macro.slc"`.
- To test actual encoding, pass the directory containing `ffmpeg.exe` and an empty output directory to `trbot_render_test.exe`. The test generates synthetic video.
- Check in-game behavior separately. Try pause and resume during a hold, seek forward, jump to a bookmark and compare the next inputs with uninterrupted playback.
