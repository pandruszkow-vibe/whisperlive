"""Minimal mod-script-pipe client for test harness only."""
import os, sys, time
uid = os.getuid()
TO = f"/tmp/audacity_script_pipe.to.{uid}"
FROM = f"/tmp/audacity_script_pipe.from.{uid}"
_to = open(TO, "w"); _from = open(FROM, "r")
def do(cmd):
    _to.write(cmd + "\n"); _to.flush()
    out = []
    while True:
        line = _from.readline()
        if line == "\n" and out: break
        if line == "": break
        out.append(line)
    return "".join(out)
if __name__ == "__main__":
    for c in sys.argv[1:]:
        print(">>", c); print(do(c))
