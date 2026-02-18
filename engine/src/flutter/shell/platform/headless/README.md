# Headless Dart VM Embedder

A minimal Flutter embedder that runs Dart/Flutter apps **without any rendering**.
All frames are discarded. Hot reload and debugging work via the VM service.

## Usage

### Building the engine (required)

The headless embedder is only available when building the Flutter engine from source:

```bash
cd engine/src
./flutter/tools/gn --unoptimized  # or your preferred config
ninja -C out/host_debug  # builds flutter_headless
```

The `flutter_headless` executable will be at `out/host_debug/flutter_headless`.

### Running with Flutter

1. Ensure your project has Linux desktop support (`flutter create .` with linux enabled)
2. Build the engine with the headless target (it's included in the platform build)
3. Run with local engine:

```bash
flutter run -d headless --local-engine=host_debug
```

The headless device only appears when using `--local-engine` since `flutter_headless`
is built as part of the engine, not shipped in the Flutter SDK.

### Standalone usage

You can also run `flutter_headless` directly with the path to your app's flutter_assets:

```bash
./flutter_headless /path/to/build/linux/x64/debug/bundle/data/flutter_assets
```

## What's included

- Dart VM with full debugging support
- VM Service for hot reload, DevTools, etc.
- Software renderer with no-op present (all frames discarded)
- No window/display - runs completely headless

## What's disabled

- All Flutter rendering (Skia/Impeller)
- Window creation
- Input handling
- Platform plugins that require display

You can add your own rendering layer in the future by modifying the embedder.
