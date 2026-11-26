/*
 * Rally Together status banner drawn into the game's image.
 * How it works: we replace the Present entry in the DXGI swapchain vtable (shared by all instances),
 * then every frame we draw the text with ID3D11DeviceContext1::ClearView on a list of rectangles:
 * no shader and no pipeline state to save. The text is rasterized once by GDI (accents included).
 */
#define INITGUID
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "plugin.h"

typedef HRESULT (STDMETHODCALLTYPE *Present_t)(IDXGISwapChain *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *Present1_t)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
static Present_t orig_present; static Present1_t orig_present1;

/* ---- text -> rectangles ---- */
typedef struct { D3D11_RECT *r; int n, cap; float col[4]; } rectset_t;
#define NSETS 4   /* 0 background, 1 normal text, 2 green (ON), 3 grey (OFF / inactive) */
static rectset_t sets[NSETS];
static unsigned built_version = ~0u; static UINT built_w, built_h;

static void push_rect(rectset_t *s, LONG l, LONG t, LONG r, LONG b) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 256; s->r = realloc(s->r, s->cap * sizeof *s->r); }
    s->r[s->n++] = (D3D11_RECT){ l, t, r, b };
}
/* Rasterizes a text segment with GDI into a DIB, then converts the lit pixels into rectangles
   (horizontal runs, merged vertically when they repeat from one row to the next). */
static int text_segment(HDC dc, uint32_t *bits, int bw, int bh, const wchar_t *txt, int x0, int y0, rectset_t *s) {
    memset(bits, 0, (size_t)bw * bh * 4);
    SIZE sz; GetTextExtentPoint32W(dc, txt, (int)wcslen(txt), &sz);
    TextOutW(dc, 0, 0, txt, (int)wcslen(txt)); GdiFlush();
    int w = sz.cx < bw ? sz.cx : bw, h = sz.cy < bh ? sz.cy : bh;
    typedef struct { int x0, x1, y0; } run_t;
    run_t *open = calloc(w + 1, sizeof *open), *cur = calloc(w + 1, sizeof *cur); int nopen = 0;
    for (int y = 0; y <= h; y++) {
        int ncur = 0;
        if (y < h) for (int x = 0; x < w; ) {
            if (!(bits[y * bw + x] & 0xffffff)) { x++; continue; }
            int a = x; while (x < w && (bits[y * bw + x] & 0xffffff)) x++;
            cur[ncur++] = (run_t){ a, x, y };
        }
        /* an open run that continues unchanged stays open, otherwise we emit its rectangle */
        for (int i = 0; i < nopen; i++) {
            int keep = 0;
            for (int j = 0; j < ncur; j++) if (cur[j].x0 == open[i].x0 && cur[j].x1 == open[i].x1) { cur[j].y0 = open[i].y0; keep = 1; break; }
            if (!keep) push_rect(s, x0 + open[i].x0, y0 + open[i].y0, x0 + open[i].x1, y0 + y);
        }
        memcpy(open, cur, ncur * sizeof *cur); nopen = ncur;
    }
    free(open); free(cur);
    return sz.cx;
}
static void build(UINT W, UINT H) {
    for (int i = 0; i < NSETS; i++) sets[i].n = 0;
    float c[NSETS][4] = { {0.03f,0.03f,0.04f,1}, {0.92f,0.92f,0.92f,1}, {0.30f,0.95f,0.35f,1}, {0.55f,0.55f,0.55f,1} };
    for (int i = 0; i < NSETS; i++) memcpy(sets[i].col, c[i], sizeof c[i]);
    int fh = (int)H / 42; if (fh < 14) fh = 14;
    HDC dc = CreateCompatibleDC(NULL);
    int bw = (int)W, bh = fh * 2;
    BITMAPINFO bi = {0}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = bw; bi.bmiHeader.biHeight = -bh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    uint32_t *bits; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    HFONT font = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, L"Arial");
    SelectObject(dc, bmp); SelectObject(dc, font); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255,255,255));
    struct { const wchar_t *t; int set; } seg[10]; int ns = 0;
    seg[ns++] = (typeof(seg[0])){ L"RALLY TOGETHER   F5 Mixed car classes: ", 1 };
    seg[ns++] = (typeof(seg[0])){ g_cars_on ? L"ON" : L"OFF", g_cars_on && g_allowed ? 2 : 3 };
    seg[ns++] = (typeof(seg[0])){ L"     F6 Rally → RX: ", 1 };
    seg[ns++] = (typeof(seg[0])){ g_rx_on ? L"ON" : L"OFF", g_rx_on && g_allowed ? 2 : 3 };
    seg[ns++] = (typeof(seg[0])){ L"     F8 Ghosts: ", 1 };
    seg[ns++] = (typeof(seg[0])){ g_ghosts_on ? L"ON" : L"OFF", g_ghosts_on && g_rx_on && g_allowed ? 2 : 3 };
    if (!g_allowed) seg[ns++] = (typeof(seg[0])){ L"     (only active in Custom / Time Trial)", 3 };
    /* total width, for centering */
    int total = 0; for (int i = 0; i < ns; i++) { SIZE s; GetTextExtentPoint32W(dc, seg[i].t, (int)wcslen(seg[i].t), &s); total += s.cx; }
    int pad = fh / 2, x = ((int)W - total) / 2, y = fh / 2 + pad;
    push_rect(&sets[0], x - pad, y - pad / 2, x + total + pad, y + fh + pad);
    for (int i = 0; i < ns; i++) x += text_segment(dc, bits, bw, bh, seg[i].t, x, y, &sets[seg[i].set]);
    DeleteObject(font); DeleteObject(bmp); DeleteDC(dc);
}

