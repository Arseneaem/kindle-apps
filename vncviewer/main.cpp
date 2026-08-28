// vncviewer — a VNC client for jailbroken Kindle e-ink devices.
// Copyright (C) 2026  AzaOne
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include <gtk/gtk.h>
#include <cairo.h>
#include <pango/pangocairo.h>
#include <rfb/rfbclient.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <unistd.h>
#include <cmath>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <signal.h>
#include <linux/fb.h>

// --- Kindle Awesome WM Protocol ---
#define KINDLE_APP_TITLE "L:A_N:application_PC:N_ID:org.kindlemodding.vnc_O:UDLR"

#define TRACE(fmt, ...) { printf("[VNC-VIEWER] " fmt "\n", ##__VA_ARGS__); fflush(stdout); }

// --- i.MX6 EPDC Direct Hardware Control ---
#define WAVEFORM_MODE_AUTO 257
#define WAVEFORM_MODE_GC16 2
#define WAVEFORM_MODE_A2   1
#define MXCFB_SEND_UPDATE _IOW('F', 0x2E, struct mxcfb_update_data)

struct mxcfb_rect {
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
};

struct mxcfb_alt_buffer_data {
    uint32_t phys_addr;
    uint32_t width;
    uint32_t height;
    struct mxcfb_rect alt_update_region;
};

struct mxcfb_update_data {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode;
    uint32_t update_mode;
    uint32_t update_marker;
    int temp;
    unsigned int flags;
    struct mxcfb_alt_buffer_data alt_buffer_data;
};

int fb_fd = -1;
int fb_width = 1072;
int fb_height = 1448;

char config_path[512] = "settings.cfg";

// Global States
rfbClient* cl = NULL;
GtkWidget *da = NULL, *main_window = NULL;
unsigned char* render_buffer = NULL;
guint vnc_timer_id = 0;

int rotation = 90; // Default Landscape 90°
int is_ready = 0;

// UI & Menu States
int menu_open = 0;
int button_visible = 1;
guint auto_hide_timer = 0;

// Draggable Floating Button States
int btn_ux = 30;
int btn_uy = 30;
const int btn_size = 70;
int is_dragging_btn = 0;
int has_dragged = 0;
int drag_start_touch_x = 0;
int drag_start_touch_y = 0;
int drag_orig_btn_x = 0;
int drag_orig_btn_y = 0;

// Optimization States
int fast_mode = 1;

enum ContrastMode {
    CONTRAST_TURBO_1BIT = 0,
    CONTRAST_LIGHT_BOOST,
    CONTRAST_DARK_BOOST,
    CONTRAST_INVERT,
    CONTRAST_ATKINSON,
    CONTRAST_FLOYD_STEINBERG,
    CONTRAST_BAYER8,
    CONTRAST_BAYER4,
    CONTRAST_HALFTONE,
    CONTRAST_NORMAL,
    CONTRAST_MODE_COUNT
};
int contrast_mode = CONTRAST_TURBO_1BIT; // За замовчуванням найшвидший режим

// Look-Up Table (LUT)
unsigned char contrast_lut[3][256];

int partial_frame_counter = 0;
const int AUTO_CLEAN_LIMIT = 80;

// Hardware E-ink Refresh Throttler
uint64_t last_epdc_time = 0;
const uint64_t MIN_REFRESH_INTERVAL_MS = 80;

uint64_t get_current_time_ms() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000 + (uint64_t)tv.tv_usec / 1000;
}

char vnc_host[256] = "127.0.0.1";
int vnc_port = 5900;
char vnc_pass[256] = "";

// Bayer 4x4 Matrix
static const int bayer4x4[4][4] = {
    {   0, 128,  32, 160 },
    { 192,  64, 224,  96 },
    {  48, 176,  16, 144 },
    { 240, 112, 208,  80 }
};

// Bayer 8x8 Matrix
static const int bayer8x8[8][8] = {
    {  0, 32,  8, 40,  2, 34, 10, 42 },
    { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 },
    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 },
    { 63, 31, 55, 23, 61, 29, 53, 21 }
};

// Halftone 4x4 Matrix
static const int halftone4x4[4][4] = {
    { 190,  60,  80, 170 },
    { 130,   0,  20, 140 },
    { 110,  90,  70, 160 },
    { 210, 230, 240, 250 }
};

// Forward declarations
void show_and_reset_button_timer();
void epdc_hardware_refresh(int x, int y, int w, int h, int is_full);
void hardware_refresh_full();
void cb_connect();
void disconnect_vnc();
void save_settings();
void load_settings();

