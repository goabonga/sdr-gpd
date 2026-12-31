# sdr-gpd

[![ci](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/sdr-gpd)](https://github.com/goabonga/sdr-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A terminal application for software-defined radio.

The application has no feature yet: it opens an interface where the only
actions are showing the keyboard shortcuts and quitting. It does not access
any radio.

## Requirements

- a C11 compiler (gcc or clang) and a C++11 compiler (g++ or clang++);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, ncursesw, json-c and
  toml11, found with `pkg-config`;
- Python 3 for the interface tests.

## Usage

```bash
sdr [--ascii] [--no-color]
sdr --help
sdr --version
sdr --dump-config
sdr --check-config
```

`--ascii` keeps the interface to ASCII characters, for a font without the
other ones; `--no-color` runs it without colours, as the `NO_COLOR`
environment variable does.

sdr exits with status 0 on success, 1 when the terminal is not
interactive or cannot be initialised or when the configuration is invalid,
and 2 on an invalid command line.

## Keys

| Default keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |

The keys can be changed in the [configuration](#configuration).

## Configuration

sdr reads `$XDG_CONFIG_HOME/sdr-gpd/config.toml` (by default
`~/.config/sdr-gpd/config.toml`) when it exists. Values left out keep their
defaults; an invalid file stops sdr with a message.

```bash
mkdir -p ~/.config/sdr-gpd
sdr --dump-config > ~/.config/sdr-gpd/config.toml   # start from the defaults
sdr --check-config                                 # validate the file
```

`[keybindings]` binds each action (`help`, `quit`) to a shortcut or to a list
of up to four: a printable character (`q`, `?`), `Ctrl+A` to `Ctrl+Z`, `F1`
to `F24`, `Up`, `Down`, `Left`, `Right`, `Home`, `End`, `PageUp`, `PageDown`,
`Enter`, `Tab`, `Space`, `Backspace` or `Delete`. An empty list disables an
action, except `quit`; a key cannot be bound to two actions.

`[theme]` sets the colours (`foreground`, `background`, `bar`, `dark`, `soft`,
`inactive`, `text`, `green`, `red`, `yellow`, `info`, `green_bright`,
`yellow_bright`, `red_bright`, `accent`, `cyan`, `black`), each as an
xterm-256 index (`-1` is the terminal default), a colour name (`red`,
`bright_blue`, `default`) or `#RRGGBB`.

[examples/config.toml](examples/config.toml) lists every setting with its
default value.

## Build

```bash
make
./build/sdr --version
```

`make install` installs the binary under `$(PREFIX)/bin` (default
`/usr/local`) and the manual page under `$(PREFIX)/share/man/man1`, honouring
`DESTDIR`; `man ./doc/sdr.1` reads it from the sources.
`make uninstall` removes the files `make install` put there.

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
