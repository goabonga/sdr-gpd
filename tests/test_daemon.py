#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""Run sdr-daemon without any radio: python3 test_daemon.py BINARY.

The daemon is always given SDR_GPD_FAKE, so that it never looks for
hardware: its devices are the lines of a file, which the tests write.
"""

import errno
import json
import os
import signal
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import time
import unittest

BINARY = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else "build/sdr-daemon"
MAGIC = 0x53474431
VERSION = 1
STATE_REQUEST, STATE, SELECT, TUNE, CAPTURE = 1, 2, 3, 4, 5
TIME, DEVICES, RECEIVER, SPECTRUM, CAPTURED, RESULT = 1, 2, 3, 4, 5, 6
MIB = 1048576


def run(*args):
    return subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=10)


def exchange(path, frame_type=STATE_REQUEST, payload=b""):
    """Send one frame and return the type and the payload of the answer."""
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
        client.settimeout(10)
        client.connect(path)
        client.sendall(struct.pack(">IIII", MAGIC, VERSION, frame_type, len(payload)) + payload)
        data = b""
        while True:
            chunk = client.recv(65536)
            if not chunk:
                break
            data += chunk
    if len(data) < 16:
        return None, data
    magic, version, answer, length = struct.unpack(">IIII", data[:16])
    assert magic == MAGIC and version == VERSION and length == len(data) - 16
    return answer, data[16:]


class Reader:
    def __init__(self, data):
        self.data, self.at = data, 0

    def take(self, layout):
        values = struct.unpack_from(">" + layout, self.data, self.at)
        self.at += struct.calcsize(">" + layout)
        return values[0] if len(values) == 1 else values

    def text(self):
        length = self.take("I")
        self.at += length
        return self.data[self.at - length:self.at].decode()


def decode(payload):
    """The state of the daemon as a dictionary."""
    found, at = {}, 0
    while at < len(payload):
        tag, length = struct.unpack(">II", payload[at:at + 8])
        found[tag] = Reader(payload[at + 8:at + 8 + length])
        at += 8 + length
    state = {"time": found[TIME].take("d")}
    r = found[DEVICES]
    state["devices"] = [(r.text(), r.text(), r.text(), r.text()) for _ in range(r.take("I"))]
    r = found[RECEIVER]
    state["id"], state["error"], state["message"] = r.text(), r.take("I"), r.text()
    state["frequency"], state["rate"], state["gain"], state["automatic"] = r.take("QIdI")
    state["limits"] = r.take("QQIIdd")
    state["format"], state["samples"] = r.take("IQ")
    r = found[SPECTRUM]
    state["levels"] = list(r.take(f"{r.take('I')}d")) if len(r.data) > 12 else []
    r = found[CAPTURED]
    state["capturing"], state["path"] = r.take("I") == 1, r.text()
    state["bytes"], state["limit"], state["started"], state["end"] = r.take("QQdI")
    r = found[RESULT]
    state["result"], state["said"] = r.take("I"), r.text()
    return state


class Options(unittest.TestCase):
    def test_version(self):
        result = run("--version")
        self.assertEqual(result.returncode, 0)
        self.assertRegex(result.stdout, r"^\d+\.\d+\.\d+\n$")

    def test_help(self):
        for option in ("--help", "-h"):
            result = run(option)
            self.assertEqual(result.returncode, 0)
            self.assertTrue(result.stdout.startswith("Usage: sdr-daemon"))
            for name in ("--socket", "--captures", "--capture-limit",
                         "--capture-reserve", "--idle"):
                self.assertIn(name, result.stdout)
            self.assertIn("never transmits", result.stdout)

    def test_bad_arguments(self):
        for args in (["--unknown"], ["--socket"], ["--captures", ""],
                     ["--capture-limit", "0"], ["--capture-limit", "much"],
                     ["--capture-limit", "1048577"], ["--capture-reserve", "-1"],
                     ["--idle", "-1"], ["--idle", "1e3"], ["--idle", "86401"],
                     ["--idle"], ["extra"]):
            result = run(*args)
            self.assertEqual(result.returncode, 2, args)
            self.assertIn("Usage: sdr-daemon", result.stderr)
            self.assertEqual(result.stdout, "")

    def test_socket_that_cannot_be_created(self):
        with tempfile.NamedTemporaryFile() as devices:
            result = subprocess.run(
                [BINARY, "--socket", "/nonexistent/dir/daemon.sock"],
                capture_output=True, text=True, timeout=10,
                env={**os.environ, "SDR_GPD_FAKE": devices.name})
        self.assertEqual(result.returncode, 1)
        self.assertIn("cannot listen on /nonexistent/dir/daemon.sock", result.stderr)


class Serving(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.folder.name, "daemon.sock")
        self.devices = os.path.join(self.folder.name, "devices")
        self.captures = os.path.join(self.folder.name, "captures")
        self.daemon = None
        self.plug("0001 Fake dongle")

    def tearDown(self):
        if self.daemon and self.daemon.poll() is None:
            self.daemon.kill()
            self.daemon.wait()
        if self.daemon:
            self.daemon.stderr.close()
        self.folder.cleanup()

    def plug(self, *lines):
        """Writes the fake devices that are plugged in, all at once."""
        with open(self.devices + ".new", "w") as f:
            f.write("".join(line + "\n" for line in lines))
        os.replace(self.devices + ".new", self.devices)

    def start(self, *args, env=None, socket_option=True):
        where = ["--socket", self.path] if socket_option else []
        self.daemon = subprocess.Popen(
            [BINARY, *where, "--captures", self.captures, "--capture-reserve", "0", *args],
            stderr=subprocess.PIPE, text=True,
            env={**os.environ, "SDR_GPD_FAKE": self.devices, **(env or {})})
        deadline = time.monotonic() + 10
        while not os.path.exists(self.path):
            self.assertIsNone(self.daemon.poll(), "the daemon stopped")
            self.assertLess(time.monotonic(), deadline, "no socket")
            time.sleep(0.02)

    def stop(self):
        self.daemon.send_signal(signal.SIGTERM)
        self.assertEqual(self.daemon.wait(timeout=10), 0)
        return self.daemon.stderr.read()

    def ask(self, frame_type=STATE_REQUEST, payload=b""):
        answer, payload = exchange(self.path, frame_type, payload)
        self.assertEqual(answer, STATE)
        return decode(payload)

    def select(self, name):
        return self.ask(SELECT, struct.pack(">I", len(name)) + name.encode())

    def tune(self, frequency, rate, gain, automatic=False):
        return self.ask(TUNE, struct.pack(">QIdI", frequency, rate, gain, automatic))

    def until(self, condition, timeout=10, bins=None):
        """Asks for the state until it is as wanted."""
        deadline = time.monotonic() + timeout
        payload = b"" if bins is None else struct.pack(">I", bins)
        while True:
            state = self.ask(payload=payload)
            if condition(state):
                return state
            self.assertLess(time.monotonic(), deadline, f"never as wanted: {state}")
            time.sleep(0.05)

    def test_lists_the_devices_and_receives_nothing_unasked(self):
        self.start()
        state = self.ask()
        self.assertLess(abs(state["time"] - time.time()), 60)
        self.assertEqual(state["devices"],
                         [("fake:0001", "fake", "Fake dongle", "0001")])
        self.assertEqual(state["id"], "")
        self.assertEqual(state["levels"], [])
        self.assertFalse(state["capturing"])
        self.assertEqual((state["result"], state["said"]), (0, ""))
        self.assertIn("fake:0001 plugged in: Fake dongle", self.stop())

    def test_sees_devices_plugged_in_and_unplugged_while_it_runs(self):
        self.plug()
        self.start()
        self.assertEqual(self.ask()["devices"], [])
        self.plug("0001 Fake dongle", "0002 Second dongle")
        state = self.until(lambda s: len(s["devices"]) == 2)
        self.assertEqual(state["devices"][1],
                         ("fake:0002", "fake", "Second dongle", "0002"))
        self.plug("0002 Second dongle")
        state = self.until(lambda s: len(s["devices"]) == 1)
        self.assertEqual(state["devices"][0][0], "fake:0002")
        told = self.stop()
        self.assertIn("fake:0002 plugged in: Second dongle", told)
        self.assertIn("fake:0001 unplugged", told)

    def test_receives_from_the_selected_device_and_tunes_it(self):
        self.start()
        state = self.select("fake:0001")
        self.assertEqual((state["result"], state["id"]), (0, "fake:0001"))
        self.assertEqual((state["frequency"], state["rate"]), (100000000, 2000000))
        self.assertEqual(state["automatic"], 1)
        self.assertEqual(state["limits"][:4], (24000000, 1766000000, 225001, 3200000))
        self.assertEqual(state["format"], 1)
        # The carrier of the fake device is at 100.2 MHz: with 1024 bins of
        # 1000 Hz around 100 MHz, 200 bins above the centre, at -6 dBFS.
        state = self.tune(100000000, 1024000, 20)
        self.assertEqual((state["result"], state["rate"], state["gain"]), (0, 1024000, 20))
        state = self.until(lambda s: len(s["levels"]) == 1024, bins=1024)
        peak = max(range(1024), key=lambda i: state["levels"][i])
        self.assertEqual(peak, 512 + 200)
        self.assertAlmostEqual(state["levels"][peak], -6.02, delta=1)
        self.assertGreater(state["samples"], 0)
        # As many levels as the client shows.
        state = self.until(lambda s: len(s["levels"]) == 64, bins=64)
        self.assertEqual(max(range(64), key=lambda i: state["levels"][i]), (512 + 200) // 16)
        # What the device refuses is said and changes nothing.
        state = self.tune(5, 1024000, 20)
        self.assertEqual(state["result"], errno.ERANGE)
        self.assertEqual(state["said"], "frequency out of range")
        self.assertEqual(state["frequency"], 100000000)
        state = self.select("fake:0009")
        self.assertEqual((state["result"], state["said"]),
                         (errno.ENODEV, "no such device: fake:0009"))
        state = self.select("")
        self.assertEqual((state["result"], state["id"], state["levels"]), (0, "", []))
        told = self.stop()
        self.assertIn("fake:0001 in use", told)
        self.assertIn("fake:0001: released by a client", told)

    def test_captures_to_a_sigmf_recording_until_asked_to_stop(self):
        self.start()
        self.assertEqual(self.ask(CAPTURE, struct.pack(">I", 1))["result"], errno.ENODEV)
        self.select("fake:0001")
        self.tune(100000000, 1024000, 20)
        state = self.ask(CAPTURE, struct.pack(">I", 1))
        self.assertEqual(state["result"], 0)
        self.assertTrue(state["capturing"])
        self.assertEqual(state["limit"], 1024 * MIB)
        data = state["path"]
        self.assertEqual(os.path.dirname(data), self.captures)
        self.assertRegex(os.path.basename(data),
                         r"^sdr-gpd_\d{8}T\d{6}Z_100000000Hz_1024000sps\.sigmf-data$")
        self.assertEqual(self.ask(CAPTURE, struct.pack(">I", 1))["result"], errno.EBUSY)
        self.assertEqual(self.tune(101000000, 1024000, 20)["result"], errno.EBUSY)
        self.assertEqual(self.select("")["result"], errno.EBUSY)
        self.until(lambda s: s["bytes"] >= 200000)
        state = self.ask(CAPTURE, struct.pack(">I", 0))
        self.assertEqual((state["result"], state["capturing"], state["end"]), (0, False, 1))
        self.assertEqual(os.path.getsize(data), state["bytes"])
        self.assertEqual(state["bytes"] % 2, 0)
        self.assertEqual(stat.S_IMODE(os.stat(data).st_mode), 0o640)
        with open(data[:-len("data")] + "meta") as f:
            meta = json.load(f)
        self.assertEqual(meta["global"]["core:datatype"], "cu8")
        self.assertEqual(meta["global"]["core:sample_rate"], 1024000)
        self.assertEqual(meta["global"]["core:hw"], "Fake dongle")
        self.assertEqual(meta["captures"][0]["core:frequency"], 100000000)
        self.assertEqual(meta["captures"][0]["core:sample_start"], 0)
        self.assertRegex(meta["captures"][0]["core:datetime"],
                         r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")
        # The samples are those of the device: unsigned bytes around 127.5
        # whose carrier reaches half the scale.
        with open(data, "rb") as f:
            samples = f.read(4096)
        self.assertGreater(max(samples), 127 + 55)
        self.assertLess(min(samples), 128 - 55)
        told = self.stop()
        self.assertIn(f"capture started: {data}", told)
        self.assertIn("capture ended (stopped): ", told)

    def test_a_capture_stops_at_its_size_limit(self):
        self.start("--capture-limit", "1")
        self.select("fake:0001")
        self.assertEqual(self.ask(CAPTURE, struct.pack(">I", 1))["limit"], MIB)
        state = self.until(lambda s: not s["capturing"])
        self.assertEqual((state["end"], state["bytes"]), (2, MIB))
        self.assertEqual(os.path.getsize(state["path"]), MIB)
        # The device is still received from.
        self.assertEqual(state["id"], "fake:0001")
        self.assertIn("capture ended (size limit reached): 1048576 bytes", self.stop())

    def test_a_capture_does_not_start_without_room_to_spare(self):
        # More free room than any disk has.
        self.start("--capture-reserve", "1048576")
        self.select("fake:0001")
        state = self.ask(CAPTURE, struct.pack(">I", 1))
        self.assertEqual(state["result"], errno.ENOSPC)
        self.assertEqual(state["said"], "the disk of the captures has no room to spare")
        self.assertFalse(state["capturing"])
        self.assertEqual([n for n in os.listdir(self.captures)], [])
        self.stop()

    def test_an_unplugged_device_is_given_up_with_its_capture(self):
        self.plug("0001 Fake dongle", "0002 Second dongle")
        self.start()
        self.select("fake:0001")
        self.ask(CAPTURE, struct.pack(">I", 1))
        self.until(lambda s: s["bytes"] > 0)
        self.plug("0002 Second dongle")
        state = self.until(lambda s: s["id"] == "")
        self.assertEqual(state["error"], errno.ENODEV)
        self.assertIn("Fake dongle stopped giving samples", state["message"])
        self.assertEqual((state["capturing"], state["end"]), (False, 5))
        self.assertEqual([d[0] for d in state["devices"]], ["fake:0002"])
        self.assertEqual(self.select("fake:0002")["error"], 0)
        told = self.stop()
        self.assertIn("fake:0001: Fake dongle stopped giving samples", told)
        self.assertIn("capture ended (device released): ", told)
        self.assertIn("fake:0001 unplugged", told)

    def test_a_device_nobody_asks_for_is_released(self):
        self.start("--idle", "0.5")
        self.select("fake:0001")
        self.assertEqual(self.ask()["id"], "fake:0001")
        time.sleep(1.2)
        state = self.ask()
        self.assertEqual((state["id"], state["error"]), ("", 0))
        self.assertIn("fake:0001: released, no client asks for it", self.stop())

    def test_socket_is_for_the_group_and_goes_with_the_daemon(self):
        self.start()
        mode = os.stat(self.path)
        self.assertTrue(stat.S_ISSOCK(mode.st_mode))
        self.assertEqual(stat.S_IMODE(mode.st_mode), 0o660)
        self.select("fake:0001")
        self.assertIn("fake:0001: released, the daemon stops", self.stop())
        self.assertFalse(os.path.exists(self.path))

    def test_socket_of_the_environment(self):
        self.start(env={"SDR_GPD_SOCKET": self.path}, socket_option=False)
        self.assertEqual(len(self.ask()["devices"]), 1)
        self.stop()

    def test_unknown_request_gets_no_answer(self):
        self.start()
        answer, payload = exchange(self.path, frame_type=99)
        self.assertIsNone(answer)
        self.assertEqual(payload, b"")
        # ...and the next client is served.
        self.assertEqual(len(self.ask()["devices"]), 1)
        self.stop()


if __name__ == "__main__":
    unittest.main()
