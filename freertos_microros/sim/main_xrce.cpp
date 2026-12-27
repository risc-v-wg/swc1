// Connects the simulated board to a real XRCE agent on this computer (127.0.0.1:8888), and
// profiles the firmware. usage: Vsimtop [clocks]
//   PROF=file      write the clocks spent per code word and per data word (see prof.py)
//   BME_OFF=a BME_ON=b   the BME280 is not connected from clock a to b
//   PROF_AT=n      start the profile at the n-th data message (default 20)
#include "Vsimtop.h"
#include "verilated.h"
#include "enc_model.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

// 1MB at 0, scratch RAM, 1MB at 0x01000000
static const int NP = (2 << 18) + 4096;
static uint32_t code[NP], data[NP];
static int idx(uint32_t a) { return a < (1u << 20) ? a >> 2 : (a >> 24) == 3 ? (1 << 18) + (a >> 2 & 4095) : (a >> 20) == 16 ? (1 << 18) + 4096 + (a >> 2 & 0x3ffff) : -1; }
static uint32_t adr(int i) { return i < (1 << 18) ? i * 4 : i < (1 << 18) + 4096 ? 0x3000000 + (i - (1 << 18)) * 4 : 0x1000000 + (i - (1 << 18) - 4096) * 4; }

static const int replyId = getenv("REPLY_ID") ? strtol(getenv("REPLY_ID"), 0, 16) : 0x25;   // data writer of /swc1_reply
int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);     // +flash
    uint64_t maxcyc = argc > 1 ? strtoull(argv[1], 0, 0) : 300000000ull;
    const char *prof = getenv("PROF"); int profat = getenv("PROF_AT") ? atoi(getenv("PROF_AT")) : 20;
    int port = getenv("AGENT_PORT") ? atoi(getenv("AGENT_PORT")) : 8888;
    int s = socket(AF_INET, SOCK_DGRAM, 0); fcntl(s, F_SETFL, O_NONBLOCK);
    sockaddr_in ag = {}; ag.sin_family = AF_INET; ag.sin_port = htons(port); ag.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, (sockaddr *)&ag, sizeof ag);
    static Enc e; Vsimtop t; t.clk = 0; t.miso = argc > 2; /* init_qspicmd: 1 with +flash */ t.bme = 1; t.rst_n = 1; t.eval(); t.rst_n = 0; t.eval();
    for (int i = 0; i < 20; i++) { t.clk = !t.clk; t.eval(); }
    t.rst_n = 1;
    std::vector<std::pair<uint64_t, Bytes>> q; size_t qh = 0;   // network and agent take 0.5 ms
    int loss = getenv("LOSS") ? atoi(getenv("LOSS")) : 0;      // lose every LOSS-th datagram, both ways
    uint64_t cmdt = 0, rtts = 0, rttmax = 0, rttn = 0, npk = 0, lost = 0;
    uint64_t lasthb = 0, up = 0, down = 0, hbdrop = 0, bad = 0, wdata = 0, prof0 = 0, io = 0, nfetch = 0;
    uint64_t bmeoff = getenv("BME_OFF") ? strtoull(getenv("BME_OFF"), 0, 0) : 0, bmeon = getenv("BME_ON") ? strtoull(getenv("BME_ON"), 0, 0) : 0;   // unplug / plug in (clocks)
    int ci = -1, di = -1; bool dbusy = false, on = false; uint16_t bport = 0; int id = 0;
    while (!Verilated::gotFinish() && now < maxcyc) {
        if (bmeoff || bmeon) t.bme = !(now >= bmeoff && now < bmeon);
        t.clk = 1; t.eval(); t.clk = 0; t.eval(); now++;
        e.pins(t.spi_csn, t.spi_sck, t.spi_mosi); t.miso = e.miso;
        if (on) {
            if (t.i_req) { ci = idx(t.i_adr); nfetch++; }
            bool stall = dbusy || t.d_rreq || t.d_wreq;
            if (ci >= 0 && !stall) code[ci]++;
            if (t.d_rreq || t.d_wreq) { di = idx(t.d_rreq ? t.d_radr : t.d_wadr); dbusy = true; }
            if (dbusy) { if (di >= 0) data[di]++; else io++; if (t.d_rdone || t.d_wdone) dbusy = false; }
        }
        if (e.sent) {
            e.sent = false; const Bytes &f = e.tx;
            if (f.size() >= 42 && f[12] == 8 && f[13] == 6) {
                if (f[21] == 1 && !memcmp(&f[38], HIP, 4)) {        // who has the agent
                    Bytes r(f.begin() + 6, f.begin() + 12); add(r, HM, 6); put16(r, 0x806); put16(r, 1); put16(r, 0x800); put16(r, 0x604); put16(r, 2);
                    add(r, HM, 6); add(r, HIP, 4); add(r, &f[22], 10); e.deliver(r);
                }
            } else if (f.size() > 42 && f[23] == 17) {
                int n = (f[38] << 8 | f[39]) - 8; bport = f[34] << 8 | f[35];
                if (sum(&f[14], 20) || ((f[40] | f[41]) && sum(&f[34], n + 8, pseudo(DIP, HIP, n + 8)))) { bad++; continue; }
                if (n > 4 && f[46] == 7 && ++wdata == (uint64_t)profat && prof) { on = true; prof0 = now; }   // WRITE_DATA
                if (n >= 12 && f[46] == 7 && f[53] == replyId && cmdt) {       // reply to /swc1_cmd
                    uint64_t d = now - cmdt; rtts += d; rttn++; if (d > rttmax) rttmax = d; cmdt = 0;
                }
                if (loss && ++npk % loss == 0) { lost++; continue; }
                up++; send(s, &f[42], n, 0);
            }
        }
        if (qh < q.size() && now >= q[qh].first) e.deliver(q[qh++].second);
        if (now % 1000 == 0 && bport) {
            uint8_t b[2048]; int n = recv(s, b, sizeof b, 0);
            if (n > 0) {
                // The simulation runs ~25 times slower than the agent's clock: pass on its
                // heartbeats at the simulated 200 ms rate only.
                bool hb = n >= 8 && b[4] == 0x0b;
                if (hb && now - lasthb < 10000000) { hbdrop++; continue; }
                if (hb) lasthb = now;
                if (loss && ++npk % loss == 0) { lost++; continue; }
                if (b[4] == 9) cmdt = now;
                Bytes p; put16(p, 8888); put16(p, bport); put16(p, 8 + n); put16(p, 0); add(p, b, n);
                Bytes f; add(f, DM, 6); add(f, HM, 6); put16(f, 0x800); f.push_back(0x45); f.push_back(0); put16(f, 28 + n);
                put16(f, ++id); put16(f, 0); f.push_back(64); f.push_back(17); put16(f, 0); add(f, HIP, 4); add(f, DIP, 4);
                int c = sum(&f[14], 20); f[24] = c >> 8; f[25] = c; add(f, p.data(), p.size()); q.push_back({ now + 25000, f }); down++;
            }
        }
    }
    printf("\n[host] clk=%llu up=%llu down=%llu data=%llu agent_heartbeats_dropped=%llu bad_checksum=%llu enc_errors=%d\n",
           (unsigned long long)now, (unsigned long long)up, (unsigned long long)down, (unsigned long long)wdata, (unsigned long long)hbdrop, (unsigned long long)bad, e.bad);
    if (rttn) printf("[host] command to reply: avg %.1f max %.1f ms (%llu)\n", rtts / 50000.0 / rttn, rttmax / 50000.0, (unsigned long long)rttn);
    if (loss) printf("[host] %llu datagrams lost on purpose\n", (unsigned long long)lost);
    if (on) {
        FILE *fp = fopen(prof, "w"); fprintf(fp, "T %llu %llu %llu %llu\n", (unsigned long long)(now - prof0), (unsigned long long)io, (unsigned long long)nfetch, (unsigned long long)(wdata - profat));
        for (int i = 0; i < NP; i++) { uint32_t a = adr(i); if (code[i] || data[i]) fprintf(fp, "%x %u %u\n", a, code[i], data[i]); }
        fclose(fp);
    }
    return 0;
}
