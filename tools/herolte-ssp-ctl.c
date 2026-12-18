/*
 * herolte-ssp-ctl: userspace diagnostic, HID verification, and BCM4774 SPI1/SSP
 * firmware control tool for hero2lte (Galaxy S7 Edge, Exynos 8890, iOS 16.7.16).
 *
 * Commands:
 *   status              Print /dev/herolte-ssp status (GPIOs, SPI1, TMU, SSP stats)
 *   hid                 Enumerate iOS IOHIDEventSystem thermal/sensor services & copyEvent()
 *   probe               Probe BCM4774 SPI1 GPIO wake & SSI read/autobaud response
 *   reset <0|1|2>       Set/pulse GPS_PWR_EN (0=low, 1=high, 2=pulse low->high)
 *   mode <0|1|2>        Set kernel mode (0=idle, 1=PassThru, 2=BBD+SSP)
 *   mcu <0|1>           Set MCU_REQ GPIO level
 *   ssp <hex...>        Send raw SSP command bytes via BBD RPC 0x21
 *   inject <k> <v...>   Inject test HID event (0=accel 1=gyro 2=als 3=prox 4=compass 5=baro)
 *   enable [mask]       Enable live SSP sensors via BBD RPC 0x21 (default 0x3f = all 6)
 *   boot-fw <path>      Boot BCM4774 ROM with bcm4774_fw.bin TLV patch and enable SSP sensors
 *   load-fw <path>      Stream raw binary blob over PassThru SSI
 */

#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

struct herolte_ssp_status {
	uint32_t hw_ready;
	uint32_t mode;
	uint32_t gpio_bits;
	uint32_t spi_ch_cfg;
	uint32_t spi_clk_cfg;
	uint32_t spi_status;
	uint32_t cmu_pclk;
	uint32_t cmu_sclk;
	uint32_t cmu_mux;
	uint32_t cmu_man_pclk;
	uint32_t cmu_man_sclk;
	uint32_t gpe2_con;
	uint32_t ssi_tx_cnt;
	uint32_t ssi_rx_cnt;
	uint32_t ssi_err_cnt;
	uint32_t mcu_wake_to;
	uint32_t bbd_pkt_cnt;
	uint32_t bbd_crc_err;
	uint32_t ssp_pkt_cnt;
	uint32_t ssp_chipid;
	int32_t  tmu_mc[4];
	int32_t  batt_mc;
	int16_t  acc[3];
	int16_t  gyro[3];
	uint32_t lux;
	uint16_t prox_raw;
	uint8_t  prox_det;
	uint8_t  pad;
};

struct herolte_ssp_inject {
	uint32_t kind;
	int32_t  v[4];
};

struct herolte_ssp_cmd {
	uint32_t len;
	uint8_t  data[256];
};

struct herolte_ssp_diag {
	uint8_t  miso_pu_cs_hi[4];
	uint8_t  miso_pu_cs_lo[4];
	uint8_t  m2_mode3_rx[8];
	uint8_t  m2_mode0_rx[8];
	uint32_t mcu_resp_pd_bits;
	uint32_t top_mux;
	uint32_t top_div;
	uint32_t top_en;
	uint32_t gpb1_con;
	uint32_t gpb1_dat;
	uint32_t gpe6_con;
	uint32_t gpg0_con;
	uint32_t gpa3_con;
	uint8_t  pmic_ok;
	uint8_t  pad[3];
	uint8_t  pmic_00_0f[16];
	uint8_t  pmic_55_64[16];
};

#define HEROLTE_SSP_IOC_STATUS      _IOR('S', 1, struct herolte_ssp_status)
#define HEROLTE_SSP_IOC_SET_MODE    _IOW('S', 2, uint32_t)
#define HEROLTE_SSP_IOC_RESET       _IOW('S', 3, uint32_t)
#define HEROLTE_SSP_IOC_SEND_SSP    _IOW('S', 4, struct herolte_ssp_cmd)
#define HEROLTE_SSP_IOC_INJECT      _IOW('S', 5, struct herolte_ssp_inject)
#define HEROLTE_SSP_IOC_RAW_XFER    _IOWR('S', 6, struct herolte_ssp_cmd)
#define HEROLTE_SSP_IOC_MCU_REQ     _IOW('S', 7, uint32_t)
#define HEROLTE_SSP_IOC_ENABLE_SNS  _IOW('S', 8, uint32_t)
#define HEROLTE_SSP_IOC_DIAG        _IOR('S', 9, struct herolte_ssp_diag)
#define HEROLTE_SSP_IOC_SET_DIV     _IOW('S', 10, uint32_t)
#define HEROLTE_SSP_IOC_POLL        _IOW('S', 11, uint32_t)

static int
open_ssp(void)
{
	int fd = open("/dev/herolte-ssp", O_RDWR);
	if (fd < 0) {
		perror("open /dev/herolte-ssp");
	}
	return fd;
}

