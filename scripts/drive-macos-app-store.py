#!/usr/bin/env python3
"""Drive a Nordstjernen window over MCP: check real sites, media, downloads, storage and printing."""
import base64
import json
import os
import pathlib
import subprocess
import sys
import time

BINARY, OUT = sys.argv[1], pathlib.Path(sys.argv[2])
MAC = sys.platform == "darwin"
DOWNLOADS = pathlib.Path.home() / "Downloads"
SITES = [
    ("wikipedia", "https://en.wikipedia.org/wiki/Polaris"),
    ("bbc", "https://www.bbc.com/news"),
    ("github", "https://github.com/nordstjernen-web/nordstjernen-sol-browser"),
    ("mdn", "https://developer.mozilla.org/en-US/docs/Web/HTML"),
    ("openstreetmap", "https://www.openstreetmap.org/#map=12/59.91/10.75"),
    ("nordstjernen", "https://nordstjernen.org/"),
    ("start", "about:start"),
]
MEDIA = "https://media.w3.org/2010/05/sintel/trailer."
failed = False


def check(name, ok, detail=""):
    global failed
    failed |= not ok
    print(("PASS: " if ok else "::error::FAIL: ") + name, detail, flush=True)


class Browser:
    def __init__(self):
        self.gui = subprocess.Popen([BINARY, "--remote-control", "about:start"],
                                    stderr=open(OUT / "drive-gui.err", "a"))
        time.sleep(6)
        self.mcp = subprocess.Popen([BINARY, "--mcp"], stdin=subprocess.PIPE,
                                    stdout=subprocess.PIPE, text=True,
                                    stderr=open(OUT / "drive-mcp.err", "a"))
        self.serial = 0
        self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": "store-test", "version": "1"}})

    def request(self, method, params):
        self.serial += 1
        self.mcp.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.serial,
                                         "method": method, "params": params}) + "\n")
        self.mcp.stdin.flush()
        while True:
            line = self.mcp.stdout.readline()
            if not line:
                raise RuntimeError("the MCP server stopped")
            reply = json.loads(line)
            if reply.get("id") == self.serial:
                return reply.get("result", reply)

    def tool(self, name, **arguments):
        return self.request("tools/call", {"name": name, "arguments": arguments})

    def text(self, name, **arguments):
        return "".join(c.get("text", "") for c in self.tool(name, **arguments).get("content", []))

    def js(self, code):
        return self.text("javascript", code=code)

    def close(self):
        self.mcp.terminate()
        self.gui.terminate()
        try:
            self.gui.wait(8)
        except subprocess.TimeoutExpired:
            self.gui.kill()


def capture(browser, name):
    for item in browser.tool("screenshot").get("content", []):
        if item.get("type") == "image":
            (OUT / f"page-{name}.png").write_bytes(base64.b64decode(item["data"]))
    if MAC:
        subprocess.run(["screencapture", "-x", str(OUT / f"screen-{name}.png")], check=False)


def sites(browser):
    for name, url in SITES:
        began = time.time()
        browser.tool("navigate", url=url)
        time.sleep(4)
        size = browser.js("document.body.innerText.length")
        capture(browser, name)
        check(f"site {name}", size.strip().isdigit() and int(size) > 60,
              f"{size.strip()[:80]} characters, {time.time() - began:.0f} s")


def media(browser):
    browser.tool("navigate", url="https://media.w3.org/2010/05/sintel/")
    for kind in ("mp4", "webm"):
        browser.js("document.body.innerHTML='<video id=v controls width=640 src=\"%s%s\"></video>';"
                   "window.p='';v.play().catch(e=>{window.p=String(e)});1" % (MEDIA, kind))
        time.sleep(9)
        state = browser.js("JSON.stringify([v.currentTime,v.videoWidth,v.paused,"
                           "v.error&&v.error.message,window.p])")
        capture(browser, f"video-{kind}")
        try:
            position, width = json.loads(state)[:2]
        except (ValueError, TypeError):
            position = width = 0
        check(f"{kind} video plays", position > 1 and width > 0, state[:200])
    helpers = subprocess.run(["ps", "-axo", "command"], capture_output=True, text=True).stdout
    check("the audio helper runs", "nordstjernen-audio" in helpers)


def downloads(browser):
    target = DOWNLOADS / "nordstjernen-store-test.txt"
    target.unlink(missing_ok=True)
    browser.tool("navigate", url="https://example.com/")
    browser.js("document.body.innerHTML='<a id=d download=\"nordstjernen-store-test.txt\" "
               "href=\"/\">save the file</a>';1")
    ref = browser.text("find", query="#d")
    ref = next((w.strip("[](),:\"") for w in ref.split() if "ref_" in w), "")
    browser.tool("click", ref=ref)
    for _ in range(20):
        if target.exists():
            break
        time.sleep(0.5)
    capture(browser, "download")
    check("a download reaches the Downloads folder", target.exists() and target.stat().st_size > 0,
          f"clicked {ref or 'nothing'}")
    target.unlink(missing_ok=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    browser = Browser()
    try:
        for step in (sites, media, downloads):
            try:
                step(browser)
            except Exception as error:
                check(step.__name__, False, repr(error))
        browser.tool("navigate", url="https://example.com/")
        browser.js("localStorage.setItem('kept','yes');"
                   "document.cookie='kept=yes; max-age=9999; secure';1")
        time.sleep(4)
        browser.close()
        browser = Browser()
        browser.tool("navigate", url="https://example.com/")
        check("localStorage survives a restart",
              browser.js("localStorage.getItem('kept')").strip().strip('"') == "yes")
        check("cookies survive a restart", "kept=yes" in browser.js("document.cookie"))
        if MAC:
            subprocess.Popen(["osascript", "-e", 'tell application "System Events" to tell '
                              f"(first process whose unix id is {browser.gui.pid}) to "
                              'set frontmost to true'])
            time.sleep(1)
            subprocess.Popen(["osascript", "-e",
                              'tell application "System Events" to keystroke "p" using control down'])
            time.sleep(6)
            subprocess.run(["screencapture", "-x", str(OUT / "screen-print.png")], check=False)
            check("the browser survives the print dialog", browser.gui.poll() is None)
    finally:
        browser.close()
    sys.exit(failed)


main()