static DXGI_FORMAT rtv_format(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return f;
    }
}
/* Stage progress: a horizontal track at the top of the screen, one mark per car (yours in green, ahead of the others). */
static void draw_progress(ID3D11DeviceContext1 *ctx1, ID3D11RenderTargetView *rtv, UINT W, UINT H) {
    int n = g_prog_n; if (n > 16) n = 16;
    LONG x0 = (LONG)W * 3 / 10, x1 = (LONG)W * 7 / 10, y = (LONG)H * 3 / 100, th = (LONG)H / 270 + 1;
    LONG mw = (LONG)H / 220 + 2, mh = (LONG)H / 55, pad = (LONG)H / 200;
    D3D11_RECT bg = { x0 - pad, y - mh / 2 - pad, x1 + pad, y + mh / 2 + pad }, track = { x0, y - th / 2, x1, y + th / 2 + 1 };
    D3D11_RECT ends[2] = { { x0 - 1, y - mh / 2, x0 + 1, y + mh / 2 }, { x1 - 1, y - mh / 2, x1 + 1, y + mh / 2 } };
    D3D11_RECT others[16]; int no = 0, have_me = 0; D3D11_RECT me = {0};
    for (int i = 0; i < n; i++) {
        float p = g_prog[i]; if (p < 0) continue;
        LONG x = x0 + (LONG)(p * (float)(x1 - x0));
        if (i == 0) { me = (D3D11_RECT){ x - mw, y - mh / 2 - pad / 2, x + mw, y + mh / 2 + pad / 2 }; have_me = 1; }
        else others[no++] = (D3D11_RECT){ x - mw / 2, y - mh / 2, x + mw / 2 + 1, y + mh / 2 };
    }
    static const float cbg[4] = {0.03f,0.03f,0.04f,1}, ctr[4] = {0.45f,0.45f,0.45f,1}, coth[4] = {0.95f,0.95f,0.95f,1}, cme[4] = {0.30f,0.95f,0.35f,1};
    ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, cbg, &bg, 1);
    ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, ctr, &track, 1);
    ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, ctr, ends, 2);
    if (no) ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, coth, others, no);
    if (have_me) ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, cme, &me, 1);
}
static void draw(IDXGISwapChain *sc) {
    int banner = overlay_visible(), prog = g_prog_show;
    if (!banner && !prog) return;
    ID3D11Device *dev = NULL; ID3D11DeviceContext *ctx = NULL; ID3D11DeviceContext1 *ctx1 = NULL;
    ID3D11Texture2D *bb = NULL; ID3D11RenderTargetView *rtv = NULL;
    if (FAILED(IDXGISwapChain_GetDevice(sc, &IID_ID3D11Device, (void **)&dev))) return;
    ID3D11Device_GetImmediateContext(dev, &ctx);
    if (FAILED(ID3D11DeviceContext_QueryInterface(ctx, &IID_ID3D11DeviceContext1, (void **)&ctx1))) goto out;
    if (FAILED(IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&bb))) goto out;
    D3D11_TEXTURE2D_DESC td; ID3D11Texture2D_GetDesc(bb, &td);
    D3D11_RENDER_TARGET_VIEW_DESC rd = {0};
    rd.Format = rtv_format(td.Format);
    rd.ViewDimension = td.SampleDesc.Count > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
    if (FAILED(ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)bb, &rd, &rtv))) goto out;
    if (prog) draw_progress(ctx1, rtv, td.Width, td.Height);
    if (!banner) goto out;
    unsigned v = overlay_version();
    if (v != built_version || td.Width != built_w || td.Height != built_h) { build(td.Width, td.Height); built_version = v; built_w = td.Width; built_h = td.Height; }
    for (int i = 0; i < NSETS; i++)
        if (sets[i].n) ID3D11DeviceContext1_ClearView(ctx1, (ID3D11View *)rtv, sets[i].col, sets[i].r, sets[i].n);