static int
cmd_status(void)
{
	int fd = open_ssp();
	if (fd < 0) return 1;
	struct herolte_ssp_status st;
	if (ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st) < 0) {
		perror("HEROLTE_SSP_IOC_STATUS");
		close(fd);
		return 1;
	}
	close(fd);
	printf("hw_ready=%u mode=%u\n", st.hw_ready, st.mode);
	printf("gpio: gps_pwr=%u host_req=%u mcu_req=%u mcu_resp=%u batch_wake=%u (bits=%#x)\n",
	    (st.gpio_bits >> 0) & 1u, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 2) & 1u,
	    (st.gpio_bits >> 3) & 1u, (st.gpio_bits >> 4) & 1u, st.gpio_bits);
	printf("spi1: ch_cfg=%#x clk_cfg=%#x status=%#x gpe2_con=%#x\n",
	    st.spi_ch_cfg, st.spi_clk_cfg, st.spi_status, st.gpe2_con);
	printf("cmu:  pclk=%#x(b19=%u) sclk=%#x(b0=%u) mux=%#x(b12=%u) man=%#x/%#x\n",
	    st.cmu_pclk, (st.cmu_pclk >> 19) & 1u,
	    st.cmu_sclk, st.cmu_sclk & 1u,
	    st.cmu_mux, (st.cmu_mux >> 12) & 1u,
	    st.cmu_man_pclk, st.cmu_man_sclk);
	printf("counters: ssi_tx=%u ssi_rx=%u ssi_err=%u wake_to=%u bbd=%u crc_err=%u ssp=%u chipid=%#x\n",
	    st.ssi_tx_cnt, st.ssi_rx_cnt, st.ssi_err_cnt, st.mcu_wake_to,
	    st.bbd_pkt_cnt, st.bbd_crc_err, st.ssp_pkt_cnt, st.ssp_chipid);
	printf("tmu: big=%.1fC little=%.1fC gpu=%.1fC isp=%.1fC batt=%.1fC\n",
	    st.tmu_mc[0] / 1000.0, st.tmu_mc[1] / 1000.0,
	    st.tmu_mc[2] / 1000.0, st.tmu_mc[3] / 1000.0, st.batt_mc / 1000.0);
	printf("sensors: acc=(%d,%d,%d) gyro=(%d,%d,%d) lux=%u prox=(det=%u raw=%u)\n",
	    st.acc[0], st.acc[1], st.acc[2],
	    st.gyro[0], st.gyro[1], st.gyro[2],
	    st.lux, st.prox_det, st.prox_raw);
	return 0;
}

static int
cmd_hid(void)
{
	void *h = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_LAZY);
	if (!h) {
		fprintf(stderr, "dlopen IOKit failed: %s\n", dlerror());
		return 1;
	}
	typedef void *(*fn_create_t)(CFAllocatorRef);
	typedef CFArrayRef (*fn_copy_svcs_t)(void *);
	typedef CFTypeRef (*fn_copy_prop_t)(void *, CFStringRef);
	typedef void *(*fn_copy_ev_t)(void *, uint32_t, void *, uint32_t);
	typedef double (*fn_get_flt_t)(void *, uint32_t);
	typedef int64_t (*fn_get_int_t)(void *, uint32_t);

	fn_create_t    pCreate    = (fn_create_t)dlsym(h, "IOHIDEventSystemClientCreate");
	fn_copy_svcs_t pCopySvcs  = (fn_copy_svcs_t)dlsym(h, "IOHIDEventSystemClientCopyServices");
	fn_copy_prop_t pCopyProp  = (fn_copy_prop_t)dlsym(h, "IOHIDServiceClientCopyProperty");
	fn_copy_ev_t   pCopyEv    = (fn_copy_ev_t)dlsym(h, "IOHIDServiceClientCopyEvent");
	fn_get_flt_t   pGetFlt    = (fn_get_flt_t)dlsym(h, "IOHIDEventGetFloatValue");
	fn_get_int_t   pGetInt    = (fn_get_int_t)dlsym(h, "IOHIDEventGetIntegerValue");

	if (!pCreate || !pCopySvcs || !pCopyProp || !pCopyEv || !pGetFlt || !pGetInt) {
		fprintf(stderr, "missing IOHID symbols\n");
		return 1;
	}

	void *client = pCreate(kCFAllocatorDefault);
	if (!client) {
		fprintf(stderr, "IOHIDEventSystemClientCreate returned NULL\n");
		return 1;
	}
	CFArrayRef svcs = pCopySvcs(client);
	if (!svcs) {
		printf("IOHIDEventSystemClientCopyServices returned NULL (0 services)\n");
		CFRelease(client);
		return 1;
	}
	CFIndex n = CFArrayGetCount(svcs);
	printf("Total IOHID services: %ld\n", (long)n);
	int temp_ok = 0, motion_ok = 0;
	for (CFIndex i = 0; i < n; i++) {
		void *svc = (void *)CFArrayGetValueAtIndex(svcs, i);
		CFTypeRef prod = pCopyProp(svc, CFSTR("Product"));
		CFTypeRef up   = pCopyProp(svc, CFSTR("PrimaryUsagePage"));
		CFTypeRef u    = pCopyProp(svc, CFSTR("PrimaryUsage"));
		char pname[128] = "?";
		int page = 0, usage = 0;
		if (prod && CFGetTypeID(prod) == CFStringGetTypeID()) {
			CFStringGetCString((CFStringRef)prod, pname, sizeof(pname), kCFStringEncodingUTF8);
		}
		if (up && CFGetTypeID(up) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)up, kCFNumberIntType, &page);
		if (u  && CFGetTypeID(u)  == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)u,  kCFNumberIntType, &usage);

		printf("  [%2ld] page=%#06x usage=%#06x Product=\"%s\"", (long)i, page, usage, pname);
		if (page == 0xff00 && usage == 0x05) {
			void *ev = pCopyEv(svc, 15 /* kIOHIDEventTypeTemperature */, NULL, 0);
			if (ev) {
				double t = pGetFlt(ev, 0x0f0000);
				printf(" -> temp=%.2f C", t);
				CFRelease(ev);
				temp_ok++;
			} else {
				printf(" -> copyEvent NULL");
			}
		} else if (page == 0xff00 && usage == 0x03) {
			void *ev = pCopyEv(svc, 13 /* Accelerometer */, NULL, 0);
			if (ev) {
				printf(" -> accel=(%.3f, %.3f, %.3f) g",
				    pGetFlt(ev, 0x0d0000), pGetFlt(ev, 0x0d0001), pGetFlt(ev, 0x0d0002));
				CFRelease(ev);
				motion_ok++;
			}
		} else if (page == 0xff00 && usage == 0x09) {
			void *ev = pCopyEv(svc, 20 /* Gyro */, NULL, 0);
			if (ev) {
				printf(" -> gyro=(%.3f, %.3f, %.3f) dps",
				    pGetFlt(ev, 0x140000), pGetFlt(ev, 0x140001), pGetFlt(ev, 0x140002));
				CFRelease(ev);
				motion_ok++;
			}
		} else if (page == 0xff00 && usage == 0x04) {
			void *ev = pCopyEv(svc, 12 /* ALS */, NULL, 0);
			if (ev) {
				printf(" -> lux=%lld", (long long)pGetInt(ev, 0x0c0000));
				CFRelease(ev);
				motion_ok++;
			}
		} else if (page == 0xff00 && usage == 0x06) {
			void *ev = pCopyEv(svc, 21 /* Compass */, NULL, 0);
			if (ev) {
				printf(" -> compass=(%.2f, %.2f, %.2f) uT",
				    pGetFlt(ev, 0x150000), pGetFlt(ev, 0x150001), pGetFlt(ev, 0x150002));
				CFRelease(ev);
				motion_ok++;
			}
		} else if (page == 0x0020 && usage == 0x11) {
			void *ev = pCopyEv(svc, 14 /* Proximity */, NULL, 0);
			if (ev) {
				printf(" -> prox_mask=%#llx level=%lld",
				    (unsigned long long)pGetInt(ev, 0x0e0000), (long long)pGetInt(ev, 0x0e0001));
				CFRelease(ev);
				motion_ok++;
			}
		} else if (page == 0x0020 && usage == 0x31) {
			void *ev = pCopyEv(svc, 31 /* AtmosphericPressure */, NULL, 0);
			if (ev) {
				printf(" -> pressure=%.3f kPa", pGetFlt(ev, 0x1f0000));
				CFRelease(ev);
				motion_ok++;
			}
		}
		printf("\n");
		if (prod) CFRelease(prod);
		if (up) CFRelease(up);
		if (u) CFRelease(u);
	}
	printf("Summary: thermal_ok=%d motion_env_ok=%d\n", temp_ok, motion_ok);
	CFRelease(svcs);
	CFRelease(client);
	return (temp_ok > 0) ? 0 : 1;
}

