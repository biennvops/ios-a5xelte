/*
 * mfc-test: standalone iOS arm64 verification tool for /dev/hakios-mfc
 * (Exynos 8890 MFC v10 hardware H.264 / HEVC decoder).
 *
 * Usage:
 *   mfc-test                       run built-in H.264 + HEVC + power-cycle self-test
 *   mfc-test <file> [--hevc] [--crc]  decode an external Annex B stream
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

#include "herolte_mfc.h"
#include "mfc_test_streams.h"

static uint32_t
crc32_update(uint32_t c, const uint8_t *p, size_t n)
{
	c = ~c;
	while (n--) {
		c ^= *p++;
		for (int k = 0; k < 8; k++) {
			c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
		}
	}
	return ~c;
}

static double
now_sec(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return tv.tv_sec + tv.tv_usec / 1e6;
}

static int
read_mfc_power(uint32_t *out)
{
	size_t sz = sizeof(*out);

	return sysctlbyname("kern.herolte_mfc_power", out, &sz, NULL, 0);
}

static void
print_mfc_status(const char *label)
{
	char buf[256];
	size_t sz = sizeof(buf) - 1;

	if (sysctlbyname("kern.herolte_mfc_status", buf, &sz, NULL, 0) == 0) {
		buf[sz] = '\0';
		printf("mfc-test: [%s] sysctl: %s\n", label, buf);
	}
}

static size_t
next_unit_h264(const uint8_t *s, size_t n, size_t at)
{
	int slice_seen = 0;

	for (size_t i = at; i + 4 < n; i++) {
		if (s[i] != 0 || s[i + 1] != 0 || s[i + 2] != 1) {
			continue;
		}
		int nt = s[i + 3] & 31;
		if (nt == 1 || nt == 5) {
			if (slice_seen && (s[i + 4] & 0x80)) {
				return (i > at && s[i - 1] == 0) ? i - 1 : i;
			}
			slice_seen = 1;
		} else if (slice_seen && (nt == 6 || nt == 7 || nt == 8 || nt == 9)) {
			return (i > at && s[i - 1] == 0) ? i - 1 : i;
		}
	}
	return n;
}

static size_t
next_unit_hevc(const uint8_t *s, size_t n, size_t at)
{
	int slice_seen = 0;

	for (size_t i = at; i + 5 < n; i++) {
		if (s[i] != 0 || s[i + 1] != 0 || s[i + 2] != 1) {
			continue;
		}
		int nt = (s[i + 3] >> 1) & 63;
		if (nt <= 21) {
			if (slice_seen && (s[i + 5] & 0x80)) {
				return (i > at && s[i - 1] == 0) ? i - 1 : i;
			}
			slice_seen = 1;
		} else if (slice_seen && (nt == 32 || nt == 33 || nt == 34 || nt == 35 || nt == 39)) {
			return (i > at && s[i - 1] == 0) ? i - 1 : i;
		}
	}
	return n;
}

static int
run_embedded(int fd, uint32_t codec, const char *name,
    const uint8_t *bs, const uint32_t *units, size_t nframes, const uint32_t *expected_crcs)
{
	struct hakios_mfc_open o;

	memset(&o, 0, sizeof(o));
	o.codec = codec;
	o.header = (uint64_t)(uintptr_t)bs;
	o.header_bytes = units[1];
	if (ioctl(fd, HAKIOS_MFC_OPEN, &o) != 0) {
		fprintf(stderr, "mfc-test: %s HAKIOS_MFC_OPEN failed: %s\n", name, strerror(errno));
		return 1;
	}
	printf("mfc-test: %s opened %ux%u (stride=%u rows=%u)\n", name, o.width, o.height, o.stride, o.rows);
	if (o.width != MFC_TEST_W || o.height != MFC_TEST_H) {
		fprintf(stderr, "mfc-test: %s unexpected size %ux%u (want %ux%u)\n",
		    name, o.width, o.height, MFC_TEST_W, MFC_TEST_H);
		return 1;
	}

	size_t y_sz = (size_t)o.width * o.height;
	size_t uv_sz = y_sz / 2;
	uint8_t *y = calloc(1, y_sz);
	uint8_t *uv = calloc(1, uv_sz);
	if (!y || !uv) {
		free(y);
		free(uv);
		return 1;
	}

	unsigned shown = 0, exact = 0;
	double t0 = now_sec();
	for (size_t i = 0; i <= nframes + 4; i++) {
		struct hakios_mfc_decode d;

		memset(&d, 0, sizeof(d));
		if (i < nframes) {
			d.stream = (uint64_t)(uintptr_t)(bs + units[i]);
			d.bytes = units[i + 1] - units[i];
			d.tag = (uint32_t)i;
		}
		d.y = (uint64_t)(uintptr_t)y;
		d.uv = (uint64_t)(uintptr_t)uv;
		d.y_stride = o.width;
		d.uv_stride = o.width;
		d.room_width = o.width;
		d.room_height = o.height;

		if (ioctl(fd, HAKIOS_MFC_DECODE, &d) != 0) {
			fprintf(stderr, "mfc-test: %s decode unit %zu failed: %s\n", name, i, strerror(errno));
			free(y);
			free(uv);
			return 1;
		}
		if (d.shown) {
			uint32_t c = crc32_update(crc32_update(0, y, y_sz), uv, uv_sz);
			size_t nz_y = 0, nz_uv = 0;
			for (size_t k = 0; k < y_sz; k++) {
				nz_y += (y[k] != 0);
			}
			for (size_t k = 0; k < uv_sz; k++) {
				nz_uv += (uv[k] != 0);
			}
			int ok = (d.shown_tag < nframes && c == expected_crcs[d.shown_tag]);
			if (ok) {
				exact++;
			}
			shown++;
			printf("mfc-test: %s frame %u: crc=0x%08x (want 0x%08x) %s nz_y=%zu/%zu nz_uv=%zu/%zu\n",
			    name, d.shown_tag, c, d.shown_tag < nframes ? expected_crcs[d.shown_tag] : 0u,
			    ok ? "EXACT" : "DIFF", nz_y, y_sz, nz_uv, uv_sz);
		}
		if (d.bytes == 0 && (d.finished || !d.shown)) {
			break;
		}
	}
	double dt = now_sec() - t0;
	free(y);
	free(uv);

	printf("mfc-test: %s summary: %u/%zu shown, %u/%zu exact ffmpeg CRC in %.2f ms\n",
	    name, shown, nframes, exact, nframes, dt * 1000.0);
	return (shown == nframes && exact == nframes) ? 0 : 1;
}

static int
run_selftest(void)
{
	uint32_t pwr = 0xdeadbeefu;

	if (read_mfc_power(&pwr) == 0) {
		printf("mfc-test: before open pd-mfc=0x%x\n", pwr);
	}
	print_mfc_status("before");

	int fd = open("/dev/hakios-mfc", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "mfc-test: open(/dev/hakios-mfc) failed: %s\n", strerror(errno));
		return 1;
	}

	struct hakios_mfc_info info;
	memset(&info, 0, sizeof(info));
	if (ioctl(fd, HAKIOS_MFC_INFO, &info) != 0) {
		fprintf(stderr, "mfc-test: HAKIOS_MFC_INFO failed: %s\n", strerror(errno));
		close(fd);
		return 1;
	}
	uint8_t kind = (uint8_t)((info.fw_version >> 24) & 0xFFu);
	if (kind < 32 || kind > 126) {
		kind = '?';
	}
	printf("mfc-test: INFO fw=0x%08x (%02x-%02x-%02x %c) hw=0x%x pd=0x%x pool=0x%llx (%u MiB)\n",
	    info.fw_version, (info.fw_version >> 16) & 0xFFu, (info.fw_version >> 8) & 0xFFu,
	    info.fw_version & 0xFFu, kind, info.mfc_version, info.pd_status,
	    (unsigned long long)info.pool_pa, info.pool_size >> 20);

	int fail = 0;
	fail |= run_embedded(fd, HAKIOS_MFC_H264, "H.264", mfc_test_h264, mfc_test_h264_units,
	    sizeof(mfc_test_h264_crcs) / sizeof(mfc_test_h264_crcs[0]), mfc_test_h264_crcs);
	fail |= run_embedded(fd, HAKIOS_MFC_HEVC, "HEVC", mfc_test_hevc, mfc_test_hevc_units,
	    sizeof(mfc_test_hevc_crcs) / sizeof(mfc_test_hevc_crcs[0]), mfc_test_hevc_crcs);

	close(fd);

	if (read_mfc_power(&pwr) == 0) {
		printf("mfc-test: after close #1 pd-mfc=0x%x (%s)\n", pwr, pwr == 0 ? "OFF OK" : "STILL ON!");
		if (pwr != 0) {
			fail = 1;
		}
	}

	/* Verify clean power-cycle recovery: re-open, decode H.264 again, close, verify pd-mfc off. */
	fd = open("/dev/hakios-mfc", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "mfc-test: reopen #2 failed: %s\n", strerror(errno));
		return 1;
	}
	fail |= run_embedded(fd, HAKIOS_MFC_H264, "H.264-reopen", mfc_test_h264, mfc_test_h264_units,
	    sizeof(mfc_test_h264_crcs) / sizeof(mfc_test_h264_crcs[0]), mfc_test_h264_crcs);
	close(fd);

	if (read_mfc_power(&pwr) == 0) {
		printf("mfc-test: after close #2 pd-mfc=0x%x (%s)\n", pwr, pwr == 0 ? "OFF OK" : "STILL ON!");
		if (pwr != 0) {
			fail = 1;
		}
	}
	print_mfc_status("after");
	printf("mfc-test: SELFTEST %s\n", fail == 0 ? "PASS" : "FAIL");
	return fail;
}

