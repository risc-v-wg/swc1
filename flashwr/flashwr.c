/*
 * swc1 Flash writer
 *   Runs on scratch RAM (0x0300_0000, 12KB) and writes data received
 *   from the UART into the serial flash on CS0 (flash address 0 = CPU 0x0).
 *
 * Why hex text instead of binary:
 *   While the CPU is running, every received byte is still passed to the
 *   UART monitor, and 0x03 (Ctrl-C) stops the CPU. Binary data could contain
 *   0x03, so all data is sent as ASCII hex.
 *
 * Protocol (PC -> swc1 uses only [0-9a-fA-F], ' ', ';', CR/LF):
 *
 *   swc1 : "\r\nFLASHWR READY\r\n"
 *   PC   : "<len> <sum>;"          len = bytes to write (hex 8 digits),
 *                                  sum = len  (check word)
 *   swc1 : "L<len>\r\n"            accepted  (or "R..." = resend, 'X' = bad length)
 *          'e' x N                 one per erased 4KB sector
 *          'G'                     ready for data
 *   PC   : "<adr> <w0> <w1> ... <wn-1> <sum>;"
 *                                  adr = flash address of w0 (must be the next one)
 *                                  n = min(64, remaining words)  (one 256B page max)
 *                                  wN = 32bit word, same as od -tx4 output
 *                                       (little endian: low byte -> lower address)
 *                                  sum = adr + w0 + ... + wn-1 (mod 2^32)
 *   swc1 : '.'   written and verified
 *          "R<reason> <a> <b>\r\n=<received chars>\r\n"
 *                receive error : nothing written, resend (see reject())
 *                reason a : address mismatch, PC restarts from address <a>
 *          '!'   verify error (written but read-back mismatch)
 *   ... repeat until all words are sent ...
 *   swc1 : "\r\nDONE <len>\r\n"  then back to "FLASHWR READY"
 *
 * Each word is written with one page-program (4 bytes) by the QSPI
 * controller's serial flash write mode (0xC000F428). Words that are
 * 0xFFFFFFFF are skipped (the sector is already erased).
 */

#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(a))

#define UART_TX       0xC000FC00u
#define UART_TXFULL   0xC000FC04u
#define UART_RX       0xC000FC0Cu
#define UART_RXEC     0xC000FC10u   /* 1: disable echo back while running */
#define INT_ENABLE    0xC000FA00u
#define INT_STATUS    0xC000FA04u    /* [0] rx  write 0 : clear, 1 : keep */
#define QSPI_FLWRITE  0xC000F428u
#define FRC_LO        0xC000F800u    /* free run counter (clk) */
#define FRC_CTRL      0xC000F810u

#define FLW_NORMAL    0x00u
#define FLW_PROG      0x01u          /* CS0 page program (02h) */
#define FLW_ERASE     0x11u          /* CS0 sector erase (20h, 4KB) */

#define RX_VALID      0x100u
#define RX_OVERRUN    0x200u

#ifndef FLASH_BASE
#define FLASH_BASE    0x00000000u    /* flash is mapped from 0x0 */
#endif
#ifndef FLASH_SIZE
#define FLASH_SIZE    0x01000000u    /* CS0 window : 16MB */
#endif
#ifndef VERIFY
#define VERIFY        1
#endif

#define SECTOR_SHIFT  12             /* 4KB */
#define SECTOR_SIZE   (1u << SECTOR_SHIFT)
#define CHUNK_WORDS   64             /* 256B per record */

/* ---------------------------------------------------------------- */
/* low level access (replaced by mocks in the PC test build)        */
/* ---------------------------------------------------------------- */
#ifndef HOST_TEST
static inline uint32_t io_rd(uint32_t a) { return REG(a); }
static inline void io_wr(uint32_t a, uint32_t d) { REG(a) = d; }
static inline void fl_wr(uint32_t a, uint32_t d) { REG(a) = d; }
static inline uint32_t fl_rd(uint32_t a) { return REG(a); }
#else
uint32_t io_rd(uint32_t a);
void io_wr(uint32_t a, uint32_t d);
void fl_wr(uint32_t a, uint32_t d);
uint32_t fl_rd(uint32_t a);
#endif

/* ---------------------------------------------------------------- */
/* UART                                                             */
/* ---------------------------------------------------------------- */
static void uputc(char c)
{
	while (io_rd(UART_TXFULL) & 1)
		;
	io_wr(UART_TX, (uint32_t)(unsigned char)c);
}

static void uputs(const char *s)
{
	while (*s)
		uputc(*s++);
}

static void uputhex(uint32_t v)
{
	for (int i = 28; i >= 0; i -= 4) {
		uint32_t n = (v >> i) & 0xf;
		uputc((char)(n < 10 ? '0' + n : 'a' + n - 10));
	}
}

