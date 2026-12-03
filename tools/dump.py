"""Dump class layouts (fields, offsets, methods, RVAs) of the running game.

Usage:
  python tools/dump.py                      # list loaded assemblies
  python tools/dump.py Assembly-CSharp.dll  # dump one or more assemblies to ./dump/
Useful after a game update to find renamed classes/fields.
"""
import os
import sys

import frida

HERE = os.path.dirname(os.path.abspath(__file__))
sess = frida.attach("DawnOfWar4.exe")
sc = sess.create_script(open(os.path.join(HERE, "dump_agent.js"), encoding="utf-8").read())
sc.load()
if len(sys.argv) == 1:
    for name, count in sc.exports_sync.assemblies():
        print(f"{count:6}  {name}")
else:
    os.makedirs("dump", exist_ok=True)
    for name in sys.argv[1:]:
        txt = sc.exports_sync.dump(name)
        with open(os.path.join("dump", name + ".txt"), "w", encoding="utf-8") as f:
            f.write(txt)
        print(name, len(txt), "bytes")
sess.detach()
