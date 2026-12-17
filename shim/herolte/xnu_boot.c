/* SPDX-License-Identifier: GPL-2.0-only
 * herolte S-Boot loader for mkpayload.py version 1 (adapted from
 * shim/a5xelte/xnu_boot.c). Single CPU, 4 KiB XNU, isolated 512 MiB RAM
 * window 0x90000000..0xb0000000: free in the herolte DTB (ESS at
 * 0x86000000, TIMA from 0xb1000000, ION from 0xc0000000).
 *
 * The probe showed S-Boot placing the initrd at 0x89000000 and the FDT at
 * 0x8a000000: only 16 MiB for a ~20 MiB XNU payload. The packer therefore
 * appends the payload to this Image (kernel slot, loaded at 0x800bc000,
 * proven with a 38 MB kernel); the initrd is only a fallback.
 */
#include <stdint.h>
#include "../fdt.h"
#include "fbtext.h"

#define LOG_BASE 0x8ffff000UL
#define RAM_BASE 0x90000000UL
#define RAM_END  0xb0000000UL
/* Second DRAM bank (DTB memory@880000000, 2 GiB): no reserved-memory node
 * in it, so XNU may own all of it (mkadt_herolte.py --bank2). */
#define BANK2_BASE 0x880000000UL
#define BANK2_END  0x900000000UL
#define DRAM_LOW 0x80000000UL
#define PAGE_SIZE 4096UL
#define BOOT_LINE_LENGTH 608
#define FAIL_DELAY_S 5U
#define GPA0_DAT_PA 0x10580004UL
#define GPA2_DAT_PA 0x10580044UL
#define APM_PMU_PA  0x105c0000UL
#define APM_SRAM_PA 0x11200000UL
#define GPD1_PA     0x136d0040UL
#define HSI2C1_PA   0x13650000UL
#define CNT_FREQ    26000000ULL
#if __has_include("out/apm_fw.h")
#include "out/apm_fw.h"
#define HAVE_APM_FW 1
#endif

struct payload_seg {
    uint64_t vmaddr, vmsize, file_off, file_size;
};
struct payload {
    char magic[8];
    uint32_t version, nsegs;
    uint64_t virt_base, entry_va, adt_off, adt_size, kernel_end;
    uint64_t phys_base, mem_size;
    char cmdline[BOOT_LINE_LENGTH];
    struct payload_seg segs[];
};
struct boot_video {
    uint64_t v_baseAddr, v_display, v_rowBytes, v_width, v_height, v_depth;
};
struct boot_args {
    uint16_t Revision, Version;
    uint64_t virtBase, physBase, memSize, topOfKernelData;
    struct boot_video Video;
    uint32_t machineType;
    uint64_t deviceTreeP;
    uint32_t deviceTreeLength;
    char CommandLine[BOOT_LINE_LENGTH];
    uint64_t bootFlags, memSizeActual;
};

_Static_assert(__builtin_offsetof(struct payload, segs) == 0x2a8, "payload layout");
_Static_assert(__builtin_offsetof(struct boot_args, CommandLine) == 108, "boot_args layout");
_Static_assert(sizeof(struct boot_args) == 736, "boot_args size");

static void zero_bytes(uintptr_t dst, uint64_t size)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    for (uint64_t i = 0; i < size; ++i)
        d[i] = 0;
}

static void copy_bytes(uintptr_t dst, uintptr_t src, uint64_t size)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    volatile const uint8_t *s = (volatile const uint8_t *)src;
    for (uint64_t i = 0; i < size; ++i)
        d[i] = s[i];
}

static void inval_bytes(uintptr_t start, uintptr_t end)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, CTR_EL0" : "=r" (ctr));
    uintptr_t line = 4UL << ((ctr >> 16) & 0xf);
    for (uintptr_t p = start & ~(line - 1); p < end; p += line)
        __asm__ volatile("dc ivac, %0" : : "r" (p) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}

