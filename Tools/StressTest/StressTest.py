#!/usr/bin/env python3
"""
Stress test for a running BrainGenix-NES server.

Talks to NES directly over its RPC port (msgpack-RPC, as the API does), so the
API is not involved. Run it against a test NES on its own port and output
directory, never against a server others are using: it sends malformed
requests on purpose, creates and deletes many simulations, and runs Netmorph.

Each test checks that NES still answers afterwards. Tests:
  malformed    bad JSON, wrong types, unknown routes, bad SetCallback
  parallel     many simulations created, polled and deleted concurrently
  doubledelete two deletes of the same simulation at once
  netmorph     a second Netmorph/StartSimulation while one runs, a restart
               after it finished, GetFile before any run
  taskpoll     many threads polling ManTaskStatus while GetConnectome results
               are published, then deleting while polls continue
  deleterun    deleting a simulation while its Netmorph run is in progress
  routes       Netmorph/ListOutputs, ListOutputFiles and GetOutputFile:
               InProgress during and after a run, bad IDs and file names,
               a planted symlink (needs -outputroot), chunked reads
  nesting      deeply nested JSON (run last: a stack overflow is a crash)

Usage:
  StressTest.py -port 8101 [-host localhost] [-tests all|name,name] [-n 48]
                [-model <netmorph model file>] [-nespid <pid>]
                [-outputroot <test NES Output_BasePath>]

Needs the msgpack package (python3-msgpack).
"""

import argparse
import base64
import itertools
import json
import os
import socket
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

import msgpack

USER = "stresstest"
DEFAULT_MODEL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                             "ThirdParty", "NetmorphCMake", "Source", "examples",
                             "nesvbp", "nesvbp-simple")

_msgid = itertools.count(1)


class RPCError(Exception):
    pass


def rpc_call(host, port, method, *params, timeout=60.0):
    """One msgpack-RPC call on its own connection: [0, id, method, params] -> [1, id, error, result]."""
    msgid = next(_msgid)
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.sendall(msgpack.packb([0, msgid, method, list(params)], use_bin_type=True))
        unpacker = msgpack.Unpacker(raw=False)
        while True:
            data = sock.recv(1 << 20)
            if not data:
                raise ConnectionError("connection closed by server")
            unpacker.feed(data)
            for msg in unpacker:
                if msg[0] == 1 and msg[1] == msgid:
                    if msg[2] is not None:
                        raise RPCError(str(msg[2]))
                    return msg[3]


class NES:
    def __init__(self, host, port):
        self.host, self.port = host, port

    def call(self, method, *params, timeout=60.0):
        return rpc_call(self.host, self.port, method, *params, timeout=timeout)

    def alive(self):
        try:
            return isinstance(self.call("GetAPIVersion", timeout=10.0), str)
        except Exception:
            return False

    def raw(self, text, timeout=60.0):
        """Send text as the NES route's JSON argument; returns the parsed reply (or raises)."""
        return json.loads(self.call("NES", text, timeout=timeout))

    def req(self, route, timeout=60.0, **params):
        """One request through the NES route; returns its response object."""
        params.setdefault("RequestUsername", USER)
        reply = self.raw(json.dumps([{"ReqID": 1, route: params}]), timeout=timeout)
        return reply[0]

    def create(self, name):
        r = self.req("Simulation/Create", Name=name)
        if r.get("StatusCode") != 0:
            raise RuntimeError("Simulation/Create failed: %s" % r)
        return r["SimulationID"]

    def wait_task(self, task_id, timeout_s=900.0, poll_s=0.2):
        """Polls ManTaskStatus until the task is no longer active; returns the last reply."""
        t_end = time.time() + timeout_s
        while time.time() < t_end:
            r = self.req("ManTaskStatus", TaskID=task_id)
            if r.get("StatusCode", 0) != 0 or r.get("TaskStatus") != 1:
                return r
            time.sleep(poll_s)
        raise TimeoutError("task %d still active after %.0f s" % (task_id, timeout_s))

    def delete(self, sim_id):
        r = self.req("Simulation/DeleteResidentByID", SimulationID=sim_id)
        if r.get("StatusCode") != 0:
            return r
        return self.wait_task(r["TaskID"])

    def wait_netmorph(self, sim_id, timeout_s=900.0):
        t_end = time.time() + timeout_s
        while time.time() < t_end:
            r = self.req("Netmorph/GetStatus", SimulationID=sim_id)
            if r.get("NetmorphStatus") in ("Done", "Failed", "None") or r.get("StatusCode") != 0:
                return r
            time.sleep(0.5)
        raise TimeoutError("Netmorph run on simulation %d not done after %.0f s" % (sim_id, timeout_s))