// --- 0. LUT Precalculation ---

void init_contrast_luts() {
    for (int i = 0; i < 256; i++) {
        // LIGHT BOOST
        if (i < 140) {
            int val = (i * i) / 140;
            contrast_lut[0][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 140 + ((i - 140) * 115) / 115;
            contrast_lut[0][i] = (unsigned char)std::min(255, (val > 225) ? 255 : val);
        }

        // DARK BOOST
        if (i < 50) {
            int val = (i * i) / 50;
            contrast_lut[1][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 160 + ((i - 50) * 95) / 205;
            contrast_lut[1][i] = (unsigned char)std::min(255, (val > 210) ? 255 : val);
        }

        // INVERT
        int inv = 255 - i;
        if (inv < 140) {
            int val = (inv * inv) / 140;
            contrast_lut[2][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 140 + ((inv - 140) * 115) / 115;
            contrast_lut[2][i] = (unsigned char)std::min(255, (val > 225) ? 255 : val);
        }
    }
}

// --- 1. Config Persistence ---

void init_config_path(const char* argv0) {
    char exe_path[512];
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len != -1) {
        exe_path[len] = '\0';
        char* dir = strrchr(exe_path, '/');
        if (dir) {
            *dir = '\0';
            snprintf(config_path, sizeof(config_path), "%s/settings.cfg", exe_path);
            return;
        }
    }
    if (argv0 && strrchr(argv0, '/')) {
        char tmp[512];
        strncpy(tmp, argv0, sizeof(tmp) - 1);
        char* dir = strrchr(tmp, '/');
        if (dir) {
            *dir = '\0';
            snprintf(config_path, sizeof(config_path), "%s/settings.cfg", tmp);
            return;
        }
    }
    snprintf(config_path, sizeof(config_path), "settings.cfg");
}

void save_settings() {
    FILE* f = fopen(config_path, "w");
    if (!f) return;
    fprintf(f, "rotation=%d\n", rotation);
    fprintf(f, "fast_mode=%d\n", fast_mode);
    fprintf(f, "contrast_mode=%d\n", contrast_mode);
    fprintf(f, "btn_ux=%d\n", btn_ux);
    fprintf(f, "btn_uy=%d\n", btn_uy);
    fclose(f);
}

void load_settings() {
    FILE* f = fopen(config_path, "r");
    if (!f) return;
    char key[64], val[64];
    while (fscanf(f, "%63[^=]=%63s\n", key, val) == 2) {
        if (strcmp(key, "rotation") == 0) rotation = atoi(val);
        else if (strcmp(key, "fast_mode") == 0) fast_mode = atoi(val);
        else if (strcmp(key, "contrast_mode") == 0) contrast_mode = atoi(val);
        else if (strcmp(key, "btn_ux") == 0) btn_ux = atoi(val);
        else if (strcmp(key, "btn_uy") == 0) btn_uy = atoi(val);
    }
    fclose(f);
    TRACE("Settings loaded from %s", config_path);
}

// --- 2. E-ink Hardware Driver ---

void init_epdc() {
    fb_fd = open("/dev/fb0", O_RDWR);
    if (fb_fd >= 0) {
        struct fb_var_screeninfo vinfo;
        if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
            fb_width = vinfo.xres;
            fb_height = vinfo.yres;
            TRACE("Direct EPDC initialized. Resolution: %dx%d", fb_width, fb_height);
        }
    }
}

void epdc_hardware_refresh(int x, int y, int w, int h, int is_full) {
    uint64_t now = get_current_time_ms();
    if (!is_full && (now - last_epdc_time < MIN_REFRESH_INTERVAL_MS)) {
        return;
    }
    last_epdc_time = now;

    if (is_full) {
        x = 0; y = 0;
        w = fb_width;
        h = fb_height;
    } else {
        x = std::max(0, std::min(x, fb_width - 1));
        y = std::max(0, std::min(y, fb_height - 1));
        if (x + w > fb_width) w = fb_width - x;
        if (y + h > fb_height) h = fb_height - y;
    }

    if (w <= 0 || h <= 0) return;

    if (fb_fd >= 0) {
        struct mxcfb_update_data upd;
        memset(&upd, 0, sizeof(upd));
        upd.update_region.top = y;
        upd.update_region.left = x;
        upd.update_region.width = w;
        upd.update_region.height = h;
        upd.waveform_mode = is_full ? WAVEFORM_MODE_GC16 : (fast_mode ? WAVEFORM_MODE_A2 : WAVEFORM_MODE_AUTO);
        upd.update_mode = is_full ? 1 : 0;
        upd.temp = 24;
        upd.flags = 0;

        if (ioctl(fb_fd, MXCFB_SEND_UPDATE, &upd) == 0) {
            return;
        }
    }

    if (is_full) {
        system("/usr/sbin/eips -c 2>/dev/null || eips -c 2>/dev/null");
    } else {
        system("/usr/sbin/eips '' 2>/dev/null || eips '' 2>/dev/null");
    }
}

void request_vnc_full_update() {
    if (cl && is_ready) {
        if (!SendFramebufferUpdateRequest(cl, 0, 0, cl->width, cl->height, FALSE)) {
            disconnect_vnc();
            return;
        }
        while (WaitForMessage(cl, 0) > 0) {
            if (!HandleRFBServerMessage(cl)) {
                disconnect_vnc();
                break;
            }
        }
    }
}

void hardware_refresh_full() {
    TRACE("Full Clean Screen Refresh...");
    request_vnc_full_update();
    epdc_hardware_refresh(0, 0, fb_width, fb_height, 1);
    partial_frame_counter = 0;
}

void disconnect_vnc() {
    if (vnc_timer_id) {
        g_source_remove(vnc_timer_id);
        vnc_timer_id = 0;
    }
    if (cl) {
        TRACE("Closing dead VNC connection...");
        rfbClientCleanup(cl);
        cl = NULL;
    }
    is_ready = 0;
    if (da) gtk_widget_queue_draw(da);
    hardware_refresh_full();
    TRACE("VNC Disconnected cleanly.");
}

// --- 3. Auto-hide Timer Logic ---

gboolean on_hide_button_timeout(gpointer data) {
    if (button_visible && !menu_open && !is_dragging_btn) {
        button_visible = 0;
        if (da) gtk_widget_queue_draw(da);
    }
    auto_hide_timer = 0;
    return FALSE;
}

void show_and_reset_button_timer() {
    if (auto_hide_timer != 0) {
        g_source_remove(auto_hide_timer);
        auto_hide_timer = 0;
    }

    button_visible = 1;
    if (da) gtk_widget_queue_draw(da);

    if (!menu_open && !is_dragging_btn) {
        auto_hide_timer = g_timeout_add_seconds(10, on_hide_button_timeout, NULL);
    }
}

// --- 4. High-Speed Vector UI & Text ---

void draw_cairo_text(cairo_t* cr, const char* text, double x, double y, int font_size, int is_bold, int align_center) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    pango_layout_set_text(layout, text, -1);
    
    char font_desc[64];
    sprintf(font_desc, "Sans %s %d", is_bold ? "Bold" : "", font_size);
    PangoFontDescription *desc = pango_font_description_from_string(font_desc);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);

    int p_w, p_h;
    pango_layout_get_pixel_size(layout, &p_w, &p_h);
    
    double dx = x;
    double dy = y - (p_h / 2.0);
    if (align_center) {
        dx = x - (p_w / 2.0);
    }
    cairo_move_to(cr, dx, dy);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