static int
run_file(const char *path, uint32_t codec, int show_crc)
{
	int file = open(path, O_RDONLY);
	struct stat st;
	if (file < 0 || fstat(file, &st) != 0 || st.st_size <= 0) {
		perror("mfc-test: open input");
		return 1;
	}
	uint8_t *s = malloc((size_t)st.st_size);
	if (!s || read(file, s, (size_t)st.st_size) != st.st_size) {
		perror("mfc-test: read input");
		free(s);
		close(file);
		return 1;
	}
	close(file);

	int fd = open("/dev/hakios-mfc", O_RDWR);
	if (fd < 0) {
		perror("mfc-test: open(/dev/hakios-mfc)");
		free(s);
		return 1;
	}

	size_t (*next_fn)(const uint8_t *, size_t, size_t) =
	    (codec == HAKIOS_MFC_HEVC) ? next_unit_hevc : next_unit_h264;
	size_t end = next_fn(s, (size_t)st.st_size, 0);

	struct hakios_mfc_open o;
	memset(&o, 0, sizeof(o));
	o.codec = codec;
	o.header = (uint64_t)(uintptr_t)s;
	o.header_bytes = (uint32_t)end;
	if (ioctl(fd, HAKIOS_MFC_OPEN, &o) != 0) {
		perror("mfc-test: HAKIOS_MFC_OPEN");
		close(fd);
		free(s);
		return 1;
	}
	printf("mfc-test: %s %ux%u (%s)\n", path, o.width, o.height, codec == HAKIOS_MFC_HEVC ? "HEVC" : "H.264");

	size_t y_sz = (size_t)o.width * o.height;
	size_t uv_sz = y_sz / 2;
	uint8_t *y = malloc(y_sz);
	uint8_t *uv = malloc(uv_sz);
	struct rusage a, b;
	getrusage(RUSAGE_SELF, &a);
	double t0 = now_sec();
	size_t at = 0;
	unsigned frames = 0, shown = 0;

	for (;;) {
		struct hakios_mfc_decode d;

		memset(&d, 0, sizeof(d));
		if (at < (size_t)st.st_size) {
			end = next_fn(s, (size_t)st.st_size, at);
			d.stream = (uint64_t)(uintptr_t)(s + at);
			d.bytes = (uint32_t)(end - at);
			at = end;
			d.tag = frames++;
		}
		d.y = (uint64_t)(uintptr_t)y;
		d.uv = (uint64_t)(uintptr_t)uv;
		d.y_stride = d.uv_stride = o.width;
		d.room_width = o.width;
		d.room_height = o.height;
		if (ioctl(fd, HAKIOS_MFC_DECODE, &d) != 0) {
			perror("mfc-test: HAKIOS_MFC_DECODE");
			break;
		}
		if (d.shown) {
			shown++;
			if (show_crc) {
				uint32_t c = crc32_update(crc32_update(0, y, y_sz), uv, uv_sz);
				printf("frame %u: crc 0x%08x\n", d.shown_tag, c);
			}
		}
		if (d.bytes == 0 && (d.finished || !d.shown)) {
			break;
		}
	}
	double sec = now_sec() - t0;
	getrusage(RUSAGE_SELF, &b);
	double cpu = (b.ru_utime.tv_sec - a.ru_utime.tv_sec) + (b.ru_utime.tv_usec - a.ru_utime.tv_usec) / 1e6 +
	    (b.ru_stime.tv_sec - a.ru_stime.tv_sec) + (b.ru_stime.tv_usec - a.ru_stime.tv_usec) / 1e6;
	printf("mfc-test: %u in, %u shown in %.3f s (%.1f fps), CPU %.3f s (%.0f%%)\n",
	    frames, shown, sec, sec > 0 ? shown / sec : 0.0, cpu, sec > 0 ? cpu * 100.0 / sec : 0.0);

	close(fd);
	free(y);
	free(uv);
	free(s);
	return shown > 0 ? 0 : 1;
}

int
main(int argc, char **argv)
{
	if (argc < 2 || strcmp(argv[1], "--selftest") == 0) {
		return run_selftest();
	}
	uint32_t codec = HAKIOS_MFC_H264;
	int show_crc = 0;
	const char *path = argv[1];
	for (int i = 2; i < argc; i++) {
		if (strcmp(argv[i], "--hevc") == 0) {
			codec = HAKIOS_MFC_HEVC;
		} else if (strcmp(argv[i], "--crc") == 0 || strcmp(argv[i], "y") == 0) {
			show_crc = 1;
		}
	}
	return run_file(path, codec, show_crc);
}
