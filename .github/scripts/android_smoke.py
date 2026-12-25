#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

"""Opens the APK on a connected emulator, checks that it reaches the real server and then walks
through the Lanterna screen against a pretend account server. No real account is used.

    android_smoke.py <apk> <folder for the screenshots>
"""

import json
import re
import subprocess
import sys
import threading
import time
import xml.etree.ElementTree as ET
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

APP = "net.lanterna.citron"
PORT = 18765
NAME = "Farolito"
PASSWORD = "just-for-this-test"

apk, out = sys.argv[1], Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
seen = []  # (method, path, body) of what the app sent
friends = [
    {"pid": 1800000101, "name": "Ana", "presence":
        {"status": 2, "app_id": "0100000000010000", "app_name": "Un juego"}},
    {"pid": 1800000102, "name": "Beto", "presence": {"status": 0}},
]
requests = [{"pid": 1800000103, "name": "Carla", "presence": {"status": 1}}]


class Server(BaseHTTPRequestHandler):
    def answer(self, status, body):
        data = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def handle_any(self):
        size = int(self.headers.get("Content-Length") or 0)
        body = json.loads(self.rfile.read(size) or b"{}")
        seen.append((self.command, self.path, body))
        if self.path == "/api/login":
            if body.get("password") != PASSWORD:
                return self.answer(401, {"error": "no"})
            return self.answer(200, {"nex_token": "pretend", "account": {
                "pid": 1800000100, "username": NAME, "friend_code": "1234-5678-9012"}})
        if self.path.startswith("/api/") and self.path != "/api/health" \
                and not self.path.startswith("/api/avatar") \
                and self.headers.get("Authorization") != "Bearer pretend":
            return self.answer(401, {"error": "no"})
        if self.path == "/api/friends" and self.command == "GET":
            return self.answer(200, {"friends": friends, "requests": requests})
        if self.path == "/api/friends/accept":
            friends.extend(r for r in requests if r["pid"] == body["pid"])
            requests[:] = [r for r in requests if r["pid"] != body["pid"]]
            return self.answer(200, {})
        if self.path in ("/api/health", "/api/presence"):
            return self.answer(200, {})
        return self.answer(404, {"error": "not here"})

    do_GET = do_POST = do_PUT = handle_any

    def log_message(self, *args):
        pass


def adb(*args, check=True):
    done = subprocess.run(["adb", *args], capture_output=True, timeout=240)
    if check and done.returncode != 0:
        raise SystemExit(f"adb {' '.join(args)}: {done.stdout.decode()} {done.stderr.decode()}")
    return done.stdout


def shell(command, check=True):
    return adb("shell", command, check=check).decode(errors="replace")


def nodes():
    shell("uiautomator dump /data/local/tmp/ui.xml", check=False)
    try:
        return list(ET.fromstring(shell("cat /data/local/tmp/ui.xml", check=False)).iter("node"))
    except ET.ParseError:
        return []


def find(what, timeout=60):
    """`:id/name`, or a pattern the whole text or description must match."""
    end = time.time() + timeout
    while time.time() < end:
        for node in nodes():
            if node.get("text") == "Wait":  # "... isn't responding": the emulator is slow
                press(node)
                break
            if what.startswith(":id/"):
                if node.get("resource-id", "").endswith(what):
                    return node
            elif any(re.fullmatch(what, node.get(k, "")) for k in ("text", "content-desc")):
                return node
        time.sleep(1)
    shot("failure")
    texts = [n.get("text") or n.get("content-desc") for n in nodes()]
    raise SystemExit(f"never saw {what!r}; on screen: {[t for t in texts if t]}")


def press(node):
    x1, y1, x2, y2 = map(int, re.findall(r"\d+", node.get("bounds")))
    shell(f"input tap {(x1 + x2) // 2} {(y1 + y2) // 2}")


def tap(what, timeout=60):
    press(find(what, timeout))


