/* Native GXM transport for the experimental Godot canvas. No OpenGL calls. */
#include "../gxm_bridge.h"
#include "texture_format.h"
#include <vita2d.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shacc_runtime.h"
#include "diag.h"
static int drawing;
static int gpu_pending;
static void wait_gpu(void);
static int initialized;
static int texture_rgba4444;
static int scene3d_enabled;
typedef struct GXMTexture {
    vita2d_texture *texture;
    size_t bytes;
    int width, height;
    int rgba4444;
    struct GXMTexture *next;
} GXMTexture;
static GXMTexture *retired;
static size_t texture_bytes;
static unsigned memory_frame;
static unsigned texture_upload_count;
static int scene3d_drawing;
static float canvas_matrix[16];
static unsigned last_gpu_wait_us;
/* libvita2d helpers (utils.c): allocate and GPU-map a memory block. */
void *gpu_alloc(SceKernelMemBlockType type, unsigned int size, unsigned int alignment, unsigned int attribs, SceUID *uid);
void gpu_free(SceUID uid);
/* Static mesh arena: bump allocated, reset as a whole by the renderer when
 * its geometry cache is cleared. The GPU is idle between frames because
 * vita_gxm_end waits for rendering, so a reset never races a draw. */
#define MESH_ARENA_BYTES (24u * 1024u * 1024u)
typedef struct GXMMesh {
    vita2d_texture_vertex *vertices;
    unsigned count;
} GXMMesh;
static uint8_t *mesh_arena;
static SceUID mesh_arena_uid = -1;
static unsigned mesh_arena_used;
static int mesh_arena_failed;
static vita2d_texture *white_texture;

/* Draw batching: consecutive quads with the same texture/filter/tint are
 * appended to one contiguous pool range and submitted as a single draw.
 * vita2d_pool_memalign is a bump allocator, so back-to-back allocations of
 * 6-vertex blocks (120/96 bytes, multiples of the 8-byte alignment) are
 * contiguous. Flat-colour quads carry per-vertex colour and always merge. */
#define BATCH_MAX_VERTICES 65532u
enum { BATCH_NONE, BATCH_TEXTURED, BATCH_COLOR };
static int batch_kind;
static GXMTexture *batch_texture;
static int batch_linear;
static uint32_t batch_color;
static void *batch_start;
static unsigned batch_count;
/* Per-frame statistics, logged every PERF_FRAMES frames. */
#define PERF_FRAMES 300u
static unsigned stat_draws, stat_quads, stat_clips, stat_targets;
static unsigned long long perf_draws, perf_quads, perf_clips, perf_gpu_wait, perf_frame_us;
/* CPU time inside draw submission, comparable with [vitagl-perf] submit_us. */
static unsigned long long stat_submit_us, perf_submit;
static unsigned perf_frames;
static SceUInt64 perf_last_end;
/* Region-clip cache: vita2d re-draws two full stencil rectangles on every
 * clip change, so redundant per-item calls are skipped. */
static int clip_enabled_cache;
static int clip_rect_cache[4];
/* Offscreen render-target scene (SubViewport). */
static int target_drawing;
static int target_dependency;
/* Two full-resolution render targets for native canvas screen effects. */
static GXMTexture screen_target[2];
static int screen_target_ready, screen_target_active, screen_target_index;
static GXMTexture screen_snapshot;
#define SCREEN_MIP_LEVELS 6
static GXMTexture screen_mip[SCREEN_MIP_LEVELS];



static void screen_target_present(void);
static void canvas_shader_cleanup(void);
static void flush_batch(void) {
    if (batch_count) {
        SceUInt64 submit_started = sceKernelGetProcessTimeWide();
        if (batch_kind == BATCH_TEXTURED) {
            vita2d_texture_set_filters(batch_texture->texture,
                    batch_linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT,
                    batch_linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
            vita2d_draw_array_textured(batch_texture->texture, SCE_GXM_PRIMITIVE_TRIANGLES,
                    (const vita2d_texture_vertex *)batch_start, batch_count, batch_color);
        } else if (batch_kind == BATCH_COLOR) {
            vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, (const vita2d_color_vertex *)batch_start, batch_count);
        }
        stat_submit_us += sceKernelGetProcessTimeWide() - submit_started;
        stat_draws++;
    }
    batch_kind = BATCH_NONE;
    batch_count = 0;
    batch_start = NULL;
}

/* Adds 6 freshly allocated vertices to the open batch or starts a new one. */
static void batch_append(int kind, GXMTexture *t, int linear, uint32_t color, void *vertices, size_t vertex_size) {
    stat_quads++;
    if (batch_count && batch_kind == kind && batch_count + 6 <= BATCH_MAX_VERTICES &&
            (uint8_t *)batch_start + (size_t)batch_count * vertex_size == (uint8_t *)vertices &&
            (kind == BATCH_COLOR || (batch_texture == t && batch_linear == linear && batch_color == color))) {
        batch_count += 6;
        return;
    }
    flush_batch();
    batch_kind = kind;
    batch_texture = t;
    batch_linear = linear;
    batch_color = color;
    batch_start = vertices;
    batch_count = 6;
}

static void log_free_memory(const char *stage) {
    SceKernelFreeMemorySizeInfo info = { 0 };
    info.size = sizeof(info);
    int result = sceKernelGetFreeMemorySize(&info);
    fprintf(stderr, "[vita-memory] stage=%s result=0x%08x user_free=%u cdram_free=%u phycont_free=%u textures=%lu\n",
            stage, (unsigned int)result, info.size_user, info.size_cdram,
            info.size_phycont, (unsigned long)texture_bytes);
    fflush(stderr);
}

