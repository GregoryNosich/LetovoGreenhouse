import json
import queue
import socket
import sqlite3
import ssl
import struct
import sys
import threading
import time
import unittest
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "server"))
from receiver import validate

SETTINGS = json.loads((ROOT / "server/private/settings.json").read_text())
TOPIC = "greenhouse/greenhouse_01"
CA = str(ROOT / "server/private/ca.crt")


class LocalServerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.messages = queue.Queue()
        cls.ready = threading.Event()
        cls.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                                 client_id="greenhouse_test_" + uuid.uuid4().hex)
        cls.client.username_pw_set("greenhouse_01", SETTINGS["device_password"])
        cls.client.tls_set(CA)
        cls.client.on_connect = lambda c, u, f, r, p: c.subscribe(TOPIC + "/ack", 1)
        cls.client.on_subscribe = lambda *args: cls.ready.set()
        cls.client.on_message = lambda c, u, m: cls.messages.put((json.loads(m.payload), m.qos, m.retain))
        cls.client.connect(SETTINGS["host"], SETTINGS["port"], 30)
        cls.client.loop_start()
        if not cls.ready.wait(5):
            raise RuntimeError("ACK subscription unavailable")
        cls.test_ids = []

    @classmethod
    def tearDownClass(cls):
        cls.client.disconnect()
        cls.client.loop_stop()
        with sqlite3.connect(ROOT / "server/measurements.sqlite3") as db:
            db.executemany("DELETE FROM measurements WHERE measurement_id=?",
                           [(value,) for value in cls.test_ids])

    def publish(self, temperature=24.6, humidity=67.3, timestamp=None):
        data = dict(device_id="greenhouse_01", measurement_id=str(uuid.uuid4()),
                    timestamp=timestamp, temperature=temperature, humidity=humidity, rssi=-54)
        self.test_ids.append(data["measurement_id"])
        self.client.publish(TOPIC + "/telemetry", json.dumps(data), qos=1).wait_for_publish(3)
        return data

    def confirm(self, data):
        ack, qos, retained = self.messages.get(timeout=5)
        self.assertEqual(ack, {"measurement_id": data["measurement_id"], "status": "ok"})
        self.assertEqual(qos, 1)
        self.assertFalse(retained)
        with sqlite3.connect(ROOT / "server/measurements.sqlite3") as db:
            row = db.execute("SELECT timestamp, temperature, humidity FROM measurements WHERE measurement_id=?",
                             (data["measurement_id"],)).fetchone()
        self.assertEqual(row, (data["timestamp"], data["temperature"], data["humidity"]))

    def test_numeric_measurement_and_duplicate(self):
        data = self.publish(timestamp=int(time.time()))
        self.confirm(data)
        self.client.publish(TOPIC + "/telemetry", json.dumps(data), qos=1).wait_for_publish(3)
        self.confirm(data)
        with sqlite3.connect(ROOT / "server/measurements.sqlite3") as db:
            count = db.execute("SELECT count(*) FROM measurements WHERE measurement_id=?",
                               (data["measurement_id"],)).fetchone()[0]
        self.assertEqual(count, 1)

    def test_null_values(self):
        self.confirm(self.publish(temperature=None, humidity=None))

    def test_invalid_payloads(self):
        for value in ([], 1, None, {"device_id": "other"}):
            with self.assertRaises((ValueError, KeyError, TypeError)):
                validate(json.dumps(value))
        data = self.publish(temperature="24.6")
        with self.assertRaises(queue.Empty):
            self.messages.get(timeout=0.5)
        with sqlite3.connect(ROOT / "server/measurements.sqlite3") as db:
            self.assertIsNone(db.execute("SELECT 1 FROM measurements WHERE measurement_id=?",
                                         (data["measurement_id"],)).fetchone())

    def test_tls_rejects_wrong_server_name(self):
        context = ssl.create_default_context(cafile=CA)
        with socket.create_connection((SETTINGS["host"], SETTINGS["port"]), timeout=3) as sock:
            with self.assertRaises(ssl.SSLCertVerificationError):
                context.wrap_socket(sock, server_hostname="wrong-server.invalid")

    def test_anonymous_login_is_rejected(self):
        rejected = threading.Event()
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        client.tls_set(CA)
        client.on_connect = lambda c, u, f, reason, p: rejected.set() if reason.is_failure else None
        client.connect(SETTINGS["host"], SETTINGS["port"], 30)
        client.loop_start()
        try:
            self.assertTrue(rejected.wait(3))
        finally:
            client.disconnect()
            client.loop_stop()

    def test_ntp(self):
        request = bytearray(48)
        request[0] = 0x23
        request[40:48] = b"test-ntp"
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.settimeout(3)
            sock.sendto(request, (SETTINGS["host"], 123))
            reply, _ = sock.recvfrom(512)
        self.assertEqual(len(reply), 48)
        self.assertEqual(reply[0] & 7, 4)
        self.assertEqual(reply[24:32], request[40:48])
        seconds, fraction = struct.unpack("!II", reply[40:48])
        self.assertAlmostEqual(seconds - 2208988800 + fraction / 2**32, time.time(), delta=2)

    def test_last_will(self):
        statuses = queue.Queue()
        ready = threading.Event()
        observer = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        observer.username_pw_set(SETTINGS["username"], SETTINGS["password"])
        observer.tls_set(CA)
        observer.on_connect = lambda c, u, f, r, p: c.subscribe(TOPIC + "/status", 1)
        observer.on_subscribe = lambda *args: ready.set()
        observer.on_message = lambda c, u, m: statuses.put(json.loads(m.payload))
        observer.connect(SETTINGS["host"], SETTINGS["port"], 30)
        observer.loop_start()
        device = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, reconnect_on_failure=False)
        device.username_pw_set("greenhouse_01", SETTINGS["device_password"])
        device.tls_set(CA)
        offline = {"device_id": "greenhouse_01", "status": "offline"}
        device.will_set(TOPIC + "/status", json.dumps(offline), qos=1, retain=True)
        connected = threading.Event()
        device.on_connect = lambda *args: connected.set()
        try:
            self.assertTrue(ready.wait(3))
            device.connect(SETTINGS["host"], SETTINGS["port"], 30)
            device.loop_start()
            self.assertTrue(connected.wait(3))
            device.socket().shutdown(socket.SHUT_RDWR)
            self.assertEqual(statuses.get(timeout=3), offline)
        finally:
            device.loop_stop()
            observer.disconnect()
            observer.loop_stop()
            self.client.publish(TOPIC + "/status", b"", qos=1, retain=True).wait_for_publish(3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
