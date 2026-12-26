#!/usr/bin/env python3
"""End-to-end test of the firmware's host build.

Starts build_host/fox_one_host, connects the way the phone does (the frames of
docs/PROTOCOL.md, over TCP instead of BLE) and walks through every
application. Run it with:  make -C targets/host test
"""

import json
import os
import socket
import subprocess
import sys
import time
import traceback

SOF = 0xF1


class Link:
    def __init__(self, port: int):
        deadline = time.time() + 10
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=1)
                break
            except OSError:
                if time.time() > deadline:
                    raise
                time.sleep(0.05)
        self.buffer = b""
        self.next_id = 1
        self.events = []

    def wait_ready(self, timeout: float = 10):
        """The link is up as soon as the bt service listens, before the other
        services have started: wait until the loader (started last) answers."""
        deadline = time.time() + timeout
        while True:
            try:
                if "apps" in self.request("app.list", timeout=0.5):
                    return
            except TimeoutError:
                pass
            if time.time() > deadline:
                raise TimeoutError("the firmware did not finish starting")
            time.sleep(0.05)

    def close(self):
        self.sock.close()

    def send_raw(self, data: bytes):
        self.sock.sendall(data)

    def send(self, message: dict):
        payload = json.dumps(message, separators=(",", ":")).encode()
        self.send_raw(bytes([SOF, len(payload) & 0xFF, len(payload) >> 8]) + payload)

    def read(self, timeout: float) -> dict:
        """One message, or TimeoutError."""
        deadline = time.time() + timeout
        while True:
            while self.buffer and self.buffer[0] != SOF:
                self.buffer = self.buffer[1:]
            if len(self.buffer) >= 3:
                length = self.buffer[1] | (self.buffer[2] << 8)
                if len(self.buffer) >= 3 + length:
                    payload, self.buffer = self.buffer[3 : 3 + length], self.buffer[3 + length :]
                    return json.loads(payload.decode())
            remaining = deadline - time.time()
            if remaining <= 0:
                raise TimeoutError("no message from the firmware")
            self.sock.settimeout(remaining)
            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                raise TimeoutError("no message from the firmware") from None
            if not chunk:
                raise ConnectionError("the firmware closed the link")
            self.buffer += chunk

    def request(self, cmd: str, timeout: float = 3, **args) -> dict:
        request_id = self.next_id
        self.next_id += 1
        self.send({"id": request_id, "cmd": cmd, **args})
        while True:
            message = self.read(timeout)
            if message.get("id") == request_id:
                return message
            self.events.append(message)

    def wait_event(self, name: str, match=None, timeout: float = 5) -> dict:
        """The next event called `name` for which match(event) is true."""
        deadline = time.time() + timeout
        while True:
            for index, event in enumerate(self.events):
                if event.get("evt") == name and (match is None or match(event)):
                    # Drop it and the older events of the same kind. Other kinds stay:
                    # different services send them, so their order is not fixed.
                    self.events = [
                        other for position, other in enumerate(self.events) if position > index or other.get("evt") != name
                    ]
                    return event
            remaining = deadline - time.time()
            if remaining <= 0:
                raise TimeoutError(f"no {name} event that matches")
            try:
                self.events.append(self.read(remaining))
            except TimeoutError:
                raise TimeoutError(f"no {name} event that matches") from None

    def wait_view(self, view_type, timeout: float = 5, **fields) -> dict:
        """The next gui.view of this type (None: no view) whose fields match."""

        def match(event):
            view = event.get("view")
            if view_type is None:
                return view is None
            return (
                view is not None
                and view.get("type") == view_type
                and all(view.get(key) == value for key, value in fields.items())
            )

        return self.wait_event("gui.view", match, timeout)

    def gui(self, view_event: dict, kind: str, **args) -> dict:
        answer = self.request("gui.event", vid=view_event["vid"], t=kind, **args)
        check(answer.get("ok") is True, f"gui.event {kind} accepted")
        check(isinstance(answer.get("seq"), int) and answer["seq"] > 0, f"gui.event {kind} numbered")
        return answer


checks = 0
failures = []
SD_DIR = ""  # the folder the host build uses as its SD card
LOG_PATH = ""


def read_log() -> str:
    """The firmware's log so far. Reading a file while it is written can fail
    for a moment on some file systems (WSL's /mnt/c): that reads as empty."""
    try:
        with open(LOG_PATH) as log:
            return log.read()
    except OSError:
        return ""


def log_has(text: str) -> bool:
    """True once the firmware's log contains `text` (it is written a moment after the event)."""
    return log_count(text, 1)


def log_count(text: str, at_least: int, timeout: float = 2) -> bool:
    """True once `text` appears at least `at_least` times in the firmware's log."""
    deadline = time.time() + timeout
    while True:
        if read_log().count(text) >= at_least:
            return True
        if time.time() > deadline:
            return False
        time.sleep(0.05)


def check(condition, what: str):
    global checks
    checks += 1
    if not condition:
        failures.append(what)
        print(f"  FAIL  {what}")


def labels(view_event) -> list:
    return [item["l"] for item in view_event["view"]["items"]]


def start(link: Link, app: str):
    # Notifications left over from the app before are not this app's.
    link.events = [event for event in link.events if event.get("evt") != "notify"]
    check(link.request("app.start", app=app).get("ok") is True, f"app.start {app}")
    state = link.wait_event("app.state", lambda e: e["app"] == app)
    check(state["running"] is True, f"{app} reported running")