static void destroy_texture(GXMTexture *t) {
    vita2d_free_texture(t->texture);
    texture_bytes -= t->bytes;
    free(t);
}
void *vita_gxm_texture_create(int width, int height, const uint8_t *rgba) {
    if (!initialized || !rgba || width < 1 || height < 1 || width > 4096 || height > 4096) return NULL;
    /* CDRAM allocations are rounded to 256 KiB, including tiny font atlases. */
    size_t bytes = vita_texture_allocation_bytes(width, height, texture_rgba4444 ? 2 : 4);
    if (bytes > 64 * 1024 * 1024 || texture_bytes > 64 * 1024 * 1024 - bytes) return NULL;
    GXMTexture *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->texture = vita2d_create_empty_texture_format(width, height,
            texture_rgba4444 ? SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR : SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (!t->texture) { free(t); return NULL; }
    uint8_t *data = vita2d_texture_get_datap(t->texture);
    unsigned stride = vita2d_texture_get_stride(t->texture);
    for (int y = 0; y < height; y++) {
        const uint8_t *source = rgba + (size_t)y * width * 4;
        if (texture_rgba4444) {
            uint16_t *destination = (uint16_t *)(data + (size_t)y * stride);
            for (int x = 0; x < width; x++) destination[x] = vita_pack_rgba4444(source + x * 4);
        } else {
            memcpy(data + (size_t)y * stride, source, (size_t)width * 4);
        }
    }
    t->bytes = bytes;
    t->width = width;
    t->height = height;
    t->rgba4444 = texture_rgba4444;
    texture_bytes += bytes;
    texture_upload_count++;
    if (texture_upload_count <= 16 || texture_upload_count % 128 == 0) {
        fprintf(stderr, "[gxm2d] texture uploads=%u last=%dx%d format=%s allocation=%lu budget=%lu\n", texture_upload_count, width, height,
                texture_rgba4444 ? "RGBA4444" : "RGBA8888", (unsigned long)bytes, (unsigned long)texture_bytes);
        fflush(stderr);
    }
    return t;
}
/* Same storage, new pixels: no CDRAM block is freed and mapped again. A frame
 * still on the GPU may sample a mix of both versions, which is harmless for
 * the textures that use this (per-frame simulation output). */
int vita_gxm_texture_update(void *texture, const uint8_t *rgba, int width, int height) {
    GXMTexture *t = texture;
    if (!t || !t->texture || !rgba || width != t->width || height != t->height) return 0;
    uint8_t *data = vita2d_texture_get_datap(t->texture);
    unsigned stride = vita2d_texture_get_stride(t->texture);
    for (int y = 0; y < height; y++) {
        const uint8_t *source = rgba + (size_t)y * width * 4;
        if (t->rgba4444) {
            uint16_t *destination = (uint16_t *)(data + (size_t)y * stride);
            for (int x = 0; x < width; x++) destination[x] = vita_pack_rgba4444(source + x * 4);
        } else {
            memcpy(data + (size_t)y * stride, source, (size_t)width * 4);
        }
    }
    return 1;
}
int vita_gxm_texture_readback_supported(void) {
    return 1;
}
/* Textures live in CPU-mapped memory and are written only at creation, so
 * reading them back needs no GPU synchronisation. */
int vita_gxm_texture_read(void *texture, uint8_t *rgba, int width, int height) {
    GXMTexture *t = texture;
    if (!t || !t->texture || !rgba || width != t->width || height != t->height) return 0;
    const uint8_t *data = vita2d_texture_get_datap(t->texture);
    unsigned stride = vita2d_texture_get_stride(t->texture);
    if (!data) return 0;
    for (int y = 0; y < height; y++) {
        const uint8_t *source = data + (size_t)y * stride;
        uint8_t *destination = rgba + (size_t)y * width * 4;
        if (t->rgba4444) {
            const uint16_t *words = (const uint16_t *)source;
            for (int x = 0; x < width; x++) vita_unpack_rgba4444(words[x], destination + x * 4);
        } else {
            memcpy(destination, source, (size_t)width * 4);
        }
    }
    return 1;
}
void vita_gxm_texture_free(void *texture) {
    GXMTexture *t = texture;
    if (!t) return;
    if (drawing || target_drawing || gpu_pending) {
        t->next = retired;
        retired = t;
    } else {
        destroy_texture(t);
    }
}
void vita_gxm_texture_quad(void *texture, const float *xy, const float *uv, uint32_t color, int linear) {
    GXMTexture *t = texture;
    if (!(drawing || target_drawing) || !t) return;
    vita2d_texture_vertex *v = vita2d_pool_memalign(6 * sizeof(*v), 8);
    if (!v) return;
    const int corners[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        int k = corners[i];
        v[i].x = xy[2 * k]; v[i].y = xy[2 * k + 1]; v[i].z = 0.5f;
        v[i].u = uv[2 * k]; v[i].v = uv[2 * k + 1];
    }
    batch_append(BATCH_TEXTURED, t, linear, color, v, sizeof(*v));
}
int vita_gxm_init(void) {
    if (initialized) return 1;
    FILE *scene_file = fopen("app0:gxm3d.cfg", "rb");
    scene3d_enabled = scene_file != NULL;
    if (scene_file) fclose(scene_file);
    /* Old packages without a format marker retain their original quality. */
    texture_rgba4444 = 0;
    FILE *format_file = fopen("app0:gxm_texture_format.cfg", "rb");
    if (format_file) {
        char format[32] = {0};
        if (fgets(format, sizeof(format), format_file)) texture_rgba4444 = strcmp(format, "RGBA4444\n") == 0;
        fclose(format_file);
    }
    /* 2D games also emit thousands of tile and glyph quads per frame; the
     * default 1 MiB vertex pool silently drops draws past ~8k quads. */
    int result = vita2d_init_advanced(4 * 1024 * 1024);
    fprintf(stderr, "[gxm2d] vita2d_init=%d texture_format=%s\n", result,
            texture_rgba4444 ? "RGBA4444" : "RGBA8888");
    fflush(stderr);
    initialized = result > 0;
    log_free_memory("renderer_init");
    return initialized;
}
/* Scene guard. vita2d ignores sceGxmBeginScene failures and keeps drawing;
 * the first default-uniform reservation then writes through an invalid
 * pointer inside SceGxm (data abort). A reservation only succeeds inside a
 * scene that really began: on failure end it, drain the GPU and retry once,
 * then skip the scene rather than crash. */
extern SceGxmVertexProgram *_vita2d_colorVertexProgram;
static int scene_began(void) {
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_colorVertexProgram);
    void *probe = NULL;
    return sceGxmReserveVertexDefaultUniformBuffer(ctx, &probe) >= 0 && probe != NULL;
}
static int start_scene(vita2d_texture *target, unsigned flags, const char *where) {
    static unsigned failures;
    vita2d_start_drawing_advanced(target, flags);
    if (scene_began()) return 1;
    fprintf(stderr, "[gxm2d] scene failed to begin at %s flags=0x%x failures=%u; retrying\n", where, flags, ++failures);
    fflush(stderr);
    vita2d_end_drawing();
    sceGxmFinish(vita2d_get_context());
    vita2d_start_drawing_advanced(target, flags & ~SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY);
    if (scene_began()) return 1;
    fprintf(stderr, "[gxm2d] scene still failed at %s; skipping it\n", where);
    fflush(stderr);
    vita2d_end_drawing();
    return 0;
}
void vita_gxm_begin(uint32_t color) {
    if (!initialized || drawing) return;
    if ((memory_frame++ % 600) == 0) log_free_memory("frame");
    wait_gpu();
    /* Not vita2d_start_drawing(): it resets the vertex pool, which an
     * offscreen scene earlier in this frame may still be reading. The pool
     * is reset by wait_gpu() once the previous frame is done. */
    int began = start_scene(NULL, target_dependency ? SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY : 0, "display");
    target_dependency = 0;
    if (!began) return;
    vita2d_disable_clipping();
    clip_enabled_cache = 0;
    vita2d_set_clear_color(color);
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetViewport(ctx, 480.0f, 480.0f, 272.0f, -272.0f, 0.5f, 0.5f);
    if (scene3d_enabled) {
        sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetBackDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
    }
    vita2d_clear_screen();
    if (scene3d_enabled) {
        sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    }
    drawing = 1;
}
void vita_gxm_quad(const float *xy, uint32_t color) {
    if (!(drawing || target_drawing)) return;
    vita2d_color_vertex *v = vita2d_pool_memalign(6 * sizeof(*v), 8);
    if (!v) return;
    const int corners[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        v[i].x = xy[corners[i] * 2];
        v[i].y = xy[corners[i] * 2 + 1];
        v[i].z = 0.5f;
        v[i].color = color;
    }
    batch_append(BATCH_COLOR, NULL, 0, 0, v, sizeof(*v));
}
void vita_gxm_clip(int enabled, int x, int y, int width, int height) {
    if (target_drawing) return; /* Offscreen targets draw unclipped. */
    if (!drawing) return; /* vita2d's clip draws stencil rectangles: only inside a scene. */
    /* A full-screen clip is no clip: skip vita2d's two stencil rectangles. */
    if (enabled && x <= 0 && y <= 0 && x + width >= 960 && y + height >= 544) enabled = 0;
    if (enabled == clip_enabled_cache && (!enabled || (clip_rect_cache[0] == x && clip_rect_cache[1] == y &&
            clip_rect_cache[2] == width && clip_rect_cache[3] == height))) {
        return;
    }
    flush_batch();
    stat_clips++;
    clip_enabled_cache = enabled;
    clip_rect_cache[0] = x; clip_rect_cache[1] = y; clip_rect_cache[2] = width; clip_rect_cache[3] = height;
    if (enabled) {
        vita2d_set_clip_rectangle(x, y, x + width, y + height);
        vita2d_enable_clipping();
    } else {
        vita2d_disable_clipping();
    }
}
/* The GPU renders a frame while the CPU runs the next frame's scripts and
 * physics. Pool vertices and retired textures are only released once that
 * frame is done: at the start of the next frame, not right after submitting
 * it (R16 logs: 5-9 ms of CPU idle per frame waiting here). */
static void wait_gpu(void) {
    if (!gpu_pending) return;
    SceUInt64 wait_started = sceKernelGetProcessTimeWide();
    vita2d_wait_rendering_done();
    last_gpu_wait_us = (unsigned)(sceKernelGetProcessTimeWide() - wait_started);
    gpu_pending = 0;
    while (retired) {
        GXMTexture *t = retired;
        retired = t->next;
        destroy_texture(t);
    }
    vita2d_pool_reset();
}
static int tilt_offscreen; /* The 3D pass is in the tilt-shift target */
void vita_gxm_end(int present) {
    if (!drawing) return;
    if (tilt_offscreen) vita_gxm_tiltshift_resolve(0.0f, 1.0f, 0.0f);
    flush_batch();
    vita_gxm_scene3d_end();
    vita2d_disable_clipping();
    if (screen_target_active) screen_target_present();
    vita2d_end_drawing();
    if (present) vita2d_swap_buffers();
    gpu_pending = 1;
    drawing = 0;
    if (present) {
        SceUInt64 now = sceKernelGetProcessTimeWide();
        if (perf_last_end) perf_frame_us += now - perf_last_end;
        perf_last_end = now;
        perf_draws += stat_draws; perf_quads += stat_quads; perf_clips += stat_clips;
        perf_gpu_wait += last_gpu_wait_us;
        perf_submit += stat_submit_us;
        if (++perf_frames >= PERF_FRAMES) {
            fprintf(stderr, "[gxm2d-perf] frames=%u avg_frame_us=%llu fps=%.1f draws=%llu quads=%llu clips=%llu gpu_wait_us=%llu targets=%u submit_us=%llu\n",
                    perf_frames, perf_frame_us / perf_frames, perf_frame_us ? 1000000.0 * perf_frames / (double)perf_frame_us : 0.0,
                    perf_draws / perf_frames, perf_quads / perf_frames, perf_clips / perf_frames, perf_gpu_wait / perf_frames, stat_targets,
                    perf_submit / perf_frames);
            fflush(stderr);
            perf_frames = 0; perf_draws = perf_quads = perf_clips = perf_gpu_wait = perf_frame_us = perf_submit = 0;
            stat_targets = 0;
        }
    }
    stat_draws = stat_quads = stat_clips = 0;
    stat_submit_us = 0;
}

