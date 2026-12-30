#!/usr/bin/env python3
"""Backfill of metadata for items that have none: stored before NES wrote metadata,
or copied into the storage by hand (Docs/Metadata.md, section "Existing data").

For every stored item without a metadata file it writes one with a `nes`
section (kind, ID, owner, files and sizes from the folder) marked
"backfilled": true. For Netmorph outputs described by an ExpsDB file it adds
the `user` section (batch, sample, model name, parameters, scores) and the
versions and random seed the ExpsDB recorded. Nothing is guessed: what is not
known is left out. Existing metadata files are never changed.

With --mark, the outputs behind an ExpsDB's results are marked do_not_delete:
for each sample, the latest run that has scores (else its latest run). Earlier
runs of the same sample get metadata but no mark.

It only writes with --write; without it, it reports what it would do.
Run it on the machine that holds the storage, as a user who may write there,
once NES 1.9.0 is running there, and while no batch is running. It can be run
again: items that have metadata are left alone.

Example (the decisions of 2026-12-07):
  Tools/BackfillMetadata.py \\
    --expsdb ~/src/BrainEmulationChallenge/src/models/Drosophilla_model/ExpsDB_nm2026.11.0.json \\
    --expsdb ~/src/BrainEmulationChallenge/src/models/Drosophilla_model/ExpsDB.json \\
    --expsdb ~/src/BrainEmulationChallenge-autoassoc-rerun/src/models/autoassociative/ExpsDB_phase0_nm2026.11.0.json \\
    --mark ExpsDB_nm2026.11.0 --mark ExpsDB_phase0_nm2026.11.0 \\
    --reason "results used in optimization"            # add --write to write
"""

import argparse
import collections
import datetime
import hashlib
import json
import os
import socket
import sys
import time

KIND_FOLDERS = {
    "NetmorphOutput": "NetmorphOutput",
    "SavedSimulation": "SavedSimulations",
    "Model": "Models",
    "Renders": "Renders",
    "NeuroglancerDataset": "NeuroglancerDatasets",
}
FOLDER_KINDS = ("NetmorphOutput", "Renders", "NeuroglancerDataset")