def expect_closed(link: Link, app: str):
    # The app takes its view down first, then the loader reports it closed. An app closed before it
    # drew anything had no view to take down, and "no view" is not sent twice in a row.
    state = link.wait_event("app.state", lambda e: e["app"] == app and e["running"] is False)
    views = [event for event in link.events if event.get("evt") == "gui.view"]
    check(not views or views[-1]["view"] is None, f"{app} took its view down")
    link.events = [event for event in link.events if event.get("evt") != "gui.view"]
    check(state is not None, f"{app} reported closed")


def test_system(link: Link):
    print("system")
    check(link.request("sys.ping").get("ok") is True, "sys.ping")
    info = link.request("sys.info")
    check(info.get("name") == "Fox One" and info.get("target") == "host" and info.get("api") == 2, "sys.info identity")
    check(info.get("sd") is True, "sys.info reports the SD card")
    check(info.get("batt", {}).get("pct") == 87, "sys.info battery")
    answer = link.request("no.such.command")
    check(answer.get("ok") is False and "err" in answer, "unknown command is refused")
    apps = link.request("app.list")["apps"]
    ids = {app["id"]: app for app in apps}
    for needed in ("subghz", "nfc", "lfrfid", "infrared", "ibutton", "ieee802154", "archive", "about", "view_gallery"):
        check(needed in ids, f"app.list has {needed}")
    check(ids["about"]["cat"] == "settings" and ids["view_gallery"]["cat"] == "debug", "app.list categories")
    check(link.request("app.start", app="nope").get("err") == "unknown app", "unknown app is refused")
    check(link.request("app.exit").get("ok") is True, "app.exit with nothing running")


def test_framing(link: Link):
    print("framing")
    # Garbage before a frame is skipped, and a frame may arrive one byte at a time.
    payload = b'{"id":9001,"cmd":"sys.ping"}'
    frame = bytes([SOF, len(payload), 0]) + payload
    link.send_raw(b"\x00\x7fjunk")
    for byte in frame:
        link.send_raw(bytes([byte]))
    message = link.read(3)
    check(message == {"id": 9001, "ok": True}, "split frame after garbage")
    # A payload that is not JSON must not take the link down.
    bad = b"this is not json"
    link.send_raw(bytes([SOF, len(bad), 0]) + bad)
    check(link.request("sys.ping").get("ok") is True, "link survives a bad payload")
    # A frame whose end never comes is dropped after a quiet second, instead of
    # taking the next request as its missing bytes.
    cut = b'{"id":9003,"cmd":"sys.ping","pad":"' + b"x" * 40
    link.send_raw(bytes([SOF, len(cut) + 20, 0]) + cut)
    time.sleep(1.6)
    check(link.request("sys.ping").get("ok") is True, "a cut-off frame does not swallow the next request")
    # A frame longer than the device accepts (2048) is dropped.
    link.send_raw(bytes([SOF, 0xFF, 0xFF]))
    check(link.request("sys.ping").get("ok") is True, "link survives an oversized frame")
    # Strings come back intact, including characters JSON has to escape.
    text = 'q"uo\\te / tab\t é'
    link.send({"id": 9002, "cmd": "sys.ping", "note": text})
    check(link.read(3) == {"id": 9002, "ok": True}, "escaped strings are parsed")


def test_storage(link: Link):
    print("storage")
    root = link.request("storage.list", path="/")
    names = {entry["n"]: entry for entry in root.get("entries", [])}
    check("readme.txt" in names and names["readme.txt"]["d"] is False and names["readme.txt"]["s"] > 0, "file listed")
    check("subghz" in names and names["subghz"]["d"] is True, "folder listed")
    check("." not in names and ".." not in names, "storage.list hides . and ..")
    check(link.request("storage.list", path="/../..").get("err") == "bad path", "path escape is refused")
    check(link.request("storage.list", path="/missing").get("err") == "not found", "missing folder")
    check(root.get("more") is False, "a short folder comes in one page")
    # "/ext" is the card's name on a Flipper; it lists the same folder.
    ext = link.request("storage.list", path="/ext")
    check({entry["n"] for entry in ext.get("entries", [])} == set(names), "/ext is the card")
    check("subghz" in {e["n"] for e in link.request("storage.list", path="/ext/").get("entries", [])}, "/ext/ too")
    # A long folder comes in pages that fit a frame, whatever the names.
    crowd = os.path.join(SD_DIR, "crowd")
    os.makedirs(crowd, exist_ok=True)
    for number in range(150):
        with open(os.path.join(crowd, f"{number:03d}_" + "n" * 200), "w") as entry:
            entry.write("x")
    seen, pages, start_at = [], 0, 0
    while pages < 20:
        page = link.request("storage.list", path="/crowd", **({"from": start_at} if start_at else {}))
        check(page.get("ok") is True, "storage.list page")
        seen += [entry["n"] for entry in page.get("entries", [])]
        start_at, pages = len(seen), pages + 1
        if not page.get("more"):
            break
    check(len(seen) == 150 and len(set(seen)) == 150 and pages > 1, f"150 long names in {pages} pages, none twice")
    for name in os.listdir(crowd):
        os.remove(os.path.join(crowd, name))
    os.rmdir(crowd)


