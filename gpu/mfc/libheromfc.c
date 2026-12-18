/*
 * libheromfc.dylib: VideoToolbox hardware H.264 ('avc1') and HEVC ('hvc1')
 * decoder plugin for hero2lte (Exynos 8890 MFC v10 via /dev/hakios-mfc).
 *
 * Loaded optionally into mediaserverd by libheroapp.dylib when /dev/hakios-mfc
 * exists and /private/var/herolte/mfc.off is absent. Falls back cleanly to
 * Apple's software decoders whenever /dev/hakios-mfc is busy, missing firmware,
 * or asked for >8-bit / non-4:2:0 streams. Closes /dev/hakios-mfc in finalize()
 * so pd-mfc powers down immediately when playback ends.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "herolte_mfc.h"

static CFTypeID (*VTVideoDecoderGetClassID_)(void);
static void *(*VTVideoDecoderGetCMBaseObject_)(void *decoder);
static OSStatus (*VTDecoderSessionSetPixelBufferAttributes_)(void *session, CFDictionaryRef attributes);
static CVPixelBufferPoolRef (*VTDecoderSessionGetPixelBufferPool_)(void *session);
static OSStatus (*VTDecoderSessionEmitDecodedFrame_)(void *session, void *frame, OSStatus status, uint32_t infoFlags, CVImageBufferRef image);
static OSStatus (*VTRegisterVideoDecoderWithInfo_)(uint32_t codec, CFDictionaryRef info, OSStatus (*create)(uint32_t, CFAllocatorRef, void **));
static OSStatus (*CMDerivedObjectCreate_)(CFAllocatorRef allocator, const void *vtable, CFTypeID classID, void **out);
static void *(*CMBaseObjectGetDerivedStorage_)(void *object);
static const CFStringRef *kVTVideoDecoderList_DecoderID_;
static const CFStringRef *kVTVideoDecoderList_DecoderName_;

#define ERR_COULD_NOT_FIND      (-12906)
#define ERR_BAD_DATA            (-12909)
#define ERR_MALFUNCTION         (-12911)
#define PENDING_MAX             64
#define RECENT_FRAMES           6

struct heromfc_dec {
	int fd;
	uint32_t codec;
	void *session;
	int length_size;
	uint8_t *header;
	size_t header_bytes;
	bool opened;
	bool drained;
	uint32_t width, height;
	CFTypeRef matrix, primaries, transfer;
	CVPixelBufferRef recent[RECENT_FRAMES];
	unsigned recent_at;
	CVPixelBufferRef spare;
	uint32_t next_tag;
	void *pending[PENDING_MAX];
	bool pending_set[PENDING_MAX];
	uint8_t *stream;
	size_t stream_bytes;
};

static void
mfc_log(const char *fmt, ...)
{
	char line[256];
	va_list ap;

	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n > 0) {
		if (n >= (int)sizeof(line)) {
			n = (int)sizeof(line) - 1;
		}
		(void)write(2, line, (size_t)n);
	}
}

static struct heromfc_dec *
dec_storage(void *decoder)
{
	return CMBaseObjectGetDerivedStorage_(VTVideoDecoderGetCMBaseObject_(decoder));
}

static bool
append_nal(uint8_t **to, size_t *at, size_t *room, const uint8_t *from, size_t bytes)
{
	static const uint8_t sc[4] = { 0, 0, 0, 1 };

	if (*at + bytes + 4 > *room) {
		size_t nroom = (*at + bytes + 4) * 2;
		uint8_t *p = realloc(*to, nroom);
		if (!p) {
			return false;
		}
		*to = p;
		*room = nroom;
	}
	memcpy(*to + *at, sc, 4);
	memcpy(*to + *at + 4, from, bytes);
	*at += bytes + 4;
	return true;
}

static bool
is_8bit_420(struct heromfc_dec *d, CMVideoFormatDescriptionRef format)
{
	if (d->codec == HAKIOS_MFC_H264) {
		const uint8_t *sps = NULL;
		size_t bytes = 0;

		if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, 0, &sps, &bytes, NULL, NULL) != noErr || bytes < 2) {
			return false;
		}
		return sps[1] == 66 || sps[1] == 77 || sps[1] == 88 || sps[1] == 100;
	}
	CFDictionaryRef atoms = CMFormatDescriptionGetExtension(format, kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms);
	CFDataRef hvcc = (atoms && CFGetTypeID(atoms) == CFDictionaryGetTypeID()) ? CFDictionaryGetValue(atoms, CFSTR("hvcC")) : NULL;
	if (!hvcc || CFGetTypeID(hvcc) != CFDataGetTypeID() || CFDataGetLength(hvcc) < 19) {
		return false;
	}
	const uint8_t *c = CFDataGetBytePtr(hvcc);
	return (c[16] & 3) == 1 && (c[17] & 7) == 0 && (c[18] & 7) == 0;
}

static bool
open_stream(struct heromfc_dec *d)
{
	struct hakios_mfc_open req;

	memset(&req, 0, sizeof(req));
	req.codec = d->codec;
	req.header = (uint64_t)(uintptr_t)d->header;
	req.header_bytes = (uint32_t)d->header_bytes;
	if (ioctl(d->fd, HAKIOS_MFC_OPEN, &req) != 0) {
		return false;
	}
	if (req.width > d->width || req.height > d->height) {
		return false;
	}
	d->opened = true;
	d->drained = false;
	return true;
}

static OSStatus
vt_start_session(void *decoder, void *session, CMVideoFormatDescriptionRef format)
{
	struct heromfc_dec *d = dec_storage(decoder);
	OSStatus (*get_ps)(CMFormatDescriptionRef, size_t, const uint8_t **, size_t *, size_t *, int *) =
	    (d->codec == HAKIOS_MFC_H264) ? CMVideoFormatDescriptionGetH264ParameterSetAtIndex
	                                  : CMVideoFormatDescriptionGetHEVCParameterSetAtIndex;
	size_t count = 0, room = 0;

	d->session = session;
	if (get_ps(format, 0, NULL, NULL, &count, &d->length_size) != noErr ||
	    count == 0 || d->length_size < 1 || d->length_size > 4) {
		return ERR_COULD_NOT_FIND;
	}
	if (!is_8bit_420(d, format)) {
		return ERR_COULD_NOT_FIND;
	}
	for (size_t i = 0; i < count; i++) {
		const uint8_t *ps = NULL;
		size_t bytes = 0;
		if (get_ps(format, i, &ps, &bytes, NULL, NULL) == noErr) {
			if (!append_nal(&d->header, &d->header_bytes, &room, ps, bytes)) {
				return ERR_COULD_NOT_FIND;
			}
		}
	}
	CMVideoDimensions dim = CMVideoFormatDescriptionGetDimensions(format);
	d->width = (uint32_t)dim.width;
	d->height = (uint32_t)dim.height;
	if (!open_stream(d)) {
		return ERR_COULD_NOT_FIND;
	}

	CFBooleanRef full = CMFormatDescriptionGetExtension(format, kCMFormatDescriptionExtension_FullRangeVideo);
	int32_t pix = (full && CFBooleanGetValue(full))
	    ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
	    : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
	int32_t w = dim.width, h = dim.height;

#define KEEP_EXT(dst, key) do { CFTypeRef v_ = CMFormatDescriptionGetExtension(format, key); d->dst = v_ ? CFRetain(v_) : NULL; } while (0)
	KEEP_EXT(matrix, kCMFormatDescriptionExtension_YCbCrMatrix);
	KEEP_EXT(primaries, kCMFormatDescriptionExtension_ColorPrimaries);
	KEEP_EXT(transfer, kCMFormatDescriptionExtension_TransferFunction);
#undef KEEP_EXT

	CFNumberRef pix_n = CFNumberCreate(NULL, kCFNumberSInt32Type, &pix);
	CFNumberRef w_n = CFNumberCreate(NULL, kCFNumberSInt32Type, &w);
	CFNumberRef h_n = CFNumberCreate(NULL, kCFNumberSInt32Type, &h);
	CFDictionaryRef iosurf = CFDictionaryCreate(NULL, NULL, NULL, 0,
	    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	const void *keys[] = {
		kCVPixelBufferPixelFormatTypeKey,
		kCVPixelBufferWidthKey,
		kCVPixelBufferHeightKey,
		kCVPixelBufferIOSurfacePropertiesKey,
	};
	const void *vals[] = { pix_n, w_n, h_n, iosurf };
	CFDictionaryRef attrs = CFDictionaryCreate(NULL, keys, vals, 4,
	    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	OSStatus st = VTDecoderSessionSetPixelBufferAttributes_(session, attrs);
	CFRelease(attrs);
	CFRelease(iosurf);
	CFRelease(pix_n);
	CFRelease(w_n);
	CFRelease(h_n);
	return st;
}

static void
emit_frame(struct heromfc_dec *d, uint32_t tag, CVPixelBufferRef image)
{
	uint32_t idx = tag % PENDING_MAX;

	if (!d->pending_set[idx]) {
		return;
	}
	d->pending_set[idx] = false;
	if (image) {
		if (d->matrix) {
			CVBufferSetAttachment(image, kCVImageBufferYCbCrMatrixKey, d->matrix, kCVAttachmentMode_ShouldPropagate);
		}
		if (d->primaries) {
			CVBufferSetAttachment(image, kCVImageBufferColorPrimariesKey, d->primaries, kCVAttachmentMode_ShouldPropagate);
		}
		if (d->transfer) {
			CVBufferSetAttachment(image, kCVImageBufferTransferFunctionKey, d->transfer, kCVAttachmentMode_ShouldPropagate);
		}
	}
	VTDecoderSessionEmitDecodedFrame_(d->session, d->pending[idx], noErr, image ? 0u : 2u, image);
	if (image) {
		CVPixelBufferRetain(image);
		if (d->recent[d->recent_at]) {
			CVPixelBufferRelease(d->recent[d->recent_at]);
		}
		d->recent[d->recent_at] = image;
		d->recent_at = (d->recent_at + 1u) % RECENT_FRAMES;
	}
}

static OSStatus
decode_unit(struct heromfc_dec *d, const uint8_t *stream, size_t bytes, uint32_t tag, bool *finished)
{
	struct hakios_mfc_decode req;
	CVPixelBufferRef image = d->spare;
	OSStatus status = noErr;

	d->spare = NULL;
	if (!image) {
		CVPixelBufferPoolRef pool = VTDecoderSessionGetPixelBufferPool_(d->session);
		if (!pool || CVPixelBufferPoolCreatePixelBuffer(NULL, pool, &image) != kCVReturnSuccess || !image) {
			return ERR_MALFUNCTION;
		}
	}
	memset(&req, 0, sizeof(req));
	req.stream = (uint64_t)(uintptr_t)stream;
	req.bytes = (uint32_t)bytes;
	req.tag = tag;

	CVPixelBufferLockBaseAddress(image, 0);
	req.y = (uint64_t)(uintptr_t)CVPixelBufferGetBaseAddressOfPlane(image, 0);
	req.uv = (uint64_t)(uintptr_t)CVPixelBufferGetBaseAddressOfPlane(image, 1);
	req.y_stride = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(image, 0);
	req.uv_stride = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(image, 1);
	req.room_width = (uint32_t)CVPixelBufferGetWidth(image);
	req.room_height = (uint32_t)CVPixelBufferGetHeight(image);
	if (ioctl(d->fd, HAKIOS_MFC_DECODE, &req) != 0) {
		status = (errno == EBADMSG) ? ERR_BAD_DATA : ERR_MALFUNCTION;
	}
	CVPixelBufferUnlockBaseAddress(image, 0);

	if (finished) {
		*finished = req.finished != 0;
	}
	if (status == noErr && req.shown) {
		emit_frame(d, req.shown_tag, image);
		CVPixelBufferRelease(image);
	} else {
		d->spare = image;
	}
	return status;
}

static OSStatus
vt_decode_frame(void *decoder, void *frame, CMSampleBufferRef sample, uint32_t flags, uint32_t *info)
{
	struct heromfc_dec *d = dec_storage(decoder);
	CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
	size_t total = block ? CMBlockBufferGetDataLength(block) : 0;
	size_t at = 0, out = 0, room = d->stream_bytes;

	(void)flags;
	if (info) {
		*info = 1u; /* kVTDecodeInfo_Asynchronous */
	}
	uint8_t *src = malloc(total + 1);
	if (!src || !block || CMBlockBufferCopyDataBytes(block, 0, total, src) != kCMBlockBufferNoErr) {
		free(src);
		VTDecoderSessionEmitDecodedFrame_(d->session, frame, ERR_BAD_DATA, 0, NULL);
		return noErr;
	}
	bool ok = true;
	while (at + (size_t)d->length_size <= total) {
		size_t nlen = 0;
		for (int i = 0; i < d->length_size; i++) {
			nlen = (nlen << 8) | src[at + (size_t)i];
		}
		at += (size_t)d->length_size;
		if (nlen > total - at) {
			break;
		}
		if (!append_nal(&d->stream, &out, &room, src + at, nlen)) {
			ok = false;
			break;
		}
		at += nlen;
	}
	d->stream_bytes = room;
	free(src);
	if (!ok || !d->stream) {
		VTDecoderSessionEmitDecodedFrame_(d->session, frame, ERR_MALFUNCTION, 0, NULL);
		return noErr;
	}
	if (d->drained) {
		CFArrayRef atts = CMSampleBufferGetSampleAttachmentsArray(sample, false);
		CFDictionaryRef first = (atts && CFArrayGetCount(atts) > 0) ? CFArrayGetValueAtIndex(atts, 0) : NULL;
		CFBooleanRef not_sync = first ? CFDictionaryGetValue(first, kCMSampleAttachmentKey_NotSync) : NULL;
		if (not_sync && CFBooleanGetValue(not_sync)) {
			VTDecoderSessionEmitDecodedFrame_(d->session, frame, noErr, 2u, NULL);
			return noErr;
		}
		if (!open_stream(d)) {
			VTDecoderSessionEmitDecodedFrame_(d->session, frame, ERR_MALFUNCTION, 0, NULL);
			return noErr;
		}
	}
	uint32_t tag = d->next_tag++ & 0x7FFFFFFFu;
	if (d->pending_set[tag % PENDING_MAX]) {
		VTDecoderSessionEmitDecodedFrame_(d->session, d->pending[tag % PENDING_MAX], ERR_BAD_DATA, 0, NULL);
	}
	d->pending[tag % PENDING_MAX] = frame;
	d->pending_set[tag % PENDING_MAX] = true;

	OSStatus st = decode_unit(d, d->stream, out, tag, NULL);
	if (st == ERR_MALFUNCTION) {
		d->pending_set[tag % PENDING_MAX] = false;
		VTDecoderSessionEmitDecodedFrame_(d->session, frame, ERR_MALFUNCTION, 0, NULL);
	} else if (st != noErr) {
		emit_frame(d, tag, NULL);
	}
	return noErr;
}

