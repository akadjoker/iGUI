#!/usr/bin/env python3
# Reads <out>/all.json (llvm-cov export of the whole run) and the per-test profiles in <out>/prof and writes
# files.txt, uncovered_functions.txt and classes.txt (see tools/coverage.sh).
import json, os, re, subprocess, sys

repo, build, out = sys.argv[1], sys.argv[2], sys.argv[3]
data = json.load(open(os.path.join(out, "all.json")))["data"][0]


def mine(p):
    return p.startswith(os.path.join(repo, "src") + "/") or p.startswith(os.path.join(repo, "include", "igui") + "/")


def rel(p):
    i = p.find("/include/")
    j = p.find("/src/")
    k = min(x for x in (i, j) if x >= 0) if (i >= 0 or j >= 0) else -1
    return p[k + 1:] if k >= 0 else p


rows = []
tot = {"lines": [0, 0], "branches": [0, 0], "functions": [0, 0]}
for f in data["files"]:
    if not mine(f["filename"]):
        continue
    s = f["summary"]
    r = [rel(f["filename"])]
    for key in ("lines", "branches", "functions"):
        r.append((s[key]["count"], s[key]["covered"]))
        tot[key][0] += s[key]["count"]
        tot[key][1] += s[key]["covered"]
    rows.append(r)
rows.sort()


def pct(c):
    return "-" if c[0] == 0 else "%6.2f%% %6d/%-6d" % (100.0 * c[1] / c[0], c[1], c[0])


with open(os.path.join(out, "files.txt"), "w") as fp:
    fp.write("%-52s %-22s %-22s %-22s\n" % ("file", "lines", "branches", "functions"))
    for r in rows:
        fp.write("%-52s %-22s %-22s %-22s\n" % (r[0], pct(r[1]), pct(r[2]), pct(r[3])))
    fp.write("%-52s %-22s %-22s %-22s\n" % ("TOTAL", pct(tuple(tot["lines"])), pct(tuple(tot["branches"])), pct(tuple(tot["functions"]))))


def demangle(names):
    names = list(names)
    if not names:
        return {}
    p = subprocess.run(["c++filt"], input="\n".join(names), capture_output=True, text=True)
    return dict(zip(names, p.stdout.split("\n")))


funcs = data["functions"]
dead = {}
for fn in funcs:
    if fn["count"] == 0 and mine(fn["filenames"][0]):
        dead.setdefault(rel(fn["filenames"][0]), set()).add(fn["name"])
dm = demangle({n for s in dead.values() for n in s})
with open(os.path.join(out, "uncovered_functions.txt"), "w") as fp:
    for f in sorted(dead):
        fp.write("== %s (%d)\n" % (f, len(dead[f])))
        for n in sorted(dm[x] for x in dead[f]):
            fp.write("  %s\n" % n[:200])

classes = []
for dp, _, fs in os.walk(os.path.join(repo, "include")):
    for fn in fs:
        for m in re.finditer(r"IG_WIDGET_CLASS\((\w+),", open(os.path.join(dp, fn), errors="replace").read()):
            if m.group(1) != "m_class":
                classes.append(m.group(1))
classes = sorted(set(classes))

# per-test constructors
tests = [l.strip() for l in open(os.path.join(out, "tests.txt"))]
cmds = json.loads(subprocess.run(["ctest", "--test-dir", build, "--show-only=json-v1"], capture_output=True, text=True).stdout)
exe = {}
for t in cmds["tests"]:
    for a in t["command"]:
        if os.path.basename(a).startswith("igui_") and os.path.isfile(a) and not a.endswith(".sh"):
            exe[t["name"]] = a
reach = {c: [] for c in classes}
callreach = {}
pat = {c: re.compile(r"^(?:\w+::)*%s::%s\(" % (c, c)) for c in classes}
for t in tests:
    pd = os.path.join(out, "prof", t + ".profdata")
    if t not in exe or not os.path.isfile(pd):
        continue
    js = json.loads(subprocess.run(["llvm-cov", "export", exe[t], "-instr-profile=" + pd,
                                    "-ignore-filename-regex=third_party|/usr/|tests/|examples/|_deps|containers|adapters"],
                                   capture_output=True, text=True).stdout)["data"][0]["functions"]
    live = {fn["name"] for fn in js if fn["count"] > 0}
    dm2 = demangle(live)
    for n in live:
        d = dm2[n]
        if d.startswith("ig::Context::") or d.startswith("GUI::"):
            callreach.setdefault(d.split("(")[0], [])
            if t not in callreach[d.split("(")[0]]:
                callreach[d.split("(")[0]].append(t)
        for c in classes:
            if c in d and pat[c].match(d):
                if t not in reach[c]:
                    reach[c].append(t)
with open(os.path.join(out, "classes.txt"), "w") as fp:
    for c in classes:
        fp.write("%-22s %s\n" % (c, ", ".join(reach[c]) if reach[c] else "NONE"))
for f in dead:
    for x in dead[f]:
        d = dm[x]
        if d.startswith("ig::Context::") or d.startswith("GUI::"):
            callreach.setdefault(d.split("(")[0], [])
with open(os.path.join(out, "calls.txt"), "w") as fp:
    for call in sorted(callreach):
        fp.write("%-60s %s\n" % (call, ", ".join(callreach[call]) if callreach[call] else "NONE"))
