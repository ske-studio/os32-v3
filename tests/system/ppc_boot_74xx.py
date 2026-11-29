"""Observe 7400 and 7410 startup through the shared boot check."""
import sys

from ppc_boot import main


if __name__ == "__main__":
    main(*sys.argv[1:], ("7400", "7410"))
