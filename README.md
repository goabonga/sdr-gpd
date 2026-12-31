# sdr-gpd

[![ci](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml/badge.svg)](https://github.com/goabonga/sdr-gpd/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/goabonga/sdr-gpd)](https://github.com/goabonga/sdr-gpd/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A terminal application for software-defined radio.

sdr-gpd is two programs: `sdr-daemon`, which detects the RTL-SDR dongles and
the bladeRF boards, receives from the one it is asked to and captures its
samples to files, and `sdr`, a terminal interface. It only receives: nothing
in it transmits, even with a board that can.

`sdr` shows the receivers the daemon detected, as they are plugged in and
unplugged, makes it receive from one of them, tunes it, shows the power of
the band it receives and captures its samples to a file.

## Requirements

- a C11 compiler (gcc or clang) and a C++11 compiler (g++ or clang++);
- [ctui](https://github.com/goabonga/ctui) >= 0.2.0, ncursesw, json-c and
  toml11, found with `pkg-config`;
- for `sdr-daemon`: librtlsdr, libbladeRF and libudev, found with
  `pkg-config`;
- Python 3 for the daemon and interface tests.

## Usage

```bash
sdr [--socket PATH] [--ascii] [--no-color]
sdr --help
sdr --version
sdr --dump-config
sdr --check-config
```

`--ascii` keeps the interface to ASCII characters, for a font without the
other ones; `--no-color` runs it without colours, as the `NO_COLOR`
environment variable does.

sdr asks `sdr-daemon` for the receivers of the machine on the socket
`--socket` names, else `$SDR_GPD_SOCKET`, or `/run/sdr-gpd/sdr-daemon.sock`
when the variable is not set, and lists each with its id, made of its kind and its serial number
(`rtlsdr:00000001`), and its name. It says so when the daemon does not
answer, why, and when no receiver is plugged in; it keeps asking, so the
daemon may be started and the receivers plugged in afterwards.

`Enter` makes the daemon receive from the receiver under the cursor: sdr
then shows the frequency, the sample rate and the gain it is tuned to, and
the power of the band it receives, in dBFS (0 being the strongest signal the
receiver can measure) over the frequency, from the lowest of the band to the
highest, as it changes. `u` releases the receiver, for another program or
another receiver. A receiver in use is shared with the other users of the
daemon: sdr shows the one in use whoever selected it. It says what the
daemon refused and why a receiver was lost.

`w` shows, under the power of the band, how it changed over time: its last
spectra, up to 64, the newest first, each frequency under itself, so that a
signal that comes and goes is seen after it went. They start again when the
frequency, the sample rate or the receiver changes. `w` again hides them.

`f`, `r` and `g` ask for the frequency of the centre of the band in MHz, for
the sample rate, which is the width of the band, in samples per second, and
for the gain in dB: a number within what the receiver accepts, typed or
stepped with `Up` and `Down` (`PageUp` and `PageDown` for ten steps), which
`Enter` asks of the daemon and `Esc` gives up. A number the daemon refuses
is said and can be corrected. `Left` and `Right` move the frequency by a
tenth of the band, `-` and `+` the gain by 1 dB, and `a` leaves the gain to
the receiver or takes it back. The receiver may tune to a value near the one
asked: sdr shows the one it is tuned to.

`c` starts a capture of the samples the receiver gives, and stops it. sdr
shows the size of the capture that runs, the size it stops at and its file,
then the size of the last one and how it ended: stopped, at its size limit,
for a disk nearly full, for a write error or with its receiver. The daemon
makes the [captures](#captures): one goes on when sdr quits, in the
directory and within the limits of the daemon, and its frequency and sample
rate cannot change, nor its receiver be released, before it is stopped.

sdr exits with status 0 on success, 1 when the terminal is not
interactive or cannot be initialised or when the configuration is invalid,
and 2 on an invalid command line.

## The daemon

`sdr-daemon` detects the software-defined radio receivers of the machine:
the RTL-SDR dongles and the Nuand bladeRF boards, those plugged in after it
started included. It receives from one of them at a time, the one a client
selects, and serves on a Unix socket the list of the devices, the tuning of
the one in use, the power of the band it receives and the state of its
capture. It only receives: nothing in it transmits, even with a bladeRF.

```bash
sdr-daemon [--socket PATH] [--captures DIRECTORY] [--capture-limit MEBIBYTES]
           [--capture-reserve MEBIBYTES] [--idle SECONDS]
sdr-daemon --help
sdr-daemon --version
```

| Option | Meaning |
| --- | --- |
| `--socket PATH` | listen on `PATH` instead of `$SDR_GPD_SOCKET`, or of `/run/sdr-gpd/sdr-daemon.sock` when the variable is not set |
| `--captures DIRECTORY` | write the captures in `DIRECTORY` instead of `/var/lib/sdr-gpd/captures` |
| `--capture-limit MEBIBYTES` | stop a capture at this size, from 1 to 1048576 (default 1024) |
| `--capture-reserve MEBIBYTES` | do not capture when the file system of the captures has less free room than this, from 0 to 1048576 (default 1024) |
| `--idle SECONDS` | release the device in use when no client asked anything for `SECONDS`, from 0 to 86400 (default 60); 0 keeps it |

A device is opened when a client selects it, and tuned to 100 MHz at
2000000 samples per second with its gain left to it, within what the device
accepts. The clients share the device in use: any of them may tune it, start
or stop a capture and release it. It is released when a client asks, when it
is unplugged or stops giving samples, and when no client asked anything for
the idle time while it captures nothing, so that another program may use it.

An RTL-SDR dongle takes 225001 to 300000 or 900001 to 3200000 samples per
second, the frequencies of its tuner and the gain of its tuner nearest to
the one asked. A bladeRF board says what it takes; its first receive channel
is used. A tuning the device refuses changes nothing.

The socket is created with the permissions `0660` and removed when the daemon
stops on `SIGINT` or `SIGTERM`. The daemon says on its standard error which
devices come and go, which one is in use and how the captures end. It exits
with 0 when stopped, 1 when it cannot listen on its socket and 2 for a bad
command line.

### Captures

A capture is a [SigMF](https://sigmf.org) recording of two files in the
directory of the captures, named after the UTC time it started at, the
frequency and the sample rate:

```
sdr-gpd_20261231T120000Z_100000000Hz_2000000sps.sigmf-data
sdr-gpd_20261231T120000Z_100000000Hz_2000000sps.sigmf-meta
```

The `.sigmf-data` file holds the samples as the device gives them, the
in-phase then the quadrature value of each: unsigned 8-bit values around
127.5 for an RTL-SDR (`cu8`), signed 16-bit little-endian values from -2048
to 2047 for a bladeRF (`ci16_le`). The `.sigmf-meta` file is their
description in JSON: that format, the sample rate, the frequency, the time
and the name of the device. Both are created with the permissions `0640`. A
client never chooses where a capture goes, and the daemon never deletes one.

A capture ends when a client stops it, when it reaches `--capture-limit`,
when the file system has less than `--capture-reserve` free (looked at when
the capture starts and every 16 MiB), when the file cannot be written and
when the device is released or lost. The frequency and the sample rate
cannot change while a capture runs; the gain can. An RTL-SDR at 2000000
samples per second fills 4 MB a second, and the default limit of 1024 MiB in
about four and a half minutes; a bladeRF fills twice as much at the same
rate.

### The service

`make install` also installs `sdr-daemon.service`, the system user `sdr-gpd`
it runs as, with no privilege, and the udev rules that give the bladeRF
boards to the group `sdr-gpd`. The user is a member of the group `rtlsdr`,
to which the rules of the rtl-sdr package give the RTL-SDR dongles. Create
the user, load the rules, then start the daemon now and at every boot:

```bash
sudo systemd-sysusers
sudo udevadm control --reload
sudo systemctl enable --now sdr-daemon.service
```

A receiver that was plugged in before the rules were loaded must be
unplugged and plugged in again. The socket and the captures belong to the
group `sdr-gpd`: add the users who run `sdr` to it, then log in again.

```bash
sudo usermod -aG sdr-gpd "$USER"
```

The captures of the service are in `/var/lib/sdr-gpd/captures`. To change
their limits or the idle time, give the daemon other options with a drop-in,
`sudo systemctl edit sdr-daemon.service`:

```ini
[Service]
ExecStart=
ExecStart=/usr/bin/sdr-daemon --socket /run/sdr-gpd/sdr-daemon.sock --captures /var/lib/sdr-gpd/captures --capture-limit 4096 --idle 0
```

A bladeRF whose FPGA is not loaded needs its image: the service makes
libbladeRF look for it in `/usr/share/bladerf/fpga`, where Arch Linux
installs the images. `journalctl -u sdr-daemon.service` shows which devices
the daemon sees and why it cannot open one.

## Keys

| Default keys | Action |
| --- | --- |
| `F1`, `?` | show the keyboard shortcuts |
| `Esc` | close the keyboard shortcuts |
| `q`, `Ctrl+Q` | quit |
| `Up`, `k` | move to the receiver above |
| `Down`, `j` | move to the receiver below |
| `Enter` | receive from the receiver under the cursor |
| `u` | release the receiver in use |
| `w` | show the band over time, or hide it |
| `f` | set the frequency |
| `Left` | go down a tenth of the band |
| `Right` | go up a tenth of the band |
| `r` | set the sample rate |
| `g` | set the gain |
| `-` | lower the gain by 1 dB |
| `+`, `=` | raise the gain by 1 dB |
| `a` | leave the gain to the receiver, or take it back |
| `c` | start a capture, or stop it |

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

`[keybindings]` binds each action (`help`, `quit`, `up`, `down`, `select`,
`release`, `frequency`, `frequency_down`, `frequency_up`, `rate`, `gain`,
`gain_down`, `gain_up`, `auto_gain`, `capture`, `waterfall`) to a shortcut or
to a list of up to four: a printable character (`q`, `?`), `Ctrl+A` to `Ctrl+Z`, `F1`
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
./build/sdr-daemon --version
```

`make` builds `sdr` and `sdr-daemon`.

`make install` installs the programs under `$(PREFIX)/bin` (default
`/usr/local`), the service under `$(PREFIX)/lib/systemd/system`, the system
user under `$(PREFIX)/lib/sysusers.d`, the rules of the bladeRF boards under
`$(PREFIX)/lib/udev/rules.d`, the manual pages under `$(PREFIX)/share/man`,
the example configuration under `$(PREFIX)/share/doc/sdr-gpd` and the licence
under `$(PREFIX)/share/licenses/sdr-gpd`, honouring `DESTDIR`;
`man ./doc/sdr.1` and `man ./doc/sdr-daemon.8` read the pages from the
sources. `make uninstall` removes the files `make install` put there.

`make help` lists the targets and the build options.

## Tests

```bash
make test
```

The unit tests run with AddressSanitizer and UndefinedBehaviorSanitizer;
pass `SANITIZE=` to disable them on platforms that reject them.
The daemon tests run `sdr-daemon` without any radio: when the environment
variable `SDR_GPD_FAKE` names a file, the daemon looks for no hardware and
its devices are the lines of that file, `SERIAL NAME` each, which give a
carrier at 100.2 MHz. The interface tests drive `sdr` in a pseudo-terminal.
`make test` also stages `make install` and checks what it ships.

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