def test_gallery(link: Link):
    print("view gallery")
    start(link, "view_gallery")
    menu = link.wait_view("submenu")
    check(menu["app"] == "view_gallery", "gui.view names the app")
    check(labels(menu) == ["Dialog", "Popup", "Text input", "Variable list", "Text box", "Loading"], "menu items")
    index = {item["l"]: item["i"] for item in menu["view"]["items"]}

    link.gui(menu, "select", i=index["Dialog"])
    dialog = link.wait_view("dialog")
    check(dialog["vid"] != menu["vid"], "vid changes on a view switch")
    check((dialog["view"]["left"], dialog["view"]["center"], dialog["view"]["right"]) == ("Left", "Center", "Right"), "dialog buttons")
    link.gui(dialog, "button", b="right")
    updated = link.wait_view("dialog", text="Last button: right\nPresses: 1")
    check(updated["vid"] == dialog["vid"], "vid stays on a content update")
    # An event for a view that is no longer shown is refused, and says why.
    stale = link.request("gui.event", vid=menu["vid"], t="select", i=index["Loading"])
    check(stale.get("ok") is False and stale.get("err") == "stale view", "input for an old view is refused")
    link.gui(dialog, "button", b="left")
    link.wait_view("dialog", text="Last button: left\nPresses: 2")
    link.gui(dialog, "back")
    menu = link.wait_view("submenu")

    link.gui(menu, "select", i=index["Popup"])
    popup = link.wait_view("popup")
    check(popup["view"]["icon"] == "ok", "popup icon")
    link.gui(popup, "ok")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=index["Popup"])
    link.wait_view("popup")
    began = time.time()
    menu = link.wait_view("submenu", timeout=6)
    check(2.0 < time.time() - began < 5.0, "popup closes on its 3 s timeout")

    link.gui(menu, "select", i=index["Text input"])
    text_input = link.wait_view("text_input")
    check(text_input["view"]["text"] == "fox" and text_input["view"]["max"] == 31, "text input default and limit")
    link.gui(text_input, "text", v='Juan "J" \\ ünï')
    box = link.wait_view("text_box")
    check(box["view"]["text"] == 'You entered:\nJuan "J" \\ ünï', "text round trip")
    link.gui(box, "back")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=index["Text input"])
    text_input = link.wait_view("text_input")
    link.gui(text_input, "text", v="x" * 100)
    box = link.wait_view("text_box")
    check(box["view"]["text"] == "You entered:\n" + "x" * 31, "over-long text is cut to the buffer")
    link.gui(box, "back")
    menu = link.wait_view("submenu")

    link.gui(menu, "select", i=index["Variable list"])
    var_list = link.wait_view("var_list")
    level = var_list["view"]["items"][0]
    check((level["l"], level["v"], level["n"], level["c"]) == ("Level", "Medium", 3, 1), "list row")
    check(var_list["view"]["items"][1]["n"] == 1, "read-only row")
    check(level.get("vals") == ["Low", "Medium", "High"], "a row names all its values")
    check("vals" not in var_list["view"]["items"][1], "a read-only row has no value list")
    link.gui(var_list, "change", i=0, c=2)
    changed = link.wait_event("gui.view", lambda e: e["view"] and e["view"]["type"] == "var_list" and e["view"]["items"][0]["c"] == 2)
    check(changed["view"]["items"][0]["v"] == "High", "list value changes")
    # Every input is acknowledged by a view that carries its number, also when
    # nothing on screen changes.
    same = link.gui(var_list, "change", i=0, c=2)
    acked = link.wait_event("gui.view", lambda e: e.get("in", 0) >= same["seq"], timeout=2)
    check(acked["view"]["items"][0]["c"] == 2 and acked["vid"] == var_list["vid"], "an input that changes nothing is acknowledged")
    ignored = link.gui(var_list, "change", i=0, c=7)
    link.gui(var_list, "change", i=9, c=0)
    check(link.request("sys.ping").get("ok") is True, "out-of-range list input is ignored")
    check(link.wait_event("gui.view", lambda e: e.get("in", 0) >= ignored["seq"], timeout=2) is not None, "ignored input is acknowledged too")
    link.gui(var_list, "back")
    menu = link.wait_view("submenu")

    link.gui(menu, "select", i=index["Loading"])
    loading = link.wait_view("loading")
    # gui.sync sends the current view again, with the same vid.
    check(link.request("gui.sync").get("ok") is True, "gui.sync")
    again = link.wait_view("loading")
    check(again["vid"] == loading["vid"], "gui.sync repeats the current view")
    check(link.request("app.start", app="nfc").get("err") == "busy", "second app is refused")
    link.gui(loading, "back")
    menu = link.wait_view("submenu")
    back = link.gui(menu, "back")
    closed = link.wait_view(None)
    check(closed.get("in", 0) >= back["seq"], "the empty view acknowledges the input that closed the app")
    state = link.wait_event("app.state", lambda e: e["app"] == "view_gallery" and e["running"] is False)
    check(state is not None, "view_gallery reported closed")
    nobody = link.request("gui.event", vid=closed["vid"], t="back")
    check(nobody.get("ok") is False and nobody.get("err") == "no app", "input with no app open is refused")


