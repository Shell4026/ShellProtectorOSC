"""Windows loopback smoke test. Run with the path to the built exe as argument."""
import hashlib
import hmac
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

HOST = "127.0.0.1"
PASSWORD = "query-test"
SALT = "1234567890abcdef" * 2
KEY = hashlib.pbkdf2_hmac("sha256", PASSWORD.encode(), SALT.encode(), 600000)
PREFIX = "/avatar/parameters/"
SALT_NAME = "SP_SALT_" + SALT


def name(param):
    return hmac.new(KEY[16:], param.encode(), "sha256").hexdigest()[:16]


mux = [name(p) for p in ["encrypt_lock", "pkey", *("encrypt_switch" + str(i) for i in range(4))]]
direct = [name("saved_key" + str(i)) for i in range(16)]
snapshot = ("one", [SALT_NAME, *mux])


class Query(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        current, names = snapshot
        change = {"VALUE": [current]}
        if current == "offline":
            self.send_error(503)
            return
        payload = {
            "/?HOST_INFO": {"NAME": "VRChat-Client-mock", "OSC_PORT": udp.getsockname()[1]},
            "/avatar": {"CONTENTS": {"change": change, "parameters": {
                "CONTENTS": {n: {"FULL_PATH": PREFIX + n} for n in names}
            }}},
            "/avatar/change": change,
        }[self.path]
        data = json.dumps(payload).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def advertise():
    # Reply only to local one-shot PTR queries, without publishing a service on the LAN.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind(("", 5353))
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                        socket.inet_aton("224.0.0.251") + socket.inet_aton(HOST))
        service = b"\x08_oscjson\x04_tcp\x05local\0"
        instance = b"\x12VRChat-Client-mock" + service
        srv = struct.pack("!HHH", 0, 0, server.server_port) + b"\x09localhost\x05local\0"
        response = (struct.pack("!6H", 0, 0x8400, 0, 1, 0, 0) + instance +
                    struct.pack("!HHIH", 33, 1, 30, len(srv)) + srv)
        while True:
            data, addr = sock.recvfrom(16384)
            if addr[0] == HOST and addr[1] != 5353 and service in data:
                sock.sendto(response, addr)


def collect(seconds):
    end = time.monotonic() + seconds
    messages = []
    while time.monotonic() < end:
        assert proc.poll() is None, proc.returncode
        try:
            data = udp.recv(4096)
        except socket.timeout:
            continue
        address = data.split(b"\0", 1)[0].decode()
        assert address.startswith(PREFIX)
        messages.append(address[len(PREFIX):])
    return messages


def check(label, expected, seconds):
    received = set(collect(seconds))
    assert received == set(expected), (label, "unexpected", received - set(expected), "missing", set(expected) - received)
    print(label, "OK", flush=True)


def switch(label, names):
    global snapshot
    snapshot = label, names
    collect(1.1)


with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp, tempfile.TemporaryDirectory() as tmp:
    udp.bind((HOST, 0))
    udp.settimeout(0.05)
    server = ThreadingHTTPServer((HOST, 0), Query)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    exe = Path(sys.argv[1]).resolve()
    binary = shutil.copy(exe, tmp)
    for lib in exe.parent.glob("*.dll"):
        shutil.copy(lib, tmp)
    settings = f"{PASSWORD}\n3\n{udp.getsockname()[1]}\n1\n50\n1\n{HOST}"
    if "--all" in sys.argv:
        settings += "\n1\n0"
    elif "--discovery" in sys.argv:
        threading.Thread(target=advertise, daemon=True).start()
    else:
        settings += f"\n0\n{server.server_port}"
    Path(tmp, "save.sav").write_text(settings)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    proc = subprocess.Popen([binary], cwd=tmp, startupinfo=startup)
    try:
        if "--all" in sys.argv:
            deadline = time.monotonic() + 60
            sent = set()
            while time.monotonic() < deadline and "pkey" not in sent:
                sent.update(collect(0.5))
            assert {"encrypt_lock", "encrypt_switch3", "pkey"} <= sent
            print("compatibility mode OK")
            sys.exit(0)
        check("speed 1", mux, 4)
        switch("two", [SALT_NAME, *direct])
        check("speed 2/4", direct, 4)
        switch("plain", ["Mood", "pkey0"])
        check("unprotected", [], 1)
        switch("wrong", [SALT_NAME, "unknown"])
        check("mismatched names", [], 1)
        switch("ambiguous", [SALT_NAME, "SP_SALT_" + "b" * 32, *mux])
        check("multiple salts", [], 1)
        switch("legacy-direct", ["pkey" + str(i) for i in range(4)])
        check("legacy direct", snapshot[1], 4)
        switch("legacy", ["encrypt_lock", "encrypt_switch0", "encrypt_switch1", "pkey"])
        check("legacy", snapshot[1], 2)
        switch("offline", [])
        check("disconnect", [], 1)
        switch("again", [SALT_NAME, *mux])
        check("reconnect", mux, 3)
    finally:
        proc.terminate()
        proc.wait()
        server.shutdown()
