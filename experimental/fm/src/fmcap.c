/*
 * fmcap - userspace AS-DMA capture from BAIC (FM audio via AP6212 PCM pins)
 *   DISC X2000, kernel 4.4.94, MIPS32
 *
 * Reads FM audio that the Broadcom module drives onto PCM pins
 * (PD02=BCLK, PD04=SDI, PD05=SYNC, chip = I2S master), captures it with the
 * Ingenic AS-DMA controller into a user ring, streams raw PCM to stdout.
 *
 * No kernel module: everything through /dev/mem + MIPS cacheflush syscall.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <time.h>

#define PAGE 4096
#define DMA_BASE   0x134d0000u
#define FIFO_BASE  0x134d1000u
#define BAIC_BASE  0x134d5000u

/* as-dma channel regs */
#define DBA(ch)  (0x00 + (ch) * 0x18)
#define DTC(ch)  (0x04 + (ch) * 0x18)
#define DCR(ch)  (0x08 + (ch) * 0x18)
#define DSR(ch)  (0x0c + (ch) * 0x18)
#define DCM(ch)  (0x10 + (ch) * 0x18)
#define DDA(ch)  (0x14 + (ch) * 0x18)
#define DGRR     0x100
#define DGER     0x104
#define AEER     0x108
#define AIPR     0x110

/* as fifo channel regs */
#define FAS(ch)  (0x00 + (ch) * 0x10)
#define FCR(ch)  (0x04 + (ch) * 0x10)
#define FFR(ch)  (0x08 + (ch) * 0x10)
#define FSR(ch)  (0x0c + (ch) * 0x10)

/* BAIC regs (offset within BAIC[n] window) */
#define BAIC_RCTL 0x00
#define BAIC_RCFG 0x04
#define BAIC_RDIV 0x08
#define BAIC_TLCR 0x20
#define BAIC_CCR  0x24

#define BAICCFG_MASTER     (1u << 0)
#define BAICCFG_NEG        (1u << 1)
#define BAICCFG_MODE_SFT   2
#define BAICCFG_MODE_I2S   (4u << 2)
#define BAICCFG_SS_SFT     8
#define BAICCFG_SS_16      (3u << 8)
#define BAICCFG_CHANNEL_SFT 17
#define BAICCFG_SLOT_SFT   24
#define BAICCCR_REN        (1u << 2)
#define BAICCCR_TEN        (1u << 3)

#define CH 4

struct desc {
	uint32_t w0;
	uint32_t dba;
	uint32_t ndoa;
	uint32_t dtc;
} __attribute__((packed));

static volatile uint32_t *dma, *fifo, *baic;
static int memfd = -1;

static inline void wr(volatile uint32_t *b, uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)((char *)b + off) = v;
}
static inline uint32_t rd(volatile uint32_t *b, uint32_t off)
{
	return *(volatile uint32_t *)((char *)b + off);
}

static void *map_phys(uint32_t phys, size_t len)
{
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, memfd, phys);
	if (p == MAP_FAILED) {
		fprintf(stderr, "mmap %08x failed: %s\n", phys, strerror(errno));
		exit(1);
	}
	return p;
}

/* MIPS cacheflush syscall: __NR_cacheflush = 4034 (o32) */
static void cache_flush(void *addr, size_t len)
{
	syscall(4034, addr, len, 3);
}

/*
 * No /proc/self/pagemap on this kernel, so physical addresses are discovered
 * by stamping a magic word into every page of our buffer and then scanning
 * physical RAM through /dev/mem for the run.
 */
#define MAGIC_BASE 0x464b4d4350000001ULL
#define MAGIC_STEP 0x9e3779b97f4a7c15ULL
#define RAM_SIZE   0x08000000u

static unsigned char *ram_map;