out:
    if (rtv) ID3D11RenderTargetView_Release(rtv);
    if (bb) ID3D11Texture2D_Release(bb);
    if (ctx1) ID3D11DeviceContext1_Release(ctx1);
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (dev) ID3D11Device_Release(dev);
}
static HRESULT STDMETHODCALLTYPE hk_present(IDXGISwapChain *sc, UINT sync, UINT flags) {
    if (!(flags & DXGI_PRESENT_TEST)) draw(sc);
    return orig_present(sc, sync, flags);
}
static HRESULT STDMETHODCALLTYPE hk_present1(IDXGISwapChain1 *sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS *p) {
    if (!(flags & DXGI_PRESENT_TEST)) draw((IDXGISwapChain *)sc);
    return orig_present1(sc, sync, flags, p);
}
static void patch_slot(void **vt, int slot, void *fn, void **orig) {
    DWORD old;
    if (vt[slot] == fn) return;
    *orig = vt[slot];
    VirtualProtect(&vt[slot], sizeof(void *), PAGE_READWRITE, &old);
    vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void *), old, &old);
}

/* Creates a dummy swapchain on a hidden window to find the vtable of the DXGI implementation. */
int overlay_install(void) {
    HMODULE d3d = LoadLibraryA("d3d11.dll");
    if (!d3d) { rt_log("overlay: d3d11.dll not found"); return 0; }
    PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN create = (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(d3d, "D3D11CreateDeviceAndSwapChain");
    HWND wnd = CreateWindowExA(0, "STATIC", "rallytogether", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    DXGI_SWAP_CHAIN_DESC sd = {0};
    sd.BufferCount = 1; sd.BufferDesc.Width = 64; sd.BufferDesc.Height = 64; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = wnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE;
    IDXGISwapChain *sc = NULL; ID3D11Device *dev = NULL; ID3D11DeviceContext *ctx = NULL;
    HRESULT hr = create ? create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, NULL, &ctx) : E_FAIL;
    if (FAILED(hr)) { rt_log("overlay: could not create the test swapchain (%08lx)", (unsigned long)hr); DestroyWindow(wnd); return 0; }
    void **vt = *(void ***)sc;
    patch_slot(vt, 8, (void *)hk_present, (void **)&orig_present);
    IDXGISwapChain1 *sc1 = NULL;
    if (SUCCEEDED(IDXGISwapChain_QueryInterface(sc, &IID_IDXGISwapChain1, (void **)&sc1))) {
        void **vt1 = *(void ***)sc1;
        patch_slot(vt1, 22, (void *)hk_present1, (void **)&orig_present1);
        IDXGISwapChain1_Release(sc1);
    }
    rt_log("overlay: Present hooked (vtable %p)", vt);
    ID3D11DeviceContext_Release(ctx); ID3D11Device_Release(dev); IDXGISwapChain_Release(sc); DestroyWindow(wnd);
    return 1;
}
