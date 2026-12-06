/*
 * fmcap_mod.c - AS audio engine capture probe for BAIC4 (FM PCM pins PD02/04/05)
 * v2: NDES (single-address) DMA so DTC is directly observable,
 *     tsz/FTH per kernel truth (tsz=4 -> 32 words = 128B burst, FTH=32 words),
 *     fmtcov indexed by DAI id (not FIFO channel).
 *
 * Vendor ground truth (as-dma.h / as-dma.c):
 *   desc0: ltie:1 tie:1 link:1 lte:1 tsz:3 rsvd:1 bai:1 | dba | ndoa | dtc
 *   DCM: NDES bit31, BAI bit8, TSZ [6:4], TIE bit1
 *   start: DSR write, DCM update, DDA=desc phy, read DDA, fmtcov on,
 *          DCR=CTE(bit0), FCR=FIFO_EN(bit0)
 */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/clk.h>
#include <linux/device.h>

static int dai_id = 4;
module_param(dai_id, int, 0644);
static int dma_ch = 9;
module_param(dma_ch, int, 0644);
static int fifo_ch = 9;
module_param(fifo_ch, int, 0644);
static bool master;
module_param(master, bool, 0644);
static bool tx;
module_param(tx, bool, 0644);
static int ss = 32;
module_param(ss, int, 0644);
static int tsz_code = 4;	/* 1=4w 2=8w 3=16w 4=32w */
module_param(tsz_code, int, 0644);
static int fth_words = 32;
module_param(fth_words, int, 0644);
static int cap_bytes = 65536;
module_param(cap_bytes, int, 0644);
static int scan;
module_param(scan, bool, 0644);
static bool ndes = true;
module_param(ndes, bool, 0644);
static bool fifo_scan;
module_param(fifo_scan, bool, 0644);
static bool clk_on = true;
module_param(clk_on, bool, 0644);
static int mux_sel = 0x14;
module_param(mux_sel, int, 0644);
static bool dsp_scan;
module_param(dsp_scan, bool, 0644);
static int div_val = 0x00080003;	/* BCLKDIV=8 (12.288M/8=1.536M), SYNLDIV=3 */
module_param(div_val, int, 0644);
static int sysclk_hz = 12288000;
module_param(sysclk_hz, int, 0644);
static bool watch;
module_param(watch, bool, 0644);

static int wait_ms = 1200;
module_param(wait_ms, int, 0644);

/* enable TEN together with REN in master mode (clock source test) */
static int ccr_ten = 1;
module_param(ccr_ten, int, 0644);

#define DESC_OFF	0x10000
#define TOTAL_BYTES	0x12000

#define DMA_BASE	0x134d0000
#define FIFO_BASE	0x134d1000
#define BAIC_BASE	0x134d5000
#define FMTC_BASE	0x134d2000

#define DBA(c)		(0x00 + (c) * 0x18)
#define DTC(c)		(0x04 + (c) * 0x18)
#define DCR(c)		(0x08 + (c) * 0x18)
#define DSR(c)		(0x0c + (c) * 0x18)
#define DCM(c)		(0x10 + (c) * 0x18)
#define DDA(c)		(0x14 + (c) * 0x18)

#define FAS(c)		(0x00 + (c) * 0x10)
#define FCR(c)		(0x04 + (c) * 0x10)
#define FFR(c)		(0x08 + (c) * 0x10)
#define FSR(c)		(0x0c + (c) * 0x10)

#define BAIC_RCTL	0x00
#define BAIC_RCFG	0x04
#define BAIC_RDIV	0x08
#define BAIC_RCGR	0x0c
#define BAIC_TCTL	0x10
#define BAIC_TCFG	0x14
#define BAIC_TDIV	0x18
#define BAIC_TCGR	0x1c
#define BAIC_TLCR	0x20
#define BAIC_CCR	0x24

struct as_desc {
	u32 w0;
	u32 dba;
	u32 ndoa;
	u32 dtc;
} __attribute__((packed));