static int
cmd_probe(void)
{
	int fd = open_ssp();
	if (fd < 0) return 1;

	struct herolte_ssp_status st;
	ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
	printf("Initial: gps_pwr=%u host_req=%u mcu_req=%u mcu_resp=%u | spi ch=%#x clk=%#x st=%#x gpe2=%#x\n",
	    (st.gpio_bits >> 0) & 1u, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 2) & 1u,
	    (st.gpio_bits >> 3) & 1u, st.spi_ch_cfg, st.spi_clk_cfg, st.spi_status, st.gpe2_con);
	printf("CMU:     pclk=%#x(b19=%u) sclk=%#x(b0=%u) mux=%#x(b12=%u) man=%#x/%#x\n",
	    st.cmu_pclk, (st.cmu_pclk >> 19) & 1u,
	    st.cmu_sclk, st.cmu_sclk & 1u,
	    st.cmu_mux, (st.cmu_mux >> 12) & 1u,
	    st.cmu_man_pclk, st.cmu_man_sclk);

	uint32_t m = 1; /* PassThru */
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);

	/* Pulse GPS_PWR_EN low -> high */
	uint32_t rst = 2;
	ioctl(fd, HEROLTE_SSP_IOC_RESET, &rst);
	usleep(50000);

	/* Assert MCU_REQ=1 and check MCU_RESP & HOST_REQ */
	uint32_t one = 1, zero = 0;
	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &one);
	usleep(10000);
	ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
	printf("After reset+MCU_REQ=1: gps_pwr=%u host_req=%u mcu_req=%u mcu_resp=%u\n",
	    (st.gpio_bits >> 0) & 1u, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 2) & 1u,
	    (st.gpio_bits >> 3) & 1u);

	/* Try 2-byte raw SSI READ header {0x20, 0x00} and 16-byte raw read */
	struct herolte_ssp_cmd xfer;
	memset(&xfer, 0, sizeof(xfer));
	xfer.len = 2;
	xfer.data[0] = 0x20;
	xfer.data[1] = 0x00;
	if (ioctl(fd, HEROLTE_SSP_IOC_RAW_XFER, &xfer) == 0) {
		printf("Raw SSI READ(2) reply: %02x %02x\n", xfer.data[0], xfer.data[1]);
	}

	/* Probe 1: Send Broadcom ROM autobaud (0x80 x 16) over SSI write and poll reply */
	uint8_t ab[16];
	memset(ab, 0x80, sizeof(ab));
	int got_any = 0;
	for (int attempt = 0; attempt < 6; attempt++) {
		ssize_t w = write(fd, ab, sizeof(ab));
		usleep(12000);
		ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
		uint8_t buf[256];
		ssize_t r = read(fd, buf, sizeof(buf));
		memset(&xfer, 0, sizeof(xfer));
		xfer.len = 2;
		xfer.data[0] = 0x20;
		xfer.data[1] = 0x00;
		ioctl(fd, HEROLTE_SSP_IOC_RAW_XFER, &xfer);
		if (r > 0 || xfer.data[0] != 0 || xfer.data[1] != 0 || ((st.gpio_bits >> 1) & 1u) || attempt == 5) {
			printf("Autobaud[%d] w=%zd hreq=%u mresp=%u raw2=%02x:%02x rd=%zd:",
			    attempt, w, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 3) & 1u,
			    xfer.data[0], xfer.data[1], r);
			for (ssize_t i = 0; i < r && i < 32; i++) printf(" %02x", buf[i]);
			printf("\n");
			if (r > 0) { got_any = 1; break; }
		}
	}

	/* Probe 2: If raw 0x80 silent, try single 0x80 and 0x00/0xF0 raw SPI transfers to inspect MISO */
	if (!got_any) {
		const uint8_t probes[3][8] = {
			{ 0x00, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80 },
			{ 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
			{ 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
		};
		for (int p = 0; p < 3; p++) {
			memset(&xfer, 0, sizeof(xfer));
			xfer.len = 8;
			memcpy(xfer.data, probes[p], 8);
			if (ioctl(fd, HEROLTE_SSP_IOC_RAW_XFER, &xfer) == 0) {
				printf("RawProbe[%d] rx:", p);
				for (int i = 0; i < 8; i++) printf(" %02x", xfer.data[i]);
				printf("\n");
			}
			usleep(10000);
		}
	}

	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &zero);
	m = 0;
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);
	close(fd);
	return 0;
}