def test_subghz(link: Link):
    print("subghz")
    start(link, "subghz")
    menu = link.wait_view("submenu")
    items = labels(menu)
    index = {item["l"]: item["i"] for item in menu["view"]["items"]}
    print("   menu:", items)
    rssi_label = next(label for label in items if "RSSI" in label or "meter" in label.lower())
    link.gui(menu, "select", i=index[rssi_label])
    meter = link.wait_view("var_list")
    rows = {row["l"]: row for row in meter["view"]["items"]}
    print("   meter rows:", {label: row["v"] for label, row in rows.items()})
    check(rows["Frequency"].get("vals") == ["315.00 MHz", "433.92 MHz", "868.35 MHz", "915.00 MHz"], "frequency row names its values")
    # A reading that has not changed is not sent again.
    readings = []
    deadline = time.time() + 3
    while time.time() < deadline:
        try:
            event = link.wait_event("gui.view", lambda e: e["view"] and e["view"]["type"] == "var_list", timeout=1)
        except TimeoutError:
            continue
        readings.append(json.dumps([event.get("in"), event["view"]]))
    check(len(readings) >= 2, "the meter keeps reading")
    check(all(a != b for a, b in zip(readings, readings[1:])), "no view is sent twice in a row")
    # The simulated radio bursts to about -48 dBm for 0.6 s in every 4 s.
    seen = set()
    deadline = time.time() + 6
    while time.time() < deadline and len(seen) < 2:
        event = link.wait_event("gui.view", lambda e: e["view"] and e["view"]["type"] == "var_list", timeout=3)
        text = " ".join(row["v"] for row in event["view"]["items"])
        if "-4" in text:
            seen.add("burst")
        if "-9" in text:
            seen.add("floor")
        check(event["vid"] == meter["vid"], "meter updates keep the vid") if len(seen) == 2 else None
    check(seen == {"burst", "floor"}, "RSSI meter follows the radio")
    frequency_row = next(i for i, row in enumerate(meter["view"]["items"]) if row["n"] > 1)
    link.gui(meter, "change", i=frequency_row, c=3)
    link.wait_event("gui.view", lambda e: e["view"] and e["view"]["type"] == "var_list" and e["view"]["items"][frequency_row]["c"] == 3)
    link.gui(meter, "back")
    menu = link.wait_view("submenu")
    status_label = next(label for label in items if "status" in label.lower() or "radio" in label.lower())
    link.gui(menu, "select", i=index[status_label])
    status = link.wait_event("gui.view", lambda e: e["view"] and e["view"]["type"] in ("text_box", "dialog"))
    print("   radio status:", status["view"]["text"].replace("\n", " | "))
    check("0x14" in status["view"]["text"] or "14" in status["view"]["text"], "both radios answer the probe")
    link.gui(status, "back")
    menu = link.wait_view("submenu")

    # Read: the simulated remote sends the Princeton key 95D5D4 at 433.92 MHz.
    link.gui(menu, "select", i=index["Read"])
    reader = link.wait_view("var_list")
    check(reader["view"]["items"][1]["v"] == "Listening", "Read is listening")
    # The app kept the frequency chosen in the meter (915 MHz), where nothing is sent.
    check(reader["view"]["items"][0]["v"] == "915.00 MHz", "frequency carried over")
    try:
        link.wait_event("notify", timeout=1.5)
        check(False, "nothing decoded from noise")
    except TimeoutError:
        check(True, "nothing decoded from noise")
    link.gui(reader, "change", i=0, c=1)
    check(link.wait_event("notify", timeout=6)["seq"] == "success", "notify on a key")
    info = link.wait_view("dialog")
    print("   key:", info["view"]["header"], "|", info["view"]["text"].replace("\n", " | "))
    check(info["view"]["header"] == "Princeton 24 bit", "key protocol and length")
    check("Key 95D5D4" in info["view"]["text"] and "TE 400 us" in info["view"]["text"], "key value and timing")
    check("433.92 MHz" in info["view"]["text"], "key frequency")
    check(info["view"].get("center") == "Save" and info["view"].get("right") == "Send", "buttons for a new key")

    # Save it under a name with characters a file name cannot have.
    link.gui(info, "button", b="center")
    name = link.wait_view("text_input")
    check(name["view"]["text"] == "Princeton_95D5D4", "suggested name")
    link.gui(name, "text", v="Garage/door")
    saved = link.wait_view("popup")
    check(saved["view"]["icon"] == "ok" and saved["view"]["text"] == "Saved", "key saved")
    menu = link.wait_view("submenu", timeout=4)
    path = os.path.join(SD_DIR, "subghz", "Garage_door.sub")
    content = open(path).read() if os.path.exists(path) else ""
    check(content == "Filetype: Flipper SubGhz Key File\nVersion: 1\nFrequency: 433920000\n"
          "Preset: FuriHalSubGhzPresetOok650Async\nProtocol: Princeton\nBit: 24\n"
          "Key: 00 00 00 00 00 95 D5 D4\nTE: 400\n", "the .sub file is in Flipper's format")

    # Saved: files from elsewhere show up too; one this firmware cannot send is refused.
    with open(os.path.join(SD_DIR, "subghz", "Raw_capture.sub"), "w") as raw:
        raw.write("Filetype: Flipper SubGhz RAW File\nVersion: 1\nFrequency: 433920000\n"
                  "Preset: FuriHalSubGhzPresetOok650Async\nProtocol: RAW\nRAW_Data: 400 -1200 1200 -400\n")
    with open(os.path.join(SD_DIR, "subghz", "Out_of_band.sub"), "w") as other:
        other.write(content.replace("433920000", "390000000"))
    link.gui(menu, "select", i=index["Saved"])
    listing = link.wait_view("submenu", header="Saved")
    check(labels(listing) == ["Garage_door", "Out_of_band", "Raw_capture"], "saved keys listed in order")
    link.gui(listing, "select", i=2)
    refused = link.wait_view("popup")
    check(refused["view"]["icon"] == "error", "a raw file is refused")
    link.gui(refused, "ok")
    listing = link.wait_view("submenu", header="Saved")
    link.gui(listing, "select", i=1)
    info = link.wait_view("dialog")
    check("390.00 MHz" in info["view"]["text"], "key from another band opens")
    link.gui(info, "button", b="right")
    refused = link.wait_view("popup")
    check(refused["view"]["icon"] == "error" and "not allowed" in refused["view"]["text"], "no sending outside the open bands")
    link.gui(refused, "ok")
    info = link.wait_view("dialog")
    link.gui(info, "back")
    listing = link.wait_view("submenu", header="Saved")

    # Send the saved key: the simulated radio logs what it was given.
    link.gui(listing, "select", i=0)
    info = link.wait_view("dialog")
    check("File Garage_door" in info["view"]["text"], "saved key opens")
    check(info["view"].get("left") == "Delete" and info["view"].get("center") is None, "buttons for a saved key")
    link.gui(info, "button", b="right")
    link.wait_view("loading")
    sent = link.wait_view("popup", timeout=6)
    check(sent["view"]["text"] == "Sent", "key sent")
    info = link.wait_view("dialog", timeout=4)
    check(log_has("TX 433920000 Hz: Princeton key=95D5D4 bits=24 te=400 x10"), "the radio was given the same key")

    # Delete it, with a confirmation that can be cancelled.
    link.gui(info, "button", b="left")
    confirm = link.wait_view("dialog", header="Delete key?")
    link.gui(confirm, "button", b="left")
    info = link.wait_view("dialog", header="Princeton 24 bit")
    link.gui(info, "button", b="left")
    confirm = link.wait_view("dialog", header="Delete key?")
    link.gui(confirm, "button", b="right")
    check(link.wait_view("popup")["view"]["text"] == "Deleted", "key deleted")
    listing = link.wait_view("submenu", header="Saved", timeout=4)
    check(labels(listing) == ["Out_of_band", "Raw_capture"] and not os.path.exists(path), "the file is gone")

    # app.exit closes the app from any depth.
    check(link.request("app.exit").get("ok") is True, "app.exit")
    expect_closed(link, "subghz")