static void __iomem *dma_base, *fifo_base, *baic_base, *fmtc_base;
static struct platform_device *pdev;
static void *buf_cpu;
static dma_addr_t buf_dma;
static bool running;
static int cap_len;

static inline u32 rdl(void __iomem *b, u32 off)	{ return readl(b + off); }
static inline void wrl(void __iomem *b, u32 off, u32 v)	{ writel(v, b + off); }

#define CPM_BASE	0x10000000
#define CPM_CLKGR1	0x28
#define CPM_AUDIOCR	0xac
#define CPM_I2S2CDR	0xe0

static void __iomem *cpm_base;

/* BAIC4 clock path per x2000-v12.dtsi:
 *   clk-rname = "mux_pcm", clk-tname = "mux_pcm", pcm-clk-parent = "div_i2s2",
 *   clk-split = 0, gate = "gate_pcm".
 * Raw CLKGR1 pokes only clear the gate; they do not set the PCM mux parent
 * nor its rate, so the BCLK never ran.  Use the clk framework instead. */
#define PCM_SYSCLK_HZ	12288000UL	/* 256 * 48k */
static struct clk *clk_pcm, *clk_pcm_parent, *clk_gate;
static bool clk_ready;

static int audio_clk_kernel(unsigned long hz)
{
	int ret;

	clk_gate = clk_get(NULL, "gate_pcm");
	clk_pcm = clk_get(NULL, "mux_pcm");
	clk_pcm_parent = clk_get(NULL, "div_i2s2");
	if (IS_ERR_OR_NULL(clk_gate) || IS_ERR_OR_NULL(clk_pcm)) {
		pr_info("fmcap: clk_get failed gate=%p pcm=%p\n",
			clk_gate, clk_pcm);
		return -ENODEV;
	}
	if (!IS_ERR_OR_NULL(clk_pcm_parent)) {
		ret = clk_set_parent(clk_pcm, clk_pcm_parent);
		pr_info("fmcap: set_parent(mux_pcm, div_i2s2) = %d\n", ret);
	}
	pr_info("fmcap: pre rate pcm=%lu parent=%lu\n",
		clk_get_rate(clk_pcm),
		IS_ERR_OR_NULL(clk_pcm_parent) ? 0UL : clk_get_rate(clk_pcm_parent));
	clk_set_rate(clk_pcm, hz);
	pr_info("fmcap: pcm rate want=%lu got=%lu\n", hz, clk_get_rate(clk_pcm));
	clk_prepare_enable(clk_gate);
	clk_prepare_enable(clk_pcm);
	clk_ready = true;
	return 0;
}

static void audio_clk_release(void)
{
	if (!clk_ready)
		return;
	clk_disable_unprepare(clk_pcm);
	clk_disable_unprepare(clk_gate);
	clk_ready = false;
}

/* AS audio clock is gated by default (CLKGR1 bit10 i2s2 / bit12 pcm, 1=off).
 * Without these gates the BAIC receives nothing and generates no BCLK. */
static void audio_clk_gate(void)
{
	u32 v;

	if (!clk_on || !cpm_base)
		return;
	v = rdl(cpm_base, CPM_CLKGR1);
	pr_info("fmcap: clkgr1 before %08x\n", v);
	v &= ~((1u << 10) | (1u << 12));
	wrl(cpm_base, CPM_CLKGR1, v);
	wrl(cpm_base, CPM_AUDIOCR, mux_sel);
	pr_info("fmcap: clkgr1 after %08x audiocr %08x i2s2cdr %08x\n",
		rdl(cpm_base, CPM_CLKGR1), rdl(cpm_base, CPM_AUDIOCR),
		rdl(cpm_base, CPM_I2S2CDR));
}

static u32 cfg_ss(void)
{
	u32 v = (ss == 16) ? (3u << 8) : (7u << 8);

	return (1u << 17) | v | (4u << 2) | (master ? 1u : 0u);
}

