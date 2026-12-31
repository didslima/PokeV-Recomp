#!/usr/bin/env python3
"""The battle of the day: tools/presence-worker/battle.js (in Node, with a stand-in for the Durable Object's storage) and
runtime/ui/battle_poll.cpp's parser on what it answers."""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

JS = r"""
import assert from "node:assert";
import { writeFileSync } from "node:fs";
import { BattleRoom, PAIRS, dayOf } from "./battle.mjs";

class Storage {
  m = new Map();
  async get(k) { return structuredClone(this.m.get(k)); }
  async put(k, v) { for (const [a, b] of typeof k === "string" ? [[k, v]] : Object.entries(k)) this.m.set(a, structuredClone(b)); }
  async list({ prefix, end, limit }) {
    return new Map([...this.m].filter(([k]) => k.startsWith(prefix) && k < end).sort().slice(0, limit));
  }
  async delete(keys) { for (const k of keys) this.m.delete(k); }
}
const storage = new Storage();
const room = new BattleRoom({ storage });
const call = async (path, body, now, ip = "a") => {
  const r = await room.fetch(new Request("https://x" + path, {
    method: "POST", body: JSON.stringify(body), headers: { "cf-connecting-ip": ip } }), now);
  return { status: r.status, text: await r.text() };
};
const id = (n) => n.toString(16).padStart(32, "0");
const T = Date.UTC(2027, 0, 10, 12);
const day = dayOf(T);

// 00:00 Mountain is 07:00 UTC in winter, 06:00 UTC in summer
assert.equal(dayOf(Date.UTC(2027, 0, 10, 6, 59)), day - 1);
assert.equal(dayOf(Date.UTC(2027, 0, 10, 7)), day);
assert.equal(dayOf(Date.UTC(2027, 6, 10, 5, 59)) + 1, dayOf(Date.UTC(2027, 6, 10, 6)));
const left = async (now) => Number((await call("/battle/state", {}, now)).text.split("\n")[1].split("\t")[2]);
assert.equal(await left(Date.UTC(2027, 0, 10, 6, 59)), 60);
assert.equal(await left(Date.UTC(2027, 2, 14, 7)), 23 * 3600); // the clocks go forward that day
assert.equal(await left(Date.UTC(2027, 10, 7, 6)), 25 * 3600);
storage.m.clear();
room.swept = 0;
for (const [a, b] of PAIRS) assert(Buffer.byteLength(a) < 48 && Buffer.byteLength(b) < 48 && a !== b);

let r = await call("/battle/state", {}, T);
assert(!r.text.includes("mine"), "no counts before a vote");
r = await call("/battle/vote", { id: id(1), day, choice: 1 }, T);
assert(r.text.includes("mine\t1\t1\t0"));
r = await call("/battle/vote", { id: id(1), day, choice: 2 }, T);
assert(r.text.includes("mine\t1\t1\t0"), "one vote a day");
await call("/battle/vote", { id: id(2), day, choice: 2 }, T);
r = await call("/battle/vote", { id: id(3), day: day - 1, choice: 2 }, T);
assert(!r.text.includes("mine"), "a vote for another day isn't counted");
assert(!(await call("/battle/state", { id: id(3) }, T)).text.includes("mine"));
assert.equal((await call("/battle/vote", { id: "x", day, choice: 1 }, T)).status, 400);
assert.equal((await call("/battle/vote", { id: id(4), day, choice: 3 }, T)).status, 400);
for (let i = 10; i < 28; i++) await call("/battle/vote", { id: id(i), day, choice: 1 }, T);
assert.equal((await call("/battle/vote", { id: id(99), day, choice: 1 }, T)).status, 429);
assert.equal((await call("/battle/vote", { id: id(99), day, choice: 1 }, T, "b")).status, 200);

// the next day: yesterday in the history, its voters gone
r = await call("/battle/state", { id: id(1) }, T + 86400000);
assert(!r.text.includes("mine") && r.text.includes(`past\t${day}\t20\t1\t`));
assert(![...storage.m.keys()].some((k) => k.startsWith(`v:${day}:`)));
await call("/battle/vote", { id: id(1), day: day + 1, choice: 2 }, T + 86400000);
r = await call("/battle/state", { id: id(1) }, T + 86400000);
writeFileSync("answer.txt", r.text);
// only 3 days are kept
r = await call("/battle/state", {}, T + 5 * 86400000);
assert(!r.text.includes("past"));
assert.deepEqual([...storage.m.keys()].sort(), [`d:${day + 5}`, "used"]);
// no pair twice until all have come
storage.m.clear();
room.swept = 0;
const seen = [];
for (let i = 0; i <= PAIRS.length; i++) {
  seen.push((await call("/battle/state", {}, T + i * 86400000)).text.split("\n")[1].split("\t").slice(3).join("|"));
}
assert.equal(new Set(seen.slice(0, PAIRS.length)).size, PAIRS.length);
assert.notEqual(seen[PAIRS.length], seen[PAIRS.length - 1]);
console.log("PASS battle worker");
"""