static int
cmd_diag(void)
{
	int fd = open_ssp();
	if (fd < 0) return 1;
	struct herolte_ssp_diag dg;
	if (ioctl(fd, HEROLTE_SSP_IOC_DIAG, &dg) < 0) {
		perror("HEROLTE_SSP_IOC_DIAG");
		close(fd);
		return 1;
	}
	close(fd);
	printf("MISO pull-up CS_HI (expect ff): %02x %02x %02x %02x\n",
	    dg.miso_pu_cs_hi[0], dg.miso_pu_cs_hi[1], dg.miso_pu_cs_hi[2], dg.miso_pu_cs_hi[3]);
	printf("MISO pull-up CS_LO (00=driven): %02x %02x %02x %02x\n",
	    dg.miso_pu_cs_lo[0], dg.miso_pu_cs_lo[1], dg.miso_pu_cs_lo[2], dg.miso_pu_cs_lo[3]);
	printf("MCU_RESP pull-down bits=%#x (pwr0req0=%u pwr1req0=%u pwr1req1=%u pwr1req0b=%u hreq=%u)\n",
	    dg.mcu_resp_pd_bits,
	    (dg.mcu_resp_pd_bits >> 0) & 1u, (dg.mcu_resp_pd_bits >> 1) & 1u,
	    (dg.mcu_resp_pd_bits >> 2) & 1u, (dg.mcu_resp_pd_bits >> 3) & 1u,
	    (dg.mcu_resp_pd_bits >> 4) & 1u);
	printf("2MHz Mode3 rx: %02x %02x %02x %02x %02x %02x %02x %02x\n",
	    dg.m2_mode3_rx[0], dg.m2_mode3_rx[1], dg.m2_mode3_rx[2], dg.m2_mode3_rx[3],
	    dg.m2_mode3_rx[4], dg.m2_mode3_rx[5], dg.m2_mode3_rx[6], dg.m2_mode3_rx[7]);
	printf("2MHz Mode0 rx: %02x %02x %02x %02x %02x %02x %02x %02x\n",
	    dg.m2_mode0_rx[0], dg.m2_mode0_rx[1], dg.m2_mode0_rx[2], dg.m2_mode0_rx[3],
	    dg.m2_mode0_rx[4], dg.m2_mode0_rx[5], dg.m2_mode0_rx[6], dg.m2_mode0_rx[7]);
	printf("CMU_TOP SPI1: mux=%#x div=%#x en=%#x | gpb1=%#x/%#x gpe6=%#x gpg0=%#x gpa3=%#x\n",
	    dg.top_mux, dg.top_div, dg.top_en, dg.gpb1_con, dg.gpb1_dat,
	    dg.gpe6_con, dg.gpg0_con, dg.gpa3_con);
	if (dg.pmic_ok) {
		printf("S2MPS16 00..0f:");
		for (int i = 0; i < 16; i++) printf(" %02x", dg.pmic_00_0f[i]);
		printf("\nS2MPS16 55..64 (LDO25..37):");
		for (int i = 0; i < 16; i++) printf(" %02x", dg.pmic_55_64[i]);
		printf("\n");
	} else {
		printf("S2MPS16: APM read failed\n");
	}
	return 0;
}

