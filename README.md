# AudioWorkspace

C++20 audio project framework.

## Build

```sh
cmake -S . -B build -DAW_WITH_TRACKTION=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

CMake downloads the pinned upstream Tracktion Engine and JUCE revisions over HTTPS.
For offline builds use `-DAW_TRACKTION_SOURCE_DIR=/path/to/tracktion_engine` with its submodules initialized.

To test the standalone project model without dependencies, configure with `-DAW_WITH_TRACKTION=OFF`.

See `docs/architecture.md` for implementation status and `NOTICE.md` for third-party notices.
