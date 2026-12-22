// Drawing, as in Uniwake: Direct2D into a premultiplied 32-bit bitmap that is copied over the extended
// DWM frame, DirectWrite greyscale text. Coordinates are device pixels.

typedef struct { float r, g, b, a; } Col;
static Col hexc(unsigned v, float a) { Col c = { (v >> 16 & 255) / 255.f, (v >> 8 & 255) / 255.f, (v & 255) / 255.f, a }; return c; }
static Col gray(int v, float a) { Col c = { v / 255.f, v / 255.f, v / 255.f, a }; return c; }
static Col fade(Col c, float a) { c.a *= a; return c; }

enum { F_BODY, F_BODYB, F_SMALL, F_SMALLB, F_TITLE, F_ICON, F_ICONS, F_ICONL, F_LOGO, F_COUNT };
enum { T_CENTER = 1, T_RIGHT = 2, T_VC = 4, T_WRAP = 8, T_ELL = 16 };

static struct {
    ID2D1Factory* d2d;
    IDWriteFactory* dw;
    ID2D1DCRenderTarget* rt;
    ID2D1SolidColorBrush* br;
    IDWriteRenderingParams* par;
    IDWriteTextFormat* f[F_COUNT];
    IDWriteInlineObject* sign[F_COUNT];
    HDC dc; HBITMAP bmp; void* bits;
    int w, h;
    float s;                                         // device pixels per dip
} G = { .s = 1 };
static float d(double v) { return (float)(v * G.s); }

#define RT ((ID2D1RenderTarget*)G.rt)
#define RELEASE(p) do { if (p) { ((IUnknown*)(p))->lpVtbl->Release((IUnknown*)(p)); (p) = NULL; } } while (0)

typedef HRESULT (WINAPI *PFN_D2D1CreateFactory)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**);
typedef HRESULT (WINAPI *PFN_DWriteCreateFactory)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);