/* PXIN reflects pad level even when the pin is muxed to a function, so this
 * reads PD0..PD7 in a tight loop and counts transitions.  Used to prove
 * whether BAIC4 actually drives BCLK/SYNC while the pins are muxed. */
static void pin_watch(void)
{
	void __iomem *p = ioremap(0x10010300, 4);
	u32 last, v, ch, cnt[8];
	int i, r;

	if (!p) {
		pr_info("fmcap: pinwatch ioremap failed\n");
		return;
	}
	for (r = 0; r < 8; r++)
		cnt[r] = 0;
	last = rdl(p, 0);
	pr_info("fmcap: pinwatch start PD=%08x\n", last);
	for (i = 0; i < 4000000; i++) {
		v = rdl(p, 0);
		ch = v ^ last;
		last = v;
		if (ch)
			for (r = 0; r < 8; r++)
				if (ch & (1u << r))
					cnt[r]++;
	}
	pr_info("fmcap: pinwatch end PD=%08x edges 0:%u 1:%u 2:%u 3:%u 4:%u 5:%u 6:%u 7:%u\n",
		last, cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5],
		cnt[6], cnt[7]);
	iounmap(p);
}

static u32 burst_bytes(void)	{ return 4u * (1u << (tsz_code - 1)) * 4u; }

static void ch_stop(int dc, int fc)
{
	int i;

	wrl(fifo_base, FCR(fc), 0);
	wrl(dma_base, DCR(dc), 0);
	wrl(dma_base, DSR(dc), 0x3c);
	wrl(dma_base, DCR(dc), 2);
	for (i = 0; i < 200; i++) {
		if (!(rdl(dma_base, DSR(dc)) & 0x2))
			break;
		udelay(50);
	}
	wrl(dma_base, DCR(dc), 0);
}

static void hw_stop(void)
{
	ch_stop(dma_ch, fifo_ch);
	wrl(baic_base, BAIC_CCR, 0);
}

/* ---- NDES single-address channel: DBA/DTC are working registers ---- */
/* NDES mode: DDA must point at a descriptor (w0 ctrl, dba data addr,
 * ndoa next desc, dtc burst count) -- NOT at the data buffer itself. */
static int ndes_start(int dc, dma_addr_t dst, u32 bytes)
{
	u32 bursts = bytes / burst_bytes();
	struct as_desc *d = (struct as_desc *)((char *)buf_cpu + DESC_OFF);
	dma_addr_t dphys = buf_dma + DESC_OFF;

	if (bursts == 0)
		return -EINVAL;

	memset((void *)d, 0, sizeof(*d));
	/* tie=1 (bit1), tsz, bai=1 (bit8), link=0 (single shot) */
	d->w0 = (1u << 1) | ((u32)tsz_code << 4) | (1u << 8);
	d->dba = (u32)dst;
	d->ndoa = 0;
	d->dtc = bursts;
	wmb();

	wrl(dma_base, DCR(dc), 0);
	wrl(dma_base, DSR(dc), 0x3c);
	wrl(dma_base, DCM(dc), (1u << 31) | (1u << 1));	/* NDES + TIE */
	wrl(dma_base, DDA(dc), (u32)dphys);
	(void)rdl(dma_base, DDA(dc));
	wrl(dma_base, DCR(dc), 1);			/* CTE */
	pr_info("fmcap: ndes ch%d desc=%08x w0=%08x dba=%08x dtc=%u dcm=%08x\n",
		dc, (u32)dphys, d->w0, d->dba, bursts,
		rdl(dma_base, DCM(dc)));
	return bursts;
}