void draw_cairo_button(cairo_t* cr, double x, double y, double w, double h, const char* text, int is_active) {
    cairo_set_source_rgb(cr, is_active ? 0.0 : 1.0, is_active ? 0.0 : 1.0, is_active ? 0.0 : 1.0);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill_preserve(cr);
    
    cairo_set_source_rgb(cr, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0);
    cairo_set_line_width(cr, 3.0);
    cairo_stroke(cr);
    
    cairo_set_source_rgb(cr, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0);
    draw_cairo_text(cr, text, x + w / 2.0, y + h / 2.0, 18, 1, 1);
}

void get_user_coords(int tx, int ty, int* ux, int* uy) {
    int win_w = (da && da->allocation.width > 100) ? da->allocation.width : fb_width;
    int win_h = (da && da->allocation.height > 100) ? da->allocation.height : fb_height;

    if (rotation == 90) {
        *ux = ty;
        *uy = win_w - tx;
    } else if (rotation == 270) {
        *ux = win_h - ty;
        *uy = tx;
    } else if (rotation == 180) {
        *ux = win_w - tx;
        *uy = win_h - ty;
    } else {
        *ux = tx;
        *uy = ty;
    }
}

const char* get_contrast_mode_name(int mode) {
    switch (mode) {
        case CONTRAST_TURBO_1BIT:      return "Contrast: Turbo 1-Bit (Max Speed)";
        case CONTRAST_LIGHT_BOOST:     return "Contrast: Light Boost";
        case CONTRAST_DARK_BOOST:      return "Contrast: Dark Boost";
        case CONTRAST_INVERT:          return "Contrast: Invert";
        case CONTRAST_ATKINSON:        return "Contrast: Atkinson (Mac)";
        case CONTRAST_FLOYD_STEINBERG: return "Contrast: Floyd-Steinberg";
        case CONTRAST_BAYER8:          return "Contrast: Bayer 8x8";
        case CONTRAST_BAYER4:          return "Contrast: Bayer 4x4";
        case CONTRAST_HALFTONE:        return "Contrast: Halftone Dot";
        case CONTRAST_NORMAL:          return "Contrast: Normal (Raw)";
        default:                       return "Contrast: Normal";
    }
}

