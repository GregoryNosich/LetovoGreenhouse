import json
import logging
import re
import ssl
import sys
import threading
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt


def main():
    root = Path(__file__).resolve().parents[1]
    config = (root / "config.h").read_text(encoding="utf-8-sig")

    def setting(name):
        match = re.search(r"constexpr char " + name + r'\[\]\s*=\s*("(?:[^"\\]|\\.)*")\s*;', config)
        if not match:
            raise ValueError(f"Missing setting: {name}")
        return json.loads(match[1])

    certificate = (root / "ca_certificate.h").read_text(encoding="ascii")
    ca = re.search(r'R"PEM\((.*?)\)PEM"', certificate, re.S).group(1).strip()
    port = int(re.search(r"MQTT_PORT\s*=\s*(\d+)", config).group(1))
    host = setting("MQTT_HOST")
    complete = threading.Event()
    result = []
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,
                         client_id="gh_check_" + uuid.uuid4().hex[:8],
                         protocol=mqtt.MQTTv311)
    if "--verbose" in sys.argv:
        logging.basicConfig(level=logging.DEBUG)
        client.enable_logger()
    client.username_pw_set(setting("MQTT_USER"), setting("MQTT_PASSWORD"))
    context = ssl.create_default_context(cadata=ca)
    context.maximum_version = ssl.TLSVersion.TLSv1_2
    client.tls_set_context(context)
    client.connect_timeout = 10

    def on_connect(client, userdata, flags, reason, properties):
        if reason.is_failure:
            result.append(f"MQTT rejected: {reason}")
            complete.set()
        else:
            print("MQTT authentication accepted", flush=True)
            client.subscribe(f"greenhouse/{setting('DEVICE_ID')}/ack", qos=1)

    def on_disconnect(client, userdata, flags, reason, properties):
        if reason.is_failure and not complete.is_set():
            result.append(f"MQTT disconnected: {reason}")
            complete.set()

    def on_subscribe(client, userdata, mid, reasons, properties):
        result.append("ok" if len(reasons) == 1 and reasons[0].value == 1 else f"Subscription rejected: {reasons}")
        complete.set()

    client.on_connect = on_connect
    client.on_disconnect = on_disconnect
    client.on_subscribe = on_subscribe
    client.connect(host, port, keepalive=30)
    client.loop_start()
    try:
        if not complete.wait(10):
            raise TimeoutError("MQTT confirmation timed out")
        if result != ["ok"]:
            raise RuntimeError(result[0])
        print(f"{host}:{port}: TLS + hostname, MQTT 3.1.1 login and ACK subscription QoS 1 OK")
        print("No telemetry or status messages were published.")
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