/* ---- Broadcom BBD Transport + RPC encoder matching /vendor/bin/hw/lhd ---- */
static const uint8_t bbd_crc8_tbl[256] = {
	0x00, 0x4d, 0x9a, 0xd7, 0x79, 0x34, 0xe3, 0xae, 0xf2, 0xbf, 0x68, 0x25, 0x8b, 0xc6, 0x11, 0x5c,
	0xa9, 0xe4, 0x33, 0x7e, 0xd0, 0x9d, 0x4a, 0x07, 0x5b, 0x16, 0xc1, 0x8c, 0x22, 0x6f, 0xb8, 0xf5,
	0x1f, 0x52, 0x85, 0xc8, 0x66, 0x2b, 0xfc, 0xb1, 0xed, 0xa0, 0x77, 0x3a, 0x94, 0xd9, 0x0e, 0x43,
	0xb6, 0xfb, 0x2c, 0x61, 0xcf, 0x82, 0x55, 0x18, 0x44, 0x09, 0xde, 0x93, 0x3d, 0x70, 0xa7, 0xea,
	0x3e, 0x73, 0xa4, 0xe9, 0x47, 0x0a, 0xdd, 0x90, 0xcc, 0x81, 0x56, 0x1b, 0xb5, 0xf8, 0x2f, 0x62,
	0x97, 0xda, 0x0d, 0x40, 0xee, 0xa3, 0x74, 0x39, 0x65, 0x28, 0xff, 0xb2, 0x1c, 0x51, 0x86, 0xcb,
	0x21, 0x6c, 0xbb, 0xf6, 0x58, 0x15, 0xc2, 0x8f, 0xd3, 0x9e, 0x49, 0x04, 0xaa, 0xe7, 0x30, 0x7d,
	0x88, 0xc5, 0x12, 0x5f, 0xf1, 0xbc, 0x6b, 0x26, 0x7a, 0x37, 0xe0, 0xad, 0x03, 0x4e, 0x99, 0xd4,
	0x7c, 0x31, 0xe6, 0xab, 0x05, 0x48, 0x9f, 0xd2, 0x8e, 0xc3, 0x14, 0x59, 0xf7, 0xba, 0x6d, 0x20,
	0xd5, 0x98, 0x4f, 0x02, 0xac, 0xe1, 0x36, 0x7b, 0x27, 0x6a, 0xbd, 0xf0, 0x5e, 0x13, 0xc4, 0x89,
	0x63, 0x2e, 0xf9, 0xb4, 0x1a, 0x57, 0x80, 0xcd, 0x91, 0xdc, 0x0b, 0x46, 0xe8, 0xa5, 0x72, 0x3f,
	0xca, 0x87, 0x50, 0x1d, 0xb3, 0xfe, 0x29, 0x64, 0x38, 0x75, 0xa2, 0xef, 0x41, 0x0c, 0xdb, 0x96,
	0x42, 0x0f, 0xd8, 0x95, 0x3b, 0x76, 0xa1, 0xec, 0xb0, 0xfd, 0x2a, 0x67, 0xc9, 0x84, 0x53, 0x1e,
	0xeb, 0xa6, 0x71, 0x3c, 0x92, 0xdf, 0x08, 0x45, 0x19, 0x54, 0x83, 0xce, 0x60, 0x2d, 0xfa, 0xb7,
	0x5d, 0x10, 0xc7, 0x8a, 0x24, 0x69, 0xbe, 0xf3, 0xaf, 0xe2, 0x35, 0x78, 0xd6, 0x9b, 0x4c, 0x01,
	0xf4, 0xb9, 0x6e, 0x23, 0x8d, 0xc0, 0x17, 0x5a, 0x06, 0x4b, 0x9c, 0xd1, 0x7f, 0x32, 0xe5, 0xa8,
};

static uint8_t
bbd_crc8_calc(const uint8_t *buf, size_t len)
{
	uint8_t c = 0;
	for (size_t i = 0; i < len; i++) c = bbd_crc8_tbl[c ^ buf[i]];
	return (uint8_t)((c >> 4) | ((c & 0x0fu) << 4));
}

static size_t
bbd_escape_frame(const uint8_t *raw, size_t rlen, uint8_t *enc)
{
	size_t n = 0;
	enc[n++] = 0xb0;
	enc[n++] = 0x00;
	for (size_t i = 0; i < rlen; i++) {
		uint8_t b = raw[i];
		if (b == 0xb0)      { enc[n++] = 0xb0; enc[n++] = 0x03; }
		else if (b == 0x11) { enc[n++] = 0xb0; enc[n++] = 0x04; }
		else if (b == 0x13) { enc[n++] = 0xb0; enc[n++] = 0x05; }
		else                { enc[n++] = b; }
	}
	enc[n++] = 0xb0;
	enc[n++] = 0x01;
	return n;
}

static int
bbd_send_packet(int fd, uint8_t *tx_seq, uint16_t flags, uint8_t rel_ack, uint8_t rel_seq,
    const uint8_t *payload, uint16_t plen)
{
	uint8_t raw[1100];
	uint8_t enc[2300];
	size_t r = 0;

	if (plen > 1024u) return -1;
	if (plen > 0xffu) flags |= 0x0040u;
	if (flags > 0xffu) flags |= 0x0080u;

	raw[r++] = (*tx_seq)++;
	raw[r++] = (uint8_t)(plen & 0xffu);
	raw[r++] = (uint8_t)(flags & 0xffu);
	if (flags & 0x0001u) raw[r++] = rel_ack;
	if (flags & 0x0002u) raw[r++] = rel_seq;
	if (flags & 0x0040u) raw[r++] = (uint8_t)(plen >> 8);
	if (flags & 0x0080u) raw[r++] = (uint8_t)(flags >> 8);
	if (flags & 0x0100u) raw[r++] = 0x00;
	if (flags & 0x0200u) raw[r++] = 0x00;
	if (plen > 0 && payload) {
		memcpy(raw + r, payload, plen);
		r += plen;
	}
	raw[r] = bbd_crc8_calc(raw + 1, r - 1);
	r++;

	size_t elen = bbd_escape_frame(raw, r, enc);
	size_t off = 0;
	while (off < elen) {
		size_t ch = elen - off;
		if (ch > 254u) ch = 254u;
		if (write(fd, enc + off, ch) < 0) return -1;
		off += ch;
	}
	return 0;
}

