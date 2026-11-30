"""Run the boot command and B ISR with the sample-clock OPNA and the V86 IRQ model."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.irq12_delivery import verify
from tests.support.media import main, run

ARCHIVE = Path("build/out/opna/pic/target/i386-os32-snd/release/libos32_opna.a")

if __name__ == "__main__":
    main(lambda config: run("make", str(ARCHIVE.resolve())),
         lambda config: verify(config, ARCHIVE))