def test_nfc(link: Link):
    print("nfc")
    start(link, "nfc")
    menu = link.wait_view("submenu")
    index = {item["l"]: item["i"] for item in menu["view"]["items"]}
    print("   menu:", list(index))
    read_label = next(label for label in index if "read" in label.lower() and "info" not in label.lower())
    link.gui(menu, "select", i=index[read_label])
    notify = link.wait_event("notify", timeout=6)
    check(notify["seq"] == "success", "notify on a card")
    result = link.wait_event("gui.view", lambda e: e["view"] and "04 A2 5B 1C 7F 61 80" in json.dumps(e["view"]))
    print("   card:", result["view"].get("text", "").replace("\n", " | "))
    check(result["view"]["type"] in ("dialog", "text_box"), "card shown")
    link.gui(result, "back")
    link.wait_event("gui.view", lambda e: e["view"] is not None)
    check(link.request("app.exit").get("ok") is True, "app.exit")
    expect_closed(link, "nfc")


def test_infrared(link: Link):
    print("infrared")
    start(link, "infrared")
    menu = link.wait_view("submenu")
    check(labels(menu) == ["Learn new remote", "Saved remotes"], "infrared menu")
    link.gui(menu, "select", i=1)
    empty = link.wait_view("dialog", header="Saved remotes")
    link.gui(empty, "button", b="center")
    menu = link.wait_view("submenu", header="Infrared")

    # Learn: the simulated remote's first button is NEC address 04 command 08.
    link.gui(menu, "select", i=0)
    link.wait_view("loading")
    check(link.wait_event("notify", timeout=5)["seq"] == "success", "notify on a signal")
    learned = link.wait_view("dialog")
    print("   learned:", learned["view"]["header"], "|", learned["view"]["text"].replace("\n", " | "))
    check(learned["view"]["header"] == "NEC" and learned["view"]["text"] == "Address 04\nCommand 08", "NEC decoded")
    link.gui(learned, "button", b="center")
    check(log_has("TX NEC address=04 command=08"), "Send replays the learned signal")
    link.gui(learned, "button", b="right")
    button = link.wait_view("text_input", header="Name the button")
    check(button["view"]["text"] == "Power", "suggested button name")
    link.gui(button, "text", v="Power")
    remote = link.wait_view("text_input", header="Name the remote")
    link.gui(remote, "text", v="TV")
    buttons = link.wait_view("submenu", header="TV")
    check(labels(buttons) == ["Power", "+ Learn a button", "Delete remote"], "the new remote opens")

    # A second button: a signal of no known protocol is kept raw.
    link.gui(buttons, "select", i=next(item["i"] for item in buttons["view"]["items"] if item["l"].startswith("+")))
    link.wait_view("loading")
    learned = link.wait_view("dialog", timeout=5)
    check(learned["view"]["header"] == "Unknown signal" and "13 samples" in learned["view"]["text"], "unknown signal kept raw")
    link.gui(learned, "button", b="right")
    button = link.wait_view("text_input", header="Name the button")
    link.gui(button, "text", v="Odd one")
    buttons = link.wait_view("submenu", header="TV")
    check(labels(buttons) == ["Power", "Odd one", "+ Learn a button", "Delete remote"], "button added to the same remote")
    path = os.path.join(SD_DIR, "infrared", "TV.ir")
    content = open(path).read() if os.path.exists(path) else ""
    check(content == "Filetype: IR signals file\nVersion: 1\n#\nname: Power\ntype: parsed\nprotocol: NEC\n"
          "address: 04 00 00 00\ncommand: 08 00 00 00\n#\nname: Odd one\ntype: raw\nfrequency: 38000\n"
          "duty_cycle: 0.330000\ndata: 2400 600 1200 600 600 600 1200 600 600 600 600 600 1200\n",
          "the .ir file is in Flipper's format")

    # Pressing a button sends it; one of a protocol not handled yet says so.
    link.gui(buttons, "select", i=1)
    check(log_has("TX raw 13 timings at 38000 Hz"), "raw button sent")
    with open(path, "a") as remote_file:
        remote_file.write("#\nname: Vol_up\ntype: parsed\nprotocol: SIRC\naddress: 01 00 00 00\ncommand: 12 00 00 00\n")
    link.gui(buttons, "back")
    menu = link.wait_view("submenu", header="Infrared")
    link.gui(menu, "select", i=1)
    remotes = link.wait_view("submenu", header="Saved remotes")
    check(labels(remotes) == ["TV"], "remote listed")
    link.gui(remotes, "select", i=0)
    buttons = link.wait_view("submenu", header="TV")
    check(labels(buttons)[:3] == ["Power", "Odd one", "Vol_up"], "buttons from the file")
    link.gui(buttons, "select", i=0)
    check(log_has("TX NEC address=04 command=08"), "parsed button sent")
    link.gui(buttons, "select", i=2)
    refused = link.wait_view("popup")
    check(refused["view"]["icon"] == "error", "unsupported protocol is reported")
    link.gui(refused, "ok")
    buttons = link.wait_view("submenu", header="TV")

    link.gui(buttons, "select", i=next(item["i"] for item in buttons["view"]["items"] if item["l"] == "Delete remote"))
    confirm = link.wait_view("dialog", header="Delete remote?")
    link.gui(confirm, "button", b="right")
    check(link.wait_view("popup")["view"]["text"] == "Deleted" and not os.path.exists(path), "remote deleted")
    link.wait_view("submenu", header="Infrared", timeout=4)
    link.request("app.exit")
    expect_closed(link, "infrared")


