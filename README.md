# sdr-gpd

[![ci](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/sdr-gpd)](https://github.com/goabonga/sdr-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A terminal application for software-defined radio.

## Requirements

- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, found with
  `pkg-config`, and ncursesw;
- Python 3 for the interface tests.

## Usage

```bash
sdr
sdr --help
sdr --version
```

## Keys

| Key | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |

## Build

```bash
make
./build/sdr --version
```

`make install` installs the binary under `$(PREFIX)/bin` (default
`/usr/local`) and the manual page under `$(PREFIX)/share/man/man1`, honouring
`DESTDIR`; `man ./doc/sdr.1` reads it from the sources.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The interface tests drive the program in a pseudo-terminal.
`make test` also stages `make install` and checks the manual page.

## Code quality

```bash
make format-check   # clang-format
make lint           # clang-tidy
make format         # apply clang-format
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE)