static int hexval(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static int rec_nw;                  /* words received in the last record */
static int rec_nc;                  /* chars received in the last record */
static char rec_err;                /* 0, 'o' overrun, 'w' short word, 'f' too many words */

#define RAW_MAX  ((CHUNK_WORDS + 2) * 9 + 32)
static unsigned char raw[RAW_MAX];

/*
 * UART rx : do NOT poll the VALID bit of 0xC000FC0C. Every read clears it, and
 * when a character arrives in the same cycle as the (delayed) read the clear
 * wins (io_uart_out.v), so the character is silently lost; a tight polling
 * loop can lock to the character period and lose bursts.
 * Instead poll the rx interrupt status (0xC000FA04 bit0): set by the same rx
 * pulse, not cleared by reads, cleared by us right after it is seen.
 * It latches only when mie.MEIE = 1 and 0xFA00 bit0 = 1 (mstatus.MIE = 0, so
 * no interrupt is taken). 0xFC0C bit9 still tells a character was overwritten
 * before it was read (CPU too slow).
 *
 * Receive one record "<w0> <w1> ... <wk>;" into buf.
 * Phase 1 only stores characters (keeps the per-character work minimal, the
 * rx register holds one character only); phase 2 parses the hex words.
 * Returns number of words (sum word included) or -1 on error.
 */
static int recv_record(uint32_t *buf, int maxw)
{
	int nw = 0, nd = 0, nc = 0, n;
	uint32_t w = 0, flags = 0;
	char err = 0;

	/* phase 1 : receive until ';' */
	for (;;) {
		uint32_t v;
		while ((io_rd(INT_STATUS) & 1) == 0)
			;
		io_wr(INT_STATUS, 0x6);         /* clear rx, keep int0 / rx2 */
		v = io_rd(UART_RX);
		flags |= v;
		if (nc < RAW_MAX)
			raw[nc] = (unsigned char)v;
		nc++;
		if ((v & 0xff) == ';')
			break;
	}

	/* phase 2 : parse */
	n = nc < RAW_MAX ? nc : RAW_MAX;
	for (int i = 0; i < n; i++) {
		int h = hexval(raw[i]);
		if (h >= 0) {
			w = (w << 4) | (uint32_t)h;
			if (++nd == 8) {
				if (nw < maxw)
					buf[nw] = w;
				else if (!err)
					err = 'f';
				nw++;
				nd = 0;
				w = 0;
			}
		} else if (nd != 0) {
			if (!err)
				err = 'w';      /* short word */
			nd = 0;
			w = 0;
		}
	}
	if (nc > RAW_MAX && !err)
		err = 'f';
	if (flags & RX_OVERRUN)
		err = 'o';
	rec_nw = nw;
	rec_nc = nc;
	rec_err = err;
	return err ? -1 : nw;
}

/* drop anything received so far : called just before every response,
 * the PC sends the next record only after it got the response */
static void rx_flush(void)
{
	io_rd(UART_RX);
	io_wr(INT_STATUS, 0x6);
}

/* resend request :
 *   "R<reason> <a> <b>\r\n=<received chars>\r\n"
 *   reason o overrun, w short word, f too many words : a = words, b = chars
 *          n word count, s sum                       : a = words, b = chars
 *          a address mismatch                        : a = expected, b = received */
static void reject(char reason, uint32_t a, uint32_t b)
{
	int n = rec_nc < RAW_MAX ? rec_nc : RAW_MAX;

	rx_flush();
	uputc('R');
	uputc(reason);
	uputc(' ');
	uputhex(a);
	uputc(' ');
	uputhex(b);
	uputs("\r\n=");
	for (int i = 0; i < n; i++) {
		unsigned char c = raw[i];
		uputc((c >= 0x20 && c < 0x7f) ? (char)c : '?');
	}
	uputs("\r\n");
}

static void reject_rec(char reason)
{
	reject(rec_err ? rec_err : reason, (uint32_t)rec_nw, (uint32_t)rec_nc);
}

/* sum check : last word == sum of the others */
static int check_sum(const uint32_t *buf, int n)
{
	uint32_t s = 0;
	for (int i = 0; i < n - 1; i++)
		s += buf[i];
	return s == buf[n - 1];
}

/* ---------------------------------------------------------------- */
/* flash                                                            */
/* ---------------------------------------------------------------- */
static void flash_erase(uint32_t adr)
{
	io_wr(QSPI_FLWRITE, FLW_ERASE);
	fl_wr(adr, 0);                  /* erases the 4KB sector of adr; waits BUSY */
	io_wr(QSPI_FLWRITE, FLW_NORMAL);
}

/* write n words; returns 0 if OK, 1 on verify error */
static int flash_write(uint32_t adr, const uint32_t *buf, int n)
{
	io_wr(QSPI_FLWRITE, FLW_PROG);
	for (int i = 0; i < n; i++) {
		if (buf[i] != 0xffffffffu)
			fl_wr(adr + ((uint32_t)i << 2), buf[i]);   /* 4B page program */
	}
	io_wr(QSPI_FLWRITE, FLW_NORMAL);
#if VERIFY
	for (int i = 0; i < n; i++) {
		if (fl_rd(adr + ((uint32_t)i << 2)) != buf[i])
			return 1;
	}
#endif
	return 0;
}

/* ---------------------------------------------------------------- */
/* main                                                             */
/* ---------------------------------------------------------------- */
static uint32_t rbuf[CHUNK_WORDS + 2];

static void session(void)
{
	uint32_t len, nwords, nsect, adr, done;
	int n;

	uputs("\r\nFLASHWR READY\r\n");

	/* 1) length record */
	for (;;) {
		n = recv_record(rbuf, 2);
		if (n == 2 && check_sum(rbuf, 2))
			break;
		reject_rec(n == 2 ? 's' : 'n');
	}
	len = rbuf[0];
	rx_flush();
	if (len == 0 || len > FLASH_SIZE - FLASH_BASE) {
		uputc('X');
		return;
	}
	uputc('L');
	uputhex(len);
	uputs("\r\n");

	nwords = (len + 3) >> 2;
	nsect = (len + SECTOR_SIZE - 1) >> SECTOR_SHIFT;

	/* 2) erase all 4KB sectors covering len */
	adr = FLASH_BASE;
	for (uint32_t s = 0; s < nsect; s++) {
		flash_erase(adr);
		adr += SECTOR_SIZE;
		uputc('e');
	}

	/* 3) data records "<adr> <w0> ... <sum>;", written 4 bytes at a time */
	rx_flush();
	uputc('G');
	adr = FLASH_BASE;
	done = 0;
	while (done < nwords) {
		uint32_t want = nwords - done;
		if (want > CHUNK_WORDS)
			want = CHUNK_WORDS;
		n = recv_record(rbuf, CHUNK_WORDS + 2);
		if (n < 0) {
			reject_rec(0);
			continue;
		}
		if (n >= 2 && check_sum(rbuf, n) && rbuf[0] != adr) {
			reject('a', adr, rbuf[0]);      /* PC resyncs to adr */
			continue;
		}
		if (n != (int)want + 2) {
			reject_rec('n');
			continue;
		}
		if (!check_sum(rbuf, n)) {
			reject_rec('s');
			continue;
		}
		/* adr walks over 4KB sector boundaries (all pre-erased) */
		n = flash_write(adr, rbuf + 1, (int)want);
		rx_flush();
		uputc(n ? '!' : '.');
		adr += want << 2;
		done += want;
	}

	uputs("\r\nDONE ");
	uputhex(len);
	uputs("\r\n");
}

/* ---------------------------------------------------------------- */
/* speed check : clk cycles for 64 accesses, printed at start-up     */
/* ---------------------------------------------------------------- */
static volatile uint32_t bench_mem;

static void bench(void)
{
	uint32_t t0, t1, base, ior, iow, mem, loop;

	io_wr(FRC_CTRL, 3);             /* reset + run */
	t0 = io_rd(FRC_LO);
	t1 = io_rd(FRC_LO);
	base = t1 - t0;                 /* one FRC read */

	t0 = io_rd(FRC_LO);
	for (int i = 0; i < 64; i++)
		(void)io_rd(UART_TXFULL);
	t1 = io_rd(FRC_LO);
	ior = t1 - t0 - base;

	t0 = io_rd(FRC_LO);
	for (int i = 0; i < 64; i++)
		io_wr(UART_RXEC, 1);
	t1 = io_rd(FRC_LO);
	iow = t1 - t0 - base;

	t0 = io_rd(FRC_LO);
	for (int i = 0; i < 64; i++)
		(void)bench_mem;
	t1 = io_rd(FRC_LO);
	mem = t1 - t0 - base;

	t0 = io_rd(FRC_LO);
	for (volatile int i = 0; i < 64; i++)
		;
	t1 = io_rd(FRC_LO);
	loop = t1 - t0 - base;

	uputs("\r\nBENCH(clk/64) frc ");
	uputhex(base);
	uputs(" io_rd ");
	uputhex(ior);
	uputs(" io_wr ");
	uputhex(iow);
	uputs(" mem_rd ");
	uputhex(mem);
	uputs(" loop ");
	uputhex(loop);
}

int main(void)
{
#ifndef HOST_TEST
	/* rx status latch needs mie.MEIE; keep mstatus.MIE = 0 (no interrupt) */
	__asm__ volatile ("csrci mstatus, 8");
	__asm__ volatile ("csrs mie, %0" :: "r"(1u << 11));
#endif
	io_wr(INT_ENABLE, 1);           /* rx status latch only (MIE = 0) */
	io_wr(UART_RXEC, 1);            /* no echo back of received data */
	io_wr(QSPI_FLWRITE, FLW_NORMAL);
	io_rd(UART_RX);                 /* clear rx flags */
	io_wr(INT_STATUS, 0);           /* clear stale status */
	bench();

	for (;;)
		session();
	return 0;
}