/* Offscreen render targets (SubViewport). Drawn before the main scene of
 * the frame; the main scene waits on the fragment dependency. Coordinates
 * use the same 960x544 ortho space, mapped onto the target by the viewport. */
void *vita_gxm_target_create(int width, int height) {
    if (!initialized || width < 1 || height < 1 || width > 2048 || height > 2048) return NULL;
    GXMTexture *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->texture = vita2d_create_empty_texture_rendertarget(width, height, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (!t->texture) { free(t); return NULL; }
    t->bytes = vita_texture_allocation_bytes(width, height, 4);
    texture_bytes += t->bytes;
    return t;
}
int vita_gxm_target_begin(void *target, uint32_t clear_color) {
    GXMTexture *t = target;
    if (!initialized || !t || drawing || target_drawing) return 0;
    /* Targets are the first scene of a frame: release the previous one. */
    wait_gpu();
    if (!start_scene(t->texture, SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY, "subviewport")) return 0;
    SceGxmContext *ctx = vita2d_get_context();
    float w = (float)vita2d_texture_get_width(t->texture), h = (float)vita2d_texture_get_height(t->texture);
    sceGxmSetViewport(ctx, w * 0.5f, w * 0.5f, h * 0.5f, -h * 0.5f, 0.5f, 0.5f);
    vita2d_disable_clipping();
    vita2d_set_clear_color(clear_color);
    vita2d_clear_screen();
    target_drawing = 1;
    stat_targets++;
    return 1;
}
void vita_gxm_target_end(void) {
    if (!target_drawing) return;
    flush_batch();
    vita2d_end_drawing();
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetViewport(ctx, 480.0f, 480.0f, 272.0f, -272.0f, 0.5f, 0.5f);
    target_drawing = 0;
    target_dependency = 1;
}
void vita_gxm_finish(void) {
    if (!initialized) return;
    vita_gxm_end(0);
    wait_gpu();
    canvas_shader_cleanup();
    for (int k = 0; k < 2; k++) {
        if (screen_target[k].texture) {
            vita2d_free_texture(screen_target[k].texture);
            texture_bytes -= screen_target[k].bytes;
            memset(&screen_target[k], 0, sizeof(GXMTexture));
        }
    }
    for (int k = 1; k < SCREEN_MIP_LEVELS; k++) {
        if (screen_mip[k].texture) {
            vita2d_free_texture(screen_mip[k].texture);
            texture_bytes -= screen_mip[k].bytes;
            memset(&screen_mip[k], 0, sizeof(GXMTexture));
        }
    }
    screen_target_ready = 0;
    if (mesh_arena) { gpu_free(mesh_arena_uid); mesh_arena = NULL; mesh_arena_used = 0; }
    if (white_texture) { vita2d_free_texture(white_texture); white_texture = NULL; }
    vita2d_fini();
    initialized = 0;
}
/* Prototype reuses the pinned libvita2d vertex programs with a real MVP matrix.
 * Their shader computes homogeneous clip coordinates; GXM performs clipping,
 * perspective divide, interpolation and depth testing. This private symbol is
 * deliberately isolated here until a standalone GXM shader cache replaces it. */
extern float _vita2d_ortho_matrix[16];
void vita_gxm_scene3d_end(void) {
    if (!scene3d_drawing) return;
    flush_batch();
    memcpy(_vita2d_ortho_matrix, canvas_matrix, sizeof(canvas_matrix));
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    scene3d_drawing = 0;
}
static void begin_scene3d(void) {
    if (scene3d_drawing) return;
    SceGxmContext *ctx = vita2d_get_context();
    memcpy(canvas_matrix, _vita2d_ortho_matrix, sizeof(canvas_matrix));
    sceGxmSetViewport(ctx, 480.0f, 480.0f, 272.0f, -272.0f, 0.5f, 0.5f);
    sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmSetBackDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
    scene3d_drawing = 1;
}
int vita_gxm_triangles3d(void *texture, const float *xyz, const float *uv, unsigned count, const float *mvp, uint32_t color) {
    if (!drawing || !scene3d_enabled || !xyz || !mvp || !count || count > 3072 || count % 3 || (texture && !uv)) return 0;
    void *vertices = vita2d_pool_memalign(count * (texture ? sizeof(vita2d_texture_vertex) : sizeof(vita2d_color_vertex)), 8);
    if (!vertices) return 0;
    flush_batch();
    begin_scene3d();
    memcpy(_vita2d_ortho_matrix, mvp, sizeof(canvas_matrix));
    if (texture) {
        GXMTexture *t = texture;
        vita2d_texture_vertex *v = vertices;
        for (unsigned i = 0; i < count; i++) {
            v[i].x = xyz[i*3]; v[i].y = xyz[i*3+1]; v[i].z = xyz[i*3+2];
            v[i].u = uv[i*2]; v[i].v = uv[i*2+1];
        }
        vita2d_texture_set_filters(t->texture, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_POINT);
        vita2d_draw_array_textured(t->texture, SCE_GXM_PRIMITIVE_TRIANGLES, v, count, color);
    } else {
        vita2d_color_vertex *v = vertices;
        for (unsigned i = 0; i < count; i++) {
            v[i].x = xyz[i*3]; v[i].y = xyz[i*3+1]; v[i].z = xyz[i*3+2]; v[i].color = color;
        }
        vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, v, count);
    }
    return 1;
}
void *vita_gxm_mesh_create(const float *xyz, const float *uv, unsigned count) {
    if (!initialized || !scene3d_enabled || !xyz || !count || count % 3 || mesh_arena_failed) return NULL;
    if (!mesh_arena) {
        /* CDRAM first: the arena only feeds the GPU and the CPU only writes
         * it, and a 24 MB USER block left 2 MB of user memory on device
         * (v0.3 self test, 2026-11-12). gpu_alloc falls back to other
         * memory types when CDRAM is short. */
        mesh_arena = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, MESH_ARENA_BYTES, 16,
                SCE_GXM_MEMORY_ATTRIB_READ, &mesh_arena_uid);
        if (!mesh_arena) {
            /* Keep the CPU path working when USER memory is short. */
            mesh_arena_failed = 1;
            fprintf(stderr, "[gxm3d] mesh arena allocation failed bytes=%u; using CPU vertex path\n", MESH_ARENA_BYTES);
            fflush(stderr);
            return NULL;
        }
        log_free_memory("mesh_arena");
    }
    unsigned bytes = (count * sizeof(vita2d_texture_vertex) + 15u) & ~15u;
    unsigned header = (sizeof(GXMMesh) + 15u) & ~15u;
    if (mesh_arena_used + header + bytes > MESH_ARENA_BYTES) return NULL;
    GXMMesh *mesh = (GXMMesh *)(mesh_arena + mesh_arena_used);
    mesh->vertices = (vita2d_texture_vertex *)(mesh_arena + mesh_arena_used + header);
    mesh->count = count;
    for (unsigned i = 0; i < count; i++) {
        vita2d_texture_vertex *v = &mesh->vertices[i];
        v->x = xyz[i * 3]; v->y = xyz[i * 3 + 1]; v->z = xyz[i * 3 + 2];
        v->u = uv ? uv[i * 2] : 0.0f; v->v = uv ? uv[i * 2 + 1] : 0.0f;
    }
    mesh_arena_used += header + bytes;
    return mesh;
}
static int mesh_linear;
int vita_gxm_mesh_draw(void *handle, void *texture, const float *mvp, uint32_t color) {
    GXMMesh *mesh = handle;
    if (!drawing || !scene3d_enabled || !mesh || !mvp) return 0;
    if (!texture && !white_texture) {
        white_texture = vita2d_create_empty_texture_format(8, 8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
        if (!white_texture) return 0;
        memset(vita2d_texture_get_datap(white_texture), 0xff, vita2d_texture_get_stride(white_texture) * 8);
    }
    vita2d_texture *t = texture ? ((GXMTexture *)texture)->texture : white_texture;
    flush_batch();
    begin_scene3d();
    memcpy(_vita2d_ortho_matrix, mvp, sizeof(canvas_matrix));
    vita2d_texture_set_filters(t, mesh_linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT,
            mesh_linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
    /* vita2d's linear index buffer holds 65535 entries. */
    for (unsigned offset = 0; offset < mesh->count; offset += 65532u) {
        unsigned batch = mesh->count - offset < 65532u ? mesh->count - offset : 65532u;
        vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLES, mesh->vertices + offset, batch, color);
    }
    return 1;
}
/* Rewrites a mesh in its existing arena slot (same vertex count). The
 * previous frame may still read the slot until vita_gxm_begin waits, so call
 * this only from the draw. Uncached arena memory: no flush needed. */
int vita_gxm_mesh_update(void *handle, const float *xyz, const float *uv, unsigned count) {
    GXMMesh *mesh = handle;
    if (!mesh || !xyz || count != mesh->count || (count % 3u) != 0) return 0;
    for (unsigned i = 0; i < count; i++) {
        vita2d_texture_vertex *v = &mesh->vertices[i];
        v->x = xyz[i * 3]; v->y = xyz[i * 3 + 1]; v->z = xyz[i * 3 + 2];
        v->u = uv ? uv[i * 2] : 0.0f; v->v = uv ? uv[i * 2 + 1] : 0.0f;
    }
    return 1;
}
/* Positions only, gathered through the surface's index buffer: a mesh that
 * moves every frame (CPU-simulated surfaces) skips the decode and the
 * flattened copy, and the write-combined slot is written once, in order. */
int vita_gxm_mesh_update_indexed(void *handle, const float *xyz, unsigned vertex_count, const void *indices, int index_bytes, unsigned count) {
    GXMMesh *mesh = handle;
    if (!mesh || !xyz || !indices || count != mesh->count || (count % 3u) != 0) return 0;
    if (index_bytes == 2) {
        const uint16_t *index = indices;
        for (unsigned i = 0; i < count; i++) if (index[i] >= vertex_count) return 0;
        for (unsigned i = 0; i < count; i++) {
            const float *p = xyz + (unsigned)index[i] * 3u;
            vita2d_texture_vertex *v = &mesh->vertices[i];
            v->x = p[0]; v->y = p[1]; v->z = p[2];
        }
    } else if (index_bytes == 4) {
        const uint32_t *index = indices;
        for (unsigned i = 0; i < count; i++) if (index[i] >= vertex_count) return 0;
        for (unsigned i = 0; i < count; i++) {
            const float *p = xyz + index[i] * 3u;
            vita2d_texture_vertex *v = &mesh->vertices[i];
            v->x = p[0]; v->y = p[1]; v->z = p[2];
        }
    } else {
        return 0;
    }
    return 1;
}
void vita_gxm_mesh_filter(int linear) {
    mesh_linear = linear ? 1 : 0;
}
void vita_gxm_mesh_reset(void) {
    mesh_arena_used = 0;
}
unsigned vita_gxm_mesh_arena_used(void) {
    return mesh_arena_used;
}
unsigned vita_gxm_last_gpu_wait_us(void) {
    return last_gpu_wait_us;
}
void vita_gxm_set_vsync(int enabled) {
    vita2d_set_vblank_wait(enabled ? 1 : 0);
}
/* Blended 3D overlays (decals) test depth but must not write it. */
void vita_gxm_depth_write(int enabled) {
    if (!drawing || !scene3d_enabled) return;
    begin_scene3d();
    SceGxmContext *ctx = vita2d_get_context();
    SceGxmDepthWriteMode mode = enabled ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    sceGxmSetFrontDepthWriteEnable(ctx, mode);
    sceGxmSetBackDepthWriteEnable(ctx, mode);
}
/* Per-vertex lighting pass: vita2d's own color shaders, recompiled by the
 * shader patcher with a 2x multiply blend (dst = 2 * src * dst). The first
 * pass draws the albedo texture; this pass multiplies it by vertex colors
 * that store light / 2, so 0x80 leaves a pixel unchanged and 0xff doubles it. */
extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern SceGxmVertexProgram *_vita2d_colorVertexProgram;
extern const SceGxmProgramParameter *_vita2d_colorWvpParam;
static SceGxmShaderPatcherId light_fragment_id;
static SceGxmFragmentProgram *light_fragment_program;
static int light_program_failed;
static SceGxmShaderPatcherId shadow_fragment_id;
static SceGxmFragmentProgram *shadow_fragment_program;
static int shadow_program_failed;
typedef struct GXMLightMesh {
    vita2d_color_vertex *vertices;
    unsigned count;
} GXMLightMesh;
static int ensure_light_program(void) {
    if (light_fragment_program) return 1;
    if (light_program_failed) return 0;
    SceGxmShaderPatcher *patcher = vita2d_get_shader_patcher();
    int err = patcher ? sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &light_fragment_id) : -1;
    if (err >= 0) {
        static const SceGxmBlendInfo blend = {
            .colorMask = SCE_GXM_COLOR_MASK_ALL,
            .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
            .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
            .colorSrc = SCE_GXM_BLEND_FACTOR_DST_COLOR,
            .colorDst = SCE_GXM_BLEND_FACTOR_SRC_COLOR,
            .alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO,
            .alphaDst = SCE_GXM_BLEND_FACTOR_ONE,
        };
        err = sceGxmShaderPatcherCreateFragmentProgram(patcher, light_fragment_id,
                SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                &blend, &color_v_gxp_start, &light_fragment_program);
    }
    fprintf(stderr, "[gxm3d] vertex lighting program rc=0x%08x\n", (unsigned)err);
    fflush(stderr);
    if (err < 0 || !light_fragment_program) {
        light_fragment_program = NULL;
        light_program_failed = 1;
        return 0;
    }
    return 1;
}
static void draw_light_vertices(const vita2d_color_vertex *vertices, unsigned count, const float *mvp) {
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_colorVertexProgram);
    sceGxmSetFragmentProgram(ctx, light_fragment_program);
    void *uniforms;
    sceGxmReserveVertexDefaultUniformBuffer(ctx, &uniforms);
    sceGxmSetUniformDataF(uniforms, _vita2d_colorWvpParam, 0, 16, mvp);
    for (unsigned offset = 0; offset < count; offset += 65532u) {
        unsigned batch = count - offset < 65532u ? count - offset : 65532u;
        sceGxmSetVertexStream(ctx, 0, vertices + offset);
        sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), batch);
    }
}
int vita_gxm_vertex_lighting_available(void) {
    return initialized && scene3d_enabled && ensure_light_program();
}
void *vita_gxm_light_mesh_create(const float *xyz, unsigned count) {
    if (!mesh_arena || !xyz || !count || count % 3 || !ensure_light_program()) return NULL;
    unsigned bytes = (count * sizeof(vita2d_color_vertex) + 15u) & ~15u;
    unsigned header = (sizeof(GXMLightMesh) + 15u) & ~15u;
    if (mesh_arena_used + header + bytes > MESH_ARENA_BYTES) return NULL;
    GXMLightMesh *mesh = (GXMLightMesh *)(mesh_arena + mesh_arena_used);
    mesh->vertices = (vita2d_color_vertex *)(mesh_arena + mesh_arena_used + header);
    mesh->count = count;
    for (unsigned i = 0; i < count; i++) {
        vita2d_color_vertex *v = &mesh->vertices[i];
        v->x = xyz[i * 3]; v->y = xyz[i * 3 + 1]; v->z = xyz[i * 3 + 2];
        v->color = 0xff808080u;
    }
    mesh_arena_used += header + bytes;
    return mesh;
}
/* Called while the CPU builds a frame; vita_gxm_end waited for the GPU, so
 * the previous frame no longer reads these vertices. */
