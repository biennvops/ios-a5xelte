#!/usr/bin/env python3
"""Adapt a Mesa 25.0.x tree for Panfrost-in-OSMesa on the Galaxy S7's iOS.

  patch-mesa.py MESA_DIR

Every edit asserts that the text it replaces is found exactly once, so a
Mesa change shows up as a clear failure here rather than a silent no-op.
Also copies hero_hw.c into the OSMesa target.
"""
import shutil
import sys
from pathlib import Path

mesa = Path(sys.argv[1])
here = Path(__file__).resolve().parent


def edit(rel, old, new):
    path = mesa / rel
    text = path.read_text()
    assert text.count(old) == 1, f'{rel}: expected text found {text.count(old)} times:\n{old}'
    path.write_text(text.replace(old, new))
    print('patched', rel)


# libdrm (our stand-in) on Darwin when Panfrost is built: Mesa only looks
# for it on systems with KMS.
edit('meson.build',
     "with_gallium_drisw_kms = false\nif system_has_kms_drm\n",
     "with_gallium_drisw_kms = false\n"
     "if system_has_kms_drm or (host_machine.system() == 'darwin' and with_gallium_panfrost)\n")

# BO mappings come from the HeroGPU user client, not mmap() on the DRM fd.
edit('src/panfrost/lib/kmod/pan_kmod.h',
     "static inline void *\npan_kmod_bo_mmap(",
     "#ifdef __APPLE__\n"
     "void *herodrm_mmap(void *addr, size_t size, int prot, int flags, int fd, off_t offset);\n"
     "#endif\n\n"
     "static inline void *\npan_kmod_bo_mmap(")
edit('src/panfrost/lib/kmod/pan_kmod.h',
     "   host_addr = os_mmap(host_addr, size, prot, flags, bo->dev->fd,\n",
     "#ifdef __APPLE__\n"
     "   host_addr = herodrm_mmap(host_addr, size, prot, flags, bo->dev->fd,\n"
     "                            mmap_offset + bo_offset);\n"
     "#else\n"
     "   host_addr = os_mmap(host_addr, size, prot, flags, bo->dev->fd,\n")
edit('src/panfrost/lib/kmod/pan_kmod.h',
     "                       mmap_offset + bo_offset);\n   if (host_addr == MAP_FAILED) {",
     "                       mmap_offset + bo_offset);\n#endif\n   if (host_addr == MAP_FAILED) {")

# Imported IOSurfaces (herodrm_surface_import) are stand-in descriptors, not
# dma-bufs: their size comes from the libdrm stand-in.
edit('src/panfrost/lib/kmod/pan_kmod.c',
     "      size_t size = lseek(fd, 0, SEEK_END);\n",
     "#ifdef __APPLE__\n"
     "      extern int64_t herodrm_prime_size(int fd);\n"
     "      size_t size = (size_t)herodrm_prime_size(fd);\n"
     "#else\n"
     "      size_t size = lseek(fd, 0, SEEK_END);\n"
     "#endif\n")

edit('src/gallium/drivers/panfrost/pan_bo.c',
     "   if (os_munmap((void *)(uintptr_t)bo->ptr.cpu, panfrost_bo_size(bo))) {",
     "#ifdef __APPLE__\n"
     "   int herodrm_munmap(void *addr, size_t size);\n"
     "   if (herodrm_munmap((void *)(uintptr_t)bo->ptr.cpu, panfrost_bo_size(bo))) {\n"
     "#else\n"
     "   if (os_munmap((void *)(uintptr_t)bo->ptr.cpu, panfrost_bo_size(bo))) {\n"
     "#endif")

# OSMesa: the GPU screen first, softpipe when it is unavailable.
edit('src/gallium/targets/osmesa/osmesa_target.c',
     "struct pipe_screen *\nosmesa_create_screen(void)\n{\n",
     "struct pipe_screen *hero_hw_create_screen(void) __attribute__((weak));\n\n"
     "struct pipe_screen *\nosmesa_create_screen(void)\n{\n"
     "   if (hero_hw_create_screen) {\n"
     "      struct pipe_screen *hw = hero_hw_create_screen();\n"
     "      if (hw)\n"
     "         return debug_screen_wrap(hw);\n"
     "   }\n\n")
