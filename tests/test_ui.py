#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Drive the sdr-gpd interface in a pseudo-terminal: python3 test_ui.py BINARY."""

import fcntl
import glob
import json
import os
import pty
import re
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/sdr"
VERSION = subprocess.run([BINARY, "--version"], capture_output=True,
                         check=True).stdout.strip()
BRAND = "\U000f043b".encode()  # the radio tower of the Nerd Fonts


DAEMON = os.path.join(os.path.dirname(BINARY), "sdr-daemon")


class UiTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.addCleanup(self.home.cleanup)
        # No test talks to a daemon of the machine.
        self.socket = os.path.join(self.home.name, "daemon.sock")
        self.devices = os.path.join(self.home.name, "devices")
        self.captures = os.path.join(self.home.name, "captures")
        self.daemon = None

    def plug(self, *lines):
        """Writes the fake receivers that are plugged in, all at once."""
        with open(self.devices + ".new", "w") as f:
            f.write("".join(line + "\n" for line in lines))
        os.replace(self.devices + ".new", self.devices)

    def start_daemon(self, *args):
        """Runs sdr-daemon on receivers that are no hardware."""
        if not os.path.exists(self.devices):
            self.plug("0001 Fake dongle")
        self.daemon = subprocess.Popen(
            [DAEMON, "--socket", self.socket, "--captures", self.captures,
             "--capture-reserve", "0", *args],
            stderr=subprocess.DEVNULL,
            env={**os.environ, "SDR_GPD_FAKE": self.devices})
        self.addCleanup(self.stop_daemon)
        deadline = time.monotonic() + 10
        while not os.path.exists(self.socket):
            self.assertIsNone(self.daemon.poll(), "the daemon stopped")
            self.assertLess(time.monotonic(), deadline, "no socket")
            time.sleep(0.02)

    def stop_daemon(self):
        if self.daemon.poll() is None:
            self.daemon.terminate()
            self.daemon.wait(timeout=10)

    def configure(self, text):
        folder = os.path.join(self.home.name, "sdr-gpd")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "config.toml"), "w") as f:
            f.write(text)

    def spawn(self, rows=24, columns=80, locale="C.UTF-8", args=(), env=None):
        extra = env or {}
        pid, master = pty.fork()
        if pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))
            env = dict(os.environ, TERM="xterm-256color", LC_ALL=locale,
                       XDG_CONFIG_HOME=self.home.name,
                       SDR_GPD_SOCKET=self.socket)
            env.pop("NO_COLOR", None)
            env.pop("CTUI_ASCII", None)
            env.update(extra)
            os.execve(BINARY, [BINARY, *args], env)
        self.addCleanup(self.reap, pid, master)
        return pid, master

    def reap(self, pid, master):
        try:
            os.kill(pid, 9)
            os.waitpid(pid, 0)
        except (ChildProcessError, ProcessLookupError):
            pass
        os.close(master)

    def read_until(self, master, needle, timeout=10):
        data, end = b"", time.monotonic() + timeout
        while needle not in data:
            left = end - time.monotonic()
            if left <= 0:
                self.fail(f"{needle!r} not shown; got {data[-400:]!r}")
            ready, _, _ = select.select([master], [], [], left)
            if not ready:
                continue
            try:
                chunk = os.read(master, 4096)
            except OSError:
                break
            if not chunk:
                break
            data += chunk
        self.assertIn(needle, data)
        return data

    def drain(self, master, delay=0.0):
        """What the interface writes in delay seconds: a receiver in use
        keeps it writing."""
        data, end = b"", time.monotonic() + delay
        while True:
            left = max(0.0, end - time.monotonic())
            if not select.select([master], [], [], left)[0]:
                break
            try:
                chunk = os.read(master, 65536)
            except OSError:
                break
            if not chunk:
                break
            data += chunk
            if left <= 0 and len(chunk) < 65536:
                break
        return data

    def shown(self, master, needle, columns=120, timeout=10, rows=30):
        """Waits for needle on a screen drawn again in full, and returns that
        screen: a terminal is sent the changed cells only, which seldom hold
        a whole text."""
        self.widths = getattr(self, "widths", {})
        end = time.monotonic() + timeout
        data = b""
        while time.monotonic() < end:
            self.drain(master)
            width = self.widths[master] = self.widths.get(master, columns) + 1
            fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, width, 0, 0))
            data = self.drain(master, 0.3)
            if needle in data:
                return data
        self.fail(f"{needle!r} not shown; got {data[-400:]!r}")

    def wait_exit(self, pid, master, timeout=10):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                try:
                    os.read(master, 4096)
                except OSError:
                    pass
            done, status = os.waitpid(pid, os.WNOHANG)
            if done:
                return os.waitstatus_to_exitcode(status)
        self.fail("the interface did not exit")

    def test_shows_the_bars_and_quits_on_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"sdr-gpd")
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_quits_on_ctrl_q(self):
        pid, master = self.spawn()
        self.read_until(master, b"sdr-gpd")
        os.write(master, b"\x11")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_footer_starts_with_the_name_and_ends_with_the_version(self):
        pid, master = self.spawn()
        data = self.read_until(master, VERSION)
        footer = data[data.rindex(b"sdr-gpd"):]
        text = re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]|\x1b\(B", b"", footer).strip()
        self.assertTrue(text.startswith(b"sdr-gpd"), text)
        self.assertTrue(text.endswith(VERSION), text)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_header_starts_with_the_brand_icon(self):
        pid, master = self.spawn()
        data = self.read_until(master, b"sdr-gpd")
        self.assertIn(b" " + BRAND + b" ", data)
        self.assertNotIn(b"(~)", data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_brand_is_an_ascii_tag_outside_utf8(self):
        pid, master = self.spawn(locale="C")
        data = self.read_until(master, b"sdr-gpd")
        self.assertIn(b" (~) ", data)
        self.assertNotIn(BRAND, data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_ascii_draws_the_ascii_tag_in_a_utf8_locale(self):
        pid, master = self.spawn(args=["--ascii"])
        data = self.read_until(master, b"sdr-gpd")
        self.assertIn(b" (~) ", data)
        self.assertNotIn(BRAND, data)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def colours(self, **spawn):
        pid, master = self.spawn(**spawn)
        data = self.read_until(master, VERSION)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)
        return re.findall(rb"\x1b\[(?:[0-9;]*;)?[34](?:8;5;[0-9]+|[0-7])(?:;[0-9;]*)?m", data)

    def test_no_color_and_the_variable_draw_without_colours(self):
        self.assertTrue(self.colours())
        self.assertFalse(self.colours(args=["--no-color"]))
        self.assertFalse(self.colours(env={"NO_COLOR": "1"}))

    def test_requires_a_terminal(self):
        result = subprocess.run([BINARY], stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"an interactive terminal is required", result.stderr)

    def open_help(self, key=b"\x1bOP"):
        pid, master = self.spawn()
        self.read_until(master, b"sdr-gpd")
        os.write(master, key)
        self.read_until(master, b"shortcuts")
        return pid, master

    def still_running(self, pid, master, delay=0.3):
        end = time.monotonic() + delay
        while time.monotonic() < end:
            if select.select([master], [], [], 0.05)[0]:
                os.read(master, 4096)
            if os.waitpid(pid, os.WNOHANG)[0]:
                return False
        return True

    def close_and_quit(self, pid, master, closing):
        os.write(master, closing)
        time.sleep(0.2)  # past the escape delay
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_f1_opens_the_shortcuts_and_esc_closes_them(self):
        pid, master = self.open_help()
        self.close_and_quit(pid, master, b"\x1b")

    def test_question_mark_opens_the_shortcuts_and_f1_closes_them(self):
        pid, master = self.open_help(b"?")
        self.close_and_quit(pid, master, b"\x1bOP")

    def test_q_in_the_shortcuts_closes_them_only(self):
        pid, master = self.open_help()
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_the_close_button_closes_the_shortcuts(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_help")
        result = subprocess.run([helper, "--close", "24", "80"], capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.open_help()
        click = f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode()
        self.close_and_quit(pid, master, click)

    def test_the_configuration_binds_the_shortcuts(self):
        self.configure('[keybindings]\nquit = "x"\nhelp = "h"\n')
        pid, master = self.spawn()
        self.read_until(master, b"sdr-gpd")
        os.write(master, b"h")
        self.read_until(master, b"shortcuts")
        os.write(master, b"h")
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"x")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_an_invalid_configuration_stops_before_the_interface(self):
        self.configure("[colours]\n")
        pid, master = self.spawn()
        self.read_until(master, b"colours: unknown configuration table")
        self.assertEqual(self.wait_exit(pid, master), 1)

    def quit(self, pid, master):
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_says_when_the_daemon_does_not_answer(self):
        pid, master = self.spawn(columns=200)
        data = self.read_until(master, b"sdr-daemon.service")
        self.assertIn(b"sdr-daemon does not answer on " + self.socket.encode()
                      + b": No such file or directory.", data)
        self.assertIn(b"Is it running? Start it with: systemctl start", data)
        self.quit(pid, master)

    def test_says_when_the_socket_is_for_others(self):
        if os.geteuid() == 0:
            self.skipTest("root connects to any socket")
        self.start_daemon()
        os.chmod(self.socket, 0)
        pid, master = self.spawn(columns=200)
        data = self.read_until(master, b"group sdr-gpd.")
        self.assertIn(b"Permission denied.", data)
        self.assertIn(b"The socket is for the members of the group sdr-gpd.", data)
        self.quit(pid, master)

    def test_lists_the_receivers(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start_daemon()
        pid, master = self.spawn()
        data = self.read_until(master, b"fake:0002  Second dongle")
        self.assertIn(b"Receivers", data)
        self.assertIn(b"fake:0001  Fake dongle", data)
        self.quit(pid, master)

    def test_says_when_no_receiver_is_plugged_in_and_sees_one_come_and_go(self):
        self.plug()
        self.start_daemon()
        pid, master = self.spawn()
        self.read_until(master, b"No receiver is plugged in.")
        self.plug("0007 Late dongle")
        self.read_until(master, b"fake:0007  Late dongle")
        self.plug()
        self.read_until(master, b"No receiver is plugged in.")
        self.quit(pid, master)

    def test_starts_before_the_daemon_and_outlives_it(self):
        pid, master = self.spawn(columns=200)
        self.read_until(master, b"sdr-daemon does not answer")
        self.start_daemon()
        self.read_until(master, b"fake:0001  Fake dongle")
        self.stop_daemon()
        # What the daemon last said stays, with why it is not fresh.
        self.read_until(master, b"sdr-daemon: No such file or directory")
        self.quit(pid, master)

    def test_socket_option_names_the_daemon_to_ask(self):
        self.start_daemon()
        pid, master = self.spawn(args=["--socket", self.socket],
                                 env={"SDR_GPD_SOCKET": "/nonexistent/sock"})
        self.read_until(master, b"fake:0001  Fake dongle")
        self.quit(pid, master)

    def receive(self, keys=b"\r", **spawn):
        """Starts the interface and receives from a fake receiver."""
        if self.daemon is None:
            self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120, **spawn)
        self.read_until(master, b"fake:0001  Fake dongle")
        os.write(master, keys)
        return pid, master

    def test_enter_receives_from_the_receiver_under_the_cursor(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120)
        data = self.read_until(master, b"under the cursor.")
        self.assertIn(b"No receiver is in use. Enter receives from the one", data)
        os.write(master, b"j\r")
        data = self.read_until(master, b"gain automatic")
        self.assertIn(b"Receiving from fake:0002: 100.000000 MHz, "
                      b"2000000 samples per second, gain automatic", data)
        self.assertIn(b"(in use)", data)
        # The band received: its power in dBFS between its two edges.
        data = self.read_until(master, b"101.000000 MHz")
        self.assertIn(b"99.000000 MHz", data)
        self.assertIn(b"dBFS", data)
        self.assertIn(b"-120", data)
        self.quit(pid, master)

    def test_the_cursor_goes_back_up(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120)
        self.read_until(master, b"under the cursor.")
        os.write(master, b"jjk\r")
        self.read_until(master, b"Receiving from fake:0001:")
        self.quit(pid, master)

    def test_release_gives_the_receiver_up(self):
        pid, master = self.receive()
        self.read_until(master, b"Receiving from fake:0001:")
        os.write(master, b"u")
        self.read_until(master, b"No receiver is in use.")
        # Nothing to release any more: the key does nothing.
        os.write(master, b"u")
        self.assertTrue(self.still_running(pid, master))
        self.quit(pid, master)

    def test_says_why_a_receiver_was_lost(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start_daemon()
        pid, master = self.receive()
        self.read_until(master, b"Receiving from fake:0001:")
        self.plug("0002 Second dongle")
        self.read_until(master, b"Fake dongle stopped giving samples: No such device.\x1b")
        self.quit(pid, master)

    def test_says_what_the_daemon_refuses(self):
        self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120)
        self.read_until(master, b"fake:0001  Fake dongle")
        # The receiver goes between what the interface last saw and Enter.
        self.daemon.send_signal(19)
        self.plug()
        os.write(master, b"\r")
        time.sleep(0.3)
        self.daemon.send_signal(18)
        self.read_until(master, b"cannot open fake:0001: no fake receiver 0001")
        self.quit(pid, master)

    def test_the_configuration_binds_select_and_release(self):
        self.configure('[keybindings]\nselect = "s"\nrelease = "Backspace"\n')
        pid, master = self.receive(keys=b"\rs")
        self.read_until(master, b"Receiving from fake:0001:")
        os.write(master, b"u\x7f")
        self.read_until(master, b"No receiver is in use. s receives")
        self.quit(pid, master)

    def tuned(self, master, text):
        return self.shown(master, text.encode())

    def test_the_frequency_dialog_tunes_the_receiver(self):
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"f")
        data = self.read_until(master, b"Esc cancels")
        self.assertIn(b"Frequency", data)
        self.assertIn(b"The centre of the band, from 24.000000 to 1766.000000 MHz.", data)
        os.write(master, b"433.92\r")
        self.tuned(master, "433.920000 MHz")
        # The band shown is the one received.
        self.tuned(master, "432.920000 MHz")
        self.quit(pid, master)

    def test_the_rate_and_gain_dialogs_tune_the_receiver(self):
        pid, master = self.receive()
        self.read_until(master, b"2000000 samples per second")
        os.write(master, b"r")
        self.read_until(master, b"from 225001 to 3200000 samples/s.")
        os.write(master, b"1024000\r")
        self.tuned(master, "1024000 samples per second")
        os.write(master, b"g")
        self.read_until(master, b"from 0.0 to 49.6 dB.")
        os.write(master, b"33.5\r")
        self.tuned(master, "gain 33.5 dB")
        self.quit(pid, master)

    def test_esc_and_the_close_button_close_the_dialog_without_tuning(self):
        helper = os.path.join(os.path.dirname(BINARY), "test_tunedlg")
        result = subprocess.run([helper, "--close", "30", "120"],
                                capture_output=True, check=True)
        y, x = (int(n) + 1 for n in result.stdout.split())
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"f")
        self.read_until(master, b"Esc cancels")
        os.write(master, b"\x1b")
        time.sleep(0.2)  # past the escape delay
        # Closed: g opens the dialog of the gain, which would be typed
        # into a dialog still open.
        os.write(master, b"g")
        self.read_until(master, b"The gain of the receiver")
        os.write(master, f"\x1b[<0;{x};{y}M\x1b[<0;{x};{y}m".encode())
        time.sleep(0.2)
        os.write(master, b"q")
        self.assertEqual(self.wait_exit(pid, master), 0)

    def test_q_in_the_dialog_does_not_quit(self):
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"f")
        self.read_until(master, b"Esc cancels")
        os.write(master, b"q")
        self.assertTrue(self.still_running(pid, master))
        os.write(master, b"\x1b")
        time.sleep(0.2)
        self.quit(pid, master)

    def test_the_arrows_move_the_frequency_by_a_tenth_of_the_band(self):
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"\x1bOC")
        self.tuned(master, "100.200000 MHz")
        os.write(master, b"\x1bOD\x1bOD")
        self.tuned(master, "99.800000 MHz")
        self.quit(pid, master)

    def test_the_gain_keys_step_it_and_a_leaves_it_to_the_receiver(self):
        pid, master = self.receive()
        self.read_until(master, b"gain automatic")
        os.write(master, b"g20\r")
        self.tuned(master, "gain 20.0 dB")
        os.write(master, b"+")
        self.tuned(master, "gain 21.0 dB")
        os.write(master, b"--")
        self.tuned(master, "gain 19.0 dB")
        os.write(master, b"a")
        self.tuned(master, "gain automatic")
        os.write(master, b"a")
        self.tuned(master, "gain 19.0 dB")
        self.quit(pid, master)

    def test_the_tuning_keys_do_nothing_without_a_receiver_in_use(self):
        self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120)
        self.read_until(master, b"under the cursor.")
        os.write(master, b"frga+-\x1bOC\x1bOD")
        self.assertTrue(self.still_running(pid, master))
        # No dialog took the q.
        self.quit(pid, master)

    def recordings(self):
        return sorted(glob.glob(os.path.join(self.captures, "*.sigmf-data")))

    def test_c_starts_a_capture_and_stops_it(self):
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"c")
        data = self.shown(master, b"Capturing: ")
        self.assertRegex(data, rb"Capturing: [0-9.]+ (B|KiB|MiB) of at most 1\.00 GiB, in")
        (path,) = self.recordings()
        self.assertIn(path.encode(), data)
        self.assertRegex(os.path.basename(path),
                         r"^sdr-gpd_\d{8}T\d{6}Z_100000000Hz_2000000sps\.sigmf-data$")
        deadline = time.monotonic() + 10
        while os.path.getsize(path) < 200000:
            self.assertLess(time.monotonic(), deadline, "nothing captured")
            time.sleep(0.05)
        os.write(master, b"c")
        data = self.shown(master, b"(stopped) in")
        self.assertRegex(data, rb"Captured [0-9.]+ (KiB|MiB) \(stopped\) in")
        self.assertIn(path.encode(), data)
        size = os.path.getsize(path)
        self.assertGreaterEqual(size, 200000)
        with open(path[:-len("data")] + "meta") as f:
            meta = json.load(f)
        self.assertEqual(meta["global"]["core:datatype"], "cu8")
        self.assertEqual(meta["global"]["core:sample_rate"], 2000000)
        self.assertEqual(meta["captures"][0]["core:frequency"], 100000000)
        # Stopped for good, and c starts another.
        time.sleep(0.3)
        self.assertEqual(os.path.getsize(path), size)
        time.sleep(1.1)  # another second, another name
        os.write(master, b"c")
        self.shown(master, b"Capturing: ")
        self.assertEqual(len(self.recordings()), 2)
        self.quit(pid, master)

    def test_a_capture_stops_at_its_limit_and_says_so(self):
        self.start_daemon("--capture-limit", "1")
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"c")
        self.shown(master, b"Captured 1.0 MiB (size limit reached) in")
        (path,) = self.recordings()
        self.assertEqual(os.path.getsize(path), 1048576)
        self.quit(pid, master)

    def test_the_band_cannot_change_while_a_capture_runs(self):
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"c")
        self.shown(master, b"Capturing: ")
        # The dialog says what the daemon refuses and stays for another
        # number.
        os.write(master, b"f433\r")
        self.shown(master, b"a capture is running")
        os.write(master, b"\x1b")
        time.sleep(0.2)
        os.write(master, b"\x1b")
        time.sleep(0.2)
        os.write(master, b"\x1bOC")
        self.shown(master, b"a capture is running")
        os.write(master, b"u")
        data = self.shown(master, b"stop it to change the device")
        self.assertIn(b"Receiving from fake:0001: 100.000000 MHz", data)
        # The gain may change.
        os.write(master, b"g20\r")
        self.shown(master, b"gain 20.0 dB")
        self.quit(pid, master)
        # The interface gone, the capture goes on: the daemon makes it.
        size = os.path.getsize(self.recordings()[0])
        time.sleep(0.5)
        self.assertGreater(os.path.getsize(self.recordings()[0]), size)

    def test_a_lost_receiver_ends_its_capture(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start_daemon()
        pid, master = self.receive()
        self.read_until(master, b"100.000000 MHz")
        os.write(master, b"c")
        self.shown(master, b"Capturing: ")
        self.plug("0002 Second dongle")
        data = self.shown(master, b"(device released) in")
        self.assertIn(b"Fake dongle stopped giving samples", data)
        self.quit(pid, master)

    def test_c_does_nothing_without_a_receiver_in_use(self):
        self.start_daemon()
        pid, master = self.spawn(rows=30, columns=120)
        self.read_until(master, b"under the cursor.")
        os.write(master, b"c")
        self.assertTrue(self.still_running(pid, master, 0.5))
        self.assertFalse(os.path.exists(self.captures) and self.recordings())
        self.quit(pid, master)

    def test_w_shows_the_band_over_time_and_hides_it(self):
        # Without colours a level is a character, from "." to "@".
        pid, master = self.receive(args=["--ascii", "--no-color"])
        self.read_until(master, b"100.000000 MHz")
        self.assertNotIn(b"..::==**##@@", self.drain(master, 0.5))
        os.write(master, b"w")
        data = self.shown(master, b"..::==**##@@")
        # The carrier of the fake receiver stands out of the noise, row
        # after row.
        rows = re.findall(rb"\.{20,}[*#@]+\.{20,}", data)
        self.assertGreaterEqual(len(rows), 2)
        os.write(master, b"w")
        time.sleep(0.3)
        self.drain(master, 0.2)
        self.assertNotIn(b"..::==**##@@", self.drain(master, 0.5))
        self.quit(pid, master)

    def test_the_keys_of_the_list_do_nothing_without_a_receiver(self):
        pid, master = self.spawn()
        self.read_until(master, b"sdr-daemon does not answer")
        os.write(master, b"jk\x1bOA\x1bOB")
        self.assertTrue(self.still_running(pid, master))
        self.quit(pid, master)


if __name__ == "__main__":
    unittest.main()
