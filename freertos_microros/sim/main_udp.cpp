// Test host for the UDP echo firmware: sends ARP, ping and UDP datagrams and checks the replies.
#include "Vsimtop.h"
#include "verilated.h"
#include "enc_model.h"

static Bytes ip(int proto, const Bytes &pl) {
    static int id; Bytes f; add(f, DM, 6); add(f, HM, 6); put16(f, 0x800);
    f.push_back(0x45); f.push_back(0); put16(f, 20 + pl.size()); put16(f, ++id); put16(f, 0);
    f.push_back(64); f.push_back(proto); put16(f, 0); add(f, HIP, 4); add(f, DIP, 4);
    int c = sum(&f[14], 20); f[24] = c >> 8; f[25] = c;
    add(f, pl.data(), pl.size()); return f;
}
static Bytes arp() {
    Bytes f(6, 0xff); add(f, HM, 6); put16(f, 0x806); put16(f, 1); put16(f, 0x800); put16(f, 0x604); put16(f, 1);
    add(f, HM, 6); add(f, HIP, 4); f.insert(f.end(), 6, 0); add(f, DIP, 4); return f;
}
static Bytes data(int n, int seed) { Bytes d(n); for (int i = 0; i < n; i++) d[i] = i * 7 + seed * 31 + (i >> 8); return d; }
static Bytes ping(int n) {
    Bytes p; put16(p, 0x800); put16(p, 0); put16(p, 0x77); put16(p, 1); Bytes d = data(n, 3); add(p, d.data(), n);
    int c = sum(p.data(), p.size()); p[2] = c >> 8; p[3] = c; return ip(1, p);
}
static Bytes udp(int n, int seed, int sport) {
    Bytes p; put16(p, sport); put16(p, 7777); put16(p, 8 + n); put16(p, 0); Bytes d = data(n, seed); add(p, d.data(), n);
    int c = sum(p.data(), p.size(), pseudo(HIP, DIP, p.size())); if (!c) c = 0xffff; p[6] = c >> 8; p[7] = c; return ip(17, p);
}
static bool okip(const Bytes &f, int proto, int pl) {
    return (int)f.size() >= 34 + pl && !memcmp(&f[0], HM, 6) && !memcmp(&f[6], DM, 6) && f[12] == 8 && f[13] == 0 &&
        sum(&f[14], 20) == 0 && f[23] == proto && (f[16] << 8 | f[17]) == 20 + pl && !memcmp(&f[26], DIP, 4) && !memcmp(&f[30], HIP, 4);
}
struct Test { int kind, n; };              // 0 ARP, 1 ping, 2 UDP, 3 burst of 4 UDP, 4 quiet
static bool check(const Test &t, const Bytes &f, int seed, int sport) {
    if (t.kind == 0) return f.size() >= 42 && f[12] == 8 && f[13] == 6 && f[21] == 2 && !memcmp(&f[22], DM, 6) && !memcmp(&f[28], DIP, 4) && !memcmp(&f[32], HM, 6);
    Bytes d = data(t.n, t.kind == 1 ? 3 : seed);
    if (!okip(f, t.kind == 1 ? 1 : 17, 8 + t.n) || (t.n && memcmp(&f[42], &d[0], t.n))) return false;
    if (t.kind == 1) return f[34] == 0 && sum(&f[34], 8 + t.n) == 0;
    return (f[34] << 8 | f[35]) == 7777 && (f[36] << 8 | f[37]) == sport &&
        ((f[40] | f[41]) == 0 || sum(&f[34], 8 + t.n, pseudo(DIP, HIP, 8 + t.n)) == 0);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    uint64_t maxcyc = argc > 1 ? strtoull(argv[1], 0, 0) : 500000000ull;
    uint64_t noenc = getenv("NOENC") ? 60000000 : 0;   // module connected only after this time
    static Enc e; Vsimtop t; t.clk = 0; t.miso = 0; t.rst_n = 1; t.eval(); t.rst_n = 0; t.eval();
    for (int i = 0; i < 20; i++) { t.clk = !t.clk; t.eval(); }
    t.rst_n = 1;
    std::vector<Test> ts = { {0,0},{1,56},{2,1},{2,16},{2,100},{2,512},{2,1024},{2,1472},{3,64},{2,0},{1,1000},{2,1472},{3,700} };
    for (int i = 0; i < 12; i++) ts.push_back({ 2, 1 + (i * 347) % 1472 });   // also wraps the 22 KB RX ring
    ts.push_back({3,1472});
    int part = 0, parts = 1;               // PART=i/n: run every n-th test (ARP always first)
    if (getenv("PART")) sscanf(getenv("PART"), "%d/%d", &part, &parts);
    if (parts > 1) { std::vector<Test> u = { ts[0] }; for (size_t i = 1; i < ts.size(); i++) if ((int)i % parts == part) u.push_back(ts[i]); ts = u; }
    bool flood = getenv("FLOOD");          // next datagram as soon as the reply is out
    if (flood) { ts.assign(1, { 0, 0 }); ts.insert(ts.end(), 20, { 2, 700 }); }
    size_t k = 0; int want = 0, got = 0, fail = 0; uint64_t t0 = 0, idle = 0; bool ready = false;
    const char *nm[] = { "arp ", "ping", "udp ", "burst" };
    while (!Verilated::gotFinish() && now < maxcyc) {
        t.clk = 1; t.eval(); t.clk = 0; t.eval(); now++;
        e.pins(t.spi_csn, t.spi_sck, t.spi_mosi); t.miso = e.miso & (now >= noenc);
        if (!ready) { if (e.rxen()) { ready = true; idle = now + 3000000; } continue; }
        if (want == 0 && now >= idle) {
            if (k == ts.size()) break;
            Test &x = ts[k]; want = x.kind == 3 ? 4 : 1; got = 0; t0 = now;
            for (int i = 0; i < want; i++)
                e.deliver(x.kind == 0 ? arp() : x.kind == 1 ? ping(x.n) : udp(x.n, k + i, 40000 + k + i));
        }
        if (e.sent) {
            e.sent = false;
            if (!want) { printf("[host] unexpected frame, %zu bytes, type %02x%02x\n", e.tx.size(), e.tx[12], e.tx[13]); continue; }
            bool ok = check(ts[k], e.tx, k + got, 40000 + k + got);
            if (!ok) fail++;
            got++;
            if (got == want) {
                printf("[host] %s %4d bytes x%d: %s  %.1f ms\n", nm[ts[k].kind], ts[k].n, want, fail ? "NG" : "ok", (now - t0) / 50000.0);
                fflush(stdout); want = 0; k++; idle = now + 137000 + (k * 97003) % 500000;
                if (flood) idle = now;   // vary the phase to the tick
            }
        }
        if (want && now - t0 > 150000000) { printf("[host] %s %d bytes: NO REPLY (%d of %d)\n", nm[ts[k].kind], ts[k].n, got, want); fail++; break; }
    }
    // let the statistics line come out
    for (uint64_t end = now + 30000000; now < end && !Verilated::gotFinish(); now++) {
        t.clk = 1; t.eval(); t.clk = 0; t.eval(); e.pins(t.spi_csn, t.spi_sck, t.spi_mosi); t.miso = e.miso;
    }
    bool pass = k == ts.size() && !fail && !e.bad && e.pkts == 0;
    printf("\n[host] tests %zu/%zu fail=%d enc_errors=%d pending=%d clk=%llu\nUDP TEST %s\n", k, ts.size(), fail, e.bad, e.pkts,
           (unsigned long long)now, pass ? "PASSED" : "FAILED");
    return !pass;
}
