# Repository Guidelines

## Project Structure

- `client/main.cpp` starts the Qt Widgets application. `window.h` declares shared window state. Keep message handling in `window_network.cpp`, layout persistence in `window_layout.cpp`, and HUD rendering in `window_hud*.cpp`.
- `client/reference/` holds logos and the field image. Register assets in `client/resources.qrc` and new C++ sources in the root `CMakeLists.txt`.
- `RM2027-CustomTerminal-CommunicationBackend/` is a Git submodule providing MQTT and video libraries. Keep backend changes separate from client changes.

## Build and Run

Run from the repository root in Ubuntu or WSL with GUI support. Check that the backend checkout, CMake 3.16+, a C++17 compiler, Qt 5.15 Widgets, and Paho MQTT C++ development libraries are available.

Configure once, then rebuild after edits.

```bash
cmake -S . -B build/hj-client
cmake --build build/hj-client --target HJ_Client -j 4
```

Start the telemetry demo in one terminal.

```bash
python3 python/run_demo_server.py --host 127.0.0.1 --port 3333
```

Launch the client in another terminal. Video requires a separate UDP source.

```bash
./build/hj-client/HJ_Client --host 127.0.0.1 --port 3333 --id 3 --video-port 3334
```

## Coding Style

Use four spaces and same-line opening braces in C++. Follow `Window`, `applyWindowPreferences()`, `demoMode_`, and `video_view.cpp` for classes, methods, private fields, and filenames. Keep functions short and avoid redundant checks. Follow nearby formatting. The repository has no configured formatter or linter.

## Testing

The client has no automated test target or coverage threshold. Run the demo and check both views with F3. Verify that explicit zeros display as `0` and unavailable values as `--`. Stop and restart the server. Confirm live values clear on disconnect and return only after fresh messages arrive. For layout changes, resize panels and relaunch to check persistence.

## Commits and Pull Requests

Follow recent subjects such as `fix(client): restore data validity and workspace layout` or `feat(ui): add panel resizing`. Keep commits focused. Describe the change, link related issues, list checks performed, and attach screenshots for visual changes. Exclude build output and IDE settings.

## Agent Instructions

Confirm source-file boundaries before editing. Ask before downloads or cleanup. Never delete files in bulk. Explain approval requests briefly in Chinese and flag incorrect commands.
