"""python -m swtorfx.workspace --work <folder with workspace.json>

  --port N        this port; 0 = any free one. Without it: the first free one of 8830 to 8849
  --no-open       does not open the browser
  --with-parent   ends when its standard input is closed (for a program that starts it)
  --rebuild       makes the catalogue anew
It prints one line "READY <address>" when it listens. Ctrl+C ends it.
"""

import argparse
import sys
import threading
import webbrowser

from . import Refused, server


def port(text: str) -> int:
    if not text.isdecimal() or int(text) > 65535:
        raise argparse.ArgumentTypeError("a port is a number from 0 to 65535")
    return int(text)


def main() -> int:
    ap = argparse.ArgumentParser(prog="swtorfx.workspace", description="The SWTOR effects and ability workspace, in the browser")
    ap.add_argument("--work", required=True, help="the folder with workspace.json")
    ap.add_argument("--port", type=port, default=None, help="0 = any free one; without it the first free one of 8830 to 8849")
    ap.add_argument("--no-open", action="store_true", help="do not open the browser")
    ap.add_argument("--with-parent", action="store_true", help="end when the standard input is closed")
    ap.add_argument("--rebuild", action="store_true", help="make the catalogue anew")
    a = ap.parse_args()
    try:
        app = server.App(a.work)
        web = server.Server(app, a.port)
    except Refused as e:
        print(e, file=sys.stderr)
        return 1
    if a.rebuild or app.catalog.state() == "none":
        app.build_catalog()
    else:
        threading.Thread(target=app.catalog.warm, daemon=True).start()
    if a.with_parent:
        def wait():
            while sys.stdin.buffer.read(4096):
                pass
            web.shutdown()
        threading.Thread(target=wait, daemon=True).start()
    print(f"READY {web.address}", flush=True)
    if not a.no_open:
        webbrowser.open(web.address)
    try:
        web.serve_forever(poll_interval=0.2)
    except KeyboardInterrupt:
        pass
    web.server_close()
    app.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