void vita_gxm_light_mesh_set_colors(void *handle, const uint32_t *colors) {
    GXMLightMesh *mesh = handle;
    if (!mesh || !colors) return;
    for (unsigned i = 0; i < mesh->count; i++) mesh->vertices[i].color = colors[i];
}
int vita_gxm_light_mesh_draw(void *handle, const float *mvp) {
    GXMLightMesh *mesh = handle;
    if (!drawing || !mesh || !mvp || !ensure_light_program()) return 0;
    begin_scene3d();
    draw_light_vertices(mesh->vertices, mesh->count, mvp);
    return 1;
}
/* Dynamic/skinned equivalent of the resident light mesh. The posed vertices
 * already live on the CPU, so use the per-frame pool and the same 2x
 * multiplicative lighting program without consuming the persistent arena. */
int vita_gxm_light_triangles(const float *xyz, const uint32_t *colors, unsigned count, const float *mvp) {
    if (!drawing || !xyz || !colors || !count || count > 3072 || count % 3 || !mvp || !ensure_light_program()) return 0;
    vita2d_color_vertex *vertices = vita2d_pool_memalign(count * sizeof(*vertices), 8);
    if (!vertices) return 0;
    for (unsigned i = 0; i < count; i++) {
        vertices[i].x = xyz[i * 3]; vertices[i].y = xyz[i * 3 + 1]; vertices[i].z = xyz[i * 3 + 2];
        vertices[i].color = colors[i];
    }
    flush_batch();
    begin_scene3d();
    draw_light_vertices(vertices, count, mvp);
    return 1;
}
static int ensure_shadow_program(void) {
    if (shadow_fragment_program) return 1;
    if (shadow_program_failed) return 0;
    SceGxmShaderPatcher *patcher = vita2d_get_shader_patcher();
    int err = patcher ? sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &shadow_fragment_id) : -1;
    if (err >= 0) {
        static const SceGxmBlendInfo blend = {
            .colorMask = SCE_GXM_COLOR_MASK_ALL,
            .colorFunc = SCE_GXM_BLEND_FUNC_MIN,
            .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
            .colorSrc = SCE_GXM_BLEND_FACTOR_ONE,
            .colorDst = SCE_GXM_BLEND_FACTOR_ONE,
            .alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO,
            .alphaDst = SCE_GXM_BLEND_FACTOR_ONE,
        };
        err = sceGxmShaderPatcherCreateFragmentProgram(patcher, shadow_fragment_id,
                SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                &blend, &color_v_gxp_start, &shadow_fragment_program);
    }
    fprintf(stderr, "[gxm3d] projected shadow program rc=0x%08x\n", (unsigned)err);
    fflush(stderr);
    if (err < 0 || !shadow_fragment_program) {
        shadow_fragment_program = NULL;
        shadow_program_failed = 1;
        return 0;
    }
    return 1;
}
int vita_gxm_shadow_triangles(const float *xyz, unsigned count, const float *mvp, uint32_t color) {
    if (!drawing || !xyz || !count || count > 3072 || count % 3 || !mvp || !ensure_shadow_program()) return 0;
    vita2d_color_vertex *vertices = vita2d_pool_memalign(count * sizeof(*vertices), 8);
    if (!vertices) return 0;
    for (unsigned i = 0; i < count; i++) {
        vertices[i].x = xyz[i * 3]; vertices[i].y = xyz[i * 3 + 1]; vertices[i].z = xyz[i * 3 + 2];
        vertices[i].color = color;
    }
    flush_batch();
    begin_scene3d();
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_colorVertexProgram);
    sceGxmSetFragmentProgram(ctx, shadow_fragment_program);
    void *uniforms;
    sceGxmReserveVertexDefaultUniformBuffer(ctx, &uniforms);
    sceGxmSetUniformDataF(uniforms, _vita2d_colorWvpParam, 0, 16, mvp);
    sceGxmSetVertexStream(ctx, 0, vertices);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), count);
    return 1;
}
/* Additive blending for glows and flares (the original shader uses blend_add). */

