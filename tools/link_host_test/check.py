#!/usr/bin/env python3
"""Compares the output of the simulated gateways (run.sh) with the expected one."""
import sys

EXPECTED = {
    "alpha": ["bad\tok"] * 10 + [
        "fast\tnil\tgateway name not found", "fast\tnil\tbusy",
        "result\tvalues\ttrue\tnil", "result\tping\ttrue\tnil",
        "pong\tbeta\t41", "pong\tbeta\t42", "result\tcrash\ttrue\tnil",
        "result\tnohost\tfalse\tgateway name not found",
        "result\tgone\tfalse\tno answer", "result\twrong key\tfalse\tno answer",
        "result\tfull\ttrue\tnil", "result\tafter\ttrue\tnil",
        "result\treload\ttrue\tnil", "result\tping2\ttrue\tnil",
        "pong\tbeta\t51", "pong\tbeta\t52", "result\toff\ttrue\tnil",
        "result\tnobody\tfalse\tno script receives messages there",
        "result\tright key\ttrue\tnil", "queued\t8\tbusy"],
    "beta": ["any\talpha\t" + x + "\t127.0.0.21" for x in (
        "v\tfloat\t21.5", "v\tinteger\t7", "v\tstring\tżółw", "v\tstring\t",
        "v\tboolean\ttrue", "v\tboolean\tfalse", "v\tfloat\t-2.14748365e+09",
        "last\tnil\tnil", "after\tinteger\t2", "bin\tstring\t\0\1\udcff", "newest\tinteger\t5",
        "f2\tinteger\t2", "f3\tinteger\t3", "f4\tinteger\t4")],
    "gamma": ["nokey\tfalse\tno link key", "nokey\tnil\tno link key",
              "short\tfalse", "got\talpha\tlate\t2"],
}
KINDS = ("fast\t", "bad\t", "result\t", "pong\t", "queued\t", "any\t", "nokey\t", "short\t", "got\t")
failed = 0
for path, (name, want) in zip(sys.argv[1:], EXPECTED.items()):
    text = open(path, encoding="utf-8", errors="surrogateescape").read()
    lines = [l for l in text.splitlines() if l.startswith(KINDS)]
    errors = [l for l in text.splitlines()
              if ("LUA ERROR" in l and "handler failed" not in l) or "STACK" in l
              or "Sanitizer" in l or "runtime error" in l]
    if sorted(lines) != sorted(want) or errors or "STATUS" not in text:
        failed += 1
        print(f"{name}: FAILED")
        for l in set(want) - set(lines): print("  missing:", l)
        for l in set(lines) - set(want): print("  extra:  ", l)
        for l in errors: print("  ", l)
    else:
        print(f"{name}: {len(lines)} lines ok")
v = [l for l in open(sys.argv[2], encoding="utf-8", errors="surrogateescape") if l.startswith("any\talpha\tv")]
if v != [l + "\n" for l in EXPECTED["beta"] if l.startswith("any\talpha\tv")]:
    failed += 1
    print("beta: values out of order")
sys.exit(failed != 0)
