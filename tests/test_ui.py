#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Drive the sdr-gpd interface in a pseudo-terminal: python3 test_ui.py BINARY."""

import fcntl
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


class UiTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.addCleanup(self.home.cleanup)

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
                       XDG_CONFIG_HOME=self.home.name)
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


if __name__ == "__main__":
    unittest.main()
