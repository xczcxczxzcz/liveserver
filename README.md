# liveserver

An extremely small Linux-only static dev server written in C++.

It serves a directory, picks an available port, injects a browser reload client into HTML files, watches files for changes, and refreshes connected browsers over a WebSocket.

## Build

```bash
cmake -S . -B build
cmake --build build
```

The compiled binary is created at `build/liveserver`.

## Install

Install to the default CMake prefix:

```bash
cmake --install build
```

On most Linux systems, the default prefix installs the binary to `/usr/local/bin`.
If that location requires elevated permissions, run:

```bash
sudo cmake --install build
```

## Usage

Serve the current directory:

```bash
liveserver
```

Serve a specific directory:

```bash
liveserver ./dist
```

Choose a preferred port:

```bash
liveserver ./dist --port 5173
```

If that port is busy, `liveserver` automatically tries the next available port. Use `--strict-port` to fail instead.

## Options

```text
Usage: liveserver [directory] [options]

Options:
  --port <port>          Preferred port (default: 3000)
  --strict-port          Fail if --port is unavailable
  --disable-logging      Disable console logging
  --verbose              Show low-level connection logs
  --no-color             Disable ANSI colors
  --no-live-reload       Disable file watching and browser refresh
  --poll <ms>            File watch poll interval (default: 250)
  --help                 Show help
```

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).
