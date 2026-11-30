"""期待の出所: PPC_FD_BOOT_STAGEC_DESIGN.md §2・§3・§5。"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.ppc_of_loader import verify_client
from tests.support.media import main


def verify(config):
    for dma in (False, True):
        verify_client(network=True, dma=dma)


if __name__ == "__main__":
    main(lambda config: None, verify)
