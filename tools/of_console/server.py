"""Run with python3 -m tools.of_console.server --help."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
from urllib.parse import parse_qsl, urlsplit

from .journal import Journal
from .session import Session
from .telnet import Telnet
from .uart import Uart


class Handler(BaseHTTPRequestHandler):
    def handle_request(self):
        url = urlsplit(self.path)
        method = self.command
        routes = ["status", "read", "log"] if method == "GET" else ["send_line", "wait_for", "reconnect", "pager"]
        try:
            if url.path not in ["/api/" + route for route in routes]:
                code, body = 404, dict(error="unknown route")
            else:
                if method == "POST":
                    if self.headers.get_content_type() != "application/json":
                        raise ValueError("expected application/json")
                    length = int(self.headers.get("Content-Length", "0"))
                    if length <= 0:
                        raise ValueError("missing body")
                    data = json.loads(self.rfile.read(length))
                    if not isinstance(data, dict):
                        raise ValueError("expected object")
                else:
                    data = dict(parse_qsl(url.query))
                    for key in ("after", "limit"):
                        if key in data:
                            data[key] = int(data[key])
                code, body = self.server.session.request(url.path[5:], data)
        except ValueError as exc:
            code, body = 400, dict(error=str(exc))
        payload = json.dumps(body, ensure_ascii=False).encode()
        try:
            self.respond(code, payload)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def respond(self, code, payload):
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    do_GET = do_POST = handle_request


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    backend = parser.add_mutually_exclusive_group(required=True)
    backend.add_argument("--telnet", metavar="HOST")
    backend.add_argument("--holder", metavar="HOST:PORT")
    backend.add_argument("--uart", type=Path, metavar="DIRECTORY")
    parser.add_argument("--telnet-port", type=int, default=23)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--journal", required=True)
    args = parser.parse_args()
    if args.holder:
        host, separator, port = args.holder.rpartition(":")
        if not (host and separator and port.isascii() and port.isdecimal() and 0 < int(port) <= 65535):
            parser.error("--holder requires HOST:PORT")
        args.telnet, args.telnet_port = host, int(port)
    journal = Journal(args.journal)
    with ThreadingHTTPServer(("127.0.0.1", args.port), Handler) as server:
        server.session = (Session(lambda: Uart(args.uart), journal, "mac99", "uart") if args.uart
                          else Session(lambda: Telnet(args.telnet, args.telnet_port), journal, args.telnet, "telnet"))
        try:
            server.serve_forever()
        finally:
            server.session.stop()
            journal.file.close()


if __name__ == "__main__":
    main()
