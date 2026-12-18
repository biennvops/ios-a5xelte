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
 *   load-fw <path>      Stream BCM4774 firmware blob (raw binary) via PassThru SSI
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

#define HEROLTE_SSP_IOC_STATUS      _IOR('S', 1, struct herolte_ssp_status)
#define HEROLTE_SSP_IOC_SET_MODE    _IOW('S', 2, uint32_t)
#define HEROLTE_SSP_IOC_RESET       _IOW('S', 3, uint32_t)
#define HEROLTE_SSP_IOC_SEND_SSP    _IOW('S', 4, struct herolte_ssp_cmd)
#define HEROLTE_SSP_IOC_INJECT      _IOW('S', 5, struct herolte_ssp_inject)
#define HEROLTE_SSP_IOC_RAW_XFER    _IOWR('S', 6, struct herolte_ssp_cmd)
#define HEROLTE_SSP_IOC_MCU_REQ     _IOW('S', 7, uint32_t)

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
	printf("spi1: ch_cfg=%#x clk_cfg=%#x status=%#x\n",
	    st.spi_ch_cfg, st.spi_clk_cfg, st.spi_status);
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
	printf("Initial: gps_pwr=%u host_req=%u mcu_req=%u mcu_resp=%u spi_st=%#x\n",
	    (st.gpio_bits >> 0) & 1u, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 2) & 1u,
	    (st.gpio_bits >> 3) & 1u, st.spi_status);

	uint32_t m = 1; /* PassThru */
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);

	/* Pulse GPS_PWR_EN high */
	uint32_t rst = 2;
	ioctl(fd, HEROLTE_SSP_IOC_RESET, &rst);
	usleep(50000);

	/* Assert MCU_REQ=1 and check MCU_RESP */
	uint32_t one = 1, zero = 0;
	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &one);
	usleep(10000);
	ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
	printf("After reset+MCU_REQ=1: gps_pwr=%u host_req=%u mcu_req=%u mcu_resp=%u\n",
	    (st.gpio_bits >> 0) & 1u, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 2) & 1u,
	    (st.gpio_bits >> 3) & 1u);

	/* Try 2-byte raw SSI READ header {0x20, 0x00} */
	struct herolte_ssp_cmd xfer;
	memset(&xfer, 0, sizeof(xfer));
	xfer.len = 2;
	xfer.data[0] = 0x20;
	xfer.data[1] = 0x00;
	if (ioctl(fd, HEROLTE_SSP_IOC_RAW_XFER, &xfer) == 0) {
		printf("Raw SSI READ(2) reply: %02x %02x\n", xfer.data[0], xfer.data[1]);
	}

	/* Send Broadcom ROM autobaud (0x80 x 16) over SSI write and poll reply */
	uint8_t ab[16];
	memset(ab, 0x80, sizeof(ab));
	for (int attempt = 0; attempt < 5; attempt++) {
		ssize_t w = write(fd, ab, sizeof(ab));
		usleep(12000);
		ioctl(fd, HEROLTE_SSP_IOC_STATUS, &st);
		uint8_t buf[256];
		ssize_t r = read(fd, buf, sizeof(buf));
		if (r > 0 || ((st.gpio_bits >> 1) & 1u)) {
			printf("Autobaud[%d] w=%zd host_req=%u mcu_resp=%u -> %zd bytes:",
			    attempt, w, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 3) & 1u, r);
			for (ssize_t i = 0; i < r && i < 32; i++) printf(" %02x", buf[i]);
			printf("\n");
			if (r > 0) break;
		} else if (attempt == 4) {
			printf("Autobaud[4] w=%zd host_req=%u mcu_resp=%u -> %zd bytes\n",
			    w, (st.gpio_bits >> 1) & 1u, (st.gpio_bits >> 3) & 1u, r);
		}
	}

	ioctl(fd, HEROLTE_SSP_IOC_MCU_REQ, &zero);
	m = 0;
	ioctl(fd, HEROLTE_SSP_IOC_SET_MODE, &m);
	close(fd);
	return 0;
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
		fprintf(stderr, "Usage: %s status|hid|probe|reset <0|1|2>|mode <0|1|2>|mcu <0|1>|ssp <hex...>|inject <k> <v...>|load-fw <path>\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "status") == 0) return cmd_status();
	if (strcmp(argv[1], "hid") == 0)    return cmd_hid();
	if (strcmp(argv[1], "probe") == 0)  return cmd_probe();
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