static void clean_bytes(uintptr_t start, uintptr_t end)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, CTR_EL0" : "=r" (ctr));
    uintptr_t line = 4UL << ((ctr >> 16) & 0xf);
    for (uintptr_t p = start & ~(line - 1); p < end; p += line)
        __asm__ volatile("dc civac, %0" : : "r" (p) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}

static int magic_ok(const char *value)
{
    const char *want = "SWEETXNU";
    for (unsigned i = 0; i < 8; ++i)
        if (value[i] != want[i])
            return 0;
    return 1;
}

static uintptr_t align_page(uintptr_t value)
{
    return (value + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static uint64_t counter(void)
{
    uint64_t value;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r" (value));
    return value;
}

static void delay_us(uint64_t us)
{
    uint64_t ticks = us * 26ULL;
    uint64_t t0 = counter();
    while (counter() - t0 < ticks)
        ;
}

static int has_substr(const char *hay, const char *needle)
{
    for (unsigned i = 0; hay[i]; ++i) {
        unsigned j = 0;
        while (needle[j] && hay[i + j] == needle[j])
            ++j;
        if (!needle[j])
            return 1;
    }
    return 0;
}

static void i2c1_init(void)
{
    volatile uint32_t *gpd1 = (volatile uint32_t *)GPD1_PA;
    volatile uint32_t *i2c = (volatile uint32_t *)HSI2C1_PA;
    gpd1[8 / 4] &= ~0xf0U;
    gpd1[0 / 4] = (gpd1[0 / 4] & ~0xff00U) | 0x2200U;
    i2c[0x00 / 4] = 0x80000009U;
    i2c[0x00 / 4] = 0x00000009U;
    i2c[0x48 / 4] = 0;
    i2c[0x60 / 4] = 0x78787800U;
    i2c[0x64 / 4] = 0x3c007878U;
    i2c[0x68 / 4] = 0x000100f0U;
    i2c[0x6c / 4] = 0x3cU;
    i2c[0x08 / 4] = 0xfU;
    i2c[0x40 / 4] = 0x80000000U;
    i2c[0x20 / 4] = 0;
    __asm__ volatile("dsb sy" : : : "memory");
}

static int i2c1_msg(uint8_t addr, int receive, uint8_t *bytes, unsigned count, int stop)
{
    volatile uint32_t *i2c = (volatile uint32_t *)HSI2C1_PA;
    int xfer_done = 0;
    unsigned done = 0;

    i2c[0x24 / 4] = i2c[0x24 / 4];
    i2c[0x04 / 4] = 3U | (receive ? (1U << 4) : (1U << 16));
    i2c[0x70 / 4] = (uint32_t)addr << 10;
    i2c[0x00 / 4] = 9U | (receive ? 0x40U : 0x80U);
    i2c[0x20 / 4] = 0xf80U | (receive ? 0x42U : 1U);
    i2c[0x44 / 4] = count | (receive ? 0x10000U : 0U) | (stop ? 0x20000U : 0U) | 0x80000000U;
    for (unsigned us = 0; us < 20000; ++us) {
        uint32_t irq = i2c[0x24 / 4];
        if (irq)
            i2c[0x24 / 4] = irq;
        if (irq & 0xf00U)
            break;
        if (irq & 0x80U)
            xfer_done = 1;
        if (receive) {
            while (done < count && ((i2c[0x0c / 4] >> 16) & 0x7fU))
                bytes[done++] = (uint8_t)i2c[0x38 / 4];
        } else {
            while (done < count && !(i2c[0x0c / 4] & (1U << 7)))
                i2c[0x34 / 4] = bytes[done++];
        }
        if (done == count && (xfer_done || (receive && stop))) {
            i2c[0x20 / 4] = 0;
            if (!stop)
                return 1;
            for (unsigned n = 0; n < 10000; ++n) {
                if (!(i2c[0x50 / 4] & (1U << 17)))
                    return 1;
                delay_us(1);
            }
            break;
        }
        delay_us(1);
    }
    i2c[0x20 / 4] = 0;
    i2c1_init();
    return 0;
}

static int i2c1_read(uint8_t addr, uint8_t reg, uint8_t *out, unsigned len)
{
    for (unsigned a = 0; a < 3; ++a) {
        uint8_t r = reg;
        if (i2c1_msg(addr, 0, &r, 1, 0) && i2c1_msg(addr, 1, out, len, 1))
            return 1;
        delay_us(500);
    }
    return 0;
}

static int i2c1_write1(uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    for (unsigned a = 0; a < 3; ++a) {
        if (i2c1_msg(addr, 0, b, 2, 1))
            return 1;
        delay_us(500);
    }
    return 0;
}

static unsigned append_str(char *dst, unsigned pos, const char *s)
{
    while (*s && pos < 38)
        dst[pos++] = *s++;
    dst[pos] = 0;
    return pos;
}

static unsigned append_u32(char *dst, unsigned pos, uint32_t v)
{
    char tmp[12];
    unsigned n = 0;
    if (v == 0)
        tmp[n++] = '0';
    else
        while (v && n < 10) {
            tmp[n++] = (char)('0' + (v % 10U));
            v /= 10U;
        }
    while (n && pos < 38)
        dst[pos++] = tmp[--n];
    dst[pos] = 0;
    return pos;
}

static void charger_draw(void)
{
    uint8_t b[2];
    char line[40];
    unsigned n;

    hero_fb_clear();
    hero_fb_text(1, "OFFLINE CHARGING");

    if (i2c1_read(0x36U, 0x06U, b, 2)) {
        uint32_t raw = (uint32_t)b[0] | ((uint32_t)b[1] << 8);
        uint32_t pct = (raw * 100000U) / (256U * 990U);
        if (pct > 100U) pct = 100U;
        n = append_str(line, 0, "BATTERY  ");
        n = append_u32(line, n, pct);
        append_str(line, n, "%");
        hero_fb_text(3, line);
    }
    if (i2c1_read(0x36U, 0x09U, b, 2)) {
        uint32_t raw = (uint32_t)b[0] | ((uint32_t)b[1] << 8);
        uint32_t mv = (uint32_t)(((uint64_t)raw * 78125ULL) / 1000000ULL);
        n = append_str(line, 0, "VOLTAGE  ");
        n = append_u32(line, n, mv);
        append_str(line, n, " MV");
        hero_fb_text(4, line);
    }
    if (i2c1_read(0x36U, 0x0aU, b, 2)) {
        int32_t raw = (int16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
        int32_t ma = (raw * 15625) / 100000;
        n = append_str(line, 0, "CURRENT  ");
        if (ma < 0) {
            n = append_str(line, n, "-");
            ma = -ma;
        } else {
            n = append_str(line, n, "+");
        }
        n = append_u32(line, n, (uint32_t)ma);
        append_str(line, n, " MA");
        hero_fb_text(5, line);
    }
    hero_fb_text(7, "HOLD POWER 2S TO BOOT");
    hero_fb_text(8, "HOLD VOL UP FOR TWRP");
}

/*
 * Offline low-power charging loop (1 core at boot clock, OLED blanked after 5 s).
 * Returns 1 to boot iOS (Power held ~1.5 s), 0 to reboot into TWRP (Vol+ held),
 * or powers completely off (PS_HOLD low) if the charger cable is unplugged.
 */
static int hero_charger_mode(void)
{
    volatile uint32_t *pmu = (volatile uint32_t *)APM_PMU_PA;
    uint8_t d0 = 0, c0 = 0, c6 = 0, c9 = 0;

    /* Ensure MAX77854 keeps charging with WDT disabled and 1500 mA input limit. */
    if (i2c1_read(0x69U, 0xbdU, &c6, 1))
        (void)i2c1_write1(0x69U, 0xbdU, (uint8_t)((c6 | 0x0cU) | 0x01U));
    if (i2c1_read(0x69U, 0xb7U, &c0, 1))
        (void)i2c1_write1(0x69U, 0xb7U, 0x05U);
    if (i2c1_read(0x69U, 0xc0U, &c9, 1) && (c9 & 0x7fU) < 0x2dU)
        (void)i2c1_write1(0x69U, 0xc0U, (uint8_t)((c9 & 0x80U) | 0x2dU));

    charger_draw();
    int screen_on = 1;
    uint64_t screen_t0 = counter();
    uint64_t last_chg = screen_t0;
    unsigned pwr_ticks = 0;
    unsigned unplugged = 0;
    int prev_tap = 0;

    for (;;) {
        delay_us(100000); /* 100 ms */
        uint32_t gpa0 = *(volatile uint32_t *)GPA0_DAT_PA;
        uint32_t gpa2 = *(volatile uint32_t *)GPA2_DAT_PA;
        int volup = (gpa0 & (1U << 3)) == 0;
        int home  = (gpa0 & (1U << 5)) == 0;
        int pwr   = (gpa2 & (1U << 4)) == 0;

        if (volup)
            return 0; /* -> TWRP */

        if (pwr) {
            if (++pwr_ticks >= 15U) { /* ~1.5 s continuous Power hold */
                hero_fb_clear();
                hero_fb_text(1, "BOOTING IOS...");
                return 1;
            }
        } else {
            pwr_ticks = 0;
        }

        int tap = pwr || home;
        if (tap && !prev_tap) {
            charger_draw();
            screen_on = 1;
            screen_t0 = counter();
        }
        prev_tap = tap;

        uint64_t now = counter();
        if (screen_on && (now - screen_t0) >= 5ULL * CNT_FREQ) {
            hero_fb_clear();
            screen_on = 0;
        }
        if ((now - last_chg) >= 2ULL * CNT_FREQ) {
            last_chg = now;
            if (i2c1_read(0x69U, 0xb3U, &d0, 1)) {
                if (((d0 >> 5) & 3U) != 3U) {
                    if (++unplugged >= 2U) {
                        hero_fb_clear();
                        pmu[0x808 / 4] = 0;
                        pmu[0x80c / 4] = 0;
                        __asm__ volatile("dsb sy" : : : "memory");
                        pmu[0x330c / 4] &= ~(1U << 8);
                        __asm__ volatile("dsb sy" : : : "memory");
                        for (;;)
                            __asm__ volatile("wfi");
                    }
                } else {
                    unplugged = 0;
                    if (i2c1_read(0x69U, 0xbdU, &c6, 1))
                        (void)i2c1_write1(0x69U, 0xbdU, (uint8_t)(c6 | 0x0dU));
                }
            }
            if (screen_on)
                charger_draw();
        }
    }
}

/* Show why the loader stopped, give time for a photo, then request TWRP. */
static uintptr_t fail(volatile uint64_t *log, int64_t step, const char *why)
{
    uint64_t freq;
    log[10] = (uint64_t)step;
    clean_bytes(LOG_BASE, LOG_BASE + PAGE_SIZE);
    hero_fb_text(3, "LOADER FAIL:");
    hero_fb_text(4, why);
    hero_fb_text(5, "TWRP EN 30 S");
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r" (freq));
    if (!freq)
        freq = 26000000U;
    uint64_t t0 = counter();
    while ((counter() - t0) / freq < FAIL_DELAY_S)
        ;
    return 0;
}

/* Returns entry PA or zero. Status stays in the log page at LOG_BASE. */
uintptr_t hero_prepare_xnu(uintptr_t fdt, volatile uint64_t *log, uint64_t el, uint64_t sctlr)
{
    uint64_t rd_start, rd_end;
    log[77] = hero_fb_enable();
    hero_fb_text(0, "HEROLTE XNU LOADER");
    /* Vol+ (GPA0 pin 3, active low) held at boot -> straight to TWRP. */
    if ((*(volatile uint32_t *)GPA0_DAT_PA & (1U << 3)) == 0) {
        hero_fb_text(1, "VOL UP HELD: TWRP");
        return 0;
    }
    /* Switch MAX77854 MUIC (0x25 on HSI2C_1 0x13650000, GPD1-2/3) to USB_AP (reg 0x0c = 0x49). */
    i2c1_init();
    (void)i2c1_write1(0x25U, 0x0cU, 0x49U);
    /*
     * Offline charging mode: S-Boot boots BOOT with androidboot.mode=charger when plugged into
     * a charger while powered off, and herolte_power_down(0) sets INFORM3=0x12345673 if a charger
     * keeps PMIC rails up past PS_HOLD low. Stay in bare-metal low-power charging instead of
     * booting iOS back up.
     */
    {
        volatile uint32_t *pmu = (volatile uint32_t *)APM_PMU_PA;
        uint32_t inform3 = pmu[0x80c / 4];
        char fdt_args[2048];
        int charger_boot = (inform3 == 0x12345673U);
        if (inform3 == 0x12345673U) {
            pmu[0x80c / 4] = 0;
            __asm__ volatile("dsb sy" : : : "memory");
        }
        if (!charger_boot && fdt && !(fdt & 7) &&
            fdt_chosen_str(fdt, "bootargs", fdt_args, sizeof(fdt_args))) {
            if (has_substr(fdt_args, "androidboot.mode=charger") ||
                has_substr(fdt_args, "charging_mode=0x3031"))
                charger_boot = 1;
        }
        if (charger_boot) {
            if (!hero_charger_mode())
                return 0;
        }
    }
#if defined(HAVE_APM_FW)
    volatile uint32_t *sram = (volatile uint32_t *)APM_SRAM_PA;
    if (sram[0] != 0x00004000U) {
        volatile uint32_t *pmu = (volatile uint32_t *)APM_PMU_PA;
        pmu[0x2500 / 4] |= 1U;
        pmu[0x2508 / 4] &= ~(1U << 15);
        __asm__ volatile("dsb sy" : : : "memory");
        for (unsigned i = 0; i < sizeof(hero_apm_fw) / 4; ++i)
            sram[i] = hero_apm_fw[i];
        for (unsigned i = sizeof(hero_apm_fw) / 4; i < 4096; ++i)
            sram[i] = 0;
        __asm__ volatile("dsb sy" : : : "memory");
    }
#endif
    if (el != 4)
        return fail(log, -10, "NOT EL1");
    if (sctlr & 1)
        return fail(log, -11, "MMU ALREADY ON");
    /* Appended payload first: its length is bounded by the Image header. */
    extern char _start[], _image_end[];
    uint64_t image_size = *(volatile uint64_t *)(uintptr_t)(_start + 16);
    rd_start = (uintptr_t)_image_end;
    rd_end = (uintptr_t)_start + image_size;
    if (rd_end <= rd_start || !magic_ok((const char *)rd_start)) {
        if (!fdt || (fdt & 7) ||
            !fdt_chosen_u64(fdt, "linux,initrd-start", &rd_start) ||
            !fdt_chosen_u64(fdt, "linux,initrd-end", &rd_end) ||
            rd_end <= rd_start)
            return fail(log, -1, "NO PAYLOAD");
    }
    if (rd_start < DRAM_LOW || rd_end > RAM_BASE)
        return fail(log, -1, "PAYLOAD OVERLAPS XNU RAM");
    log[11] = rd_start;
    log[12] = rd_end;

    const struct payload *p = (const struct payload *)(uintptr_t)rd_start;
    uint64_t length = rd_end - rd_start;
    if (length < sizeof(*p) || !magic_ok(p->magic) || p->version != 1 ||
        !p->nsegs || p->nsegs > 32 ||
        __builtin_offsetof(struct payload, segs) + p->nsegs * sizeof(struct payload_seg) > length ||
        p->adt_off > length || p->adt_size > length - p->adt_off)
        return fail(log, -2, "BAD SWEETXNU PAYLOAD");
    /* The payload itself sits below RAM_BASE, outside both windows. */
    uint64_t window_end = p->phys_base >= BANK2_BASE ? BANK2_END : RAM_END;
    int in_low = p->phys_base >= RAM_BASE && p->phys_base < RAM_END;
    int in_bank2 = p->phys_base >= BANK2_BASE && p->phys_base < BANK2_END;
    if (!(in_low || in_bank2) ||
        !p->mem_size || p->mem_size > window_end - p->phys_base ||
        p->entry_va < p->virt_base || p->kernel_end < p->virt_base)
        return fail(log, -3, "PAYLOAD RAM OUTSIDE WINDOW");
    hero_fb_hex(2, "RAM BASE", p->phys_base);
    log[13] = p->phys_base;
    log[14] = p->mem_size;
    uintptr_t memory_end = p->phys_base + p->mem_size;
    uintptr_t kernel_end = p->phys_base + (p->kernel_end - p->virt_base);
    if (kernel_end >= memory_end)
        return fail(log, -3, "KERNEL TOO LARGE");

    hero_fb_text(1, "COPYING KERNEL");
    /* Discard stale cachelines from previous boots over SMP trampoline + XNU bootstrap RAM. */
    inval_bytes(0x8fffe000UL, 0x8ffff000UL);
    inval_bytes(p->phys_base, p->phys_base + (p->mem_size < 0x4000000UL ? p->mem_size : 0x4000000UL));
    for (uint32_t i = 0; i < p->nsegs; ++i) {
        const struct payload_seg *s = &p->segs[i];
        if (s->vmaddr < p->virt_base || s->file_size > s->vmsize ||
            s->file_off > length || s->file_size > length - s->file_off ||
            s->vmsize > p->mem_size || s->vmaddr - p->virt_base > p->mem_size - s->vmsize)
            return fail(log, -4, "BAD SEGMENT");
        uintptr_t dst = p->phys_base + (s->vmaddr - p->virt_base);
        copy_bytes(dst, rd_start + s->file_off, s->file_size);
        zero_bytes(dst + s->file_size, s->vmsize - s->file_size);
        clean_bytes(dst, dst + s->vmsize);
    }
    log[10] = 4;
    uintptr_t adt_pa = kernel_end;
    uintptr_t ba_pa = align_page(adt_pa + p->adt_size);
    if (ba_pa + PAGE_SIZE > memory_end || ba_pa < adt_pa)
        return fail(log, -5, "NO ROOM FOR BOOT ARGS");
    copy_bytes(adt_pa, rd_start + p->adt_off, p->adt_size);
    zero_bytes(ba_pa, PAGE_SIZE);
    volatile struct boot_args *ba = (volatile struct boot_args *)ba_pa;
    ba->Revision = 2;
    ba->Version = 2;
    ba->virtBase = p->virt_base;
    ba->physBase = p->phys_base;
    ba->memSize = p->mem_size;
    ba->topOfKernelData = ba_pa + PAGE_SIZE;
    ba->deviceTreeP = p->virt_base + (adt_pa - p->phys_base);
    ba->deviceTreeLength = (uint32_t)p->adt_size;
    for (unsigned i = 0; i < BOOT_LINE_LENGTH; ++i)
        ba->CommandLine[i] = p->cmdline[i];
    ba->memSizeActual = p->mem_size;
    clean_bytes(adt_pa, ba_pa + PAGE_SIZE);

    uintptr_t entry_pa = p->phys_base + (p->entry_va - p->virt_base);
    if (entry_pa >= kernel_end)
        return fail(log, -6, "ENTRY OUTSIDE KERNEL");
    log[15] = entry_pa;
    log[16] = p->nsegs;
    log[17] = ba_pa;
    log[10] = 5;
    hero_fb_hex(1, "ENTRY", entry_pa);
    hero_fb_hex(2, "BOOTARGS", ba_pa);
    hero_fb_hex(4, "USBPMU", *(volatile uint32_t *)(APM_PMU_PA + 0x704UL));
    hero_fb_text(3, "JUMP TO XNU");
    clean_bytes(LOG_BASE, LOG_BASE + PAGE_SIZE);
    __asm__ volatile("ic iallu; dsb sy; isb" : : : "memory");
    return entry_pa;
}