class Results:
    def __init__(self):
        self.lock = threading.Lock()
        self.failures = []
        self.checks = 0

    def check(self, ok, what):
        with self.lock:
            self.checks += 1
            if not ok:
                self.failures.append(what)
                print("    FAIL: " + what, flush=True)
        return ok


def rss_mb(pid):
    try:
        with open("/proc/%d/status" % pid) as f:
            for line in f:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1]) / 1024.0
    except OSError:
        return None


# ---------------------------------------------------------------- tests

def test_malformed(nes, res, args):
    cases = [
        ("not JSON", "{this is not json"),
        ("empty string", ""),
        ("JSON object instead of array", '{"Simulation/Create": {"Name": "x"}}'),
        ("array of numbers", "[1, 2, 3]"),
        ("ReqID is a string", '[{"ReqID": "abc", "Simulation/Create": {"Name": "x", "RequestUsername": "%s"}}]' % USER),
        ("params not an object", '[{"ReqID": 1, "Simulation/Create": "not an object"}]'),
        ("unknown route", '[{"ReqID": 1, "No/Such/Route": {}}]'),
        ("SimulationID is a string", '[{"ReqID": 1, "Simulation/GetStatus": {"SimulationID": "zero"}}]'),
        ("SimulationID huge", '[{"ReqID": 1, "Simulation/GetStatus": {"SimulationID": 99999999999}}]'),
        ("SimulationID negative", '[{"ReqID": 1, "Simulation/GetStatus": {"SimulationID": -5}}]'),
        ("missing parameters", '[{"ReqID": 1, "Netmorph/StartSimulation": {"SimulationID": 0}}]'),
        ("ManTaskStatus unknown task", '[{"ReqID": 1, "ManTaskStatus": {"TaskID": 123456789}}]'),
        ("ManTaskStatus TaskID wrong type", '[{"ReqID": 1, "ManTaskStatus": {"TaskID": [1, 2]}}]'),
    ]
    for name, text in cases:
        try:
            nes.raw(text, timeout=20.0)
        except (RPCError, json.JSONDecodeError):
            pass  # an error reply is fine; the server must survive
        except Exception as e:
            res.check(False, "malformed/%s: unexpected %s: %s" % (name, type(e).__name__, e))
        res.check(nes.alive(), "malformed/%s: NES stopped answering" % name)
    for name, payload in [("SetCallback empty object", "{}"), ("SetCallback not JSON", "garbage"),
                          ("SetCallback port as string", '{"CallbackHost": "localhost", "CallbackPort": "x"}')]:
        try:
            nes.call("SetCallback", payload, timeout=20.0)
        except RPCError:
            pass
        except Exception as e:
            res.check(False, "malformed/%s: unexpected %s: %s" % (name, type(e).__name__, e))
        res.check(nes.alive(), "malformed/%s: NES stopped answering" % name)


def test_parallel(nes, res, args):
    n = args.n
    with ThreadPoolExecutor(max_workers=n) as pool:
        ids = list(pool.map(lambda i: nes.create("stress-par-%d" % i), range(n)))
    res.check(len(set(ids)) == n, "parallel: %d creates gave %d distinct IDs" % (n, len(set(ids))))

    def work(sim_id):
        for _ in range(5):
            r = nes.req("Simulation/GetStatus", SimulationID=sim_id)
            if r.get("StatusCode") != 0:
                return "GetStatus failed: %s" % r
        r = nes.delete(sim_id)
        if r.get("TaskStatus") != 0:
            return "delete of %d did not succeed: %s" % (sim_id, r)
        r = nes.req("Simulation/GetStatus", SimulationID=sim_id)
        if r.get("StatusCode") == 0:
            return "GetStatus on deleted simulation %d succeeded" % sim_id
        return None

    t0 = time.time()
    with ThreadPoolExecutor(max_workers=n) as pool:
        for err in pool.map(work, ids):
            if err:
                res.check(False, "parallel: " + err)
            else:
                res.check(True, "")
    print("    %d simulations polled and deleted in %.1f s" % (n, time.time() - t0))
    res.check(nes.alive(), "parallel: NES stopped answering")