static void baic_rx_cfg(void)
{
	/* shared-register mode: clock comes from the TX block, so reset the
	 * transmitter, program TCFG/TDIV, then reset the receiver. */
	wrl(baic_base, BAIC_TCTL, 1);		/* BAICCTR_RST */
	wrl(baic_base, BAIC_TLCR, 0);
	wrl(baic_base, BAIC_TCFG, cfg_ss());
	wrl(baic_base, BAIC_TDIV, div_val);
	wrl(baic_base, BAIC_RCTL, 1);
	wrl(baic_base, BAIC_RCFG, cfg_ss());
	wrl(baic_base, BAIC_RDIV, div_val);
	wrl(baic_base, BAIC_TLCR, 0);	/* clk_split = 0: RX/TX share regs */
	wrl(fmtc_base, dai_id * 4, 0x1000u | ((ss == 16) ? 0x300u : 0x700u) | 1u);
}

static void baic_rx_on(void)
{
	u32 tsz_words = 1u << (tsz_code + 1);	/* burst size in words */

	/* clk_split=0: BCLK is generated by the TX block.  Master capture
	 * therefore needs TEN as well as REN, otherwise no clock at all. */
	wrl(baic_base, BAIC_CCR, (tx ? (1u << 3) : (1u << 2)) |
	    ((master && ccr_ten) ? (1u << 3) : 0u));
	wrl(fifo_base, FAS(fifo_ch), 0x180);
	wrl(fifo_base, FFR(fifo_ch),
	    ((u32)tsz_words << 16) | (tx ? 0 : (1u << 7)));
	wrl(fifo_base, FCR(fifo_ch), 1);
}

/* evidence: does channel dc pull from FIFO fifo_ch ? */
static u32 probe_ch(int dc)
{
	u32 before, after;

	baic_rx_cfg();
	baic_rx_on();
	mdelay(6);

	wrl(fifo_base, FCR(fifo_ch), 0);
	wrl(fifo_base, FAS(fifo_ch), 0x180);
	wrl(fifo_base, FFR(fifo_ch),
	    ((u32)fth_words << 16) | (tx ? 0 : (1u << 7)));
	wrl(fifo_base, FCR(fifo_ch), 1);
	mdelay(4);

	ndes_start(dc, buf_dma, 4096);
	wrl(dma_base, DCR(dc), 1);
	mdelay(8);
	before = rdl(dma_base, DTC(dc));
	mdelay(10);
	after = rdl(dma_base, DTC(dc));

	ch_stop(dc, fifo_ch);
	wrl(baic_base, BAIC_CCR, 0);

	pr_info("fmcap: probe dma=%d fifo=%d dtc %u -> %u dsr=%08x dba=%08x\n",
		dc, fifo_ch, before, after,
		rdl(dma_base, DSR(dc)), rdl(dma_base, DBA(dc)));
	return before - after;
}

static void do_fifo_scan(void)
{
	int fc;

	pr_info("fmcap: fifo scan with dai=%d ccr=%08x\n", dai_id,
		rdl(baic_base, BAIC_CCR));
	/* clk_split=0: BCLK is generated by the TX block.  Master capture
	 * therefore needs TEN as well as REN, otherwise no clock at all. */
	wrl(baic_base, BAIC_CCR, (tx ? (1u << 3) : (1u << 2)) | (master ? (1u << 3) : 0u));
	for (fc = 0; fc < 10; fc++) {
		u32 fsr;

		if (fc == 3)
			continue;
		wrl(fifo_base, FCR(fc), 0);
		wrl(fifo_base, FAS(fc), 0x180);
		wrl(fifo_base, FFR(fc), (4u << 16) | (1u << 7));
		wrl(fifo_base, FCR(fc), 1);
		mdelay(20);
		fsr = rdl(fifo_base, FSR(fc));
		pr_info("fmcap: fifo%d fcr=%08x fsr=%08x lvl=%u\n", fc,
			rdl(fifo_base, FCR(fc)), fsr, (fsr >> 16) & 0x1fff);
		wrl(fifo_base, FCR(fc), 0);
	}
	wrl(baic_base, BAIC_CCR, 0);
}

