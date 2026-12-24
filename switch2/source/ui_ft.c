#include "ui_ft.h"

#include <switch.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <stdlib.h>
#include <string.h>

#define MAX_FACES 4
#define GLYPH_CACHE_CAP 512

typedef struct {
    bool     used;
    uint32_t cp;
    int      px;
    int      w;
    int      h;
    int      left;
    int      top;
    int      advance;
    uint32_t stamp;
    uint8_t* alpha;
} CachedGlyph;

static Framebuffer  g_fb;
static uint32_t*    g_cur_fb = NULL;
static uint32_t     g_stride_px = UI_W;
static bool         g_fb_init = false;
static bool         g_pl_init = false;

static FT_Library   g_ft = NULL;
static PlFontData   g_fonts[MAX_FACES];
static FT_Face      g_faces[MAX_FACES];
static int          g_face_count = 0;

static CachedGlyph  g_cache[GLYPH_CACHE_CAP];
static uint32_t     g_clock = 1;

static void load_shared_font(PlSharedFontType type) {
    if (g_face_count >= MAX_FACES) return;
    PlFontData* fd = &g_fonts[g_face_count];
    if (R_FAILED(plGetSharedFontByType(fd, type))) return;
    FT_Face face = NULL;
    if (FT_New_Memory_Face(g_ft, (const FT_Byte*)fd->address, (FT_Long)fd->size, 0, &face) != 0) return;
    g_faces[g_face_count++] = face;
}

bool ui_ft_init(void) {
    if (R_FAILED(plInitialize(PlServiceType_User))) return false;
    g_pl_init = true;

    if (FT_Init_FreeType(&g_ft) != 0) {
        ui_ft_exit();
        return false;
    }

    // Prioritize Simplified Chinese for CJK UI, then Standard, Extended, Traditional.
    load_shared_font(PlSharedFontType_ChineseSimplified);
    load_shared_font(PlSharedFontType_Standard);
    load_shared_font(PlSharedFontType_NintendoExt);
    load_shared_font(PlSharedFontType_ChineseTraditional);

    if (g_face_count == 0) {
        ui_ft_exit();
        return false;
    }

    NWindow* win = nwindowGetDefault();
    if (R_FAILED(framebufferCreate(&g_fb, win, UI_W, UI_H, PIXEL_FORMAT_RGBA_8888, 2))) {
        ui_ft_exit();
        return false;
    }
    framebufferMakeLinear(&g_fb);
    g_fb_init = true;
    return true;
}

void ui_ft_exit(void) {
    for (int i = 0; i < GLYPH_CACHE_CAP; i++) {
        free(g_cache[i].alpha);
        g_cache[i].alpha = NULL;
        g_cache[i].used = false;
    }
    for (int i = 0; i < g_face_count; i++) {
        if (g_faces[i]) FT_Done_Face(g_faces[i]);
        g_faces[i] = NULL;
    }
    g_face_count = 0;
    if (g_ft) {
        FT_Done_FreeType(g_ft);
        g_ft = NULL;
    }
    if (g_fb_init) {
        framebufferClose(&g_fb);
        g_fb_init = false;
    }
    if (g_pl_init) {
        plExit();
        g_pl_init = false;
    }
}

void ui_ft_begin(void) {
    if (!g_fb_init) return;
    u32 stride = 0;
    g_cur_fb = (uint32_t*)framebufferBegin(&g_fb, &stride);
    g_stride_px = stride / 4;
}

void ui_ft_end(void) {
    if (!g_fb_init || !g_cur_fb) return;
    framebufferEnd(&g_fb);
    g_cur_fb = NULL;
}

void ui_ft_clear(uint32_t color) {
    if (!g_cur_fb) return;
    for (int y = 0; y < UI_H; y++) {
        uint32_t* row = g_cur_fb + (size_t)y * g_stride_px;
        for (int x = 0; x < UI_W; x++) row[x] = color;
    }
}

void ui_ft_rect(int x, int y, int w, int h, uint32_t color) {
    if (!g_cur_fb || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > UI_W ? UI_W : x + w;
    int y1 = y + h > UI_H ? UI_H : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t* row = g_cur_fb + (size_t)yy * g_stride_px;
        for (int xx = x0; xx < x1; xx++) row[xx] = color;
    }
}

void ui_ft_border(int x, int y, int w, int h, int t, uint32_t color) {
    ui_ft_rect(x, y, w, t, color);
    ui_ft_rect(x, y + h - t, w, t, color);
    ui_ft_rect(x, y, t, h, color);
    ui_ft_rect(x + w - t, y, t, h, color);
}

static FT_Face pick_face(uint32_t cp, FT_UInt* out_idx) {
    for (int i = 0; i < g_face_count; i++) {
        FT_UInt gi = FT_Get_Char_Index(g_faces[i], cp);
        if (gi != 0) {
            *out_idx = gi;
            return g_faces[i];
        }
    }
    *out_idx = FT_Get_Char_Index(g_faces[0], '?');
    return g_faces[0];
}