def now_utc():
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def utc_of(seconds):
    return datetime.datetime.fromtimestamp(seconds, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def is_metadata_file(name):
    return name == "metadata.json" or name.endswith(".metadata.json") or "metadata.json.tmp." in name


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def file_entry(path, checksums):
    st = os.stat(path, follow_symlinks=False)
    e = {"name": os.path.basename(path), "bytes": st.st_size}
    if path.endswith(".zst"):
        e["compressed"] = "zstd"  # bytes are the compressed size; no checksum of the content yet
    elif checksums:
        e["sha256"] = sha256_of(path)
    return e, st.st_mtime


def describe_flat(folder, checksums):
    files, newest = [], 0
    for name in sorted(os.listdir(folder)):
        p = os.path.join(folder, name)
        if is_metadata_file(name) or os.path.islink(p) or not os.path.isfile(p):
            continue
        e, mtime = file_entry(p, checksums)
        files.append(e)
        newest = max(newest, mtime)
    return {"files": files, "file_count": len(files), "total_bytes": sum(f["bytes"] for f in files)}, newest


def describe_tree(folder):
    count = total = newest = 0
    for root, dirs, names in os.walk(folder):
        dirs[:] = [d for d in dirs if not os.path.islink(os.path.join(root, d))]
        for name in names:
            p = os.path.join(root, name)
            if is_metadata_file(name) or os.path.islink(p):
                continue
            st = os.stat(p, follow_symlinks=False)
            count += 1
            total += st.st_size
            newest = max(newest, st.st_mtime)
    return {"file_count": count, "total_bytes": total}, newest


def load_expsdbs(paths):
    """Map output ID -> (batch, entry) and batch -> entries."""
    by_output, batches = {}, collections.OrderedDict()
    for path in paths:
        batch = os.path.splitext(os.path.basename(path))[0]
        with open(path) as f:
            data = json.load(f)
        entries = [e for group in data.values() if isinstance(group, list) for e in group]
        batches[batch] = entries
        for e in entries:
            out = e.get("OUT", {}).get("NetmorphOutputDirectory")
            if out:
                by_output[os.path.basename(out.rstrip("/"))] = (batch, e)
    return by_output, batches


def has_scores(entry):
    out = entry.get("OUT", {})
    return "error" not in out and any(k not in ("modelname", "NetmorphOutputDirectory", "synapse_contact_fraction",
                                                  "report_randomseed") for k in out)


def chosen_outputs(entries):
    """For each sample, the latest run that has scores, else its latest run."""
    by_sample = collections.defaultdict(list)
    for e in entries:
        out = e.get("OUT", {}).get("NetmorphOutputDirectory")
        if not out:
            continue
        by_sample[str(e.get("IN", {}).get("sample", e.get("OUT", {}).get("modelname", "")))].append(e)
    chosen = {}
    for sample, runs in by_sample.items():
        runs.sort(key=lambda e: e.get("IN", {}).get("datetime", [""])[0])
        scored = [e for e in runs if has_scores(e)]
        best = (scored or runs)[-1]
        chosen[os.path.basename(best["OUT"]["NetmorphOutputDirectory"].rstrip("/"))] = sample
    return chosen


def user_section(batch, entry):
    IN, OUT = entry.get("IN", {}), entry.get("OUT", {})
    user = {"batch": batch}
    if "sample" in IN:
        user["sample"] = int(IN["sample"]) if str(IN["sample"]).isdigit() else IN["sample"]
    for k in ("modelfile", "growdays_override"):
        if k in IN:
            user[k] = IN[k]
    for k in ("pars", "directives"):
        if k in IN:
            user["parameters"] = IN[k]
    for k in ("NumPN", "NumKC", "NumMBON"):
        if k in IN:
            user.setdefault("parameters", {})[k] = IN[k]
    if "scriptversion" in IN:
        user["scriptversion"] = IN["scriptversion"][0] if isinstance(IN["scriptversion"], list) else IN["scriptversion"]
    if "datetime" in IN:
        user["batch_started"] = IN["datetime"][0] if isinstance(IN["datetime"], list) else IN["datetime"]
    results = {k: v for k, v in OUT.items() if k not in ("NetmorphOutputDirectory", "modelname")}
    if "modelname" in OUT:
        user["modelname"] = OUT["modelname"]
    if results:
        user["results"] = results
    return user


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", default="/var/lib/BrainGenix/NES", help="NES Output_BasePath")
    ap.add_argument("--expsdb", action="append", default=[], help="an ExpsDB file (repeat for several)")
    ap.add_argument("--mark", action="append", default=[], help="ExpsDB name (file name without .json) whose results to mark do_not_delete")
    ap.add_argument("--reason", default="results used in optimization", help="reason recorded with the marks")
    ap.add_argument("--checksums", action="store_true", help="also SHA-256 of uncompressed files (slow on large storage)")
    ap.add_argument("--skip-recent", type=float, default=60, metavar="MINUTES",
                    help="skip items changed in the last MINUTES (a run may still be writing them; default 60)")
    ap.add_argument("--write", action="store_true", help="write the files (default: only report)")
    args = ap.parse_args()

    by_output, batches = load_expsdbs(args.expsdb)
    unknown = [m for m in args.mark if m not in batches]
    if unknown:
        sys.exit("--mark names no loaded ExpsDB: %s (loaded: %s)" % (unknown, list(batches)))
    to_mark = {}
    for m in args.mark:
        for out_id, sample in chosen_outputs(batches[m]).items():
            to_mark[out_id] = (m, sample)

    who = "backfill by %s@%s" % (os.environ.get("USER", "?"), socket.gethostname())
    stamp = now_utc()
    counts = collections.Counter()
    marked_found = set()

    for owner in sorted(os.listdir(args.base)):
        root = os.path.join(args.base, owner)
        if os.path.islink(root) or not os.path.isdir(root):
            continue
        for kind, folder in KIND_FOLDERS.items():
            kdir = os.path.join(root, folder)
            if os.path.islink(kdir) or not os.path.isdir(kdir):
                continue
            for name in sorted(os.listdir(kdir)):
                item = os.path.join(kdir, name)
                if is_metadata_file(name) or os.path.islink(item):
                    continue
                if kind in FOLDER_KINDS:
                    if not os.path.isdir(item):
                        continue
                    item_id, meta_path = name, os.path.join(item, "metadata.json")
                elif kind == "SavedSimulation":
                    if not (os.path.isfile(item) and name.endswith(".NES")):
                        continue
                    item_id, meta_path = name[:-4], item + ".metadata.json"
                else:
                    if not os.path.isfile(item):
                        continue
                    item_id, meta_path = name, item + ".metadata.json"
                if os.path.lexists(meta_path):
                    counts["kept (has metadata): " + kind] += 1
                    if item_id in to_mark:
                        marked_found.add(item_id)
                        counts["to mark, but has metadata already: left as is"] += 1
                    continue

                nes = {"kind": kind, "id": item_id, "owner": owner, "backfilled": True, "backfilled_at": stamp}
                if kind == "NetmorphOutput":
                    desc, newest = describe_flat(item, args.checksums)
                elif kind in FOLDER_KINDS:
                    desc, newest = describe_tree(item)
                else:
                    e, newest = file_entry(item, args.checksums)
                    desc = {"files": [e], "file_count": 1, "total_bytes": e["bytes"]}
                if newest and time.time() - newest < args.skip_recent * 60:
                    counts["skipped (changed in the last %g minutes): %s" % (args.skip_recent, kind)] += 1
                    continue
                nes.update(desc)
                if newest:
                    nes["last_modified"] = utc_of(newest)
                doc = {"format": 1, "nes": nes, "client": {}, "user": {}, "links": {}, "changes": []}

                if kind == "NetmorphOutput" and item_id in by_output:
                    batch, entry = by_output[item_id]
                    IN = entry.get("IN", {})
                    if "netmorph_version" in IN:
                        nes["netmorph_version"] = IN["netmorph_version"]
                    if "nes_commit" in IN:
                        nes["nes_commit"] = IN["nes_commit"]
                    if "randomseed" in IN:
                        nes["random_seed"] = IN["randomseed"]
                    doc["user"] = user_section(batch, entry)
                    counts["described by " + batch] += 1
                if item_id in to_mark and kind == "NetmorphOutput":
                    batch, sample = to_mark[item_id]
                    doc["do_not_delete"] = {"value": True, "set_by": who, "set": stamp, "reason": args.reason}
                    doc["changes"].append({"who": who, "when": stamp, "what": "do_not_delete set: " + args.reason})
                    marked_found.add(item_id)
                    counts["marked do_not_delete from " + batch] += 1
                counts["backfilled: " + kind] += 1

                if args.write:
                    tmp = meta_path + ".tmp.%d.0" % os.getpid()
                    with open(tmp, "w") as f:
                        json.dump(doc, f, indent=2)
                        f.write("\n")
                    os.chmod(tmp, 0o666)
                    os.replace(tmp, meta_path)

    for k in sorted(counts):
        print("%6d  %s" % (counts[k], k))
    missing = sorted(set(to_mark) - marked_found)
    if missing:
        print("%6d  outputs to mark that are not in storage, e.g. %s" % (len(missing), missing[:3]))
    print("(dry run: nothing written; add --write)" if not args.write else "written")


if __name__ == "__main__":
    main()