/* ---- DSP bus (0x134d4000): source LI -> slot -> target LO ---- */
#define DSP_BASE	0x134d4000
#define DSP_BTSET	0x00
#define DSP_BTCLR	0x04
#define DSP_BTSR	0x08
#define DSP_BST0	0x1c
#define DSP_BST1	0x20
#define DSP_BST2	0x24
#define DSP_BTT0	0x28
#define DSP_BTT1	0x2c

static void __iomem *dsp_base;

static const u32 bst_reg[16] = { DSP_BST0, DSP_BST0, DSP_BST0, DSP_BST0,
	DSP_BST0, DSP_BST0, DSP_BST1, DSP_BST1, DSP_BST1, DSP_BST1, DSP_BST1,
	DSP_BST2, DSP_BST2, DSP_BST2, DSP_BST2, DSP_BST2 };
static const u32 bst_sft[16] = { 0, 5, 10, 16, 21, 26, 0, 5, 10, 16, 21,
	0, 5, 10, 16, 21 };
static const u32 btt_reg[12] = { DSP_BTT0, DSP_BTT0, DSP_BTT0, DSP_BTT0,
	DSP_BTT0, DSP_BTT0, DSP_BTT1, DSP_BTT1, DSP_BTT1, DSP_BTT1, DSP_BTT1,
	DSP_BTT1 };
static const u32 btt_sft[12] = { 0, 5, 10, 16, 21, 26, 0, 5, 10, 16, 21, 26 };

static void dsp_set(u32 reg, u32 sft, u32 val)
{
	u32 v = rdl(dsp_base, reg);

	v = (v & ~(0x1fu << sft)) | ((val & 0x1fu) << sft);
	wrl(dsp_base, reg, v);
}

static void do_dsp_scan(void)
{
	u32 save_bst0 = rdl(dsp_base, DSP_BST0), save_bst1 = rdl(dsp_base, DSP_BST1);
	u32 save_bst2 = rdl(dsp_base, DSP_BST2), save_btt0 = rdl(dsp_base, DSP_BTT0);
	u32 save_btt1 = rdl(dsp_base, DSP_BTT1);
	const u32 slot = 9;
	int lo, li;

	pr_info("fmcap: dsp scan slot=%u bst=%08x/%08x/%08x btt=%08x/%08x\n", slot,
		save_bst0, save_bst1, save_bst2, save_btt0, save_btt1);

	wrl(baic_base, BAIC_CCR, (1u << 2) | (master ? (1u << 3) : 0u));

	for (lo = 0; lo < 12; lo++) {
		u32 hits = 0, i;
		u32 *w = (u32 *)buf_cpu;

		if (lo > 9 || lo == 3)
			continue;
		ndes_start(lo, buf_dma, 8192);
		wrl(fifo_base, FCR(lo), 0);
		wrl(fifo_base, FAS(lo), 0x180);
		wrl(fifo_base, FFR(lo), (4u << 16) | (1u << 7));
		wrl(fifo_base, FCR(lo), 1);
		for (i = 0; i < 512; i++)
			w[i] = 0xA5A5A5A5;
		wmb();
		wrl(dma_base, DCR(lo), 1);
		mdelay(20);
		pr_info("fmcap: lo=%d pre-route buf0=%08x fifo lvl=%u\n", lo, w[0],
			(rdl(fifo_base, FSR(lo)) >> 16) & 0x1fff);
		for (li = 0; li < 16; li++) {
			u32 v0, lvl;

			for (i = 0; i < 512; i++)
				w[i] = 0xA5A5A5A5;
			wmb();
			dsp_set(bst_reg[li], bst_sft[li], slot);
			dsp_set(btt_reg[lo], btt_sft[lo], slot);
			wrl(dsp_base, DSP_BTSET, 1u << slot);
			mdelay(20);
			v0 = *(volatile u32 *)buf_cpu;
			lvl = (rdl(fifo_base, FSR(lo)) >> 16) & 0x1fff;
			if (v0 != 0xA5A5A5A5 || lvl)
				pr_info("fmcap: HIT li=%d lo=%d buf0=%08x lvl=%u\n",
					li, lo, v0, lvl);
			hits += (v0 != 0xA5A5A5A5) || lvl;
			wrl(dsp_base, DSP_BTCLR, 1u << slot);
			dsp_set(bst_reg[li], bst_sft[li], 0);
		}
		dsp_set(btt_reg[lo], btt_sft[lo], 0);
		pr_info("fmcap: lo=%d done hits=%u\n", lo, hits);
		wrl(fifo_base, FCR(lo), 0);
		wrl(dma_base, DCR(lo), 0);
	}

	wrl(dsp_base, DSP_BST0, save_bst0);
	wrl(dsp_base, DSP_BST1, save_bst1);
	wrl(dsp_base, DSP_BST2, save_bst2);
	wrl(dsp_base, DSP_BTT0, save_btt0);
	wrl(dsp_base, DSP_BTT1, save_btt1);
	wrl(baic_base, BAIC_CCR, 0);
}

