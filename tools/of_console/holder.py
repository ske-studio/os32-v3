"""Keep one G4 Telnet connection across console server restarts."""
import argparse
import logging
import select
import socket
from contextlib import ExitStack

LIMIT = 64 * 1024


def relay(listener, g4):
    output = bytearray()
    partial = bytearray()
    command = bytearray()
    client = None
    try:
        while True:
            readers = [listener, g4]
            writers = [g4] if command else []
            if client is not None:
                # Stop reading the server while the G4 is not taking input.
                if len(command) < LIMIT:
                    readers.append(client)
                if partial or output:
                    writers.append(client)
            readable, writable, _ = select.select(readers, writers, [])
            disconnect = listener in readable
            if client is not None and not disconnect:
                try:
                    if client in readable:
                        data = client.recv(4096)
                        if not data:
                            raise EOFError
                        command.extend(data)
                    if client in writable:
                        sent = client.send(partial or output)
                        if not partial:
                            partial, output = output, partial
                        del partial[:sent]
                except (OSError, EOFError):
                    disconnect = True
            if g4 in writable and command and client is not None and len(command) >= LIMIT:
                # Server reads were paused: make sure it is still there before
                # forwarding its queued input (peek, do not consume).
                try:
                    alive = (not select.select([client], [], [], 0)[0]
                             or client.recv(1, socket.MSG_PEEK) != b"")
                except OSError:
                    alive = False
                if not alive:
                    disconnect = True
            if client is not None and disconnect:
                client.close()
                client = None
                command.clear()
                if partial:
                    logging.warning("dropped %d partially sent output bytes", len(partial))
                    partial.clear()
            if listener in readable:
                client, _ = listener.accept()
            if g4 in writable and command:
                del command[:g4.send(command)]
            if g4 in readable:
                data = g4.recv(4096)
                if not data:
                    logging.warning("G4 closed the connection (EOF)")
                    return
                output.extend(data)
                dropped = len(partial) + len(output) - LIMIT
                if dropped > 0:
                    oldest = min(dropped, len(partial))
                    del partial[:oldest]
                    del output[:dropped - oldest]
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
