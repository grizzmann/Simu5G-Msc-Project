"""Check application delivery, independently of simulation fingerprints."""
import sys
from pathlib import Path

for line in Path(sys.argv[1]).read_text().splitlines():
    fields = line.split()
    if (len(fields) == 4 and fields[0] == "scalar"
            and fields[1].endswith(".ue[0].app[0]") and fields[2] == "bytesRcvd"):
        received = float(fields[3])
        if received != 50000:
            raise SystemExit(f"NTN TCP delivery FAILED: {received} bytes, expected 50000")
        print("NTN TCP delivered 50000 bytes PASS")
        break
else:
    raise SystemExit("NTN TCP delivery FAILED: missing receiver byte count")
