# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/).

## [0.2.0] - 2027-01-01

### Added

- define the frames and the encoding of the daemon socket (`8c988be`)
- compute the power spectrum of received samples (`f3ba172`)
- carry the devices, the receiver and its spectrum in a state (`428f159`)
- write a capture as a SigMF recording within limits (`cd9c851`)
- list the devices of the backends and give each an id (`a2a1421`)
- add receivers that are no hardware, listed in a file (`d727bd3`)
- receive from a device in a thread that keeps its spectrum (`18f0341`)
- answer the requests of the clients on a Unix socket (`2fd3ab8`)
- do what the clients ask of the detected devices (`1b658d0`)
- receive from RTL-SDR dongles with librtlsdr (`ea8f81c`)
- receive from bladeRF boards with libbladeRF (`88770de`)
- notice the USB devices plugged in and unplugged (`06b4ed4`)
- add sdr-daemon serving the detected receivers to its clients (`38c9a17`)
- ask the daemon for its state and for what a user wants (`d830210`)
- **ui**: list the receivers the daemon detected (`ca0222b`)
- **cli**: add --socket to ask a daemon listening elsewhere (`f46d220`)
- **ui**: receive from a receiver and show the power of its band (`1fa5594`)
- **ui**: tune the receiver in use (`6d672bb`)
- **ui**: start and stop a capture of what the receiver gives (`45032b0`)
- **ui**: show how the band changes over time (`59070f6`)

### Fixed

- **cli**: say in the usage all that sdr does (`c3f6a78`)
- build sdr-daemon with clang (`b4e7386`)

## [0.1.0] - 2027-01-01

### Added

- add the sdr cli printing its version, built with make (`bf67fad`)
- **ui**: open the sdr interface between the ctui tab and status bars (`0a25b2e`)
- **ui**: show the keyboard shortcuts on F1 in a closable dialog (`fe70b9a`)
- **config**: read the keybindings and the theme from config.toml (`553ffd8`)
- **ui**: show a brand icon alone in the header (`f6e58be`)
- **cli**: add the --ascii and --no-color options (`b721819`)