extern const SceGxmProgram texture_v_gxp_start;
extern SceGxmVertexProgram *_vita2d_textureVertexProgram;
extern const SceGxmProgramParameter *_vita2d_textureWvpParam;


/* GXM screen-texture capture: render the canvas into a GXM texture.
 * The shader's screen sampler always points to the other surface. */
static int screen_target_init(void) {
    if (screen_target_ready) return 1;
    if (!initialized) return 0;
    for (int i = 0; i < 2; ++i) {
        screen_target[i].texture = vita2d_create_empty_texture_rendertarget(
                960, 544, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
        if (!screen_target[i].texture) {
            for (int k = 0; k <= i; ++k) {
                if (screen_target[k].texture) vita2d_free_texture(screen_target[k].texture);
                texture_bytes -= screen_target[k].bytes;
                memset(&screen_target[k], 0, sizeof(GXMTexture));
            }
            fprintf(stderr, "[gxm2d-screen] allocation FAILED\n");
            fflush(stderr);
            return 0;
        }
        screen_target[i].bytes = vita_texture_allocation_bytes(960, 544, 4);
        texture_bytes += screen_target[i].bytes;
    }
    const int mw[SCREEN_MIP_LEVELS] = { 960, 480, 240, 120, 60, 30 };
    const int mh[SCREEN_MIP_LEVELS] = { 544, 272, 136, 68, 34, 17 };
    for (int level = 1; level < SCREEN_MIP_LEVELS; ++level) {
        screen_mip[level].texture = vita2d_create_empty_texture_rendertarget(
                mw[level], mh[level], SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
        if (!screen_mip[level].texture) {
            fprintf(stderr, "[gxm2d-screen] mip allocation level=%d FAILED\n", level);
            fflush(stderr);
            for (int j = 1; j <= level; ++j) {
                if (screen_mip[j].texture) vita2d_free_texture(screen_mip[j].texture);
                texture_bytes -= screen_mip[j].bytes;
                memset(&screen_mip[j], 0, sizeof(GXMTexture));
            }
            for (int j = 0; j < 2; ++j) {
                if (screen_target[j].texture) vita2d_free_texture(screen_target[j].texture);
                texture_bytes -= screen_target[j].bytes;
                memset(&screen_target[j], 0, sizeof(GXMTexture));
            }
            return 0;
        }
        screen_mip[level].bytes = vita_texture_allocation_bytes(mw[level], mh[level], 4);
        texture_bytes += screen_mip[level].bytes;
    }
    screen_target_ready = 1;
    fprintf(stderr, "[gxm2d-screen] ping-pong native screen targets + 5 mip levels ready\n");
    fflush(stderr);
    return 1;
}
static void screen_target_state(void) {
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetViewport(ctx, 480.f, 480.f, 272.f, -272.f, .5f, .5f);
    vita2d_disable_clipping();
    clip_enabled_cache = 0;
}
int vita_gxm_canvas_screen_begin(uint32_t color) {
    if (!initialized || drawing || target_drawing || tilt_offscreen || !screen_target_init()) return 0;
    if ((memory_frame++ % 600) == 0) log_free_memory("screen_capture");
    wait_gpu();
    screen_target_index = 0;
    int flags = SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY |
            (target_dependency ? SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY : 0);
    if (!start_scene(screen_target[0].texture, flags, "canvas_screen")) return 0;
    target_dependency = 0;
    screen_target_state();
    vita2d_set_clear_color(color);
    vita2d_clear_screen();
    drawing = 1;
    screen_target_active = 1;
    screen_snapshot.texture = NULL;
    return 1;
}
void *vita_gxm_canvas_screen_snapshot(void) {
    if (!screen_target_active || !drawing) return NULL;
    flush_batch();
    vita2d_disable_clipping();
    vita2d_end_drawing();
    drawing = 0;
    screen_snapshot = screen_target[screen_target_index];
    screen_mip[0] = screen_snapshot;
    // Hardware downsample passes. Each level reads a completed previous
    // surface and writes to a different target (no read/write feedback).
    for (int level = 1; level < SCREEN_MIP_LEVELS; ++level) {
        vita2d_texture *src = screen_mip[level - 1].texture;
        vita2d_texture *dst = screen_mip[level].texture;
        vita2d_start_drawing_advanced(dst,
                SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY | SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY);
        SceGxmContext *ctx = vita2d_get_context();
        const float w = (float)vita2d_texture_get_width(dst);
        const float h = (float)vita2d_texture_get_height(dst);
        sceGxmSetViewport(ctx, w * .5f, w * .5f, h * .5f, -h * .5f, .5f, .5f);
        vita2d_disable_clipping();
        vita2d_set_clear_color(0xff000000u);
        vita2d_clear_screen();
        vita2d_texture_set_filters(src, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
        vita2d_draw_texture_scale(src, 0.f, 0.f,
                960.f / (float)vita2d_texture_get_width(src),
                544.f / (float)vita2d_texture_get_height(src));
        vita2d_end_drawing();
        stat_targets++;
    }
    screen_target_index ^= 1;
    vita2d_start_drawing_advanced(screen_target[screen_target_index].texture,
            SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY | SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY);
    screen_target_state();
    vita2d_set_clear_color(0xff000000u);
    vita2d_clear_screen();
    vita2d_draw_texture(screen_snapshot.texture, 0.f, 0.f);
    drawing = 1;
    return &screen_snapshot;
}
static void screen_target_present(void) {
    flush_batch();
    vita2d_disable_clipping();
    vita2d_end_drawing();
    vita2d_start_drawing_advanced(NULL, SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY);
    screen_target_state();
    vita2d_draw_texture(screen_target[screen_target_index].texture, 0.f, 0.f);
    screen_target_active = 0;
    screen_snapshot.texture = NULL;
}

/* Native ShaderMaterial fragment programs. These use the real GXM shader
 * patcher rather than converting the project to fixed-function image effects.
 * Programs are compiled once on the Vita by vitaShaRK/SceShaccCg and cached
 * for the session. The existing vita2d textured vertex shader remains active.
 */
#define GXM_CANVAS_SHADER_LIMIT 32
typedef struct GXMCanvasShader {
    unsigned long long key;
    SceGxmProgram *gxp;
    SceGxmShaderPatcherId id;
    SceGxmFragmentProgram *fragment;
    unsigned uniform_count;
    unsigned draw_count;
} GXMCanvasShader;
static GXMCanvasShader canvas_shaders[GXM_CANVAS_SHADER_LIMIT];
static unsigned canvas_shader_count;
/* A failing source used by several ShaderMaterials must not repeatedly
 * invoke the firmware compiler (some Godot scenes recreate RIDs per frame).
 * Cache failures by source fingerprint until the next process. */
#define GXM_FAILED_SOURCE_LIMIT 96
static unsigned long long canvas_failed_sources[GXM_FAILED_SOURCE_LIMIT];
static unsigned canvas_failed_source_count;

static vita2d_texture *canvas_white;
static unsigned long long canvas_shader_hash(const char *src) {
    unsigned long long h = 1469598103934665603ull;
    for (; *src; src++) h = (h ^ (unsigned char)*src) * 1099511628211ull;
    return h;
}
/* Persistent shader binaries (RE4 port lesson: never compile in the middle of
 * gameplay). Lookup order for a translated Cg source with hash <key>:
 *   1. app0:shadercache/<key>.gxp  - shipped in the VPK (harvested on device);
 *      used even when the on-device compiler is off.
 *   2. ux0:data/<game>/shadercache/<key>.gxp - written after the first
 *      successful compile, so later launches skip SceShaccCg.
 *   3. ux0:data/<game>/shadercache/<key>.fail - a source that failed before is
 *      not compiled again.
 * The folder name carries a version; bump it when the translator output or
 * the fragment setup changes in a way that keeps the same source hash. */
#define GXM_SHADER_CACHE_DIR "shadercache"
#define GXM_SHADER_CACHE_MAX (256 * 1024)
static void shader_cache_path(char *out, unsigned cap, const char *root, unsigned long long key, const char *ext) {
    const unsigned n = (unsigned)strlen(root);
    const char *sep = (n && root[n - 1] == ':') ? "" : "/"; /* "app0:" vs "ux0:data/x" */
    snprintf(out, cap, "%s%s" GXM_SHADER_CACHE_DIR "/%016llx.%s", root, sep, key, ext);
}
static SceGxmProgram *shader_cache_load(const char *path, unsigned *out_size) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return NULL;
    SceOff len = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    SceGxmProgram *program = NULL;
    if (len > 16 && len <= GXM_SHADER_CACHE_MAX) {
        program = malloc((size_t)len);
        if (program && sceIoRead(fd, program, (SceSize)len) != (int)len) {
            free(program);
            program = NULL;
        }
    }
    sceIoClose(fd);
    /* A truncated or foreign file must never reach the shader patcher. */
    if (program && (memcmp(program, "GXP", 3) != 0 || sceGxmProgramCheck(program) < 0 ||
            sceGxmProgramGetSize(program) != (unsigned)len)) {
        fprintf(stderr, "[gxm-shacc] cache entry rejected: %s\n", path);
        free(program);
        program = NULL;
    }
    if (program) *out_size = (unsigned)len;
    return program;
}
static void shader_cache_write(unsigned long long key, const char *ext, const void *data, unsigned size) {
    char dir[160], path[192], tmp[200];
    snprintf(dir, sizeof(dir), "%s/" GXM_SHADER_CACHE_DIR, vita_data_dir());
    sceIoMkdir(dir, 0777);
    shader_cache_path(path, sizeof(path), vita_data_dir(), key, ext);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    SceUID fd = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd < 0) return;
    const int written = size ? sceIoWrite(fd, data, size) : 0;
    sceIoClose(fd);
    if (written != (int)size) {
        sceIoRemove(tmp);
        return;
    }
    /* Write then rename: a power-off mid-write leaves only the .tmp file. */
    sceIoRemove(path);
    sceIoRename(tmp, path);
}
static int shader_cache_has(const char *root, unsigned long long key, const char *ext) {
    char path[192];
    SceIoStat st;
    shader_cache_path(path, sizeof(path), root, key, ext);
    return sceIoGetstat(path, &st) >= 0;
}
static unsigned shader_cache_hits;
static unsigned shader_cache_misses;
int vita_gxm_canvas_shader_compiler_enabled(void) {
    return vita_shacc_enabled();
}
int vita_gxm_canvas_compiler_idle(void) {
    return initialized && !drawing && !target_drawing && !scene3d_drawing;
}
int vita_gxm_canvas_shader_create(const char *cg_source) {
    if (!initialized || !cg_source || !*cg_source) return 0;
    if (!vita_gxm_canvas_compiler_idle()) {
        fprintf(stderr, "[gxm-shacc] REFUSED compile inside active GXM scene\n");
        fflush(stderr);
        return 0;
    }
    const unsigned long long key = canvas_shader_hash(cg_source);
    for (unsigned i = 0; i < canvas_shader_count; i++) {
        if (canvas_shaders[i].key == key) return (int)i + 1;
    }
    for (unsigned i = 0; i < canvas_failed_source_count; i++) {
        if (canvas_failed_sources[i] == key) return 0;
    }
    if (canvas_shader_count >= GXM_CANVAS_SHADER_LIMIT) {
        fprintf(stderr, "[gxm-shacc] shader limit reached (%d)\n", GXM_CANVAS_SHADER_LIMIT);
        return 0;
    }
    unsigned size = 0;
    char cache_file[192];
    const unsigned long long t_begin = sceKernelGetProcessTimeWide();
    shader_cache_path(cache_file, sizeof(cache_file), "app0:", key, "gxp");
    SceGxmProgram *copy = shader_cache_load(cache_file, &size);
    if (!copy && vita_shacc_enabled()) {
        shader_cache_path(cache_file, sizeof(cache_file), vita_data_dir(), key, "gxp");
        copy = shader_cache_load(cache_file, &size);
    }
    if (copy) {
        shader_cache_hits++;
        fprintf(stderr, "[gxm-shacc] cache hit %s bytes=%u load_us=%u\n", cache_file, size,
                (unsigned)(sceKernelGetProcessTimeWide() - t_begin));
    } else {
        if (!vita_shacc_enabled()) return 0;
        if (shader_cache_has(vita_data_dir(), key, "fail")) {
            fprintf(stderr, "[gxm-shacc] key=%llx failed on an earlier run, not compiling again\n", key);
            fflush(stderr);
            if (canvas_failed_source_count < GXM_FAILED_SOURCE_LIMIT)
                canvas_failed_sources[canvas_failed_source_count++] = key;
            return 0;
        }
        shader_cache_misses++;
        const SceGxmProgram *compiled = vita_shacc_compile_fragment(cg_source, &size);
        if (!compiled || !size) {
            fprintf(stderr, "[gxm-shacc] shader compile failed key=%llx (failure cached)\n", key);
            fflush(stderr);
            if (canvas_failed_source_count < GXM_FAILED_SOURCE_LIMIT)
                canvas_failed_sources[canvas_failed_source_count++] = key;
            vita_shacc_release_output();
            shader_cache_write(key, "fail", NULL, 0);
            return 0;
        }
        copy = malloc(size);
        if (!copy) { vita_shacc_release_output(); return 0; }
        memcpy(copy, compiled, size);
        vita_shacc_release_output();
        fprintf(stderr, "[gxm-shacc] compiled key=%llx compile_us=%u (cache miss)\n", key,
                (unsigned)(sceKernelGetProcessTimeWide() - t_begin));
        shader_cache_write(key, "gxp", copy, size);
    }
    SceGxmShaderPatcher *patcher = vita2d_get_shader_patcher();
    GXMCanvasShader *entry = &canvas_shaders[canvas_shader_count];
    SceGxmShaderPatcherId id = 0;
    int rc = patcher ? sceGxmShaderPatcherRegisterProgram(patcher, copy, &id) : -1;
    fprintf(stderr, "[gxm-shacc] patcher register rc=0x%08x id=%u key=%llx\n",
            (unsigned)rc, (unsigned)id, key);
    fflush(stderr);
    SceGxmFragmentProgram *program = NULL;
    if (rc >= 0) {
        const SceGxmBlendInfo mix = {
            .colorMask = SCE_GXM_COLOR_MASK_ALL,
            .colorFunc = SCE_GXM_BLEND_FUNC_ADD, .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
            .colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
            .colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
            .alphaDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        };
        rc = sceGxmShaderPatcherCreateFragmentProgram(patcher, id,
                SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &mix,
                &texture_v_gxp_start, &program);
        fprintf(stderr, "[gxm-shacc] patcher create-fragment rc=0x%08x program=%p key=%llx\n",
                (unsigned)rc, (void *)program, key);
        fflush(stderr);
    }
    if (rc < 0 || !program) {
        fprintf(stderr, "[gxm-shacc] fragment register failed rc=0x%08x key=%llx\n", (unsigned)rc, key);
        fflush(stderr);
        if (id) sceGxmShaderPatcherUnregisterProgram(patcher, id);
        free(copy);
        return 0;
    }
    entry->key = key; entry->gxp = copy; entry->id = id; entry->fragment = program;
    canvas_shader_count++;
    fprintf(stderr, "[gxm-shacc] compiled program=%u bytes=%u key=%llx cache_hits=%u cache_misses=%u\n",
            canvas_shader_count, size, key, shader_cache_hits, shader_cache_misses);
    fflush(stderr);
    return (int)canvas_shader_count;
}
static void canvas_shader_cleanup(void) {
    SceGxmShaderPatcher *patcher = initialized ? vita2d_get_shader_patcher() : NULL;
    if (patcher) {
        for (unsigned i = 0; i < canvas_shader_count; i++) {
            GXMCanvasShader *shader = &canvas_shaders[i];
            if (shader->fragment) sceGxmShaderPatcherReleaseFragmentProgram(patcher, shader->fragment);
            if (shader->id) sceGxmShaderPatcherUnregisterProgram(patcher, shader->id);
            free(shader->gxp);
            memset(shader, 0, sizeof(*shader));
        }
    }
    canvas_shader_count = 0;
    canvas_failed_source_count = 0;
    if (canvas_white) { vita2d_free_texture(canvas_white); canvas_white = NULL; }
    vita_shacc_shutdown();
}

static vita2d_texture *canvas_shader_white(void) {
    if (canvas_white) return canvas_white;
    canvas_white = vita2d_create_empty_texture_format(1, 1, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (canvas_white) {
        uint32_t *p = (uint32_t *)vita2d_texture_get_datap(canvas_white);
        *p = 0xffffffffu;
    }
    return canvas_white;
}
int vita_gxm_canvas_shader_draw(int handle, void *texture, void *screen_texture,
        const float *xy, const float *uv, uint32_t color,
        const VitaGXMCanvasUniform *uniforms, unsigned uniform_count,
        const VitaGXMCanvasSampler *samplers, unsigned sampler_count) {
    if ((!drawing && !target_drawing) || handle < 1 || handle > (int)canvas_shader_count || !xy || !uv) return 0;
    GXMCanvasShader *shader = &canvas_shaders[handle - 1];
    if (!shader->fragment) return 0;
    flush_batch();
    GXMTexture *input = texture;
    GXMTexture *screen = screen_texture;
    vita2d_texture *tex = input ? input->texture : canvas_shader_white();
    if (!tex) return 0;
    vita2d_texture_vertex *v = vita2d_pool_memalign(6 * sizeof(*v), 8);
    if (!v) return 0;
    const int corners[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        const int j = corners[i];
        v[i].x = xy[j * 2]; v[i].y = xy[j * 2 + 1]; v[i].z = 0.5f;
        v[i].u = uv[j * 2]; v[i].v = uv[j * 2 + 1];
    }
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
    sceGxmSetFragmentProgram(ctx, shader->fragment);
    void *vbuf = NULL, *fbuf = NULL;
    sceGxmReserveVertexDefaultUniformBuffer(ctx, &vbuf);
    sceGxmSetUniformDataF(vbuf, _vita2d_textureWvpParam, 0, 16, _vita2d_ortho_matrix);
    sceGxmReserveFragmentDefaultUniformBuffer(ctx, &fbuf);
    for (unsigned i = 0; i < uniform_count && i < 48; i++) {
        const VitaGXMCanvasUniform *u = &uniforms[i];
        const SceGxmProgramParameter *param = sceGxmProgramFindParameterByName(shader->gxp, u->name);
        if (param && u->components >= 1 && u->components <= 4)
            sceGxmSetUniformDataF(fbuf, param, 0, u->components, u->value);
    }
    const SceGxmProgramParameter *tint = sceGxmProgramFindParameterByName(shader->gxp, "gxm_tint");
    if (tint) {
        float vals[4] = {
            (color & 255) / 255.f, ((color >> 8) & 255) / 255.f,
            ((color >> 16) & 255) / 255.f, ((color >> 24) & 255) / 255.f
        };
        sceGxmSetUniformDataF(fbuf, tint, 0, 4, vals);
    }
    sceGxmSetFragmentTexture(ctx, 0, &tex->gxm_tex);
    if (screen) {
        sceGxmSetFragmentTexture(ctx, 1, &screen->texture->gxm_tex);
        for (int level = 1; level < SCREEN_MIP_LEVELS; ++level) {
            if (screen_mip[level].texture)
                sceGxmSetFragmentTexture(ctx, level + 1, &screen_mip[level].texture->gxm_tex);
        }
    }
    for (unsigned i = 0; i < sampler_count && i < 4; ++i) {
        GXMTexture *additional = samplers && samplers[i].texture ? samplers[i].texture : NULL;
        vita2d_texture *source = additional ? additional->texture : canvas_shader_white();
        if (source) sceGxmSetFragmentTexture(ctx, i + 7, &source->gxm_tex);
    }
    sceGxmSetVertexStream(ctx, 0, v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16,
            vita2d_get_linear_indices(), 6);
    if (shader->draw_count++ == 0) {
        fprintf(stderr, "[gxm-shacc] GPU DRAW submitted handle=%d key=%llx uniforms=%u samplers=%u\n",
                handle, shader->key, uniform_count, sampler_count);
        fflush(stderr);
    }
    stat_draws++;
    return 1;
}

void vita_gxm_blend_add(int enabled) {
    vita2d_set_blend_mode_add(enabled ? 1 : 0);
}

/* Tilt-shift blur. The 3D pass renders into a full-size target;
 * resolve() halves it three times (each step a bilinear 2x2 box), softens the
 * quarter and eighth levels with a 4-tap tent, copies the sharp frame to the
 * display and blends the soft levels in through destination-alpha ramps that
 * grow toward the top and bottom edges. vita2d's own shaders are reused with
 * blend states that write colour only, so target alpha stays at 1. */
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;
extern const SceGxmProgram texture_tint_f_gxp_start;
extern SceGxmVertexProgram *_vita2d_textureVertexProgram;
extern const SceGxmProgramParameter *_vita2d_textureWvpParam;
extern const SceGxmProgramParameter *_vita2d_textureTintColorParam;
enum { TILT_FULL, TILT_HALF, TILT_QUARTER, TILT_QUARTER_SOFT, TILT_EIGHTH, TILT_EIGHTH_SOFT, TILT_COUNT };
static const unsigned tilt_sizes[TILT_COUNT][2] = { {960, 544}, {480, 272}, {240, 136}, {240, 136}, {120, 68}, {120, 68} };
static vita2d_texture *tilt_targets[TILT_COUNT];
static SceGxmFragmentProgram *tilt_copy, *tilt_mix, *tilt_dst_mix, *tilt_alpha;
static int tilt_failed;
static float tilt_ortho[16];
#define TILT_RGB (SCE_GXM_COLOR_MASK_R | SCE_GXM_COLOR_MASK_G | SCE_GXM_COLOR_MASK_B)

static int tilt_fragment(SceGxmShaderPatcherId id, SceGxmColorMask mask, SceGxmBlendFactor src, SceGxmBlendFactor dst,
        const SceGxmProgram *vertex, SceGxmFragmentProgram **out) {
    SceGxmBlendInfo blend = {
        .colorMask = mask,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = src,
        .colorDst = dst,
        .alphaSrc = src,
        .alphaDst = dst,
    };
    return sceGxmShaderPatcherCreateFragmentProgram(vita2d_get_shader_patcher(), id,
            SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &blend, vertex, out);
}

static int tilt_ready(void) {
    if (tilt_alpha) return 1;
    if (tilt_failed) return 0;
    int err = 0;
    for (int i = 0; i < TILT_COUNT && err >= 0; i++) {
        vita2d_texture *t = vita2d_create_empty_texture_rendertarget(tilt_sizes[i][0], tilt_sizes[i][1], SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
        if (!t) { err = -1; break; }
        memset(vita2d_texture_get_datap(t), 0xff, vita2d_texture_get_stride(t) * tilt_sizes[i][1]);
        vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
        tilt_targets[i] = t;
        texture_bytes += vita_texture_allocation_bytes(tilt_sizes[i][0], tilt_sizes[i][1], 4);
    }
    SceGxmShaderPatcher *patcher = vita2d_get_shader_patcher();
    SceGxmShaderPatcherId texture_id, tint_id, color_id;
    if (err >= 0) err = patcher ? sceGxmShaderPatcherRegisterProgram(patcher, &texture_f_gxp_start, &texture_id) : -1;
    if (err >= 0) err = sceGxmShaderPatcherRegisterProgram(patcher, &texture_tint_f_gxp_start, &tint_id);
    if (err >= 0) err = sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &color_id);
    if (err >= 0) err = tilt_fragment(texture_id, TILT_RGB, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO, &texture_v_gxp_start, &tilt_copy);
    if (err >= 0) err = tilt_fragment(tint_id, TILT_RGB, SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, &texture_v_gxp_start, &tilt_mix);
    if (err >= 0) err = tilt_fragment(texture_id, TILT_RGB, SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, &texture_v_gxp_start, &tilt_dst_mix);
    if (err >= 0) err = tilt_fragment(color_id, SCE_GXM_COLOR_MASK_A, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO, &color_v_gxp_start, &tilt_alpha);
    fprintf(stderr, "[gxm3d] tilt-shift targets and programs rc=0x%08x\n", (unsigned)err);
    fflush(stderr);
    if (err < 0 || !tilt_copy || !tilt_mix || !tilt_dst_mix || !tilt_alpha) {
        for (int i = 0; i < TILT_COUNT; i++) {
            if (!tilt_targets[i]) continue;
            texture_bytes -= vita_texture_allocation_bytes(tilt_sizes[i][0], tilt_sizes[i][1], 4);
            vita2d_free_texture(tilt_targets[i]);
            tilt_targets[i] = NULL;
        }
        tilt_alpha = NULL;
        tilt_failed = 1;
        return 0;
    }
    memcpy(tilt_ortho, _vita2d_ortho_matrix, sizeof(tilt_ortho));
    return 1;
}

static void tilt_states(SceGxmContext *ctx, unsigned width, unsigned height) {
    sceGxmSetViewport(ctx, width * 0.5f, width * 0.5f, height * 0.5f, -(height * 0.5f), 0.5f, 0.5f);
    vita2d_disable_clipping();
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
}

/* Full-width band of a target, in the shared 960x544 ortho space. */
static void tilt_quad(SceGxmFragmentProgram *program, int source, float y0, float y1, float du, float dv, float alpha) {
    vita2d_texture_vertex *v = vita2d_pool_memalign(4 * sizeof(*v), 8);
    if (!v) return;
    const float xs[4] = {0.0f, 960.0f, 0.0f, 960.0f}, ys[4] = {y0, y0, y1, y1};
    for (int i = 0; i < 4; i++) {
        v[i].x = xs[i]; v[i].y = ys[i]; v[i].z = 0.5f;
        v[i].u = xs[i] / 960.0f + du; v[i].v = ys[i] / 544.0f + dv;
    }
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
    sceGxmSetFragmentProgram(ctx, program);
    void *uniforms;
    sceGxmReserveVertexDefaultUniformBuffer(ctx, &uniforms);
    sceGxmSetUniformDataF(uniforms, _vita2d_textureWvpParam, 0, 16, tilt_ortho);
    if (program == tilt_mix) {
        const float tint[4] = {1.0f, 1.0f, 1.0f, alpha};
        sceGxmReserveFragmentDefaultUniformBuffer(ctx, &uniforms);
        sceGxmSetUniformDataF(uniforms, _vita2d_textureTintColorParam, 0, 4, tint);
    }
    sceGxmSetFragmentTexture(ctx, 0, &tilt_targets[source]->gxm_tex);
    sceGxmSetVertexStream(ctx, 0, v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), 4);
    stat_draws++;
}

static void tilt_begin(int target) {
    vita2d_start_drawing_advanced(tilt_targets[target], SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY | SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY);
    tilt_states(vita2d_get_context(), tilt_sizes[target][0], tilt_sizes[target][1]);
    stat_targets++;
}

static void tilt_downsample(int target, int source) {
    tilt_begin(target);
    tilt_quad(tilt_copy, source, 0.0f, 544.0f, 0.0f, 0.0f, 1.0f);
    vita2d_end_drawing();
}

/* Four bilinear taps on the source's texel corners: a 3x3 tent. Each tap
 * blends 1/n over the previous ones, so all four weigh the same. */
static void tilt_soften(int target, int source) {
    float du = 0.5f / tilt_sizes[source][0], dv = 0.5f / tilt_sizes[source][1];
    tilt_begin(target);
    tilt_quad(tilt_copy, source, 0.0f, 544.0f, -du, -dv, 1.0f);
    tilt_quad(tilt_mix, source, 0.0f, 544.0f, du, -dv, 1.0f / 2.0f);
    tilt_quad(tilt_mix, source, 0.0f, 544.0f, -du, dv, 1.0f / 3.0f);
    tilt_quad(tilt_mix, source, 0.0f, 544.0f, du, dv, 1.0f / 4.0f);
    vita2d_end_drawing();
}

/* Blur amount: 1 at the top and bottom screen edges, 0 inside the focus band. */
static float tilt_amount(float y, float top, float bottom) {
    float amount = 0.0f;
    if (top > 0.0f && y < top) amount = (top - y) / top;
    if (bottom < 1.0f && y > bottom) {
        float below = (y - bottom) / (1.0f - bottom);
        if (below > amount) amount = below;
    }
    return amount;
}

/* Writes destination alpha over [r0, r1] of the screen: the weight of one
 * blur level, ramping in over [from, to] of the blur amount. */
static void tilt_ramp(float r0, float r1, float top, float bottom, float strength, float from, float to) {
    enum { SEGMENTS = 16 };
    vita2d_color_vertex *v = vita2d_pool_memalign(SEGMENTS * 6 * sizeof(*v), 8);
    if (!v) return;
    for (int s = 0; s < SEGMENTS; s++) {
        float ya = r0 + (r1 - r0) * s / SEGMENTS, yb = r0 + (r1 - r0) * (s + 1) / SEGMENTS;
        float wa = (tilt_amount(ya, top, bottom) * strength - from) / (to - from);
        float wb = (tilt_amount(yb, top, bottom) * strength - from) / (to - from);
        wa = wa < 0.0f ? 0.0f : (wa > 1.0f ? 1.0f : wa);
        wb = wb < 0.0f ? 0.0f : (wb > 1.0f ? 1.0f : wb);
        uint32_t ca = ((uint32_t)(wa * 255.0f + 0.5f) << 24) | 0xffffffu;
        uint32_t cb = ((uint32_t)(wb * 255.0f + 0.5f) << 24) | 0xffffffu;
        const float xs[6] = {0.0f, 960.0f, 960.0f, 0.0f, 960.0f, 0.0f};
        const float ys[6] = {ya, ya, yb, ya, yb, yb};
        for (int i = 0; i < 6; i++) {
            vita2d_color_vertex *p = &v[s * 6 + i];
            p->x = xs[i]; p->y = ys[i] * 544.0f; p->z = 0.5f;
            p->color = ys[i] == ya ? ca : cb;
        }
    }
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetVertexProgram(ctx, _vita2d_colorVertexProgram);
    sceGxmSetFragmentProgram(ctx, tilt_alpha);
    void *uniforms;
    sceGxmReserveVertexDefaultUniformBuffer(ctx, &uniforms);
    sceGxmSetUniformDataF(uniforms, _vita2d_colorWvpParam, 0, 16, tilt_ortho);
    sceGxmSetVertexStream(ctx, 0, v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), SEGMENTS * 6);
    stat_draws++;
}