edit('src/gallium/targets/osmesa/meson.build',
     "libosmesa = shared_library(\n  osmesa_lib_name,\n  'osmesa_target.c',\n",
     "osmesa_hero_files = []\n"
     "osmesa_hero_deps = []\n"
     "if host_machine.system() == 'darwin' and with_gallium_panfrost\n"
     "  osmesa_hero_files += 'hero_hw.c'\n"
     "  osmesa_hero_deps += [driver_panfrost, dep_libdrm, idep_xmlconfig]\n"
     "endif\n\n"
     "libosmesa = shared_library(\n  osmesa_lib_name,\n  'osmesa_target.c', osmesa_hero_files,\n")
edit('src/gallium/targets/osmesa/meson.build',
     "    dep_ws2_32, dep_thread, dep_clock, dep_unwind, driver_swrast, idep_mesautil,\n",
     "    dep_ws2_32, dep_thread, dep_clock, dep_unwind, driver_swrast, idep_mesautil,\n"
     "    osmesa_hero_deps,\n")

# OpenGL ES contexts from OSMesa (profile 0x36), for the EAGL shim that
# CoreAnimation's GLES renderer runs on (gpu/eagl). From Bergamota's
# gpu/eagl/mesa patch (MIT).
edit('src/gallium/frontends/osmesa/osmesa.c',
     "             profile != OSMESA_COMPAT_PROFILE)\n            return NULL;",
     "             profile != OSMESA_COMPAT_PROFILE &&\n"
     "             profile != 0x36 /* OpenGL ES profile */)\n            return NULL;")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "      ? API_OPENGL_CORE : API_OPENGL_COMPAT;\n",
     "      ? API_OPENGL_CORE : API_OPENGL_COMPAT;\n"
     "   if (profile == 0x36) /* GLES context: major 1 = ES1, else ES2/ES3 */\n"
     "      attribs.profile = (version_major == 1) ? API_OPENGLES : API_OPENGLES2;\n")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "   attribs.flags = 0;  /* ST_CONTEXT_FLAG_x */\n",
     "   attribs.flags = (profile == 0x36 && !getenv(\"HERO_ERRORS\")) ? ST_CONTEXT_FLAG_NO_ERROR : 0;\n")

edit('src/gallium/frontends/osmesa/osmesa.c',
     '#include "state_tracker/st_context.h"\n',
     '#include "state_tracker/st_context.h"\n#include "main/glthread.h"\n')
edit('src/gallium/frontends/osmesa/osmesa.c',
     "      global_fscreen->get_egl_image = NULL;\n",
     "      global_fscreen->get_egl_image = NULL;\n"
     "      global_fscreen->set_background_context = osmesa_set_background_context;\n")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "static void\ncreate_st_manager(void)\n",
     "static void\nosmesa_set_background_context(struct st_context *st, struct util_queue_monitoring *q)\n"
     "{ (void)st; (void)q; }\n\n"
     "static void\ncreate_st_manager(void)\n")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "   osmesa->st->frontend_context = osmesa;\n",
     "   osmesa->st->frontend_context = osmesa;\n"
     "   { const char *gt = getenv(\"HERO_GLTHREAD\");\n"
     "     if (gt && gt[0] == '1') _mesa_glthread_init(osmesa->st->ctx); }\n")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "      pp_free(osmesa->pp);\n"
     "      st_destroy_context(osmesa->st);\n",
     "      if (osmesa->st && osmesa->st->ctx)\n"
     "         _mesa_glthread_finish(osmesa->st->ctx);\n"
     "      pp_free(osmesa->pp);\n"
     "      st_destroy_context(osmesa->st);\n")
edit('src/gallium/frontends/osmesa/osmesa.c',
     "   if (!osmesa && !buffer) {\n"
     "      st_api_make_current(NULL, NULL, NULL);\n"
     "      return GL_TRUE;\n"
     "   }\n",
     "   { OSMesaContext cur = OSMesaGetCurrentContext();\n"
     "     if (cur && cur->st && cur->st->ctx) _mesa_glthread_finish(cur->st->ctx); }\n"
     "   if (!osmesa && !buffer) {\n"
     "      st_api_make_current(NULL, NULL, NULL);\n"
     "      return GL_TRUE;\n"
     "   }\n"
     "   if (osmesa && osmesa->st && osmesa->st->ctx)\n"
     "      _mesa_glthread_finish(osmesa->st->ctx);\n")

# Panfrost BO cache tuning: scan past busy BOs in dontwait fetch, round medium BOs to
# cache-friendly sizes for higher hit rate across animated FBOs, and cap LRU at 256 BOs / 10 s
# (prevents both 530 MB FBO thrash and MAX_BOS=4096 handle exhaustion).
edit('src/gallium/drivers/panfrost/pan_bo.c',
     "      if (!panfrost_bo_wait(entry, dontwait ? 0 : INT64_MAX, true))\n"
     "         break;\n",
     "      if (!panfrost_bo_wait(entry, dontwait ? 0 : INT64_MAX, true)) {\n"
     "         if (dontwait)\n"
     "            continue;\n"
     "         break;\n"
     "      }\n")
