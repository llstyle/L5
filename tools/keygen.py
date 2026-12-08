#!/usr/bin/env python3
"""L5–6. Генерация общего 256-битного ключа на ПК.

Ключ берётся из криптографического ГСЧ ОС (модуль secrets), а не из
random/времени. Сохраняется в tools/key.hex (в .gitignore) и печатается
строка, которую нужно вставить в монитор порта платы:  key <64 hex>
"""
import os
import secrets
import sys

from l56common import KEY_FILE, COUNTER_FILE, fingerprint

if os.path.exists(KEY_FILE) and "--force" not in sys.argv:
    sys.exit(f"{KEY_FILE} уже есть. Для нового ключа: python3 keygen.py --force")

key = secrets.token_bytes(32)
with open(KEY_FILE, "w") as f:
    f.write(key.hex() + "\n")
os.chmod(KEY_FILE, 0o600)
with open(COUNTER_FILE, "w") as f:   # новый ключ – счётчик с нуля (как на плате)
    f.write("0")

print(f"ключ сохранён в {KEY_FILE}, отпечаток {fingerprint(key)}")
print("Вставьте в монитор порта платы (pio device monitor) и нажмите Enter:\n")
print(f"key {key.hex()}\n")
print("Плата ответит: # SEC: key stored in NVS, fingerprint", fingerprint(key))
