"""mac99 UART0 duplex pipe."""
import os
import select


class Uart:
    ending = b"\r"

    def __init__(self, directory, process=None):
        self.process = process
        self.rx = os.open(directory / "uart.out", os.O_RDONLY | os.O_NONBLOCK)
        try:
            self.tx = os.open(directory / "uart.in", os.O_WRONLY | os.O_NONBLOCK)
        except OSError:
            os.close(self.rx)
            raise

    def ready(self, timeout):
        """Wait outside the session lock until a read would not block."""
        return bool(select.select([self.rx], [], [], timeout)[0]) or (
            self.process is not None and self.process.poll() is not None)

    def read(self):
        if select.select([self.rx], [], [], 0)[0]:
            return os.read(self.rx, 4096)
        if self.process and self.process.poll() is not None:
            return b""
        return None

    def decode(self, raw):
        return raw, b""

    def write(self, data):
        return os.write(self.tx, data)

    def close(self):
        os.close(self.tx)
        os.close(self.rx)
