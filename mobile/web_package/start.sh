#!/bin/sh
# Serves the app to the browser of this computer only.
cd "$(dirname "$0")" || exit
command -v python3 > /dev/null || { echo "This needs Python 3, see README.txt."; exit 1; }
exec python3 -c '
import functools, http.server, webbrowser

url = "http://localhost:8123/"

class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".js": "text/javascript", ".wasm": "application/wasm"}

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")  # or an update would mix with the old files
        super().end_headers()

    def log_message(self, *args):
        pass

try:
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 8123),
                                             functools.partial(Handler, directory="app"))
except OSError:
    print("Something already runs at " + url + ", probably TreeSheets.")
    webbrowser.open(url)
    raise SystemExit
print("TreeSheets runs at " + url + " until you close this window or press Ctrl+C.")
webbrowser.open(url)
try:
    server.serve_forever()
except KeyboardInterrupt:
    pass
'
