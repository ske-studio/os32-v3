from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check("pci_resource_match", ["sys/dev/pci/pci_resource_match.c",
                                      "sys/dev/pci/pci_decode.c"],
               cflags=["-DHAVE_PCI_RESOURCE_MATCH"])