int vita_gxm_begin_offscreen(uint32_t color) {
    static int skip_logged;
    if (initialized && (drawing || target_drawing) && !skip_logged) {
        skip_logged = 1;
        fprintf(stderr, "[gxm3d] tilt-shift skipped: frame already begun before the 3D pass\n");
        fflush(stderr);
    }
    if (!initialized || drawing || target_drawing || !scene3d_enabled || !tilt_ready()) return 0;
    if ((memory_frame++ % 600) == 0) log_free_memory("frame");
    wait_gpu();
    vita2d_start_drawing_advanced(tilt_targets[TILT_FULL],
            SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY | (target_dependency ? SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY : 0));
    target_dependency = 0;
    vita2d_disable_clipping();
    clip_enabled_cache = 0;
    vita2d_set_clear_color(color);
    SceGxmContext *ctx = vita2d_get_context();
    sceGxmSetViewport(ctx, 480.0f, 480.0f, 272.0f, -272.0f, 0.5f, 0.5f);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
    vita2d_clear_screen();
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    drawing = 1;
    tilt_offscreen = 1;
    return 1;
}

void vita_gxm_tiltshift_resolve(float top, float bottom, float strength) {
    if (!tilt_offscreen) return;
    tilt_offscreen = 0;
    flush_batch();
    vita_gxm_scene3d_end();
    vita2d_disable_clipping();
    clip_enabled_cache = 0;
    vita2d_end_drawing();
    top = top < 0.0f ? 0.0f : (top > 1.0f ? 1.0f : top);
    bottom = bottom < top ? top : (bottom > 1.0f ? 1.0f : bottom);
    int blur = strength > 0.0f && (top > 0.0f || bottom < 1.0f);
    if (blur) {
        tilt_downsample(TILT_HALF, TILT_FULL);
        tilt_downsample(TILT_QUARTER, TILT_HALF);
        tilt_soften(TILT_QUARTER_SOFT, TILT_QUARTER);
        tilt_downsample(TILT_EIGHTH, TILT_QUARTER_SOFT);
        tilt_soften(TILT_EIGHTH_SOFT, TILT_EIGHTH);
    }
    vita2d_start_drawing_advanced(NULL, SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY);
    tilt_states(vita2d_get_context(), 960, 544);
    tilt_quad(tilt_copy, TILT_FULL, 0.0f, 544.0f, 0.0f, 0.0f, 1.0f);
    if (blur) {
        const int levels[2] = {TILT_QUARTER_SOFT, TILT_EIGHTH_SOFT};
        const float from[2] = {0.0f, 0.4f}, to[2] = {0.5f, 1.0f};
        for (int level = 0; level < 2; level++) {
            if (top > 0.0f) tilt_ramp(0.0f, top, top, bottom, strength, from[level], to[level]);
            if (bottom < 1.0f) tilt_ramp(bottom, 1.0f, top, bottom, strength, from[level], to[level]);
            if (top > 0.0f) tilt_quad(tilt_dst_mix, levels[level], 0.0f, top * 544.0f, 0.0f, 0.0f, 1.0f);
            if (bottom < 1.0f) tilt_quad(tilt_dst_mix, levels[level], bottom * 544.0f, 544.0f, 0.0f, 0.0f, 1.0f);
        }
    }
}
