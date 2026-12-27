"""bin -> nibble hex for psram_model ({byte address, half}: low nibble first).
The rest of the 1MB is filled with random data, like PSRAM after power on."""
import random, sys
d = open(sys.argv[1], "rb").read()
random.seed(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
d += bytes(random.getrandbits(8) for _ in range((1 << 20) - len(d)))
with open(sys.argv[2], "w") as f:
    f.write("\n".join("%x\n%x" % (b & 15, b >> 4) for b in d) + "\n")
