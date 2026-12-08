"""L5–6. Общие функции для отправителя и атакующего.

Формат команды (43 байта, целые big-endian):
  node_id 4 | counter 4 | cmd 1 | value 2 | HMAC-SHA256(key, первые 11 байт) 32
"""
import hashlib
import hmac
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
KEY_FILE = os.path.join(HERE, "key.hex")          # не в git
COUNTER_FILE = os.path.join(HERE, "counter.txt")  # не в git
CAPTURE_FILE = os.path.join(HERE, "captured.bin") # не в git

TOPIC_PREFIX = "utm/si254/vereskul/tamper"
TOPIC_CMD = TOPIC_PREFIX + "/cmd"
TOPIC_SECURITY = TOPIC_PREFIX + "/security"

NODE_ID = 0x53493235  # "SI25", как CMD_NODE_ID в config.h
CMDS = {"mute": 0x01, "unmute": 0x02, "test": 0x03}
BODY_LEN, MAC_LEN = 11, 32
MSG_LEN = BODY_LEN + MAC_LEN


def build(key: bytes, counter: int, cmd: int, value: int, node: int = NODE_ID) -> bytes:
    body = struct.pack(">IIBH", node, counter, cmd, value)
    return body + hmac.new(key, body, hashlib.sha256).digest()


def parse(msg: bytes) -> dict:
    node, ctr, cmd, value = struct.unpack(">IIBH", msg[:BODY_LEN])
    return {"node": node, "counter": ctr, "cmd": cmd, "value": value, "mac": msg[BODY_LEN:].hex()}


def verify(key: bytes, msg: bytes) -> bool:
    if len(msg) != MSG_LEN:
        return False
    exp = hmac.new(key, msg[:BODY_LEN], hashlib.sha256).digest()
    return hmac.compare_digest(exp, msg[BODY_LEN:])


def fingerprint(key: bytes) -> str:
    """Первые 4 байта SHA-256(key) – так же, как keyFingerprint() на плате."""
    return hashlib.sha256(key).digest()[:4].hex().upper()


def load_key() -> bytes:
    try:
        with open(KEY_FILE) as f:
            key = bytes.fromhex(f.read().strip())
    except FileNotFoundError:
        sys.exit(f"нет {KEY_FILE}: сначала python3 keygen.py")
    if len(key) != 32:
        sys.exit("ключ должен быть 32 байта (64 hex)")
    return key


def next_counter() -> int:
    """Счётчик отправителя: хранится в файле, только возрастает."""
    try:
        with open(COUNTER_FILE) as f:
            c = int(f.read().strip())
    except (FileNotFoundError, ValueError):
        c = 0
    c += 1
    with open(COUNTER_FILE, "w") as f:
        f.write(str(c))
    return c


def mqtt_client(name: str):
    import paho.mqtt.client as mqtt
    try:  # paho-mqtt 2.x
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=name)
    except AttributeError:  # paho-mqtt 1.x
        return mqtt.Client(client_id=name)


def publish_once(host: str, port: int, payload: bytes, name: str, user=None, password=None):
    c = mqtt_client(name)
    if user:
        c.username_pw_set(user, password)
    c.connect(host, port, keepalive=10)
    c.loop_start()
    info = c.publish(TOPIC_CMD, payload, qos=0, retain=False)
    info.wait_for_publish(timeout=5)
    c.loop_stop()
    c.disconnect()


def add_broker_args(p):
    p.add_argument("--host", default=os.environ.get("MQTT_HOST", "localhost"),
                   help="брокер (по умолчанию localhost или $MQTT_HOST)")
    p.add_argument("--port", type=int, default=int(os.environ.get("MQTT_PORT", "1883")))
    p.add_argument("--user", default=os.environ.get("MQTT_USER"))
    p.add_argument("--password", default=os.environ.get("MQTT_PASS"))