static BOOL gInit(void) {
    static const GUID IID_D2D = { 0x06152247, 0x6f50, 0x465a, { 0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07 } };
    static const GUID IID_DW  = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };
    HMODULE a = LoadLibraryExW(L"d2d1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), b = LoadLibraryExW(L"dwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!a || !b) return FALSE;
    PFN_D2D1CreateFactory d2 = (PFN_D2D1CreateFactory)(void*)GetProcAddress(a, "D2D1CreateFactory");
    PFN_DWriteCreateFactory dw = (PFN_DWriteCreateFactory)(void*)GetProcAddress(b, "DWriteCreateFactory");
    if (!d2 || !dw || FAILED(d2(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_D2D, NULL, (void**)&G.d2d))) return FALSE;
    if (FAILED(dw(DWRITE_FACTORY_TYPE_SHARED, &IID_DW, (IUnknown**)&G.dw))) return FALSE;
    G.dw->lpVtbl->CreateRenderingParams(G.dw, &G.par);
    return TRUE;
}
static const wchar_t* family(const wchar_t* want, const wchar_t* fallback) {
    IDWriteFontCollection* c = NULL;
    UINT32 i;
    BOOL f = FALSE;
    if (SUCCEEDED(G.dw->lpVtbl->GetSystemFontCollection(G.dw, &c, FALSE)) && c) { c->lpVtbl->FindFamilyName(c, want, &i, &f); RELEASE(c); }
    return f ? want : fallback;
}
static void gScale(float s) {
    static const struct { float px; int wt, icon; } F[F_COUNT] = { { 14, 400, 0 }, { 14, 600, 0 }, { 12, 400, 0 }, { 12, 600, 0 }, { 20, 600, 0 }, { 16, 400, 1 }, { 10, 400, 1 }, { 22, 400, 1 }, { 18, 400, 1 } };
    const wchar_t* tx = family(L"Segoe UI Variable Text", L"Segoe UI");
    const wchar_t* ic = family(L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    G.s = s;
    for (int i = 0; i < F_COUNT; i++) {
        RELEASE(G.sign[i]);
        RELEASE(G.f[i]);
        G.dw->lpVtbl->CreateTextFormat(G.dw, F[i].icon ? ic : tx, NULL, (DWRITE_FONT_WEIGHT)F[i].wt, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, F[i].px * s, L"en-us", &G.f[i]);
        if (G.f[i]) G.dw->lpVtbl->CreateEllipsisTrimmingSign(G.dw, G.f[i], &G.sign[i]);
    }
}
static void gResize(int w, int h) {
    w = max(w, 1); h = max(h, 1);
    if (G.dc && G.w == w && G.h == h) return;
    if (G.dc) { DeleteDC(G.dc); DeleteObject(G.bmp); }
    G.w = w; G.h = h;
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    G.dc = CreateCompatibleDC(NULL);
    G.bmp = CreateDIBSection(G.dc, &bi, DIB_RGB_COLORS, &G.bits, NULL, 0);
    SelectObject(G.dc, G.bmp);
}
static BOOL gBegin(Col bg) {
    if (!G.rt) {
        D2D1_RENDER_TARGET_PROPERTIES p = { 0 };
        p.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        p.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        p.dpiX = p.dpiY = 96;
        if (FAILED(G.d2d->lpVtbl->CreateDCRenderTarget(G.d2d, &p, &G.rt))) { G.rt = NULL; return FALSE; }
        D2D1_COLOR_F w = { 1, 1, 1, 1 };
        RT->lpVtbl->CreateSolidColorBrush(RT, &w, NULL, &G.br);
        RT->lpVtbl->SetTextAntialiasMode(RT, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        if (G.par) RT->lpVtbl->SetTextRenderingParams(RT, G.par);
    }
    RECT r = { 0, 0, G.w, G.h };
    if (FAILED(G.rt->lpVtbl->BindDC(G.rt, G.dc, &r))) return FALSE;
    RT->lpVtbl->BeginDraw(RT);
    D2D1_COLOR_F c = { bg.r, bg.g, bg.b, bg.a };
    RT->lpVtbl->Clear(RT, &c);
    return TRUE;
}
static void gEnd(HDC to) {
    if (FAILED(RT->lpVtbl->EndDraw(RT, NULL, NULL))) { RELEASE(G.br); RELEASE(G.rt); }
    GdiFlush();
    if (to) BitBlt(to, 0, 0, G.w, G.h, G.dc, 0, 0, SRCCOPY);
}
static ID2D1Brush* brush(Col c) {
    D2D1_COLOR_F k = { c.r, c.g, c.b, c.a };
    G.br->lpVtbl->SetColor(G.br, &k);
    return (ID2D1Brush*)G.br;
}
static void fillRect(float x, float y, float w, float h, Col c) {
    D2D1_RECT_F r = { x, y, x + w, y + h };
    RT->lpVtbl->FillRectangle(RT, &r, brush(c));
}
static void fillRound(float x, float y, float w, float h, float rad, Col c) {
    D2D1_ROUNDED_RECT r = { { x, y, x + w, y + h }, rad, rad };
    RT->lpVtbl->FillRoundedRectangle(RT, &r, brush(c));
}
static void strokeRound(float x, float y, float w, float h, float rad, float t, Col c) {
    D2D1_ROUNDED_RECT r = { { x + t / 2, y + t / 2, x + w - t / 2, y + h - t / 2 }, rad - t / 2, rad - t / 2 };
    RT->lpVtbl->DrawRoundedRectangle(RT, &r, brush(c), t, NULL);
}
static void circle(float cx, float cy, float r, Col c) {
    D2D1_ELLIPSE e = { { cx, cy }, r, r };
    RT->lpVtbl->FillEllipse(RT, &e, brush(c));
}
static void ring(float cx, float cy, float r, float t, Col c) {
    D2D1_ELLIPSE e = { { cx, cy }, r, r };
    RT->lpVtbl->DrawEllipse(RT, &e, brush(c), t, NULL);
}
static void line(float x0, float y0, float x1, float y1, float t, Col c) {
    D2D1_POINT_2F a = { x0, y0 }, b = { x1, y1 };
    RT->lpVtbl->DrawLine(RT, a, b, brush(c), t, NULL);
}
static void clipOn(float x, float y, float w, float h) {
    D2D1_RECT_F r = { x, y, x + w, y + h };
    RT->lpVtbl->PushAxisAlignedClip(RT, &r, D2D1_ANTIALIAS_MODE_ALIASED);
}
static void clipOff(void) { RT->lpVtbl->PopAxisAlignedClip(RT); }

static IDWriteTextLayout* layoutOf(const wchar_t* s, int f, float w, float h, int o) {
    IDWriteTextLayout* l = NULL;
    if (!G.f[f] || FAILED(G.dw->lpVtbl->CreateTextLayout(G.dw, s, (UINT32)wcslen(s), G.f[f], max(w, 0), max(h, 0), &l))) return NULL;
    l->lpVtbl->SetTextAlignment(l, o & T_CENTER ? DWRITE_TEXT_ALIGNMENT_CENTER : o & T_RIGHT ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    l->lpVtbl->SetParagraphAlignment(l, o & T_VC ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    l->lpVtbl->SetWordWrapping(l, o & T_WRAP ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (o & T_ELL) {
        DWRITE_TRIMMING t = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        l->lpVtbl->SetTrimming(l, &t, G.sign[f]);
    }
    return l;
}
static void text(const wchar_t* s, int f, float x, float y, float w, float h, Col c, int o) {
    if (!*s) return;
    IDWriteTextLayout* l = layoutOf(s, f, w, h, o);
    if (!l) return;
    D2D1_POINT_2F at = { roundf(x), roundf(y) };
    RT->lpVtbl->DrawTextLayout(RT, at, l, brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    RELEASE(l);
}
static float measure(const wchar_t* s, int f, float w, BOOL wrap, float* hOut) {
    DWRITE_TEXT_METRICS m = { 0 };
    IDWriteTextLayout* l = layoutOf(s, f, w, 100000, wrap ? T_WRAP : 0);
    if (l) { l->lpVtbl->GetMetrics(l, &m); RELEASE(l); }
    if (hOut) *hOut = ceilf(m.height);
    return ceilf(m.widthIncludingTrailingWhitespace);
}
static void glyph(int code, int f, float cx, float cy, Col c) {
    wchar_t s[2] = { (wchar_t)code, 0 };
    float b = d(48);
    text(s, f, cx - b / 2, cy - b / 2, b, b, c, T_CENTER | T_VC);
}
