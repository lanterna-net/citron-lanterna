#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

"""Opens the APK on a connected emulator, checks that it reaches the real server and then walks
through the Lanterna screen against a pretend account server. No real account is used. Then it
installs a driver and the Online Deluxe mods for a pretend game, from the GitHub of their authors.

    android_smoke.py <apk> <folder for the screenshots>
"""

import json
import re
import struct
import subprocess
import sys
import tempfile
import threading
import time
import xml.etree.ElementTree as ET
import zlib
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


def pretend_game(name, program_id, color):
    """A homebrew file with a name, an id and a picture, and no code."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + \
            struct.pack(">I", zlib.crc32(kind + data))

    size = 128
    rows = b"".join(b"\0" + b"".join(bytes(c * (2 * size - x - y) // (2 * size) for c in color)
                                     for x in range(size)) for y in range(size))
    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    icon = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) \
        + chunk(b"IEND", b"")
    nacp = bytearray(0x4000)
    for language in range(16):
        nacp[language * 0x300:language * 0x300 + len(name.encode())] = name.encode()
        nacp[language * 0x300 + 0x200:language * 0x300 + 0x208] = b"Lanterna"
    nacp[0x3060:0x3063] = b"1.0"
    nacp[0x3078:0x3080] = struct.pack("<Q", program_id)  # the save data owner
    nacp[0x3038:0x3040] = struct.pack("<Q", program_id)  # the presence group
    header = bytearray(0x80)
    header[0x10:0x14] = b"NRO0"
    header[0x18:0x1C] = struct.pack("<I", len(header))
    sections = struct.pack("<QQQQQQ", 0x38, len(icon), 0x38 + len(icon), len(nacp), 0, 0)
    return bytes(header) + b"ASET" + bytes(4) + sections + icon + bytes(nacp)


def launch():
    shell(f"am force-stop {APP}")
    shell(f"monkey -p {APP} -c android.intent.category.LAUNCHER 1")


def hold(what):
    x1, y1, x2, y2 = map(int, re.findall(r"\d+", find(what).get("bounds")))
    x, y = (x1 + x2) // 2, (y1 + y2) // 2
    shell(f"input swipe {x} {y} {x} {y} 900")
    find(":id/button_start")


def listing(folder):
    return set(shell(f"ls {folder}", check=False).split())


def drivers():
    files = f"/sdcard/Android/data/{APP}/files"
    # Drivers: this makes the emulator look like a phone with an Adreno.
    shell("setenforce 0; touch /dev/kgsl-3d0; chmod 666 /dev/kgsl-3d0", check=False)
    shell("setprop debug.lanterna.gpu 'Adreno (TM) 750'")
    launch()
    tap("Close", 180)
    tap("Settings")
    tap("GPU driver manager")
    time.sleep(2)
    shot("drivers")
    tap(":id/button_download")
    tap("(?s)Turnip T.*recommended.*")
    wait_for("the driver is downloaded",
             lambda: any(name.endswith(".zip") for name in listing(f"{files}/gpu_drivers")), 180)
    time.sleep(3)  # the progress window also has its name
    find("(?i).*turnip.*", 30)
    shot("drivers-installed")
    tap(":id/button_download")
    find("Drivers for Adreno 750")
    shot("drivers-found")


def mods():
    files = f"/sdcard/Android/data/{APP}/files"
    skyline = f"{files}/sdmc/atmosphere/contents/01006A800016E000/romfs/skyline"
    mine = "libmy_own_mod.nro"
    shell(f"mkdir -p {skyline}/plugins && echo mine > {skyline}/plugins/{mine}")
    owner = shell(f"stat -c %u {files}").strip()
    shell(f"chown -R {owner} {files}/sdmc", check=False)

    # A library of pretend games, one of them with the id that has the mods.
    with tempfile.TemporaryDirectory() as folder:
        for name, program_id, color in (
                ("Juego de prueba", 0x01006A800016E000, (255, 181, 71)),
                ("Carrera de papel", 0x0100000000AA0000, (120, 130, 220)),
                ("Isla del faro", 0x0100000000AB0000, (90, 180, 160))):
            (Path(folder) / f"{name}.nro").write_bytes(pretend_game(name, program_id, color))
        shell("mkdir -p /sdcard/Games")
        for file in Path(folder).iterdir():
            adb("push", str(file), f"/sdcard/Games/{file.name}")
    launch()
    tap("Close", 180)
    time.sleep(2)
    shot("games-empty")
    tap(":id/button_add_games")
    wait_for("the folder picker opens", lambda: any(
        n.get("package", "").endswith("documentsui") for n in nodes()))
    tap("Games")
    tap("(?i)use this folder")
    tap("(?i)allow")
    tap("OK")

    # The mods are offered once, and the ones that were there go to a backup.
    find("SSBU Online Deluxe", 120)
    shot("mods-offer")
    tap("Move to a backup")
    find("Online Deluxe is ready", 240)
    shot("mods-ready")
    installed = listing(f"{skyline}/plugins")
    print("plugins:", sorted(installed), flush=True)
    assert {"libarcropolis.nro", "libnro_hook.nro", "libsmashline_plugin.nro", "libimgui_smash.nro",
            "libssbu_pia_manager.nro", "libssbu_online_deluxe.nro"} <= installed
    assert any("sync" in name for name in installed) and mine not in installed
    assert listing(f"{skyline}/../../exefs"), "no loader"
    menus = f"{files}/sdmc/ultimate/arcropolis/resources"
    assert {"config.json", "ui"} <= listing(menus), "no menus of arcropolis"
    assert listing(f"{skyline}.backup_*/plugins") == {mine}
    assert not listing(f"{files}/cache/smash_mods"), "left the downloads behind"
    print("ok: mods installed, the others in a backup", flush=True)
    tap("(?i)close|ok")
    time.sleep(2)
    shot("games")
    hold("Juego de prueba")
    time.sleep(1)
    shot("game")

    # Again from the game, and now the player's own mods stay on.
    shell(f"echo mine > {skyline}/plugins/{mine}")
    tap("SSBU Online Deluxe")
    tap("Keep them")
    find("Online Deluxe is ready", 240)
    assert listing(f"{skyline}/plugins") == installed | {mine}
    print("ok: mods updated, the others still there", flush=True)
    tap("(?i)close|ok")
    shell("input keyevent 4")


def looks():
    # How everything looks at night, lying down and the first time.
    shell("cmd uimode night yes")
    time.sleep(3)
    find("Juego de prueba")
    time.sleep(1)
    shot("night-games")
    hold("Juego de prueba")
    time.sleep(1)
    shot("night-game")
    shell("input keyevent 4")
    tap("Search")
    time.sleep(2)
    shot("night-search")
    tap("Settings")
    time.sleep(2)
    shot("night-settings")
    swipe_up()
    time.sleep(1)
    shot("night-settings-2")
    shell("settings put system accelerometer_rotation 0; settings put system user_rotation 1")
    time.sleep(4)
    shot("night-settings-wide")
    tap("Games")
    time.sleep(2)
    shot("night-games-wide")
    hold("Carrera de papel")
    time.sleep(1)
    shot("night-game-wide")
    shell("settings put system user_rotation 0; cmd uimode night no")
    launch()
    tap("Close", 180)
    find("Juego de prueba")
    print("ok: the folder of games survives a restart", flush=True)


def first_time():
    shell(f"am force-stop {APP}")
    shell(f"sed -i '/FirstApplicationLaunch/d' /data/data/{APP}/shared_prefs/{APP}_preferences.xml")
    launch()
    find("Welcome!.*", 180)
    shot("welcome")


def console_profile():
    return shell(f"md5sum /sdcard/Android/data/{APP}/files/nand/system/save/"
                 "8000000000000010/su/avators/profiles.dat", check=False)


def open_lanterna():
    launch()
    tap("Close", 180)  # "Encryption keys are missing": there are none here
    tap("Settings")
    time.sleep(2)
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
    # The launcher of the emulator hangs at times, and its notice covers the app.
    shell("settings put global hide_error_dialogs 1")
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

    # 4. What the app downloads.
    mods()
    looks()
    drivers()
    first_time()


try:
    main()
finally:
    (out / "logcat.txt").write_bytes(adb("logcat", "-d", check=False))
    log = shell(f"cat /sdcard/Android/data/{APP}/files/log/citron_log.txt", check=False)
    (out / "citron_log.txt").write_text(log, encoding="utf8")