static const CachedGlyph* get_glyph(uint32_t cp, int px) {
    uint32_t hash = (cp * 2654435761u ^ (uint32_t)px * 40503u) % GLYPH_CACHE_CAP;
    for (int k = 0; k < 8; k++) {
        int idx = (int)((hash + (uint32_t)k) % GLYPH_CACHE_CAP);
        if (g_cache[idx].used && g_cache[idx].cp == cp && g_cache[idx].px == px) {
            g_cache[idx].stamp = ++g_clock;
            return &g_cache[idx];
        }
    }

    // Evict oldest among 8 probe slots.
    int victim = (int)hash;
    uint32_t best_stamp = g_cache[victim].stamp;
    for (int k = 0; k < 8; k++) {
        int idx = (int)((hash + (uint32_t)k) % GLYPH_CACHE_CAP);
        if (!g_cache[idx].used) { victim = idx; break; }
        if (g_cache[idx].stamp < best_stamp) {
            best_stamp = g_cache[idx].stamp;
            victim = idx;
        }
    }

    CachedGlyph* slot = &g_cache[victim];
    free(slot->alpha);
    memset(slot, 0, sizeof(*slot));

    FT_UInt gi = 0;
    FT_Face face = pick_face(cp, &gi);
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px);
    if (FT_Load_Glyph(face, gi, FT_LOAD_RENDER) != 0) {
        return NULL;
    }

    FT_GlyphSlot gs = face->glyph;
    slot->used = true;
    slot->cp = cp;
    slot->px = px;
    slot->w = (int)gs->bitmap.width;
    slot->h = (int)gs->bitmap.rows;
    slot->left = gs->bitmap_left;
    slot->top = gs->bitmap_top;
    slot->advance = (int)(gs->advance.x >> 6);
    slot->stamp = ++g_clock;

    if (slot->w > 0 && slot->h > 0) {
        size_t sz = (size_t)slot->w * (size_t)slot->h;
        slot->alpha = (uint8_t*)malloc(sz);
        if (slot->alpha) {
            for (int row = 0; row < slot->h; row++) {
                memcpy(slot->alpha + (size_t)row * (size_t)slot->w,
                       gs->bitmap.buffer + (size_t)row * (size_t)gs->bitmap.pitch,
                       (size_t)slot->w);
            }
        }
    }
    return slot;
}

static uint32_t blend_px(uint32_t dst, uint32_t src, uint32_t alpha) {
    if (alpha == 0) return dst;
    if (alpha >= 255) return src;
    uint32_t inv = 255 - alpha;
    uint32_t r = ((src & 0xFF) * alpha + (dst & 0xFF) * inv) / 255;
    uint32_t g = (((src >> 8) & 0xFF) * alpha + ((dst >> 8) & 0xFF) * inv) / 255;
    uint32_t b = (((src >> 16) & 0xFF) * alpha + ((dst >> 16) & 0xFF) * inv) / 255;
    return UI_RGBA(r, g, b, 255);
}

static uint32_t next_utf8(const char** s) {
    uint32_t cp = 0;
    ssize_t used = decode_utf8(&cp, (const uint8_t*)*s);
    if (used <= 0) {
        cp = '?';
        used = 1;
    }
    *s += used;
    return cp;
}

int ui_ft_text_width(int px, const char* utf8) {
    if (!utf8) return 0;
    int w = 0;
    const char* p = utf8;
    while (*p) {
        const CachedGlyph* g = get_glyph(next_utf8(&p), px);
        if (g) w += g->advance;
    }
    return w;
}

void ui_ft_text(int x, int y, int px, uint32_t color, const char* utf8) {
    if (!g_cur_fb || !utf8) return;
    int baseline = y + (px * 85) / 100;
    int cx = x;
    const char* p = utf8;
    while (*p) {
        uint32_t cp = next_utf8(&p);
        const CachedGlyph* g = get_glyph(cp, px);
        if (!g) continue;
        if (g->alpha) {
            int gx0 = cx + g->left;
            int gy0 = baseline - g->top;
            for (int row = 0; row < g->h; row++) {
                int yy = gy0 + row;
                if (yy < 0 || yy >= UI_H) continue;
                uint32_t* dst_row = g_cur_fb + (size_t)yy * g_stride_px;
                const uint8_t* src_row = g->alpha + (size_t)row * (size_t)g->w;
                for (int col = 0; col < g->w; col++) {
                    int xx = gx0 + col;
                    if (xx < 0 || xx >= UI_W) continue;
                    uint8_t a = src_row[col];
                    if (a) dst_row[xx] = blend_px(dst_row[xx], color, a);
                }
            }
        }
        cx += g->advance;
    }
}
