#!/usr/bin/env python3
"""L5–6. Законный отправитель аутентифицированных команд.

  python3 sender.py --host <IP брокера> test 3     # проверка лампы 3 с (положительный контроль)
  python3 sender.py --host <IP брокера> mute 60    # заглушить тревогу на 60 с
  python3 sender.py --host <IP брокера> unmute
"""
import argparse

from l56common import (CMDS, TOPIC_CMD, add_broker_args, build, load_key,
                       next_counter, parse, publish_once)

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
add_broker_args(p)
p.add_argument("cmd", choices=CMDS.keys())
p.add_argument("value", nargs="?", type=int, default=None)
a = p.parse_args()

value = a.value if a.value is not None else {"mute": 60, "unmute": 0, "test": 3}[a.cmd]
key = load_key()
ctr = next_counter()
msg = build(key, ctr, CMDS[a.cmd], value)
publish_once(a.host, a.port, msg, f"l56-sender-{ctr}", a.user, a.password)
f = parse(msg)
print(f"-> {TOPIC_CMD}: {len(msg)} B  node={f['node']:08X} counter={ctr} "
      f"cmd={a.cmd}(0x{CMDS[a.cmd]:02X}) value={value}")
print(f"   hex: {msg.hex()}")