static void ram_map_init(void)
{
	ram_map = mmap(NULL, RAM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, memfd, 0);
	if (ram_map == MAP_FAILED) { perror("map ram"); exit(1); }
	fprintf(stderr, "ram[0]=%08x ram[1M]=%08x\n",
		*(volatile uint32_t *)ram_map,
		*(volatile uint32_t *)(ram_map + 0x100000));
}

static void *alloc_contig(size_t need, uint32_t *phys)
{
	size_t pages = need / PAGE;

	for (int attempt = 0; attempt < 8; attempt++) {
		unsigned char *base = mmap(NULL, need, PROT_READ | PROT_WRITE,
					   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (base == MAP_FAILED) { perror("alloc"); break; }
		for (size_t i = 0; i < pages; i++)
			*(uint64_t *)(base + i * PAGE) = MAGIC_BASE + i * MAGIC_STEP;
		mlock(base, need);
		long rc = syscall(4034, base, need, 3);
		fprintf(stderr, "flush rc=%ld stamp=%016llx (dram @ram_map says %016llx)\n",
			rc, (unsigned long long)*(uint64_t *)base,
			(unsigned long long)*(uint64_t *)ram_map);
		(void)rc;

		for (size_t p = 0; p + pages < RAM_SIZE / PAGE; p++) {
			unsigned char *rp = ram_map + p * PAGE;
			if (*(uint64_t *)rp != MAGIC_BASE)
				continue;
			size_t k;
			for (k = 1; k < pages; k++)
				if (*(uint64_t *)(rp + k * PAGE) !=
				    MAGIC_BASE + k * MAGIC_STEP)
					break;
			if (k == pages) {
				*phys = (uint32_t)(p * PAGE);
				fprintf(stderr, "buffer at phys %08x (%zu pages)\n",
					*phys, pages);
				return base;
			}
		}
		munmap(base, need);
	}
	fprintf(stderr, "no physically contiguous %zu bytes found\n", need);
	exit(1);
}

static void msleep(int ms)
{
	struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
	nanosleep(&ts, NULL);
}

int main(int argc, char **argv)
{
	int rate = 48000, periods = 8, period_bytes = 4096, seconds = 0;
	int fifo_words = 0x100, tsz = 3;	/* tsz=3 -> 16 words per burst */
	int init_only = 0;
	const char *outfile = NULL;
	uint32_t ccr, rcfg;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-r") && i + 1 < argc) rate = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-p") && i + 1 < argc) periods = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-b") && i + 1 < argc) period_bytes = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-t") && i + 1 < argc) seconds = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-o") && i + 1 < argc) outfile = argv[++i];
		else if (!strcmp(argv[i], "-d") && i + 1 < argc) fifo_words = strtol(argv[++i], 0, 0);
		else if (!strcmp(argv[i], "-z") && i + 1 < argc) tsz = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--init-only")) init_only = 1;
		else { fprintf(stderr, "unknown arg %s\n", argv[i]); return 1; }
	}
	(void)rate;

	memfd = open("/dev/mem", O_RDWR | O_SYNC);
	if (memfd < 0) { perror("/dev/mem"); return 1; }

	dma  = map_phys(DMA_BASE, PAGE);
	fifo = map_phys(FIFO_BASE, PAGE);
	baic = map_phys(BAIC_BASE + 0x1000 * CH, PAGE);

	size_t ring_bytes = (size_t)period_bytes * periods;
	uint32_t base_phys;
	ram_map_init();
	unsigned char *base = alloc_contig(PAGE + ring_bytes, &base_phys);
	struct desc *desc = (struct desc *)base;
	uint32_t desc_phys = base_phys;
	unsigned char *ring = base + PAGE;
	uint32_t ring_phys = base_phys + PAGE;

	int ts_bytes = (1 << (tsz + 1)) * 4;
	int bursts = period_bytes / ts_bytes;

	for (int i = 0; i < periods; i++) {
		desc[i].w0 = 1u | 2u | 4u | ((uint32_t)tsz << 4) | (1u << 8);
		desc[i].dba = ring_phys + i * period_bytes;
		desc[i].ndoa = desc_phys + ((i + 1) % periods) * sizeof(struct desc);
		desc[i].dtc = bursts;
	}
	/* descriptor page + our own magic writebacks must reach DRAM */
	cache_flush(base, PAGE + ring_bytes);

	fprintf(stderr, "ring phys=%08x len=%zu desc phys=%08x bursts=%d ts=%dB\n",
		ring_phys, ring_bytes, desc_phys, bursts, ts_bytes);

	/* ---- stop / reset channel ---- */
	wr(dma, DCR(CH), 0);
	wr(dma, DSR(CH), 0x3c);
	wr(fifo, FCR(CH), 0);
	wr(fifo, FCR(CH), 4);
	wr(baic, BAIC_CCR, 0);

	/* ---- BAIC receive config: I2S slave, 16bit, 2ch, slot2 ---- */
	rcfg = ((2 - 1) << BAICCFG_SLOT_SFT)      /* 2 slots (stereo) */
		| ((2u >> 1) << BAICCFG_CHANNEL_SFT)
		| BAICCFG_SS_16
		| BAICCFG_MODE_I2S;
	wr(baic, BAIC_RDIV, 0);
	wr(baic, BAIC_RCFG, rcfg);
	/* ICDC off, clk split off */
	wr(baic, BAIC_TLCR, 0);

	/* ---- FIFO ---- */
	wr(fifo, FAS(CH), fifo_words);
	wr(fifo, FFR(CH), ((uint32_t)(ts_bytes / 4) << 16) | (1u << 7));
	wr(fifo, FCR(CH), 1);

	/* ---- DMA channel ---- */
	wr(dma, DSR(CH), 0x3c);
	wr(dma, DCM(CH), 2);			/* TIE, descriptor mode */
	wr(dma, DDA(CH), desc_phys);
	(void)rd(dma, DDA(CH));
	wr(dma, DCR(CH), 1);			/* CTE */

	/* ---- start receiver ---- */
	ccr = rd(baic, BAIC_CCR);
	wr(baic, BAIC_CCR, ccr | BAICCCR_REN);

	int outfd = 1;
	if (init_only) {
		fprintf(stderr, "init done dba=%08x dsr=%08x fcr=%08x\n",
			rd(dma, DBA(CH)), rd(dma, DSR(CH)), rd(fifo, FCR(CH)));
		return 0;
	}
	if (outfile) {
		outfd = open(outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (outfd < 0) { perror(outfile); return 1; }
	}

	/* stream ring -> stdout */
	uint32_t last = rd(dma, DBA(CH));
	uint32_t consumed = last;
	time_t t0 = time(NULL);
	long total = 0;

	for (;;) {
		msleep(5);
		uint32_t now = rd(dma, DBA(CH));
		if (now < ring_phys || now > ring_phys + ring_bytes)
			continue;
		uint32_t have = (now >= consumed) ? (now - consumed) : (ring_bytes - (consumed - ring_phys));
		if (have > ring_bytes) have = ring_bytes;

		uint32_t off = consumed - ring_phys;
		while (have) {
			uint32_t chunk = have;
			if (off + chunk > ring_bytes) chunk = ring_bytes - off;
			cache_flush(ring + off, chunk);
			if (write(outfd, ring + off, chunk) != (ssize_t)chunk) {
				perror("write"); goto done;
			}
			total += chunk;
			off = (off + chunk) % ring_bytes;
			have -= chunk;
			consumed = ring_phys + off;
		}
		if (seconds && (time(NULL) - t0) >= seconds)
			break;
	}
done:
	fprintf(stderr, "captured %ld bytes\n", total);

	/* ---- stop ---- */
	wr(fifo, FCR(CH), 0);
	wr(baic, BAIC_CCR, 0);
	wr(dma, DCR(CH), 0);
	wr(dma, DSR(CH), 0x3c);
	if (outfd != 1) close(outfd);
	return 0;
}
