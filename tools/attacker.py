#!/usr/bin/env python3
"""L5–6. Атакующий: негативные тесты c, d, e (только свой топик!).

Атакующий НЕ знает ключ. Он видит трафик на брокере и может:
  sniff            перехватить одну команду из топика cmd → captured.bin
  bitflip [N]      c) перехваченное сообщение с одним изменённым битом N
                      (по умолчанию бит 0 младшего байта value, смещение 10)
  wrongkey         d) команда mute 300, подписанная другим (случайным) ключом,
                      с большим счётчиком
  replay           e) перехваченное сообщение повторно, без изменений
  short            длина 42 байта (проверка длины)

Пример:
  python3 attacker.py --host <IP> sniff      # в другом окне: sender.py mute 60
  python3 attacker.py --host <IP> replay
"""
import argparse
import secrets
import sys
import time

from l56common import (CAPTURE_FILE, CMDS, MSG_LEN, TOPIC_CMD, add_broker_args,
                       build, mqtt_client, parse, publish_once)

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
add_broker_args(p)
p.add_argument("mode", choices=["sniff", "bitflip", "wrongkey", "replay", "short"])
p.add_argument("bit", nargs="?", type=int, default=10 * 8,
               help="номер бита для bitflip (0…343), по умолчанию 80 = младший бит value")
a = p.parse_args()


def load_capture() -> bytes:
    try:
        with open(CAPTURE_FILE, "rb") as f:
            return f.read()
    except FileNotFoundError:
        sys.exit("нет captured.bin: сначала attacker.py sniff и одна команда sender.py")


def show(tag, msg):
    info = parse(msg) if len(msg) >= 11 else {}
    print(f"-> {TOPIC_CMD}: {tag}, {len(msg)} B {info if info else ''}")
    print(f"   hex: {msg.hex()}")


if a.mode == "sniff":
    got = {}

    def on_message(c, u, m, *rest):
        got["msg"] = m.payload

    def on_connect(c, u, *rest):
        c.subscribe(TOPIC_CMD)

    c = mqtt_client("l56-attacker-sniff")
    if a.user:
        c.username_pw_set(a.user, a.password)
    c.on_connect = on_connect
    c.on_message = on_message
    c.connect(a.host, a.port, keepalive=30)
    c.loop_start()
    print(f"жду команду в {TOPIC_CMD} (отправьте её sender.py)...")
    t0 = time.time()
    while "msg" not in got and time.time() - t0 < 120:
        time.sleep(0.1)
    c.loop_stop()
    c.disconnect()
    if "msg" not in got:
        sys.exit("ничего не пришло за 120 с")
    with open(CAPTURE_FILE, "wb") as f:
        f.write(got["msg"])
    show("перехвачено", got["msg"])
    sys.exit(0)

if a.mode == "bitflip":
    msg = bytearray(load_capture())
    if not 0 <= a.bit < len(msg) * 8:
        sys.exit("номер бита вне сообщения")
    msg[a.bit // 8] ^= 1 << (a.bit % 8)
    msg = bytes(msg)
    tag = f"c) изменён бит {a.bit} (байт {a.bit // 8})"
elif a.mode == "wrongkey":
    other = secrets.token_bytes(32)   # ключ атакующего, не ключ устройства
    msg = build(other, 4_000_000_000, CMDS["mute"], 300)
    tag = "d) подписано другим ключом"
elif a.mode == "replay":
    msg = load_capture()
    tag = "e) повтор перехваченного сообщения"
else:
    msg = load_capture()[:MSG_LEN - 1]
    tag = "длина 42 байта"

show(tag, msg)
publish_once(a.host, a.port, msg, "l56-attacker", a.user, a.password)