def test_lfrfid(link: Link):
    print("lfrfid")
    start(link, "lfrfid")
    menu = link.wait_view("submenu")
    check(labels(menu) == ["Read", "Saved"], "rfid menu")
    link.gui(menu, "select", i=0)
    link.wait_view("loading")
    check(link.wait_event("notify", timeout=5)["seq"] == "success", "notify on a tag")
    info = link.wait_view("dialog")
    print("   tag:", info["view"]["header"], "|", info["view"]["text"].replace("\n", " | "))
    check(info["view"]["header"] == "EM4100" and "ID 01 23 45 67 89" in info["view"]["text"], "tag read")
    check("Card 0591751049" in info["view"]["text"], "printed card number")
    link.gui(info, "button", b="center")
    name = link.wait_view("text_input")
    check(name["view"]["text"] == "Tag_0123456789", "suggested tag name")
    link.gui(name, "text", v="Office")
    check(link.wait_view("popup")["view"]["text"] == "Saved", "tag saved")
    menu = link.wait_view("submenu", timeout=4)
    path = os.path.join(SD_DIR, "lfrfid", "Office.rfid")
    content = open(path).read() if os.path.exists(path) else ""
    check(content == "Filetype: Flipper RFID key\nVersion: 1\nKey type: EM4100\nData: 01 23 45 67 89\n",
          "the .rfid file is in Flipper's format")
    # The same name again is refused instead of overwriting.
    link.gui(menu, "select", i=0)
    info = link.wait_view("dialog", timeout=5)
    link.gui(info, "button", b="center")
    name = link.wait_view("text_input")
    link.gui(name, "text", v="Office")
    refused = link.wait_view("popup")
    check(refused["view"]["icon"] == "error" and "exists" in refused["view"]["text"], "no overwriting")
    link.gui(refused, "ok")
    info = link.wait_view("dialog")
    link.gui(info, "back")
    menu = link.wait_view("submenu")

    link.gui(menu, "select", i=1)
    listing = link.wait_view("submenu", header="Saved")
    check(labels(listing) == ["Office"], "saved tag listed")
    link.gui(listing, "select", i=0)
    info = link.wait_view("dialog")
    check("File Office" in info["view"]["text"] and info["view"].get("left") == "Delete", "saved tag opens")
    link.gui(info, "button", b="left")
    confirm = link.wait_view("dialog", header="Delete tag?")
    link.gui(confirm, "button", b="right")
    check(link.wait_view("popup")["view"]["text"] == "Deleted" and not os.path.exists(path), "tag deleted")
    empty = link.wait_view("dialog", header="Saved", timeout=4)
    link.gui(empty, "button", b="center")
    menu = link.wait_view("submenu")

    # Write a tag saved by a Flipper to the simulated T5577 (LFRFIDWorker,
    # t5577_write), then read the tag: it answers with the new number.
    gate = os.path.join(SD_DIR, "lfrfid", "Gate.rfid")
    with open(gate, "w") as file:
        file.write("Filetype: Flipper RFID key\nVersion: 1\nKey type: EM4100\nData: 0A 0B 0C 0D 0E\n")
    link.gui(menu, "select", i=1)
    listing = link.wait_view("submenu", header="Saved")
    link.gui(listing, "select", i=0)
    info = link.wait_view("dialog")
    check(info["view"].get("right") == "Write", "saved tag can be written")
    link.gui(info, "button", b="right")
    link.wait_view("loading")
    written = link.wait_view("popup", timeout=10)
    check(written["view"]["text"] == "Written", "T5577 written and verified")
    link.wait_event("notify", timeout=2)
    info = link.wait_view("dialog", timeout=4)
    link.gui(info, "back")
    listing = link.wait_view("submenu", header="Saved")
    link.gui(listing, "back")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=0)
    link.wait_view("loading")
    check(link.wait_event("notify", timeout=5)["seq"] == "success", "notify on the written tag")
    log = open(LOG_PATH, errors="replace").read()
    check("T5577 block 0 = 00148040" in log, "T5577 configured as an EM4100")
    info = link.wait_view("dialog")
    check("ID 0A 0B 0C 0D 0E" in info["view"]["text"], "the tag reads back as written")
    link.gui(info, "back")
    link.wait_view("submenu")
    os.remove(gate)
    link.request("app.exit")
    expect_closed(link, "lfrfid")


