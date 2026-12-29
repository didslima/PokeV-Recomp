#!/usr/bin/env python3
"""Unit and mock-server integration tests for runtime/ui/online_presence.cpp."""
import http.server
import json
import os
import shutil
import subprocess
import tempfile
import threading
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "runtime", "ui", "online_presence.cpp")
HDR = os.path.join(ROOT, "runtime", "ui")

HARNESS = r"""
#include "online_presence.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

std::string updater_find_curl() {
    const char *p = "/usr/bin/curl";
    return std::string(p);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *tmp = argv[1];

    // 1. Machine ID generation & persistence
    char id1[33] = {0}, id2[33] = {0};
    assert(online_presence_load_or_create_id(tmp, id1));
    assert(std::strlen(id1) == 32);
    assert(online_presence_load_or_create_id(tmp, id2));
    assert(std::strcmp(id1, id2) == 0);

    // 2. JSON stats parser
    OnlinePresenceSnapshot s{};
    assert(online_presence_parse_stats(R"({"total":200,"violet":120,"scarlet":80,"in_game":150,"in_launcher":50})", &s));
    assert(s.has_stats && s.total == 200 && s.violet == 120 && s.scarlet == 80 && s.in_game == 150 && s.in_launcher == 50);

    OnlinePresenceSnapshot bad{};
    assert(!online_presence_parse_stats("not json", &bad));
    assert(!bad.has_stats);
    assert(!online_presence_parse_stats(R"({"total":5})", &bad));

    // 3. Live heartbeat against local mock server
    online_presence_start(tmp, true);
    bool got = false;
    for (int i = 0; i < 40; i++) {
        online_presence_snapshot(&s);
        if (s.has_stats && s.total == 1 && s.violet == 1 && s.scarlet == 0) {
            got = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    assert(got && "expected initial violet launcher heartbeat");

    // 4. Switch to scarlet in-game -> still 1 total (same machine ID)
    online_presence_set_state("game", "scarlet");
    got = false;
    for (int i = 0; i < 40; i++) {
        online_presence_snapshot(&s);
        if (s.has_stats && s.total == 1 && s.violet == 0 && s.scarlet == 1 && s.in_game == 1) {
            got = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    assert(got && "expected scarlet game update with total == 1");

    // 5. Turn off -> clears stats immediately and sends /leave
    online_presence_set_enabled(false);
    online_presence_snapshot(&s);
    assert(!s.enabled && !s.has_stats);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    online_presence_stop();
    std::printf("OK %s\n", id1);
    return 0;
}
"""


class MockPresenceHandler(http.server.BaseHTTPRequestHandler):
    clients = {}
    left_ids = []

    def log_message(self, format, *args):
        pass

    def _send(self, obj, code=200):
        data = json.dumps(obj).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _summary(self):
        v = sum(1 for c in self.clients.values() if c["game"] == "violet")
        s = sum(1 for c in self.clients.values() if c["game"] == "scarlet")
        g = sum(1 for c in self.clients.values() if c["state"] == "game")
        l = sum(1 for c in self.clients.values() if c["state"] == "launcher")
        return {"total": v + s, "violet": v, "scarlet": s, "in_game": g, "in_launcher": l}

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(length).decode("utf-8"))
        if self.path == "/heartbeat":
            self.clients[body["id"]] = {"game": body["game"], "state": body["state"]}
            self._send(self._summary())
        elif self.path == "/leave":
            self.left_ids.append(body["id"])
            self.clients.pop(body["id"], None)
            self._send({"ok": True})
        else:
            self._send({"error": "not found"}, 404)


class TestOnlinePresence(unittest.TestCase):
    def test_client_and_mock_server(self):
        cxx = shutil.which("g++") or shutil.which("clang++")
        if not cxx:
            self.skipTest("no C++ compiler found")
        if not os.path.exists("/usr/bin/curl"):
            self.skipTest("/usr/bin/curl not found")

        MockPresenceHandler.clients = {}
        MockPresenceHandler.left_ids = []
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), MockPresenceHandler)
        port = server.server_address[1]
        t = threading.Thread(target=server.serve_forever, daemon=True)
        t.start()

        try:
            with tempfile.TemporaryDirectory() as tmp:
                harness_cpp = os.path.join(tmp, "harness.cpp")
                exe = os.path.join(tmp, "harness")
                with open(harness_cpp, "w", encoding="utf-8") as f:
                    f.write(HARNESS)
                subprocess.check_call([cxx, "-std=c++17", "-pthread", f"-I{HDR}", SRC, harness_cpp, "-o", exe])
                env = os.environ.copy()
                env["LARECOMP_PRESENCE_URL"] = f"http://127.0.0.1:{port}"
                out = subprocess.check_output([exe, tmp], env=env, text=True).strip()
                self.assertTrue(out.startswith("OK "), out)
                machine_id = out.split()[1]
                self.assertIn(machine_id, MockPresenceHandler.left_ids)
                self.assertEqual(MockPresenceHandler.clients, {})
        finally:
            server.shutdown()
            server.server_close()

    def test_worker_js_syntax(self):
        node = shutil.which("node")
        if not node:
            self.skipTest("node not found")
        worker = os.path.join(ROOT, "tools", "presence-worker", "worker.js")
        subprocess.check_call([node, "--input-type=module", "--check"], stdin=open(worker, "rb"))


if __name__ == "__main__":
    unittest.main()
