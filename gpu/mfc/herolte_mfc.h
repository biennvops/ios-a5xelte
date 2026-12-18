/*
 * /dev/hakios-mfc: Exynos 8890 MFC v10 (mfc0@152E0000) hardware video decoder
 * interface for hero2lte (Galaxy S7 Edge SM-G935K, iOS 16.7.16).
 */
#ifndef _SYS_HEROLTE_MFC_H_
#define _SYS_HEROLTE_MFC_H_

#include <stdint.h>
#include <sys/ioccom.h>

#define HAKIOS_MFC_H264         0u
#define HAKIOS_MFC_HEVC         1u

struct hakios_mfc_open {
	uint32_t codec;
	uint32_t header_bytes;
	uint64_t header;
	uint32_t width, height;
	uint32_t flags;
	uint32_t stride;
	uint32_t rows;
	uint32_t reserved;
};

struct hakios_mfc_decode {
	uint64_t stream;
	uint32_t bytes;
	uint32_t tag;
	uint64_t y, uv;
	uint32_t y_stride, uv_stride;
	uint32_t shown;
	uint32_t shown_tag;
	uint32_t width, height;
	uint32_t finished;
	uint32_t room_width;
	uint32_t room_height;
	uint32_t surface;
	int32_t slot;
	int32_t shown_slot;
	uint32_t used;
};

struct hakios_mfc_info {
	uint32_t fw_version;
	uint32_t mfc_version;
	uint32_t pd_status;
	uint32_t pool_size;
	uint64_t pool_pa;
	uint64_t frames_decoded;
};

#define HAKIOS_MFC_ZERO_COPY    1u

#define HAKIOS_MFC_OPEN         _IOWR('M', 1, struct hakios_mfc_open)
#define HAKIOS_MFC_DECODE       _IOWR('M', 2, struct hakios_mfc_decode)
#define HAKIOS_MFC_INFO         _IOR('M', 3, struct hakios_mfc_info)

#endif /* _SYS_HEROLTE_MFC_H_ */