/* Encode single RPC (varint id + varint len + body) into BBD reliable packet (flags=0x02) */
static int
bbd_send_rpc(int fd, uint8_t *tx_seq, uint8_t *rel_seq, uint8_t have_ack, uint8_t rel_ack,
    uint16_t rpc_id, const uint8_t *body, uint16_t blen)
{
	uint8_t pl[1040];
	uint16_t p = 0;
	if (rpc_id >= 0x80u) {
		pl[p++] = (uint8_t)(0x80u | (rpc_id >> 8));
		pl[p++] = (uint8_t)(rpc_id & 0xffu);
	} else {
		pl[p++] = (uint8_t)rpc_id;
	}
	if (blen >= 0x80u) {
		pl[p++] = (uint8_t)(0x80u | (blen >> 8));
		pl[p++] = (uint8_t)(blen & 0xffu);
	} else {
		pl[p++] = (uint8_t)blen;
	}
	if (blen > 0 && body) {
		memcpy(pl + p, body, blen);
		p += blen;
	}
	uint16_t flags = 0x0002u | (have_ack ? 0x0001u : 0u);
	return bbd_send_packet(fd, tx_seq, flags, rel_ack, (*rel_seq)++, pl, p);
}

static int
bbd_drain_and_ack(int fd, uint8_t *tx_seq, uint8_t *have_ack, uint8_t *last_rx_rel,
    uint8_t *rx_out, size_t rx_cap, int *got_sync_confirm)
{
	uint8_t buf[256];
	int total = 0;
	for (int poll = 0; poll < 4; poll++) {
		ssize_t r = read(fd, buf, sizeof(buf));
		if (r <= 0) break;
		if (rx_out && (size_t)total < rx_cap) {
			size_t cp = (size_t)r;
			if ((size_t)total + cp > rx_cap) cp = rx_cap - (size_t)total;
			memcpy(rx_out + total, buf, cp);
		}
		total += (int)r;
		/* Quick scan for BBD frames inside buf to track reliable seq / SYNC_CONFIRM */
		for (ssize_t i = 0; i + 5 < r; i++) {
			if (buf[i] == 0xb0 && buf[i + 1] == 0x00) {
				uint8_t fl = buf[i + 4];
				if ((fl & 0x80u) && i + 8 < r) {
					uint8_t fh = buf[i + 5];
					size_t p_off = (size_t)i + 6u + ((fh & 0x01u) ? 1u : 0u) + ((fh & 0x02u) ? 1u : 0u);
					if ((fh & 0x01u) && p_off < (size_t)r && buf[p_off] == 0x01) {
						if (got_sync_confirm) *got_sync_confirm = 1;
					}
				}
				if (fl & 0x02u) {
					size_t rpos = (size_t)i + 5u + ((fl & 0x01u) ? 1u : 0u);
					if (rpos < (size_t)r) {
						*last_rx_rel = buf[rpos];
						*have_ack = 1;
						bbd_send_packet(fd, tx_seq, 0x0001u, *last_rx_rel, 0, NULL, 0);
					}
				}
			}
		}
	}
	return total;
}