edit('src/gallium/drivers/panfrost/pan_bo.c',
     "   list_for_each_entry_safe(struct panfrost_bo, entry, &dev->bo_cache.lru,\n"
     "                            lru_link) {\n"
     "      /* We want all entries that have been used more than 1 sec\n"
     "       * ago to be dropped, others can be kept.\n"
     "       * Note the <= 2 check and not <= 1. It's here to account for\n"
     "       * the fact that we're only testing ->tv_sec, not ->tv_nsec.\n"
     "       * That means we might keep entries that are between 1 and 2\n"
     "       * seconds old, but we don't really care, as long as unused BOs\n"
     "       * are dropped at some point.\n"
     "       */\n"
     "      if (time.tv_sec - entry->last_used <= 2)\n"
     "         break;\n"
     "\n"
     "      list_del(&entry->bucket_link);\n"
     "      list_del(&entry->lru_link);\n"
     "      panfrost_bo_free(entry);\n"
     "   }\n",
     "   static unsigned evict_tick;\n"
     "   if ((++evict_tick & 31u) != 0)\n"
     "      return;\n"
     "   unsigned kept = 0;\n"
     "   list_for_each_entry_safe_rev(struct panfrost_bo, entry, &dev->bo_cache.lru,\n"
     "                                lru_link) {\n"
     "      if (++kept <= 256 && time.tv_sec - entry->last_used <= 10)\n"
     "         continue;\n"
     "      list_del(&entry->bucket_link);\n"
     "      list_del(&entry->lru_link);\n"
     "      panfrost_bo_free(entry);\n"
     "   }\n")
edit('src/gallium/drivers/panfrost/pan_bo.c',
     "   /* To maximize BO cache usage, don't allocate tiny BOs */\n"
     "   size = ALIGN_POT(size, 4096);\n",
     "   /* To maximize BO cache usage, don't allocate tiny BOs */\n"
     "   size = ALIGN_POT(size, 4096);\n"
     "   if (!(flags & (PAN_BO_SHARED | PAN_BO_GROWABLE))) {\n"
     "      if (size <= 262144)\n"
     "         size = util_next_power_of_two(size);\n"
     "      else if (size <= 4194304)\n"
     "         size = ALIGN_POT(size, 262144);\n"
     "   }\n")

edit('src/gallium/drivers/panfrost/pan_bo.c',
     "      if (!pan_kmod_bo_make_unevictable(entry->kmod_bo)) {\n",
     "      if (panfrost_bo_size(entry) > 65536 && !pan_kmod_bo_make_unevictable(entry->kmod_bo)) {\n")
edit('src/gallium/drivers/panfrost/pan_bo.c',
     "   pan_kmod_bo_make_evictable(bo->kmod_bo);\n"
     "\n"
     "   /* Add us to the bucket */\n"
     "   list_addtail(&bo->bucket_link, bucket);\n"
     "\n"
     "   /* Add us to the LRU list and update the last_used field. */\n"
     "   list_addtail(&bo->lru_link, &dev->bo_cache.lru);\n"
     "   clock_gettime(CLOCK_MONOTONIC, &time);\n"
     "   bo->last_used = time.tv_sec;\n",
     "   if (panfrost_bo_size(bo) > 65536)\n"
     "      pan_kmod_bo_make_evictable(bo->kmod_bo);\n"
     "\n"
     "   /* Add us to the bucket */\n"
     "   list_addtail(&bo->bucket_link, bucket);\n"
     "\n"
     "   /* Add us to the LRU list and update the last_used field. */\n"
     "   list_addtail(&bo->lru_link, &dev->bo_cache.lru);\n"
     "   static unsigned put_tick;\n"
     "   static time_t cached_sec;\n"
     "   if ((put_tick++ & 31u) == 0 || cached_sec == 0) {\n"
     "      clock_gettime(CLOCK_MONOTONIC, &time);\n"
     "      cached_sec = time.tv_sec;\n"
     "   }\n"
     "   bo->last_used = cached_sec;\n")
edit('src/gallium/drivers/panfrost/pan_bo.c',
     "      /* When the reference count goes to zero, we need to cleanup */\n"
     "      panfrost_bo_munmap(bo);\n",
     "      /* On Apple/HeroGPU herodrm_munmap is a no-op; keep ptr.cpu alive across BO cache reuse. */\n"
     "#ifndef __APPLE__\n"
     "      panfrost_bo_munmap(bo);\n"
     "#endif\n")

