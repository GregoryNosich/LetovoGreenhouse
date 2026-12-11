import json
import math
import socket
import sqlite3
import struct
import threading
import time
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt

ROOT = Path(__file__).resolve().parent
SETTINGS = json.loads((ROOT / "private/settings.json").read_text())
TOPIC = "greenhouse/greenhouse_01"


def validate(payload):
    data = json.loads(payload)
    if not isinstance(data, dict):
        raise ValueError("Expected a JSON object")
    if data["device_id"] != "greenhouse_01":
        raise ValueError("Unknown device")
    if not isinstance(data["measurement_id"], str) or len(data["measurement_id"]) != 36:
        raise ValueError("Invalid measurement ID")
    uuid.UUID(data["measurement_id"])
    for field in ("timestamp", "temperature", "humidity", "rssi"):
        value = data[field]
        if value is not None and (type(value) not in (int, float) or not math.isfinite(value)):
            raise ValueError(f"Invalid {field}")
    if data["humidity"] is not None and not 0 <= data["humidity"] <= 100:
        raise ValueError("Invalid humidity")
    if data["timestamp"] is not None and (type(data["timestamp"]) is not int or data["timestamp"] < 0):
        raise ValueError("Invalid timestamp")
    return data


def save_measurement(db, data):
    with db:
        db.execute(
            "INSERT OR IGNORE INTO measurements VALUES (?, ?, ?, ?, ?, ?)",
            tuple(data[key] for key in (
                "measurement_id", "device_id", "timestamp", "temperature", "humidity", "rssi"
            )),
        )


def serve_ntp():
    def stamp():
        now = time.time() + 2208988800
        return struct.pack("!II", int(now), int((now % 1) * 2**32))

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        try:
            sock.bind((SETTINGS["host"], 123))
        except OSError as error:
            print(f"NTP unavailable: {error}", flush=True)
            return
        print(f"NTP listening on {SETTINGS['host']}:123/UDP", flush=True)
        while True:
            request, address = sock.recvfrom(512)
            received = stamp()
            if len(request) < 48 or request[0] & 7 != 3:
                continue
            reply = bytearray(48)
            reply[:4] = bytes((0x24, 2, 6, 0xEC))
            reply[12:16] = b"LOCL"
            reply[16:24] = received
            reply[24:32] = request[40:48]
            reply[32:40] = received
            reply[40:48] = stamp()
            sock.sendto(reply, address)


def main():
    db = sqlite3.connect(ROOT / "measurements.sqlite3")
    db.execute("""CREATE TABLE IF NOT EXISTS measurements (
        measurement_id TEXT PRIMARY KEY, device_id TEXT NOT NULL,
        timestamp INTEGER, temperature REAL, humidity REAL, rssi INTEGER
    )""")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                         client_id="greenhouse_receiver", clean_session=False,
                         protocol=mqtt.MQTTv311, manual_ack=True)
    client.username_pw_set(SETTINGS["username"], SETTINGS["password"])
    client.tls_set(ca_certs=str(ROOT / "private/ca.crt"))
    client.reconnect_delay_set(1, 60)

    def on_connect(client, userdata, flags, reason, properties):
        if reason.is_failure:
            print(f"MQTT connection rejected: {reason}", flush=True)
            return
        client.subscribe([(TOPIC + "/telemetry", 1), (TOPIC + "/status", 1)])
        print("Receiver connected", flush=True)

    def on_message(client, userdata, message):
        if message.topic.endswith("/status"):
            print(f"Status: {message.payload.decode('utf-8', errors='replace')}", flush=True)
            client.ack(message.mid, message.qos)
            return
        try:
            data = validate(message.payload)
            save_measurement(db, data)
        except (ValueError, KeyError, TypeError, OverflowError, sqlite3.Error) as error:
            print(f"Measurement rejected: {error}", flush=True)
            client.ack(message.mid, message.qos)
            return
        client.publish(TOPIC + "/ack", json.dumps({
            "measurement_id": data["measurement_id"], "status": "ok"
        }), qos=1, retain=False)
        client.ack(message.mid, message.qos)
        print(json.dumps(data, ensure_ascii=False), flush=True)

    client.on_connect = on_connect
    client.on_message = on_message
    threading.Thread(target=serve_ntp, daemon=True).start()
    client.connect_async(SETTINGS["host"], SETTINGS["port"], keepalive=30)
    try:
        client.loop_forever(retry_first_connection=True)
    finally:
        client.disconnect()
        db.close()


if __name__ == "__main__":
    main()