// --- 5. All Processing & Dithering Algorithms ---

void process_and_copy_contrast(const unsigned char* src, unsigned char* dst, int img_w, int img_h) {
    int total_pixels = img_w * img_h;

    // 0. 🚀 TURBO 1-BIT (Green-Channel 32-bit Word Access - Max Speed ~0.8ms)
    if (contrast_mode == CONTRAST_TURBO_1BIT) {
        const uint32_t* s32 = (const uint32_t*)src;
        uint32_t* d32 = (uint32_t*)dst;
        int count = total_pixels;

        while (count >= 4) {
            uint32_t p0 = s32[0];
            uint32_t p1 = s32[1];
            uint32_t p2 = s32[2];
            uint32_t p3 = s32[3];

            d32[0] = (((p0 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[1] = (((p1 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[2] = (((p2 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[3] = (((p3 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;

            s32 += 4;
            d32 += 4;
            count -= 4;
        }

        while (count > 0) {
            d32[0] = (((s32[0] >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            s32++;
            d32++;
            count--;
        }
        return;
    }

    // 1. Atkinson Dithering (Classic Mac OS style)
    if (contrast_mode == CONTRAST_ATKINSON) {
        int* err0 = (int*)calloc(img_w + 4, sizeof(int));
        int* err1 = (int*)calloc(img_w + 4, sizeof(int));
        int* err2 = (int*)calloc(img_w + 4, sizeof(int));

        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int val = luma + err0[x + 1];
                val = std::max(0, std::min(255, val));

                unsigned char out_val = (val > 127) ? 255 : 0;
                int err = val - out_val;
                int shift = err >> 3;

                err0[x + 2] += shift;
                err0[x + 3] += shift;
                err1[x]     += shift;
                err1[x + 1] += shift;
                err1[x + 2] += shift;
                err2[x + 1] += shift;

                d_row[0] = out_val;
                d_row[1] = out_val;
                d_row[2] = out_val;
                d_row[3] = 0xff;

                s_row += 4;
                d_row += 4;
            }

            int* tmp = err0;
            err0 = err1;
            err1 = err2;
            err2 = tmp;
            memset(err2, 0, (img_w + 4) * sizeof(int));
        }

        free(err0); free(err1); free(err2);
        return;
    }

    // 2. Floyd-Steinberg Error Diffusion
    if (contrast_mode == CONTRAST_FLOYD_STEINBERG) {
        int* err0 = (int*)calloc(img_w + 4, sizeof(int));
        int* err1 = (int*)calloc(img_w + 4, sizeof(int));

        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int val = luma + err0[x + 1];
                val = std::max(0, std::min(255, val));

                unsigned char out_val = (val > 127) ? 255 : 0;
                int err = val - out_val;

                err0[x + 2] += (err * 7) >> 4;
                err1[x]     += (err * 3) >> 4;
                err1[x + 1] += (err * 5) >> 4;
                err1[x + 2] += (err * 1) >> 4;

                d_row[0] = out_val;
                d_row[1] = out_val;
                d_row[2] = out_val;
                d_row[3] = 0xff;

                s_row += 4;
                d_row += 4;
            }

            int* tmp = err0;
            err0 = err1;
            err1 = tmp;
            memset(err1, 0, (img_w + 4) * sizeof(int));
        }

        free(err0); free(err1);
        return;
    }

    // 3. Bayer 8x8 Matrix
    if (contrast_mode == CONTRAST_BAYER8) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* bayer_row = bayer8x8[y & 7];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int threshold = (bayer_row[x & 7] << 2);
                unsigned char val = (luma > threshold) ? 255 : 0;

                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 4. Bayer 4x4 Matrix
    if (contrast_mode == CONTRAST_BAYER4) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* bayer_row = bayer4x4[y & 3];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                unsigned char val = (luma > bayer_row[x & 3]) ? 255 : 0;

                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 5. Halftone 4x4 Dot Screen
    if (contrast_mode == CONTRAST_HALFTONE) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* h_row = halftone4x4[y & 3];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                unsigned char val = (luma > h_row[x & 3]) ? 255 : 0;

                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 6. Fast LUT Curve Modes (Light Boost, Dark Boost, Invert) & Normal Raw
    const unsigned char* lut = (contrast_mode >= 1 && contrast_mode <= 3) ? contrast_lut[contrast_mode - 1] : NULL;
    const unsigned char* s = src;
    unsigned char* d = dst;
    int count = total_pixels;

    while (count >= 4) {
        int l0 = (s[2] * 77 + s[1] * 150 + s[0] * 29) >> 8;
        unsigned char v0 = lut ? lut[l0] : (unsigned char)l0;
        d[0] = v0; d[1] = v0; d[2] = v0; d[3] = 0xff;

        int l1 = (s[6] * 77 + s[5] * 150 + s[4] * 29) >> 8;
        unsigned char v1 = lut ? lut[l1] : (unsigned char)l1;
        d[4] = v1; d[5] = v1; d[6] = v1; d[7] = 0xff;

        int l2 = (s[10] * 77 + s[9] * 150 + s[8] * 29) >> 8;
        unsigned char v2 = lut ? lut[l2] : (unsigned char)l2;
        d[8] = v2; d[9] = v2; d[10] = v2; d[11] = 0xff;

        int l3 = (s[14] * 77 + s[13] * 150 + s[12] * 29) >> 8;
        unsigned char v3 = lut ? lut[l3] : (unsigned char)l3;
        d[12] = v3; d[13] = v3; d[14] = v3; d[15] = 0xff;

        s += 16;
        d += 16;
        count -= 4;
    }
    while (count > 0) {
        int l = (s[2] * 77 + s[1] * 150 + s[0] * 29) >> 8;
        unsigned char v = lut ? lut[l] : (unsigned char)l;
        d[0] = v; d[1] = v; d[2] = v; d[3] = 0xff;
        s += 4;
        d += 4;
        count--;
    }
}

// --- 6. Expose & Drawing Pipeline ---

gboolean on_expose(GtkWidget* w, GdkEventExpose* e, gpointer data) {
    int win_w = w->allocation.width > 100 ? w->allocation.width : fb_width;
    int win_h = w->allocation.height > 100 ? w->allocation.height : fb_height;

    // 1. Рендеринг VNC
    if (is_ready && cl && cl->frameBuffer && render_buffer) {
        process_and_copy_contrast((const unsigned char*)cl->frameBuffer, render_buffer, cl->width, cl->height);

        GdkPixbuf* pb = gdk_pixbuf_new_from_data(
            render_buffer, GDK_COLORSPACE_RGB, TRUE, 8, cl->width, cl->height, cl->width * 4, NULL, NULL);

        if (pb) {
            GdkPixbuf* rot = NULL;
            if (rotation == 90) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_CLOCKWISE);
            else if (rotation == 180) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_UPSIDEDOWN);
            else if (rotation == 270) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_COUNTERCLOCKWISE);
            else rot = (GdkPixbuf*)g_object_ref(pb);

            int rw = gdk_pixbuf_get_width(rot);
            int rh = gdk_pixbuf_get_height(rot);

            if (rw == win_w && rh == win_h) {
                gdk_draw_pixbuf(w->window, w->style->fg_gc[GTK_STATE_NORMAL], rot, 0, 0, 0, 0, -1, -1, GDK_RGB_DITHER_NONE, 0, 0);
            } else {
                double vscale = std::min((double)win_w / rw, (double)win_h / rh);
                int tw = (int)(rw * vscale);
                int th = (int)(rh * vscale);
                int off_x = (win_w - tw) / 2;
                int off_y = (win_h - th) / 2;

                GdkPixbuf* sc = gdk_pixbuf_scale_simple(rot, tw, th, GDK_INTERP_NEAREST);
                gdk_draw_rectangle(w->window, w->style->black_gc, TRUE, 0, 0, win_w, win_h);
                gdk_draw_pixbuf(w->window, w->style->fg_gc[GTK_STATE_NORMAL], sc, 0, 0, off_x, off_y, -1, -1, GDK_RGB_DITHER_NONE, 0, 0);
                g_object_unref(sc);
            }

            g_object_unref(rot);
            g_object_unref(pb);
        }
    } else {
        gdk_draw_rectangle(w->window, w->style->white_gc, TRUE, 0, 0, win_w, win_h);
    }

    // 2. Векторний Cairo UI
    cairo_t *cr = gdk_cairo_create(w->window);

    if (menu_open) {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.40);
        cairo_paint(cr);
    }

    cairo_save(cr);
    int user_w, user_h;
    if (rotation == 90) {
        cairo_translate(cr, win_w, 0);
        cairo_rotate(cr, M_PI / 2.0);
        user_w = win_h;
        user_h = win_w;
    } else if (rotation == 270) {
        cairo_translate(cr, 0, win_h);
        cairo_rotate(cr, -M_PI / 2.0);
        user_w = win_h;
        user_h = win_w;
    } else if (rotation == 180) {
        cairo_translate(cr, win_w, win_h);
        cairo_rotate(cr, M_PI);
        user_w = win_w;
        user_h = win_h;
    } else {
        user_w = win_w;
        user_h = win_h;
    }

    // 3. Плаваюча кнопка [ ☰ ]
    if (button_visible && !menu_open) {
        btn_ux = std::max(10, std::min(btn_ux, user_w - btn_size - 10));
        btn_uy = std::max(10, std::min(btn_uy, user_h - btn_size - 10));

        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rectangle(cr, btn_ux, btn_uy, btn_size, btn_size);
        cairo_fill_preserve(cr);
        
        cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
        cairo_set_line_width(cr, 3.0);
        cairo_stroke(cr);

        cairo_set_line_width(cr, 5.0);
        double line_w = 40.0;
        double start_x = btn_ux + (btn_size - line_w) / 2.0;
        double end_x = start_x + line_w;

        cairo_move_to(cr, start_x, btn_uy + 18); cairo_line_to(cr, end_x, btn_uy + 18); cairo_stroke(cr);
        cairo_move_to(cr, start_x, btn_uy + 35); cairo_line_to(cr, end_x, btn_uy + 35); cairo_stroke(cr);
        cairo_move_to(cr, start_x, btn_uy + 52); cairo_line_to(cr, end_x, btn_uy + 52); cairo_stroke(cr);
    }

    // 4. Модальне вікно меню
    if (menu_open) {
        double box_w = (rotation == 90 || rotation == 270) ? 680.0 : 580.0;
        double box_h = 480.0;
        double box_x = (user_w - box_w) / 2.0;
        double box_y = (user_h - box_h) / 2.0;

        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rectangle(cr, box_x, box_y, box_w, box_h);
        cairo_fill_preserve(cr);

        cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
        cairo_set_line_width(cr, 4.0);
        cairo_stroke(cr);

        draw_cairo_text(cr, "SETTINGS", box_x + 30, box_y + 36, 20, 1, 0);
        draw_cairo_button(cr, box_x + box_w - 75, box_y + 15, 45, 42, "X", 0);

        double btn_w = box_w - 60.0;
        draw_cairo_button(cr, box_x + 30, box_y + 70,  btn_w, 52, is_ready ? "Connected (Reconnect)" : "Connect", is_ready);
        
        char mode_str[64];
        sprintf(mode_str, "Mode: %s", fast_mode ? "Fast (A2)" : "Quality (GC16)");
        draw_cairo_button(cr, box_x + 30, box_y + 136, btn_w, 52, mode_str, fast_mode);

        draw_cairo_button(cr, box_x + 30, box_y + 202, btn_w, 52, get_contrast_mode_name(contrast_mode), (contrast_mode != CONTRAST_NORMAL));

        char rot_str[64];
        sprintf(rot_str, "Rotate: %s", (rotation == 90) ? "90° (Landscape)" : (rotation == 270) ? "270° (Landscape)" : (rotation == 0) ? "0° (Portrait)" : "180° (Portrait)");
        draw_cairo_button(cr, box_x + 30, box_y + 268, btn_w, 52, rot_str, 0);

        draw_cairo_button(cr, box_x + 30, box_y + 334, btn_w, 52, "Refresh Screen", 0);
        draw_cairo_button(cr, box_x + 30, box_y + 400, btn_w, 52, "Exit", 0);
    }

    cairo_restore(cr);
    cairo_destroy(cr);

    epdc_hardware_refresh(e->area.x, e->area.y, e->area.width, e->area.height, 0);

    partial_frame_counter++;
    if (partial_frame_counter >= AUTO_CLEAN_LIMIT) {
        hardware_refresh_full();
    }

    return FALSE;
}

// --- 7. Touch & Drag Input Handlers ---

gboolean on_button_press(GtkWidget* widget, GdkEventButton* event, gpointer data) {
    if (event->button != 1) return TRUE;

    int ux, uy;
    get_user_coords((int)event->x, (int)event->y, &ux, &uy);

    int win_w = (da && da->allocation.width > 100) ? da->allocation.width : fb_width;
    int win_h = (da && da->allocation.height > 100) ? da->allocation.height : fb_height;

    int user_w = (rotation == 90 || rotation == 270) ? win_h : win_w;
    int user_h = (rotation == 90 || rotation == 270) ? win_w : win_h;

    double box_w = (rotation == 90 || rotation == 270) ? 680.0 : 580.0;
    double box_h = 480.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;
    double btn_w = box_w - 60.0;

    if (menu_open) {
        // Кнопка [ X ] або клік повз вікно
        if ((ux >= box_x + box_w - 75 && ux <= box_x + box_w - 30 && uy >= box_y + 15 && uy <= box_y + 57) ||
            (ux < box_x || ux > box_x + box_w || uy < box_y || uy > box_y + box_h)) {
            menu_open = 0;
            show_and_reset_button_timer();
            if (da) gtk_widget_queue_draw(da);
            hardware_refresh_full();
            return TRUE;
        }

        // Кнопка 1: Connect
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 70 && uy <= box_y + 122) {
            cb_connect();
            menu_open = 0;
            show_and_reset_button_timer();
            if (da) gtk_widget_queue_draw(da);
            hardware_refresh_full();
            return TRUE;
        }

        // Кнопка 2: Mode
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 136 && uy <= box_y + 188) {
            fast_mode = !fast_mode;
            save_settings();
            if (da) gtk_widget_queue_draw(da);
            hardware_refresh_full();
            return TRUE;
        }

        // Кнопка 3: Перемикання з 10 фільтрів по колу
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 202 && uy <= box_y + 254) {
            contrast_mode = (contrast_mode + 1) % CONTRAST_MODE_COUNT;
            save_settings();
            if (da) gtk_widget_queue_draw(da);
            epdc_hardware_refresh(0, 0, fb_width, fb_height, 0);
            return TRUE;
        }

        // Кнопка 4: Rotate
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 268 && uy <= box_y + 320) {
            if (rotation == 90) rotation = 270;
            else if (rotation == 270) rotation = 0;
            else if (rotation == 0) rotation = 180;
            else rotation = 90;

            save_settings();
            if (da) gtk_widget_queue_draw(da);
            hardware_refresh_full();
            return TRUE;
        }

        // Кнопка 5: Refresh Screen
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 334 && uy <= box_y + 386) {
            menu_open = 0;
            show_and_reset_button_timer();
            if (da) gtk_widget_queue_draw(da);
            hardware_refresh_full();
            return TRUE;
        }

        // Кнопка 6: Exit
        if (ux >= box_x + 30 && ux <= box_x + 30 + btn_w && uy >= box_y + 400 && uy <= box_y + 452) {
            save_settings();
            gtk_main_quit();
            return TRUE;
        }

        return TRUE;
    }

    // Клік на кнопку [ ☰ ]
    if (button_visible && (ux >= btn_ux && ux <= btn_ux + btn_size && uy >= btn_uy && uy <= btn_uy + btn_size)) {
        is_dragging_btn = 1;
        has_dragged = 0;
        drag_start_touch_x = ux;
        drag_start_touch_y = uy;
        drag_orig_btn_x = btn_ux;
        drag_orig_btn_y = btn_uy;
        show_and_reset_button_timer();
        return TRUE;
    }

    show_and_reset_button_timer();
    return TRUE;
}

gboolean on_motion_notify(GtkWidget* widget, GdkEventMotion* event, gpointer data) {
    if (!is_dragging_btn || menu_open) return TRUE;

    int ux, uy;
    get_user_coords((int)event->x, (int)event->y, &ux, &uy);

    int dx = ux - drag_start_touch_x;
    int dy = uy - drag_start_touch_y;

    if (abs(dx) > 6 || abs(dy) > 6) {
        has_dragged = 1;
    }

    if (has_dragged) {
        int win_w = (da && da->allocation.width > 100) ? da->allocation.width : fb_width;
        int win_h = (da && da->allocation.height > 100) ? da->allocation.height : fb_height;

        int user_w = (rotation == 90 || rotation == 270) ? win_h : win_w;
        int user_h = (rotation == 90 || rotation == 270) ? win_w : win_h;

        btn_ux = drag_orig_btn_x + dx;
        btn_uy = drag_orig_btn_y + dy;

        btn_ux = std::max(10, std::min(btn_ux, user_w - btn_size - 10));
        btn_uy = std::max(10, std::min(btn_uy, user_h - btn_size - 10));

        if (da) gtk_widget_queue_draw(da);
        show_and_reset_button_timer();
    }

    return TRUE;
}

gboolean on_button_release(GtkWidget* widget, GdkEventButton* event, gpointer data) {
    if (event->button != 1) return TRUE;

    if (is_dragging_btn && !menu_open) {
        if (!has_dragged) {
            menu_open = 1;
            if (da) gtk_widget_queue_draw(da);
            epdc_hardware_refresh(0, 0, fb_width, fb_height, 0);
        } else {
            save_settings();
            if (da) gtk_widget_queue_draw(da);
            epdc_hardware_refresh(0, 0, fb_width, fb_height, 0);
        }
        is_dragging_btn = 0;
        has_dragged = 0;
        show_and_reset_button_timer();
        return TRUE;
    }

    return TRUE;
}

// --- 8. VNC Network Client ---

char* vnc_get_password(rfbClient* client) { return (vnc_pass[0] != '\0') ? strdup(vnc_pass) : NULL; }

gboolean vnc_tick(gpointer data) {
    if (!cl || !is_ready) {
        vnc_timer_id = 0;
        return FALSE;
    }

    int packets = 0;
    while (WaitForMessage(cl, 0) > 0) {
        if (!HandleRFBServerMessage(cl)) {
            TRACE("Server closed connection.");
            disconnect_vnc();
            return FALSE;
        }
        packets++;
        if (packets > 6) break;
    }

    if (packets > 0 && da) {
        gtk_widget_queue_draw(da);
    }

    return TRUE;
}

void cb_connect() {
    if (cl) {
        disconnect_vnc();
    }

    cl = rfbGetClient(8, 3, 4);
    cl->serverHost = g_strdup(vnc_host);
    cl->serverPort = vnc_port;
    cl->GetPassword = vnc_get_password;
    
    if (rfbInitClient(cl, NULL, NULL)) {
        is_ready = 1;

        if (render_buffer) free(render_buffer);
        render_buffer = (unsigned char*)malloc(cl->width * cl->height * 4);

        vnc_timer_id = g_timeout_add(16, vnc_tick, NULL);
        hardware_refresh_full();
    } else {
        // rfbInitClient() on failure already calls rfbClientCleanup() and
        // frees `cl` internally — calling disconnect_vnc() here would
        // double-free it and segfault. Just drop our reference.
        TRACE("Unable to connect to VNC server %s:%d", vnc_host, vnc_port);
        cl = NULL;
        is_ready = 0;
        if (da) gtk_widget_queue_draw(da);
    }
}

// --- 9. Main Entry ---

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);

    init_contrast_luts();
    init_config_path(argv[0]);
    load_settings();

    render_buffer = (unsigned char*)malloc(1448 * 1072 * 4);

    if (argc > 1) strncpy(vnc_host, argv[1], 255);
    if (argc > 2) vnc_port = atoi(argv[2]);
    if (argc > 3) strncpy(vnc_pass, argv[3], 255);

    setenv("DISPLAY", ":0", 0);
    gtk_init(&argc, &argv);

    init_epdc();

    main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(main_window), KINDLE_APP_TITLE);
    gtk_window_fullscreen(GTK_WINDOW(main_window));

    da = gtk_drawing_area_new();
    gtk_widget_set_can_focus(da, FALSE);
    gtk_widget_set_events(da, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    gtk_container_add(GTK_CONTAINER(main_window), da);

    g_signal_connect(da, "expose-event", G_CALLBACK(on_expose), NULL);
    g_signal_connect(da, "button-press-event", G_CALLBACK(on_button_press), NULL);
    g_signal_connect(da, "button-release-event", G_CALLBACK(on_button_release), NULL);
    g_signal_connect(da, "motion-notify-event", G_CALLBACK(on_motion_notify), NULL);

    gtk_widget_show_all(main_window);

    show_and_reset_button_timer();
    hardware_refresh_full();
    gtk_main();

    save_settings();

    if (cl) disconnect_vnc();
    if (render_buffer) free(render_buffer);
    if (fb_fd >= 0) close(fb_fd);
    return 0;
}