def test_ieee802154(link: Link):
    print("zigbee / thread")
    start(link, "ieee802154")
    menu = link.wait_view("submenu")
    check(labels(menu) == ["Scan networks", "Channel energy", "Radio firmware"], "802.15.4 menu")
    link.gui(menu, "select", i=0)
    link.wait_view("loading")
    result = link.wait_view("text_box", timeout=8)
    print("   networks:", result["view"]["text"].strip().replace("\n\n", " ; ").replace("\n", " | "))
    text = result["view"]["text"]
    check("Zigbee  PAN 1A62  channel 15" in text and "-52 dBm  from 0000" in text, "Zigbee network listed")
    check("Thread  PAN FACE  channel 25" in text and "open to join" in text, "Thread network listed")
    link.gui(result, "back")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=1)
    result = link.wait_view("text_box", timeout=8)
    rows = result["view"]["text"].strip().split("\n")
    check(len(rows) == 16 and rows[0].startswith("11") and rows[15].startswith("26"), "sixteen channels measured")
    check(rows[4].count("#") > rows[0].count("#"), "a busy channel has a longer bar")
    link.gui(result, "back")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=2)
    radio = link.wait_view("dialog", timeout=5)
    check("fox-h2 0.1.0" in radio["view"]["text"], "radio version shown")
    link.gui(radio, "button", b="center")
    bridge = link.wait_view("dialog", header="No bridge")
    link.gui(bridge, "button", b="center")
    link.wait_view("submenu")
    link.request("app.exit")
    expect_closed(link, "ieee802154")


def test_small_apps(link: Link):
    print("ibutton, files, about")
    start(link, "ibutton")
    menu = link.wait_view("submenu")
    link.gui(menu, "select", i=menu["view"]["items"][0]["i"])
    link.wait_view("loading")
    result = link.wait_view("dialog", timeout=8)
    # The serial is shown most significant byte first, as printed on a key.
    check("EF BE AD DE" in result["view"]["text"] and result["view"]["header"] == "DS1990A", "iButton key read")
    view = result["view"]
    check((view.get("left"), view.get("center"), view.get("right")) == ("Emulate", "Save", "Write"), "iButton key actions")

    def dialog_with(text):
        return lambda e: e["view"] is not None and e["view"]["type"] == "dialog" and text in e["view"]["text"]

    # Save: Flipper's .ibtn format
    link.gui(result, "button", b="center")
    result = link.wait_event("gui.view", dialog_with("Saved as Key_0000EFBEADDE"))
    path = os.path.join(SD_DIR, "ibutton", "Key_0000EFBEADDE.ibtn")
    content = open(path).read() if os.path.exists(path) else ""
    check(content == "Filetype: Flipper iButton key\nVersion: 2\nProtocol: DS1990\nRom Data: 01 DE AD BE EF 00 00 29\n",
          "the .ibtn file is in Flipper's format")
    # Write: RW1990 procedure against the simulated blank (iButtonWorker)
    link.gui(result, "button", b="right")
    link.wait_view("loading")
    result = link.wait_event("gui.view", dialog_with("Written to the blank"), timeout=15)
    log = open(LOG_PATH, errors="replace").read()
    check("RW1990 written: 01 DE AD BE EF 00 00 29" in log, "the blank took the ROM")
    # Emulate: the slave waits for a reader until Back
    link.gui(result, "button", b="left")
    emulating = link.wait_event(
        "gui.view", lambda e: e["view"] is not None and e["view"]["type"] == "loading" and "Emulating" in e["view"]["text"])
    check("Emulating" in emulating["view"]["text"], "iButton emulation runs")
    link.gui(emulating, "back")
    link.wait_view("dialog")
    os.remove(path)
    link.request("app.exit")
    expect_closed(link, "ibutton")

    start(link, "archive")
    listing = link.wait_view("submenu")
    names = labels(listing)
    print("   files:", names)
    check(any("readme.txt" in name for name in names) and any("subghz" in name for name in names), "Files lists the card")
    check(not any(name.startswith(".") for name in names), "Files hides . and ..")
    folder = next(item for item in listing["view"]["items"] if "subghz" in item["l"])
    link.gui(listing, "select", i=folder["i"])
    inside = link.wait_event("gui.view", lambda e: e["view"] is not None)
    link.gui(inside, "back")
    link.wait_event("gui.view", lambda e: e["view"] is not None)
    link.request("app.exit")
    expect_closed(link, "archive")

    start(link, "about")
    about = link.wait_view("text_box")
    check("0.1.0" in about["view"]["text"], "About shows the firmware version")
    link.gui(about, "back")
    expect_closed(link, "about")