def write(field, text):
    tap(field)
    shell("input keycombination 113 29 && input keyevent 67", check=False)  # Ctrl+A, delete
    shell("input keyevent --longpress " + " ".join(["67"] * 40), check=False)
    shell(f"input text '{text}'")
    if "mInputShown=true" in shell("dumpsys input_method"):
        shell("input keyevent 4")  # put the keyboard away: it covers the buttons


def swipe_up():
    shell("input swipe 500 1500 500 700 400")


def shot(name):
    (out / f"{name}.png").write_bytes(adb("exec-out", "screencap", "-p"))
    print("screenshot:", name, flush=True)


def console_profile():
    return shell(f"md5sum /sdcard/Android/data/{APP}/files/nand/system/save/"
                 "8000000000000010/su/avators/profiles.dat", check=False)


def open_lanterna():
    shell(f"am force-stop {APP}")
    shell(f"monkey -p {APP} -c android.intent.category.LAUNCHER 1")
    tap("Close", 180)  # "Encryption keys are missing": there are none here
    tap("Settings")
    shot("settings")
    tap("Lanterna")


def wait_for(description, test, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        if test():
            return print("ok:", description, flush=True)
        time.sleep(1)
    raise SystemExit(f"never happened: {description}; requests: {[s[:2] for s in seen]}")


def main():
    for _ in range(20):  # the emulator may still be settling
        adb("root", check=False)
        adb("wait-for-device")
        if shell("id -u", check=False).strip() == "0":
            break
        time.sleep(3)
    print("abis:", shell("getprop ro.product.cpu.abilist").strip(), flush=True)
    adb("install", "--abi", "arm64-v8a", "-r", apk)

    # Skip the first-time guide.
    data = f"/data/data/{APP}"
    owner = shell(f"stat -c %U {data}").strip()
    shell(
        f"mkdir -p {data}/shared_prefs && echo '<map><boolean name=\"FirstApplicationLaunch\" "
        f"value=\"false\" /></map>' > {data}/shared_prefs/{APP}_preferences.xml && "
        f"chown -R {owner}:{owner} {data}/shared_prefs && restorecon -R {data}")

    # 1. The real server, without signing in.
    open_lanterna()
    find("Connected to Lanterna.*")
    print("ok: reaches the real server and trusts its certificate", flush=True)
    shot("signed-out")

    # 2. The pretend server.
    threading.Thread(target=ThreadingHTTPServer(("127.0.0.1", PORT), Server).serve_forever,
                     daemon=True).start()
    adb("reverse", f"tcp:{PORT}", f"tcp:{PORT}")
    shell(f"setprop debug.lanterna.api http://127.0.0.1:{PORT}")
    open_lanterna()
    wait_for("the app talks to the pretend server", lambda: seen)
    profile = console_profile()
    write(":id/email", "nobody@example.com")
    write(":id/password", "wrong")
    tap(":id/button_sign_in")
    find("Wrong e-mail or password.")
    shot("wrong-password")
    write(":id/password", PASSWORD)
    tap(":id/button_sign_in")
    find(f"Hi, {NAME}")
    find("1234-5678-9012")
    find("Carla")
    shot("signed-in")
    wait_for("presence is published",
             lambda: any(p == "/api/presence" and b.get("status") == 1 for _, p, b in seen))
    tap("Accept Carla")
    wait_for("the request is accepted", lambda: not requests)
    swipe_up()
    find("Playing Un juego")
    shot("friends")

    # 3. The session survives a restart.
    open_lanterna()
    find(f"Hi, {NAME}")
    print("ok: still signed in", flush=True)
    wait_for("the console profile, which the saves hang from, is untouched",
             lambda: console_profile() == profile, 1)
    swipe_up()
    swipe_up()
    tap("Sign out")
    find(":id/button_sign_in")
    print("ok: signed out", flush=True)
    assert PASSWORD not in shell(f"cat /sdcard/Android/data/{APP}/files/log/*", check=False)


try:
    main()
finally:
    (out / "logcat.txt").write_bytes(adb("logcat", "-d", check=False))
    log = shell(f"cat /sdcard/Android/data/{APP}/files/log/citron_log.txt", check=False)
    (out / "citron_log.txt").write_text(log, encoding="utf8")
