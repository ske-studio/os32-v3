"""Keep one G4 Telnet connection across console server restarts."""
import argparse
import logging
import select
import socket
from contextlib import ExitStack

LIMIT = 64 * 1024


def relay(listener, g4):
    output = bytearray()
    command = bytearray()
    client = None
    try:
        while True:
            readers = [listener]
            size = 4096 if client is None else min(4096, LIMIT - len(output))
            if size:
                readers.append(g4)
            writers = [g4] if command else []
            if client is not None:
                if not command:
                    readers.append(client)
                if output:
                    writers.append(client)
            readable, writable, _ = select.select(readers, writers, [])
            if client is not None:
                try:
                    if client in readable:
                        data = client.recv(4096)
                        if not data:
                            raise EOFError
                        command.extend(data)
                    if client in writable:
                        del output[:client.send(output)]
                except (OSError, EOFError):
                    client.close()
                    client = None
            if listener in readable:
                replacement, _ = listener.accept()
                if client is not None:
                    client.close()
                client = replacement
            if g4 in writable:
                del command[:g4.send(command)]
            if g4 in readable:
                data = g4.recv(size)
                if not data:
                    logging.warning("G4 closed the connection (EOF)")
                    return
                output.extend(data)
                if len(output) > LIMIT:
                    dropped = len(output) - LIMIT
                    del output[:dropped]
                    logging.warning("dropped %d oldest bytes", dropped)
    finally:
        if client is not None:
            client.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--telnet", required=True, metavar="HOST")
    parser.add_argument("--telnet-port", type=int, default=23)
    parser.add_argument("--port", type=int, default=8091)
    args = parser.parse_args(argv)
    with ExitStack() as stack:
        listener = stack.enter_context(socket.create_server(("127.0.0.1", args.port)))
        try:
            g4 = stack.enter_context(socket.create_connection((args.telnet, args.telnet_port)))
            relay(listener, g4)
        except OSError as exc:
            parser.exit(1, f"holder: {exc}\n")


if __name__ == "__main__":
    main()
