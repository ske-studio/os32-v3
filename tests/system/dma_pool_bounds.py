from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "dma_pool_bounds",
        ["sys/kern/mm/dma_pool.c", "sys/kern/mm/dma_pool_math.c", "lib/dma_contract.c"],
        cflags=("-iquote", "tests/support/fixtures/pcm_route"),
    )