# Defer panfrost_update_shader_variant from bind_vs/fs_state until draw time:
# cuts 4-5x variant lookups + mutex locks per glUseProgram to 2x and prevents bogus
# cross-program (old_FS, new_VS) variant compiles.
edit('src/gallium/drivers/panfrost/pan_shader.c',
     "   ctx->uncompiled[type] = hwcso;\n"
     "   ctx->prog[type] = NULL;\n"
     "\n"
     "   ctx->dirty |= PAN_DIRTY_TLS_SIZE;\n"
     "   ctx->dirty_shader[type] |= PAN_DIRTY_STAGE_SHADER;\n"
     "\n"
     "   if (hwcso)\n"
     "      panfrost_update_shader_variant(ctx, type);\n"
     "}\n",
     "   ctx->uncompiled[type] = hwcso;\n"
     "   ctx->prog[PIPE_SHADER_VERTEX] = NULL;\n"
     "   ctx->prog[PIPE_SHADER_FRAGMENT] = NULL;\n"
     "\n"
     "   ctx->dirty |= PAN_DIRTY_TLS_SIZE;\n"
     "   ctx->dirty_shader[type] |= PAN_DIRTY_STAGE_SHADER;\n"
     "}\n")
edit('src/gallium/drivers/panfrost/pan_shader.c',
     "static void\n"
     "panfrost_bind_vs_state(struct pipe_context *pctx, void *hwcso)\n"
     "{\n"
     "   panfrost_bind_shader_state(pctx, hwcso, PIPE_SHADER_VERTEX);\n"
     "\n"
     "   /* Fragment shaders are linked with vertex shaders */\n"
     "   struct panfrost_context *ctx = pan_context(pctx);\n"
     "   panfrost_update_shader_variant(ctx, PIPE_SHADER_FRAGMENT);\n"
     "}\n"
     "\n"
     "static void\n"
     "panfrost_bind_fs_state(struct pipe_context *pctx, void *hwcso)\n"
     "{\n"
     "   panfrost_bind_shader_state(pctx, hwcso, PIPE_SHADER_FRAGMENT);\n"
     "\n"
     "   /* Vertex shaders are linked with fragment shaders */\n"
     "   struct panfrost_context *ctx = pan_context(pctx);\n"
     "   panfrost_update_shader_variant(ctx, PIPE_SHADER_VERTEX);\n"
     "}\n",
     "static void\n"
     "panfrost_bind_vs_state(struct pipe_context *pctx, void *hwcso)\n"
     "{\n"
     "   panfrost_bind_shader_state(pctx, hwcso, PIPE_SHADER_VERTEX);\n"
     "}\n"
     "\n"
     "static void\n"
     "panfrost_bind_fs_state(struct pipe_context *pctx, void *hwcso)\n"
     "{\n"
     "   panfrost_bind_shader_state(pctx, hwcso, PIPE_SHADER_FRAGMENT);\n"
     "}\n")
edit('src/gallium/drivers/panfrost/pan_cmdstream.c',
     "   if ((ctx->dirty & PAN_DIRTY_RASTERIZER) ||\n"
     "       (prev_prim != new_prim)) {\n"
     "      panfrost_update_shader_variant(ctx, PIPE_SHADER_FRAGMENT);\n"
     "   }\n",
     "   if (!ctx->prog[PIPE_SHADER_VERTEX])\n"
     "      panfrost_update_shader_variant(ctx, PIPE_SHADER_VERTEX);\n"
     "   if (!ctx->prog[PIPE_SHADER_FRAGMENT] ||\n"
     "       (ctx->dirty & PAN_DIRTY_RASTERIZER) ||\n"
     "       (prev_prim != new_prim)) {\n"
     "      panfrost_update_shader_variant(ctx, PIPE_SHADER_FRAGMENT);\n"
     "   }\n")

# The OSMesaSweet* entry points the EAGL shim uses (GPU blit into IOSurfaces).
osmesa_c = mesa / 'src/gallium/frontends/osmesa/osmesa.c'
osmesa_c.write_text(osmesa_c.read_text() + '\n' + (here / 'osmesa_hero.inc').read_text())
print('appended osmesa_hero.inc')

shutil.copy(here / 'hero_hw.c', mesa / 'src/gallium/targets/osmesa/hero_hw.c')
print('copied hero_hw.c')