static OSStatus
vt_finish_delayed(void *decoder)
{
	struct heromfc_dec *d = dec_storage(decoder);
	bool finished = false;

	for (int i = 0; d->opened && !finished && i < PENDING_MAX; i++) {
		if (decode_unit(d, NULL, 0, 0, &finished) != noErr) {
			break;
		}
	}
	d->drained = d->opened;
	for (int i = 0; i < PENDING_MAX; i++) {
		if (d->pending_set[i]) {
			d->pending_set[i] = false;
			VTDecoderSessionEmitDecodedFrame_(d->session, d->pending[i], noErr, 2u, NULL);
		}
	}
	return noErr;
}

static Boolean
vt_can_accept(void *decoder, CMFormatDescriptionRef format)
{
	(void)decoder;
	(void)format;
	return false;
}

static OSStatus
vt_copy_supported(void *decoder, CFDictionaryRef *out)
{
	(void)decoder;
	*out = CFDictionaryCreate(NULL, NULL, NULL, 0,
	    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	return noErr;
}

static void
vt_finalize(void *object)
{
	struct heromfc_dec *d = CMBaseObjectGetDerivedStorage_(object);

	if (d->fd >= 0) {
		close(d->fd);
		d->fd = -1;
	}
	for (unsigned i = 0; i < RECENT_FRAMES; i++) {
		if (d->recent[i]) {
			CVPixelBufferRelease(d->recent[i]);
		}
	}
	free(d->header);
	free(d->stream);
	if (d->matrix) { CFRelease(d->matrix); }
	if (d->primaries) { CFRelease(d->primaries); }
	if (d->transfer) { CFRelease(d->transfer); }
	if (d->spare) { CVPixelBufferRelease(d->spare); }
}

static const struct {
	uint64_t version;
	size_t storage;
	void *equal, *invalidate;
	void (*finalize)(void *);
	void *copy_description, *copy_property, *set_property, *barrier, *protocol;
} hm_base_class = {
	1, sizeof(struct heromfc_dec), NULL, NULL, vt_finalize, NULL, NULL, NULL, NULL, NULL
};

static const struct {
	uint64_t version;
	OSStatus (*start)(void *, void *, CMVideoFormatDescriptionRef);
	OSStatus (*decode)(void *, void *, CMSampleBufferRef, uint32_t, uint32_t *);
	OSStatus (*copy_supported)(void *, CFDictionaryRef *);
	void *set_properties, *copy_serializable;
	Boolean (*can_accept)(void *, CMFormatDescriptionRef);
	OSStatus (*finish)(void *);
	void *later[4];
} hm_dec_class = {
	3, vt_start_session, vt_decode_frame, vt_copy_supported, NULL, NULL,
	vt_can_accept, vt_finish_delayed, { NULL, NULL, NULL, NULL }
};

static const struct {
	void *zero;
	const void *base, *derived;
} hm_vtable = { NULL, &hm_base_class, &hm_dec_class };

static OSStatus
vt_create(uint32_t codec, CFAllocatorRef allocator, void **out)
{
	int fd = open("/dev/hakios-mfc", O_RDWR);
	if (fd < 0) {
		return ERR_COULD_NOT_FIND;
	}
	void *obj = NULL;
	OSStatus st = CMDerivedObjectCreate_(allocator, &hm_vtable, VTVideoDecoderGetClassID_(), &obj);
	if (st != noErr) {
		close(fd);
		return st;
	}
	struct heromfc_dec *d = CMBaseObjectGetDerivedStorage_(obj);
	memset(d, 0, sizeof(*d));
	d->fd = fd;
	d->codec = (codec == 'avc1') ? HAKIOS_MFC_H264 : HAKIOS_MFC_HEVC;
	*out = obj;
	return noErr;
}

__attribute__((constructor)) static void
heromfc_register(void)
{
	if (access("/dev/hakios-mfc", F_OK) != 0 || access("/private/var/herolte/mfc.off", F_OK) == 0) {
		return;
	}
	void *vt = dlopen("/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox", RTLD_NOW | RTLD_GLOBAL);
	void *cm = dlopen("/System/Library/Frameworks/CoreMedia.framework/CoreMedia", RTLD_NOW | RTLD_GLOBAL);
	if (!vt || !cm) {
		return;
	}
#define LOOK(h, sym) (sym##_ = dlsym(h, #sym))
	if (!LOOK(vt, VTVideoDecoderGetClassID) ||
	    !LOOK(vt, VTVideoDecoderGetCMBaseObject) ||
	    !LOOK(vt, VTDecoderSessionSetPixelBufferAttributes) ||
	    !LOOK(vt, VTDecoderSessionGetPixelBufferPool) ||
	    !LOOK(vt, VTDecoderSessionEmitDecodedFrame) ||
	    !LOOK(vt, VTRegisterVideoDecoderWithInfo) ||
	    !LOOK(cm, CMDerivedObjectCreate) ||
	    !LOOK(cm, CMBaseObjectGetDerivedStorage) ||
	    !LOOK(vt, kVTVideoDecoderList_DecoderID) ||
	    !LOOK(vt, kVTVideoDecoderList_DecoderName)) {
		mfc_log("libheromfc: required VideoToolbox/CoreMedia symbols missing, skipping\n");
		return;
	}
#undef LOOK
	static const struct { uint32_t codec; const char *id, *name; } codecs[] = {
		{ 'avc1', "com.apple.videotoolbox.videodecoder.avc.herolte.mfc", "H.264 (Exynos 8890 MFC)" },
		{ 'hvc1', "com.apple.videotoolbox.videodecoder.hevc.herolte.mfc", "HEVC (Exynos 8890 MFC)" },
	};
	for (size_t i = 0; i < sizeof(codecs) / sizeof(codecs[0]); i++) {
		CFStringRef id_s = CFStringCreateWithCString(NULL, codecs[i].id, kCFStringEncodingUTF8);
		CFStringRef name_s = CFStringCreateWithCString(NULL, codecs[i].name, kCFStringEncodingUTF8);
		const void *keys[] = { *kVTVideoDecoderList_DecoderID_, *kVTVideoDecoderList_DecoderName_ };
		const void *vals[] = { id_s, name_s };
		CFDictionaryRef info = CFDictionaryCreate(NULL, keys, vals, 2,
		    &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		OSStatus st = VTRegisterVideoDecoderWithInfo_(codecs[i].codec, info, vt_create);
		CFRelease(info);
		CFRelease(id_s);
		CFRelease(name_s);
		mfc_log("libheromfc: registered '%c%c%c%c' (%d)\n",
		    (codecs[i].codec >> 24) & 0xFF, (codecs[i].codec >> 16) & 0xFF,
		    (codecs[i].codec >> 8) & 0xFF, codecs[i].codec & 0xFF, (int)st);
	}
}