static int
cmd_boot_fw(const char *path)
{
	int fd = open_ssp();
	if (fd < 0) return 1;
	int f = open(path, O_RDONLY);
	if (f < 0) {
		perror(path);
		close(fd);
		return 1;
	}
	off_t fsz = lseek(f, 0, SEEK_END);
	lseek(f, 0, SEEK_SET);
	if (fsz <= 0 || fsz > 2 * 1024 * 1024) {
		fprintf(stderr, "Invalid firmware size: %lld\n", (long long)fsz);
		close(f);
		close(fd);
		return 1;
	}
	uint8_t *fw = (uint8_t *)malloc((size_t)fsz);
	if (!fw || read(f, fw, (size_t)fsz) != fsz) {
		perror("read fw");
		free(fw);
		close(f);
		close(fd);
		return 1;
	}
	close(f);

	uint32_t m = 1, rst = 2, one = 1, zero = 0, div_slow = 12;
	ioctl(fd, HEROLTE_SSP_IOC_SET_DIV, &div_slow); /* 2.0 MHz during ROM boot */
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);
	ioctl(fd, HEROLTE_SSP_IOC_RESET, &rst);
	usleep(20000);
	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &one);
	usleep(10000);

	/* 1. AutoBaud (16 x 0x80) per lhd LhdDaemon::AutoBaud() @ 0x2172c */
	uint8_t ab[16];
	memset(ab, 0x80, sizeof(ab));
	write(fd, ab, sizeof(ab));
	usleep(12000);

	/* 2. TransportLayer::StartRemoteSync() per lhd @ 0x3f1c4: flags=0x0380, payload={0x00, sync_id} */
	uint8_t tx_seq = 0, rel_seq = 0, have_ack = 0, last_rx_rel = 0;
	uint8_t rx[256];
	int got_sync = 0, sync_rx_total = 0;
	for (uint8_t sid = 1; sid <= 6; sid++) {
		uint8_t sync_pl[2] = { 0x00, sid };
		bbd_send_packet(fd, &tx_seq, 0x0380u, 0, 0, sync_pl, 2);
		usleep(25000);
		int n = bbd_drain_and_ack(fd, &tx_seq, &have_ack, &last_rx_rel, rx, sizeof(rx), &got_sync);
		if (n > 0) {
			sync_rx_total += n;
			printf("boot-fw: RemoteSync[%u] rx=%d B (sync_confirm=%d):", sid, n, got_sync);
			for (int j = 0; j < n && j < 24; j++) printf(" %02x", rx[j]);
			printf("\n");
			if (got_sync) break;
		}
	}
	if (!got_sync) {
		struct herolte_ssp_status st;
		struct herolte_ssp_cmd r2;
		memset(&r2, 0, sizeof(r2));
		r2.len = 4; r2.data[0] = 0x20;
		ioctl(fd, HEROLTE_SSP_IOC_RAW_XFER, &r2);
		ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
		printf("boot-fw: warning: no SYNC_CONFIRM (rx=%d B, hreq=%u mresp=%u raw4=%02x %02x %02x %02x), continuing patch RPCs\n",
		    sync_rx_total, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 3) & 1u,
		    r2.data[0], r2.data[1], r2.data[2], r2.data[3]);
	}

	/* 3. Parse bcm4774_fw.bin TLVs and emit lhd BBD RPCs:
	 *    0xF4 -> RPC 0x37 (Service: 5 x u32 LE)
	 *    0xF1 -> RPC 0x05 (MemoryWrite: u32 addr + u16 len + bytes) */
	size_t pos = 0;
	unsigned recs = 0, rx_pkts = 0;
	while (pos + 3 <= (size_t)fsz) {
		uint8_t tag = fw[pos];
		uint16_t ln = (uint16_t)(fw[pos + 1] | ((uint16_t)fw[pos + 2] << 8));
		size_t rlen = 3u + (size_t)ln;
		if (pos + rlen > (size_t)fsz) {
			fprintf(stderr, "boot-fw: truncated TLV at %zu\n", pos);
			break;
		}
		const uint8_t *pl = fw + pos + 3;
		if (tag == 0xf4 && ln >= 4u) {
			uint8_t body[20];
			memset(body, 0, sizeof(body));
			size_t cp = ln < 20u ? ln : 20u;
			memcpy(body, pl, cp);
			if (bbd_send_rpc(fd, &tx_seq, &rel_seq, have_ack, last_rx_rel, 0x37u, body, 20u) < 0) {
				perror("boot-fw RPC 0x37");
				free(fw); close(fd); return 1;
			}
			have_ack = 0;
		} else if (tag == 0xf1 && ln >= 4u) {
			uint16_t dlen = (uint16_t)(ln - 4u);
			uint8_t body[1024];
			memcpy(body, pl, 4u); /* addr LE */
			body[4] = (uint8_t)(dlen & 0xffu);
			body[5] = (uint8_t)(dlen >> 8);
			memcpy(body + 6, pl + 4, dlen);
			if (bbd_send_rpc(fd, &tx_seq, &rel_seq, have_ack, last_rx_rel, 0x05u, body, (uint16_t)(6u + dlen)) < 0) {
				perror("boot-fw RPC 0x05");
				free(fw); close(fd); return 1;
			}
			have_ack = 0;
		}
		if ((recs % 4u) == 0u || recs == 0u) {
			usleep(2000);
			int n = bbd_drain_and_ack(fd, &tx_seq, &have_ack, &last_rx_rel, rx, sizeof(rx), NULL);
			if (n > 0) {
				rx_pkts++;
				if (rx_pkts <= 4u) {
					printf("boot-fw: rec %u reply (%d B):", recs, n);
					for (int j = 0; j < n && j < 20; j++) printf(" %02x", rx[j]);
					printf("\n");
				}
			}
		}
		pos += rlen;
		recs++;
	}
	free(fw);

	/* 4. Start Service APP at PatchAddress = 0x00800001 via RPC 0x37 per lhd @ 0x3937c */
	uint8_t start_body[20];
	memset(start_body, 0, sizeof(start_body));
	start_body[0] = 0x01; start_body[1] = 0x00; start_body[2] = 0x80; start_body[3] = 0x00;
	bbd_send_rpc(fd, &tx_seq, &rel_seq, have_ack, last_rx_rel, 0x37u, start_body, 20u);
	usleep(250000);
	int post_n = bbd_drain_and_ack(fd, &tx_seq, &have_ack, &last_rx_rel, rx, sizeof(rx), NULL);
	printf("boot-fw: sent %u RPCs (%zu B, %u replies) + StartService(0x00800001); post-jump rx=%d B\n",
	    recs, pos, rx_pkts, post_n);
	if (post_n > 0) {
		printf("boot-fw: post-jump bytes:");
		for (int j = 0; j < post_n && j < 32; j++) printf(" %02x", rx[j]);
		printf("\n");
	}

	/* 5. Re-sync booted firmware's BBD Transport, then switch kernel to BBD+SSP mode & enable sensors */
	tx_seq = 0; rel_seq = 0;
	uint8_t resync_pl[2] = { 0x00, 0x01 };
	bbd_send_packet(fd, &tx_seq, 0x0380u, 0, 0, resync_pl, 2);
	usleep(50000);
	int rs_n = bbd_drain_and_ack(fd, &tx_seq, &have_ack, &last_rx_rel, rx, sizeof(rx), &got_sync);
	printf("boot-fw: post-boot RemoteSync rx=%d B\n", rs_n);

	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &zero);
	m = 2;
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);
	usleep(100000);
	uint32_t mask = 0x3fu;
	ioctl(fd, HEROLTE_SSP_IOC_ENABLE_SNS, &mask);
	uint32_t poll_ms = 1200;
	ioctl(fd, HEROLTE_SSP_IOC_POLL, &poll_ms);
	close(fd);

	return cmd_status();
}