CPP = r"""
#include "battle_poll.h"
#include <cassert>
#include <cstdio>
#include <cstring>
bool online_presence_post(const char *, const char *, char *, size_t) { return false; }
int main(int, char **argv) {
    static char text[4096];
    FILE *f = std::fopen(argv[1], "rb");
    size_t n = std::fread(text, 1, sizeof text - 1, f);
    text[n] = 0;
    std::fclose(f);
    BattleSnapshot s{};
    assert(battle_poll_parse(text, &s));
    assert(s.has_data && s.mine == 2 && s.today.votes_a == 0 && s.today.votes_b == 1 && s.seconds_left > 0);
    assert(s.n_past == 1 && s.past[0].day == s.today.day - 1 && s.past[0].votes_a == 20 && s.past[0].votes_b == 1);
    assert(s.today.name_a[0] && s.past[0].name_b[0]);
    assert(!battle_poll_parse("", &s));
    assert(!battle_poll_parse("{\"error\":\"not found\"}", &s));
    assert(!battle_poll_parse("pokev-battle\t1\ntoday\tx\t1\ta\tb\n", &s));
    std::puts("PASS battle parser");
}
"""

STUBS = r"""
#include "online_presence.h"
extern "C" bool online_presence_post(const char *, const char *, char *, size_t) { return false; }
extern "C" bool online_presence_available(void) { return false; }
extern "C" bool online_presence_load_or_create_id(const char *, char out[33]) { out[0] = 0; return true; }
"""


def main():
    cxx = os.environ.get("CXX") or shutil.which("g++") or shutil.which("clang++")
    node = shutil.which("node")
    if not cxx or not node:
        sys.exit("needs a C++ compiler and node")
    with tempfile.TemporaryDirectory(prefix="pokev-battle-") as td:
        td = Path(td)
        shutil.copy(ROOT / "tools/presence-worker/battle.js", td / "battle.mjs")
        (td / "test.mjs").write_text(JS, encoding="utf-8")
        subprocess.run([node, "test.mjs"], cwd=td, check=True)
        (td / "test.cpp").write_text(CPP.replace("bool online_presence_post(const char *, const char *, char *, size_t) { return false; }\n", ""), encoding="utf-8")
        (td / "stubs.cpp").write_text(STUBS, encoding="utf-8")
        subprocess.run([cxx, "-std=c++17", "-pthread", f"-I{ROOT / 'runtime/ui'}", str(td / "test.cpp"), str(td / "stubs.cpp"),
                        str(ROOT / "runtime/ui/battle_poll.cpp"), "-o", str(td / "t")], check=True)
        subprocess.run([str(td / "t"), str(td / "answer.txt")], check=True)


if __name__ == "__main__":
    main()