static void do_scan(void)
{
	int dc;

	pr_info("fmcap: scan tsz=%d burst=%uB fth=%d dai=%d fifo=%d\n",
		tsz_code, burst_bytes(), fth_words, dai_id, fifo_ch);
	for (dc = 0; dc < 10; dc++) {
		u32 moved;

		if (dc == dma_ch)
			continue;
		moved = probe_ch(dc);
		if (moved)
			pr_info("fmcap: HIT dma=%d moved=%u bursts\n", dc, moved);
	}
	pr_info("fmcap: scan done\n");
}

static void dump_stats(const char *tag, u32 bytes)
{
	u32 *p = (u32 *)buf_cpu;
	u32 n = bytes / 4, i, ok = 0, min = 0xffffffff, max = 0;
	u32 dmin = 0xffffffff, dmax = 0, last = 0, dl = 0;
	u32 first[8];

	for (i = 0; i < 8; i++)
		first[i] = p[i];
	last = p[0];
	for (i = 0; i < n; i++) {
		u32 v = p[i], d;

		if (v != 0xffffffff && v != 0)
			ok++;
		if (v < min)
			min = v;
		if (v > max)
			max = v;
		d = (v > last) ? (v - last) : (last - v);
		if (d != 0)
			dl++;
		if (d < dmin)
			dmin = d;
		if (d > dmax)
			dmax = d;
		last = v;
	}
	pr_info("fmcap: %s %u words ok=%u min=%08x max=%08x dmax=%08x d!=0=%u\n",
		tag, n, ok, min, max, dmax, dl);
	pr_info("fmcap: %s first %08x %08x %08x %08x %08x %08x %08x %08x\n",
		tag, first[0], first[1], first[2], first[3],
		first[4], first[5], first[6], first[7]);
}

static int start_capture(void)
{
	u32 bursts;

	hw_stop();
	baic_rx_cfg();
	memset_io(buf_cpu, 0xAA, cap_bytes);
	wmb();
	baic_rx_on();

	bursts = ndes_start(dma_ch, buf_dma, cap_bytes);
	/* driver order: DMA enable first, FIFO enable last */
	wrl(fifo_base, FCR(fifo_ch), 1);
	if (watch)
		pin_watch();
	cap_len = cap_bytes;
	running = true;
	pr_info("fmcap: capture start dma=%d fifo=%d bytes=%d bursts=%u ccr=%08x fsr=%08x dsr=%08x\n",
		dma_ch, fifo_ch, cap_bytes, bursts,
		rdl(baic_base, BAIC_CCR), rdl(fifo_base, FSR(fifo_ch)),
		rdl(dma_base, DSR(dma_ch)));
	return 0;
}