def test_doubledelete(nes, res, args):
    for rep in range(5):
        sim_id = nes.create("stress-dd-%d" % rep)
        barrier = threading.Barrier(2)

        def one():
            barrier.wait()
            return nes.req("Simulation/DeleteResidentByID", SimulationID=sim_id)

        with ThreadPoolExecutor(max_workers=2) as pool:
            replies = list(pool.map(lambda _: one(), range(2)))
        accepted = [r for r in replies if r.get("StatusCode") == 0]
        res.check(len(accepted) == 1, "doubledelete: %d of 2 deletes accepted: %s" % (len(accepted), replies))
        for r in accepted:
            t = nes.wait_task(r["TaskID"], timeout_s=120)
            res.check(t.get("TaskStatus") == 0, "doubledelete: delete task did not succeed: %s" % t)
    res.check(nes.alive(), "doubledelete: NES stopped answering")


def start_netmorph(nes, sim_id, model):
    return nes.req("Netmorph/StartSimulation", SimulationID=sim_id, ModelContent=model, NeuronClass="SC")


def test_netmorph(nes, res, args):
    model = args.model_content
    sim_id = nes.create("stress-nm")
    r = nes.req("Netmorph/GetFile", SimulationID=sim_id, FileID="anything")
    res.check(r.get("StatusCode") != 0, "netmorph: GetFile before any run did not fail: %s" % r)
    r1 = start_netmorph(nes, sim_id, model)
    res.check(r1.get("StatusCode") == 0, "netmorph: first start failed: %s" % r1)
    r2 = start_netmorph(nes, sim_id, model)
    res.check(r2.get("StatusCode") != 0, "netmorph: second start while running was accepted: %s" % r2)
    r = nes.req("Netmorph/SetModelfile", SimulationID=sim_id, ModelContent="days=1;")
    res.check(r.get("StatusCode") != 0, "netmorph: SetModelfile while running was accepted: %s" % r)
    res.check(nes.alive(), "netmorph: NES stopped answering after duplicate start")
    s = nes.wait_netmorph(sim_id)
    res.check(s.get("NetmorphStatus") == "Done", "netmorph: first run did not finish: %s" % s)
    # A restart after the first run finished must be accepted (old thread collected).
    r3 = start_netmorph(nes, sim_id, model)
    res.check(r3.get("StatusCode") == 0, "netmorph: restart after finished run refused: %s" % r3)
    s = nes.wait_netmorph(sim_id)
    res.check(s.get("NetmorphStatus") == "Done", "netmorph: second run did not finish: %s" % s)
    args.netmorph_sim = sim_id  # reused by taskpoll
    res.check(nes.alive(), "netmorph: NES stopped answering")


