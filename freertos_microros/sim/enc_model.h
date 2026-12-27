// ENC424J600 model (the SPI instructions the driver uses) and frame helpers for the test hosts
#ifndef ENC_MODEL_H
#define ENC_MODEL_H
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
typedef std::vector<uint8_t> Bytes;
static uint64_t now;                       // CPU clocks

struct Enc {
    uint8_t mem[0x6000]; uint8_t reg[256];
    int bit, nbyte, pkts; uint8_t in, op, addr, out; bool sck, cs, miso;
    uint16_t ptr; uint16_t head; Bytes tx; uint64_t txdone; bool txpend; int bad;
    Enc() { memset(this, 0, offsetof(Enc, tx)); txpend = false; txdone = 0; bad = 0; cs = true; reset(); }
    uint16_t r16(int a) { return reg[a] | reg[a + 1] << 8; }
    void w16(int a, uint16_t v) { reg[a] = v; reg[a + 1] = v >> 8; }
    void reset() {
        memset(reg, 0, sizeof reg); pkts = 0;
        const uint8_t m[6] = { 0x00, 0x04, 0xa3, 0x12, 0x34, 0x56 };
        memcpy(reg + 0x64, m, 2); memcpy(reg + 0x62, m + 2, 2); memcpy(reg + 0x60, m + 4, 2);
    }
    uint8_t rdreg(int a) {
        if (a == 0x1a) return pkts;
        if (a == 0x1b) return 0x15;        // CLKRDY, PHYDPX, PHYLNK
        return reg[a];
    }
    bool rxen() { return reg[0x1e] & 1; }
    void bump(uint16_t &p) { if (++p == 0x6000) p = r16(0x04); }
    void wrreg(int a, uint8_t v, int mode) {   // 0 write 1 set 2 clear
        uint8_t n = mode == 0 ? v : mode == 1 ? reg[a] | v : reg[a] & ~v;
        reg[a] = n;
        if (a == 0x04 || a == 0x05) head = r16(0x04);
        if (a == 0x1f && mode == 1 && (v & 1)) { reg[a] &= ~1; if (pkts) pkts--; else bad++; }
        if (a == 0x1e && mode == 1 && (v & 2)) {
            int st = r16(0x00), len = r16(0x02);
            tx.assign(mem + st, mem + st + len);
            txdone = now + 50 * (len < 60 ? 64 + 20 : len + 24) * 8 / 100 + 50; // 100 Mbps
            txpend = true;
        }
    }
    // Returns the byte to send during the next byte time.
    uint8_t byte(uint8_t b) {
        int n = nbyte++;
        if (n == 0) { op = b; 
            if (op == 0xca) reset();
            else if (op == 0x2c) { ptr = r16(0x8a); }
            else if (op == 0x2a) ptr = r16(0x88);
            else if (op != 0x20 && op != 0x22 && op != 0x24 && op != 0x26) { bad++; printf("[enc] unknown opcode %02x\n", op); }
        } else if (op == 0x2a) { mem[ptr] = b; ptr = (ptr + 1) % 0x6000; return 0; }
        else if (op >= 0x20 && op <= 0x26) {
            if (n == 1) addr = b;
            else if (op != 0x20) wrreg((addr + n - 2) & 255, b, op == 0x22 ? 0 : op == 0x24 ? 1 : 2);
            if (op == 0x20) return rdreg((addr + n - 1) & 255);
        }
        if (op == 0x2c) { uint8_t v = mem[ptr]; bump(ptr); return v; }
        return 0;
    }
    void pins(bool c, bool k, bool d) {
        if (c) { bit = 0; nbyte = 0; out = 0; miso = false; }
        else if (cs) { miso = false; }
        else if (k && !sck) { in = in << 1 | d; if (++bit == 8) { bit = 0; out = byte(in); } }
        else if (!k && sck) { miso = out >> 7; out <<= 1; }
        cs = c; sck = k;
        if (txpend && now >= txdone) { txpend = false; reg[0x1e] &= ~2; sent = true; }
    }
    bool sent = false;
    bool deliver(Bytes f) {                // frame without CRC
        while (f.size() < 60) f.push_back(0);
        for (int i = 0; i < 4; i++) f.push_back(0xcc);
        uint16_t start = head, p = head; Bytes h(8);
        h[2] = f.size(); h[3] = f.size() >> 8; h[4] = 0x80;
        int tot = 8 + f.size(); tot += tot & 1;
        int next = start + tot; if (next >= 0x6000) next = next - 0x6000 + r16(0x04);
        h[0] = next; h[1] = next >> 8;
        for (uint8_t b : h) { mem[p] = b; bump(p); }
        for (uint8_t b : f) { mem[p] = b; bump(p); }
        head = next; pkts++; return true;
    }
};

static const uint8_t HM[6] = { 2, 0, 0, 0, 0, 1 }, DM[6] = { 0x00, 0x04, 0xa3, 0x12, 0x34, 0x56 };
static const uint8_t HIP[4] = { 192, 168, 0, 10 }, DIP[4] = { 192, 168, 0, 221 };
static uint16_t sum(const uint8_t *p, int n, uint32_t s = 0) {
    for (int i = 0; i < n; i++) s += i & 1 ? p[i] : p[i] << 8;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return ~s;
}
static void put16(Bytes &b, int v) { b.push_back(v >> 8); b.push_back(v); }
static void add(Bytes &b, const uint8_t *p, int n) { b.insert(b.end(), p, p + n); }
static uint32_t pseudo(const uint8_t *s, const uint8_t *d, int n) {
    uint32_t v = 17 + n; for (int i = 0; i < 4; i += 2) v += (s[i] << 8 | s[i+1]) + (d[i] << 8 | d[i+1]); return v;
}
#endif