static ssize_t fmcap_read(struct file *f, char __user *ubuf, size_t count,
			  loff_t *ppos)
{
	u32 dsr, fsr;
	int i;

	if (!running)
		return -EIO;
	if (count > cap_len)
		count = cap_len;

	/* NDES mode: DTC is not a progress counter, poll DSR_TT instead and
	 * fall back to a plain time window. */
	for (i = 0; i < (wait_ms / 5); i++) {
		dsr = rdl(dma_base, DSR(dma_ch));
		if (dsr & 0x8)
			break;
		msleep(5);
	}
	dsr = rdl(dma_base, DSR(dma_ch));
	fsr = rdl(fifo_base, FSR(fifo_ch));
	pr_info("fmcap: read done after %d ms dsr=%08x tt=%u fsr=%08x lvl=%u dba=%08x\n",
		i * 5, dsr, !!(dsr & 0x8), fsr, (fsr >> 16) & 0x1fff,
		rdl(dma_base, DBA(dma_ch)));

	{
		dump_stats("stats", cap_len);
		dma_sync_single_for_cpu(&pdev->dev, buf_dma, cap_len, DMA_FROM_DEVICE);
		if (copy_to_user(ubuf, buf_cpu, count))
			return -EFAULT;
	}
	return count;
}

static int fmcap_open(struct inode *inode, struct file *file)
{
	if (running)
		return -EBUSY;
	start_capture();
	return 0;
}

static int fmcap_release(struct inode *inode, struct file *file)
{
	hw_stop();
	running = false;
	pr_info("fmcap: stopped\n");
	return 0;
}

static const struct file_operations fmcap_fops = {
	.owner	= THIS_MODULE,
	.open	= fmcap_open,
	.release = fmcap_release,
	.read	= fmcap_read,
};

static struct miscdevice fmcap_dev = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "fmcap",
	.fops	= &fmcap_fops,
};

static int __init fmcap_init(void)
{
	int ret;

	pdev = platform_device_register_simple("fmcap", -1, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);

	audio_clk_gate();
	buf_cpu = dma_alloc_coherent(&pdev->dev, TOTAL_BYTES, &buf_dma, GFP_KERNEL);
	if (!buf_cpu) {
		ret = -ENOMEM;
		goto err_dev;
	}

	dma_base = ioremap(DMA_BASE, 0x110);
	fifo_base = ioremap(FIFO_BASE, 0x100);
	baic_base = ioremap(BAIC_BASE + 0x1000 * dai_id, 0x50);
	fmtc_base = ioremap(FMTC_BASE, 0x28);
	dsp_base = ioremap(DSP_BASE, 0x30);
	cpm_base = ioremap(CPM_BASE, 0x100);
	audio_clk_gate();
	if (clk_on)
		audio_clk_kernel(sysclk_hz);
	if (!dma_base || !fifo_base || !baic_base || !fmtc_base) {
		ret = -ENOMEM;
		goto err_free;
	}

	if (scan)
		do_scan();
	if (fifo_scan)
		do_fifo_scan();
	if (dsp_scan)
		do_dsp_scan();

	ret = misc_register(&fmcap_dev);
	if (ret)
		goto err_iounmap;

	pr_info("fmcap: loaded dai=%d buf=%pad size=%d\n", dai_id, &buf_dma,
		TOTAL_BYTES);
	return 0;

err_iounmap:
	iounmap(dma_base);
	iounmap(fifo_base);
	iounmap(baic_base);
	iounmap(fmtc_base);
err_free:
	dma_free_coherent(&pdev->dev, TOTAL_BYTES, buf_cpu, buf_dma);
err_dev:
	platform_device_unregister(pdev);
	return ret;
}

static void __exit fmcap_exit(void)
{
	hw_stop();
	running = false;
	audio_clk_release();
	misc_deregister(&fmcap_dev);
	iounmap(dma_base);
	iounmap(fifo_base);
	iounmap(baic_base);
	iounmap(fmtc_base);
	dma_free_coherent(&pdev->dev, TOTAL_BYTES, buf_cpu, buf_dma);
	platform_device_unregister(pdev);
}

module_init(fmcap_init);
module_exit(fmcap_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AS audio engine capture probe for BAIC4");