def test_taskpoll(nes, res, args):
    sim_id = getattr(args, "netmorph_sim", None)
    if sim_id is None:
        sim_id = nes.create("stress-tp")
        start_netmorph(nes, sim_id, args.model_content)
        nes.wait_netmorph(sim_id)
    stop = threading.Event()
    errors = []

    for rep in range(3):
        r = nes.req("Simulation/GetConnectome", SimulationID=sim_id)
        if not res.check(r.get("StatusCode") == 0, "taskpoll: GetConnectome refused: %s" % r):
            break
        task_id = r["TaskID"]
        finals = []
        lock = threading.Lock()

        def poll():
            while not stop.is_set():
                try:
                    t = nes.req("ManTaskStatus", TaskID=task_id)
                except Exception as e:
                    errors.append("ManTaskStatus raised %s" % e)
                    return
                if t.get("TaskStatus") != 1:
                    with lock:
                        finals.append(json.dumps(t, sort_keys=True))
                    return

        threads = [threading.Thread(target=poll) for _ in range(16)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(timeout=600)
        res.check(len(finals) == 16, "taskpoll: %d of 16 pollers saw the result" % len(finals))
        res.check(len(set(finals)) == 1, "taskpoll: pollers saw %d different final results" % len(set(finals)))

    # Delete while pollers keep asking for a (now delivered) task.
    r = nes.req("Simulation/GetConnectome", SimulationID=sim_id)
    task_id = r.get("TaskID", -1)
    stop.clear()

    def keep_polling():
        while not stop.is_set():
            try:
                nes.req("ManTaskStatus", TaskID=task_id)
                nes.req("Simulation/GetStatus", SimulationID=sim_id)
            except Exception as e:
                errors.append("poll during delete raised %s" % e)
                return

    threads = [threading.Thread(target=keep_polling) for _ in range(16)]
    for t in threads:
        t.start()
    d = nes.delete(sim_id)
    stop.set()
    for t in threads:
        t.join(timeout=60)
    res.check(d.get("TaskStatus") == 0, "taskpoll: delete during polling did not succeed: %s" % d)
    for e in errors:
        res.check(False, "taskpoll: " + e)
    res.check(nes.alive(), "taskpoll: NES stopped answering")


def test_deleterun(nes, res, args):
    sim_id = nes.create("stress-dr")
    r = start_netmorph(nes, sim_id, args.model_content)
    res.check(r.get("StatusCode") == 0, "deleterun: start failed: %s" % r)
    # Delete is not permitted while busy for engine work, but a Netmorph run is
    # joined by the delete task: the delete must finish once the run does.
    t0 = time.time()
    d = nes.delete(sim_id)
    res.check(d.get("TaskStatus") == 0 or d.get("StatusCode") != 0,
              "deleterun: delete during run gave neither success nor a clean refusal: %s" % d)
    if d.get("StatusCode") != 0:
        nes.wait_netmorph(sim_id)
        d = nes.delete(sim_id)
        res.check(d.get("TaskStatus") == 0, "deleterun: delete after run did not succeed: %s" % d)
    print("    delete during Netmorph run completed in %.1f s" % (time.time() - t0))
    r = nes.req("Netmorph/GetStatus", SimulationID=sim_id)
    res.check(r.get("StatusCode") != 0, "deleterun: status on deleted simulation succeeded: %s" % r)
    res.check(nes.alive(), "deleterun: NES stopped answering")


def b64(r):
    return base64.b64decode(r.get("FileData", ""))


def test_routes(nes, res, args):
    r = nes.req("Netmorph/ListOutputs")
    if not res.check(r.get("StatusCode") == 0 and isinstance(r.get("Outputs"), list),
                     "routes: ListOutputs failed: %s" % r):
        return
    before = {o["OutputID"] for o in r["Outputs"]}

    # A run's output is listed as InProgress while it runs, and not afterwards.
    sim_id = nes.create("stress-routes")
    s = start_netmorph(nes, sim_id, args.model_content)
    if not res.check(s.get("StatusCode") == 0, "routes: Netmorph start failed: %s" % s):
        return
    out_id = s["NetmorphOutputDirectory"].rstrip("/").split("/")[-1]
    r = nes.req("Netmorph/ListOutputs")
    entry = [o for o in r.get("Outputs", []) if o["OutputID"] == out_id]
    res.check(len(entry) == 1 and out_id not in before, "routes: new output %s not listed once: %s" % (out_id, entry))
    status = nes.req("Netmorph/GetStatus", SimulationID=sim_id).get("NetmorphStatus")
    if status != "Done" and entry:
        res.check(entry[0].get("InProgress") is True, "routes: running output not InProgress: %s (status %s)" % (entry[0], status))
    nes.wait_netmorph(sim_id)
    r = nes.req("Netmorph/ListOutputs")
    entry = [o for o in r.get("Outputs", []) if o["OutputID"] == out_id]
    res.check(len(entry) == 1 and entry[0].get("InProgress") is False and entry[0].get("NumFiles", 0) > 0,
              "routes: finished output not listed as done with files: %s" % entry)

    r = nes.req("Netmorph/ListOutputFiles", OutputID=out_id)
    files = r.get("Files", [])
    res.check(r.get("StatusCode") == 0 and files and r.get("InProgress") is False,
              "routes: ListOutputFiles failed: %s" % {k: v for k, v in r.items() if k != "Files"})
    if files:
        # Fetch the largest file whole, then in small chunks, and compare.
        f = max(files, key=lambda x: x["Bytes"])
        whole = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName=f["Name"])
        data = b64(whole)
        res.check(whole.get("StatusCode") == 0 and whole.get("EOF") is True and len(data) == f["Bytes"]
                  and whole.get("FileBytes") == f["Bytes"],
                  "routes: whole-file read of %s gave %d of %d bytes" % (f["Name"], len(data), f["Bytes"]))
        chunk, parts, offset = max(1, f["Bytes"] // 7 + 1), [], 0
        while True:
            c = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName=f["Name"], Offset=offset, Length=chunk)
            if not res.check(c.get("StatusCode") == 0, "routes: chunk at %d failed: %s" % (offset, c.get("StatusCode"))):
                break
            parts.append(b64(c))
            offset += c["Length"]
            if c.get("EOF"):
                break
        res.check(b"".join(parts) == data, "routes: chunked read differs from whole read")
        r = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName=f["Name"], Offset=f["Bytes"] + 1)
        res.check(r.get("StatusCode") != 0, "routes: Offset past end accepted")
        for bad in ({"Offset": -1}, {"Length": 0}, {"Offset": "x"}, {"Length": 1.5}):
            r = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName=f["Name"], **bad)
            res.check(r.get("StatusCode") != 0, "routes: bad parameter %s accepted" % bad)

    # Bad output IDs and file names are refused.
    for bad_id in ("", "..", "../" + out_id, out_id + "/..", "a/b", "x" * 65, "no-such-output-0000"):
        r = nes.req("Netmorph/ListOutputFiles", OutputID=bad_id)
        res.check(r.get("StatusCode") != 0, "routes: ListOutputFiles accepted OutputID %r" % bad_id)
        r = nes.req("Netmorph/GetOutputFile", OutputID=bad_id, FileName="net.obj")
        res.check(r.get("StatusCode") != 0, "routes: GetOutputFile accepted OutputID %r" % bad_id)
    for bad_name in ("", ".", "..", "../x", "a/b", "/etc/passwd", ".hidden", "x\\y", "x\ny"):
        r = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName=bad_name)
        res.check(r.get("StatusCode") != 0, "routes: GetOutputFile accepted FileName %r" % bad_name)
    r = nes.req("Netmorph/GetFile", SimulationID=sim_id, FileID="../../../../etc/passwd")
    res.check(r.get("StatusCode") != 0, "routes: GetFile accepted a path outside the output directory")

    # Symlinks planted in the output area are refused (only when we can see it).
    if args.outputroot:
        root = os.path.join(args.outputroot, USER, "NetmorphOutput")
        link_file = os.path.join(root, out_id, "planted-link")
        link_dir = os.path.join(root, "planted-dir-link")
        try:
            os.symlink("/etc/passwd", link_file)
            os.symlink(os.path.join(root, out_id), link_dir)
            r = nes.req("Netmorph/GetOutputFile", OutputID=out_id, FileName="planted-link")
            res.check(r.get("StatusCode") != 0, "routes: GetOutputFile followed a symlinked file")
            r = nes.req("Netmorph/ListOutputFiles", OutputID=out_id)
            res.check("planted-link" not in [x["Name"] for x in r.get("Files", [])],
                      "routes: ListOutputFiles listed a symlink")
            r = nes.req("Netmorph/ListOutputFiles", OutputID="planted-dir-link")
            res.check(r.get("StatusCode") != 0, "routes: ListOutputFiles followed a symlinked directory")
            r = nes.req("Netmorph/GetOutputFile", OutputID="planted-dir-link", FileName=files[0]["Name"] if files else "x")
            res.check(r.get("StatusCode") != 0, "routes: GetOutputFile went through a symlinked directory")
            r = nes.req("Netmorph/ListOutputs")
            res.check("planted-dir-link" not in [o["OutputID"] for o in r.get("Outputs", [])],
                      "routes: ListOutputs listed a symlinked directory")
        finally:
            for p in (link_file, link_dir):
                if os.path.islink(p):
                    os.unlink(p)
    else:
        print("    (no -outputroot: symlink checks skipped)")

    # Many readers at once while the output is listed and read.
    def reader(i):
        r1 = nes.req("Netmorph/ListOutputs")
        r2 = nes.req("Netmorph/ListOutputFiles", OutputID=out_id)
        return r1.get("StatusCode") == 0 and r2.get("StatusCode") == 0
    with ThreadPoolExecutor(max_workers=32) as pool:
        ok = list(pool.map(reader, range(64)))
    res.check(all(ok), "routes: %d of 64 concurrent list calls failed" % ok.count(False))

    d = nes.delete(sim_id)
    res.check(d.get("TaskStatus") == 0, "routes: delete failed: %s" % d)
    # Output stays reachable by its ID after the simulation is gone.
    r = nes.req("Netmorph/ListOutputFiles", OutputID=out_id)
    res.check(r.get("StatusCode") == 0 and r.get("InProgress") is False,
              "routes: output not reachable after its simulation was deleted: %s" % r.get("StatusCode"))
    res.check(nes.alive(), "routes: NES stopped answering")


