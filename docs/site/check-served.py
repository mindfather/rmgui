"""Verify an assembled site over HTTP against the image manifest on stdin."""

import hashlib
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


MIME = {
    ".css": {"text/css"},
    ".html": {"text/html"},
    ".js": {"text/javascript", "application/javascript"},
    ".mjs": {"text/javascript", "application/javascript"},
    ".wasm": {"application/wasm"},
}


def check(base, entries):
    aliases = {
        "": "index.html",
        "showcase/": "showcase/index.html",
        "showcase?page=2": "showcase/index.html",
        "docs/": "docs/index.html",
        "reward-hud/": "reward-hud/index.html",
    }
    routes = {urllib.parse.quote(path): path for path in entries} | aliases
    showcase_wasm = None
    for route, path in routes.items():
        with urllib.request.urlopen(base + route, timeout=8) as response:
            if response.status != 200:
                raise ValueError(f"GET /{route}: HTTP {response.status}")
            if route == "showcase?page=2" and response.geturl() != base + "showcase/?page=2":
                raise ValueError(f"GET /{route}: bad redirect to {response.geturl()}")
            digest = hashlib.sha256(response.read()).hexdigest()
            kind = response.headers.get_content_type()
        if digest != entries[path]:
            raise ValueError(f"GET /{route}: served {digest}, expected {entries[path]}")
        ext = "." + path.rsplit(".", 1)[-1]
        if ext in MIME and kind not in MIME[ext]:
            raise ValueError(f"GET /{route}: Content-Type {kind}")
        if path == "showcase/rmgui-showcase.wasm":
            showcase_wasm = kind
    for removed in ("examples.html", "showcase/nonexistent.wasm"):
        try:
            with urllib.request.urlopen(base + removed, timeout=8) as response:
                raise ValueError(f"GET /{removed}: HTTP {response.status}, expected 404")
        except urllib.error.HTTPError as error:
            if error.code != 404:
                raise
    print(f"readiness_url={base}")
    print("readiness_status=200")
    print(f"readiness_routes={len(routes)}")
    print(f"readiness_wasm_content_type={showcase_wasm}")


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: check-served.py BASE_URL < MANIFEST")
    base = sys.argv[1].rstrip("/") + "/"
    entries = {}
    for line in sys.stdin:
        sha, path = line.rstrip("\n").split(" ", 1)
        entries[path] = sha
    deadline = time.monotonic() + 60
    while True:
        try:
            check(base, entries)
            return
        except (OSError, ValueError) as error:
            if time.monotonic() >= deadline:
                raise SystemExit(f"readiness failed: {error}") from error
            time.sleep(2)


if __name__ == "__main__":
    main()