static int
cmd_load_fw(const char *path)
{
	int fd = open_ssp();
	if (fd < 0) return 1;
	int f = open(path, O_RDONLY);
	if (f < 0) {
		perror(path);
		close(fd);
		return 1;
	}
	uint32_t m = 1;
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);
	uint32_t rst = 2;
	ioctl(fd, HEROLTE_SSP_IOC_RESET, &rst);
	usleep(20000);

	uint8_t buf[254];
	size_t total = 0;
	ssize_t n;
	while ((n = read(f, buf, sizeof(buf))) > 0) {
		ssize_t w = write(fd, buf, (size_t)n);
		if (w < 0) {
			perror("write /dev/herolte-ssp");
			close(f);
			close(fd);
			return 1;
		}
		total += (size_t)w;
	}
	printf("Streamed %zu bytes from %s over SSI\n", total, path);
	close(f);
	close(fd);
	return 0;
}

int
main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "Usage: %s status|hid|probe|diag|reset <0|1|2>|mode <0|1|2>|mcu <0|1>|ssp <hex...>|inject <k> <v...>|enable [mask]|poll [ms]|boot-fw <path>|load-fw <path>\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "status") == 0) return cmd_status();
	if (strcmp(argv[1], "hid") == 0)    return cmd_hid();
	if (strcmp(argv[1], "probe") == 0)  return cmd_probe();
	if (strcmp(argv[1], "diag") == 0)   return cmd_diag();
	if (strcmp(argv[1], "boot-fw") == 0 && argc >= 3) return cmd_boot_fw(argv[2]);
	if (strcmp(argv[1], "load-fw") == 0 && argc >= 3) return cmd_load_fw(argv[2]);

	int fd = open_ssp();
	if (fd < 0) return 1;

	if (strcmp(argv[1], "reset") == 0 && argc >= 3) {
		uint32_t v = (uint32_t)strtoul(argv[2], NULL, 0);
		int rc = ioctl(fd, HEROLTE_SSP_IOC_RESET, &v);
		if (rc < 0) perror("RESET");
		close(fd);
		return rc < 0 ? 1 : 0;
	}
	if (strcmp(argv[1], "mode") == 0 && argc >= 3) {
		uint32_t v = (uint32_t)strtoul(argv[2], NULL, 0);
		int rc = ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &v);
		if (rc < 0) perror("SET_MODE");
		close(fd);
		return rc < 0 ? 1 : 0;
	}
	if (strcmp(argv[1], "mcu") == 0 && argc >= 3) {
		uint32_t v = (uint32_t)strtoul(argv[2], NULL, 0);
		int rc = ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &v);
		if (rc < 0) perror("MCU_REQ");
		close(fd);
		return rc < 0 ? 1 : 0;
	}
	if (strcmp(argv[1], "ssp") == 0 && argc >= 3) {
		struct herolte_ssp_cmd sc;
		memset(&sc, 0, sizeof(sc));
		for (int i = 2; i < argc && sc.len < 250; i++) {
			sc.data[sc.len++] = (uint8_t)strtoul(argv[i], NULL, 16);
		}
		int rc = ioctl(fd, HEROLTE_SSP_IOC_SEND_SSP, &sc);
		if (rc < 0) perror("SEND_SSP");
		close(fd);
		return rc < 0 ? 1 : 0;
	}
	if (strcmp(argv[1], "enable") == 0) {
		uint32_t mask = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 0) : 0x3fu;
		int rc = ioctl(fd, HEROLTE_SSP_IOC_ENABLE_SNS, &mask);
		if (rc < 0) perror("ENABLE_SNS");
		uint32_t poll_ms = 1000;
		ioctl(fd, HEROLTE_SSP_IOC_POLL, &poll_ms);
		close(fd);
		return rc < 0 ? 1 : cmd_status();
	}
	if (strcmp(argv[1], "poll") == 0) {
		uint32_t ms = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 0) : 1000u;
		int rc = ioctl(fd, HEROLTE_SSP_IOC_POLL, &ms);
		if (rc < 0) perror("POLL");
		close(fd);
		return rc < 0 ? 1 : cmd_status();
	}
	if (strcmp(argv[1], "inject") == 0 && argc >= 4) {
		struct herolte_ssp_inject inj;
		memset(&inj, 0, sizeof(inj));
		inj.kind = (uint32_t)strtoul(argv[2], NULL, 0);
		for (int i = 3; i < argc && (i - 3) < 4; i++) {
			inj.v[i - 3] = (int32_t)strtol(argv[i], NULL, 0);
		}
		int rc = ioctl(fd, HEROLTE_SSP_IOC_INJECT, &inj);
		if (rc < 0) perror("INJECT");
		close(fd);
		return rc < 0 ? 1 : 0;
	}

	close(fd);
	fprintf(stderr, "Unknown command: %s\n", argv[1]);
	return 2;
}