def test_nesting(nes, res, args):
    # Deeply nested JSON can overflow the stack while parsing or freeing it:
    # a crash, not an exception, so it runs last.
    for depth in (1000, 10000, 100000):
        try:
            nes.raw("[" * depth + "]" * depth, timeout=30.0)
        except (RPCError, json.JSONDecodeError):
            pass
        except Exception as e:
            res.check(False, "nesting/%d: unexpected %s: %s" % (depth, type(e).__name__, e))
        if not res.check(nes.alive(), "nesting/%d: NES stopped answering" % depth):
            return


TESTS = [("malformed", test_malformed), ("parallel", test_parallel), ("doubledelete", test_doubledelete),
         ("netmorph", test_netmorph), ("taskpoll", test_taskpoll), ("deleterun", test_deleterun), ("routes", test_routes),
         ("nesting", test_nesting)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-host", default="localhost")
    ap.add_argument("-port", type=int, required=True, help="NES RPC port of the test server")
    ap.add_argument("-tests", default="all", help="comma-separated test names, or all")
    ap.add_argument("-n", type=int, default=48, help="simulations for the parallel test")
    ap.add_argument("-model", default=DEFAULT_MODEL, help="Netmorph model file for the Netmorph tests")
    ap.add_argument("-nespid", type=int, default=0, help="NES process ID, to report its memory")
    ap.add_argument("-outputroot", default="", help="the test NES's Output_BasePath, if on this machine (symlink checks)")
    args = ap.parse_args()

    with open(args.model) as f:
        args.model_content = f.read()
    if args.model == DEFAULT_MODEL:
        # The example asks for .blend output, which a NES without Blender refuses
        # (see Docs/Blender.md); these tests don't need it.
        args.model_content += "\noutattr_make_full_blend=false;\n"

    nes = NES(args.host, args.port)
    if not nes.alive():
        print("NES at %s:%d is not answering" % (args.host, args.port))
        return 2
    print("NES at %s:%d answers (API version %s)" % (args.host, args.port, nes.call("GetAPIVersion")))

    wanted = [t for t, _ in TESTS] if args.tests == "all" else args.tests.split(",")
    res = Results()
    for name, fn in TESTS:
        if name not in wanted:
            continue
        mem = rss_mb(args.nespid) if args.nespid else None
        print("== %s%s" % (name, "" if mem is None else "  (NES RSS %.0f MB)" % mem), flush=True)
        t0 = time.time()
        try:
            fn(nes, res, args)
        except Exception as e:
            res.check(False, "%s: aborted with %s: %s" % (name, type(e).__name__, e))
        print("   %s done in %.1f s" % (name, time.time() - t0), flush=True)
        if not nes.alive():
            print("NES is no longer answering; stopping.")
            break

    mem = rss_mb(args.nespid) if args.nespid else None
    if mem is not None:
        print("NES RSS at end: %.0f MB" % mem)
    print("%d checks, %d failures" % (res.checks, len(res.failures)))
    return 1 if res.failures else 0


if __name__ == "__main__":
    sys.exit(main())