def test_bt_hid(link: Link):
    print("bluetooth keyboard")
    # Before any app uses HID: the phone is linked, so nothing is advertised.
    check(log_has("BLE advertising off"), "no advertising while the phone is linked")
    start(link, "bt_hid")
    link.wait_view("submenu")
    check(log_has('BLE HID started as "Fox One"'), "HID services added")
    # Only the keyboard is advertised: the phone is already linked.
    check(log_has("BLE advertisement 02 01 06 03 03 12 18 03 19 C1 03"), "advertised as a keyboard")
    check(log_has("BLE HID status: advertising"), "status advertising")
    # The simulated computer links half a second later.
    connected = link.wait_view("submenu", header="Connected", timeout=4)
    check(log_count("BLE HID host connected (simulated), paired", 1), "the HID host linked")
    check(log_count("BLE advertising off", 2), "advertising stops with both links up")
    check(link.request("sys.ping").get("ok") is True, "the phone link still answers")
    items = {item["l"]: item["i"] for item in connected["view"]["items"]}

    link.gui(connected, "select", i=items['Type "Hi"'])
    # Shift+H, H released (Shift with it), I, then all released.
    check(log_has("BLE HID keyboard 02 00 0B 00 00 00 00 00"), "Shift+H reported")
    check(log_has("BLE HID keyboard 00 00 0C 00 00 00 00 00"), "I reported")
    check(log_has("BLE HID keyboard 00 00 00 00 00 00 00 00"), "keys released")
    link.gui(connected, "select", i=items["Play/Pause"])
    check(log_has("BLE HID consumer CD 00 00 00"), "Play/Pause reported")
    check(log_has("BLE HID consumer 00 00 00 00"), "Play/Pause released")
    link.gui(connected, "select", i=items["Move and click"])
    check(log_has("BLE HID mouse 00 0A FB 00"), "mouse movement reported once")
    check(log_has("BLE HID mouse 01 00 00 00"), "left button reported without the movement again")
    check(log_has("BLE HID mouse 00 00 00 FF"), "scroll reported")

    # Remove pairing, as Flipper's apps do it: the host goes, then pairs again.
    link.gui(connected, "select", i=items["Forget computers"])
    check(log_has("BLE HID host disconnected (bt_disconnect)"), "bt_disconnect drops the HID host")
    check(log_has("forgot 1 HID host bond(s), kept the phone's"), "HID host bond forgotten")
    link.wait_view("submenu", header="Waiting for a computer")
    link.wait_view("submenu", header="Connected", timeout=4)
    check(log_count("BLE HID host connected (simulated), paired", 2), "the HID host paired again")
    check(link.request("sys.ping").get("ok") is True, "the phone link survived bt_disconnect")

    link.request("app.exit")
    expect_closed(link, "bt_hid")
    check(log_has("BLE HID stopped: services removed"), "HID services removed on exit")
    check(log_has("BLE HID status: off"), "status off")
    check(not log_has("BtSrv: Phone gone"), "the phone was never dropped")
    check(link.request("sys.ping").get("ok") is True, "the phone link is still up after the app")


def test_reconnect(port: int, link: Link) -> Link:
    print("reconnect")
    start(link, "view_gallery")
    first = link.wait_view("submenu")
    link.close()
    time.sleep(0.3)
    link = Link(port)
    # A phone that links while an app runs asks for the screen with gui.sync.
    check(link.request("gui.sync").get("ok") is True, "gui.sync after reconnect")
    again = link.wait_view("submenu")
    check(again["vid"] == first["vid"] and again["app"] == "view_gallery", "the running app is still on screen")
    link.request("app.exit")
    expect_closed(link, "view_gallery")
    # An app left with no phone is closed after a while (3 s in the host build,
    # 5 min on the board), so its radio does not run for nobody.
    start(link, "view_gallery")
    link.wait_view("submenu")
    link.close()
    time.sleep(5.5)
    link = Link(port)
    check(link.request("gui.sync").get("ok") is True, "gui.sync after a long absence")
    check(link.wait_view(None)["view"] is None, "the app was closed while no phone was linked")
    check(log_has("No phone for 3 s: closing"), "the log says why")
    # Start and stop quickly a few times: nothing may leak or deadlock.
    for _ in range(15):
        start(link, "about")
        link.request("app.exit")
        expect_closed(link, "about")
    return link


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    env = dict(os.environ, FOX_HOST_PORT=str(port), ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="halt_on_error=1")
    global SD_DIR, LOG_PATH
    build_dir = os.path.dirname(os.path.abspath(sys.argv[1]))
    log_path = LOG_PATH = os.path.join(build_dir, "host_test.log")
    # Start from a known card: the folders the Makefile makes, and nothing saved.
    SD_DIR = os.path.join(build_dir, "ext")
    for folder in ("subghz", "nfc", "infrared", "lfrfid", "ibutton"):
        if os.path.isdir(os.path.join(SD_DIR, folder)):
            for name in os.listdir(os.path.join(SD_DIR, folder)):
                os.remove(os.path.join(SD_DIR, folder, name))
    for folder in ("infrared", "lfrfid", "ibutton"):
        if os.path.isdir(os.path.join(SD_DIR, folder)):
            os.rmdir(os.path.join(SD_DIR, folder))
    with open(log_path, "w") as log:
        firmware = subprocess.Popen([sys.argv[1]], env=env, stdout=log, stderr=subprocess.STDOUT, bufsize=0)
        error = None
        try:
            link = Link(port)
            link.wait_ready()
            test_system(link)
            test_framing(link)
            test_storage(link)
            test_gallery(link)
            test_subghz(link)
            test_nfc(link)
            test_infrared(link)
            test_lfrfid(link)
            test_ieee802154(link)
            test_small_apps(link)
            test_bt_hid(link)
            link = test_reconnect(port, link)
            check(link.request("sys.ping").get("ok") is True, "still answering at the end")
            link.close()
        except Exception as caught:  # report it with the firmware log, then fail
            error = caught
            trace = traceback.format_exc()
        time.sleep(0.2)
        crashed = firmware.poll() is not None
        firmware.terminate()
        try:
            firmware.wait(timeout=5)
        except subprocess.TimeoutExpired:
            firmware.kill()

    if error is not None:
        failures.append(f"{type(error).__name__}: {error}")
        print(trace)
    if crashed:
        failures.append("the firmware process exited during the test")
    print(f"\n{checks} checks, {len(failures)} failure(s)")
    if failures:
        for failure in failures:
            print("  -", failure)
        print(f"\nfirmware log ({log_path}), last lines:")
        with open(log_path) as log:
            print("".join(log.readlines()[-40:]))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
