/* PresetCerto: lê o PC, guarda a leitura em %TEMP%\PresetCerto\scan.json e abre o app em janela própria (WebView2).
   A página (app/index.html) e o WebView2Loader.dll vão embutidos no .exe como recursos.

   PresetCerto.exe                    abre o app
   PresetCerto.exe --scan arquivo     só lê o PC e grava o JSON (para importar na versão web) */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "WebView2.h"
#include "scan.h"
#include "resource.h"

#define APP_TITLE   L"PresetCerto"
#ifndef APP_ID
#define APP_ID      L"PresetCerto"                    /* pastas, janela e trava de cópia única; os testes usam outro */
#endif
#define APP_CLASS   APP_ID L"Window"
#define APP_ORIGIN  L"https://presetcerto.example/"   /* domínio reservado: nunca sai do PC, o próprio .exe responde */
#define WM_SCANNED  (WM_APP + 1)
#define WM_STATUS   (WM_APP + 2)                      /* lParam: texto alocado com malloc */

static HWND g_wnd, g_splash;
static ICoreWebView2Environment *g_env;
static ICoreWebView2Controller *g_ctl;
static ICoreWebView2 *g_web;
static wchar_t *g_scan;            /* JSON da leitura, em UTF-16 */
static int g_scanned, g_navigated, g_visible;
static int g_show;

/* ---------------- pastas e arquivos ---------------- */
static void temp_dir(wchar_t *out)                    /* %TEMP%\PresetCerto */
{
    wchar_t t[MAX_PATH];
    GetTempPathW(MAX_PATH, t);
    swprintf(out, MAX_PATH, L"%ls" APP_ID, t);
    CreateDirectoryW(out, NULL);
}

static void data_dir(wchar_t *out)                    /* %LOCALAPPDATA%\PresetCerto: escolhas salvas e o loader */
{
    wchar_t t[MAX_PATH] = L"";
    SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, t);
    swprintf(out, MAX_PATH, L"%ls\\" APP_ID, t);
    CreateDirectoryW(out, NULL);
}

static int write_file(const wchar_t *path, const void *data, DWORD n)
{
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD w = 0;
    BOOL ok = WriteFile(f, data, n, &w, NULL) && w == n;
    CloseHandle(f);
    return ok;
}

static char *read_all(const wchar_t *path)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(f, NULL), got = 0;
    char *b = n < 8u * 1024 * 1024 ? (char *)malloc((size_t)n + 1) : NULL;
    if (b && (!ReadFile(f, b, n, &got, NULL) || got != n)) { free(b); b = NULL; }
    CloseHandle(f);
    if (b) b[n] = 0;
    return b;
}

static const void *resource(int id, DWORD *n)
{
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    *n = r ? SizeofResource(NULL, r) : 0;
    return g ? LockResource(g) : NULL;
}

static wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

/* ---------------- tela de abertura ---------------- */
/* Janela sem borda com a imagem (transparência por pixel). O texto fica na faixa livre abaixo do nome. */
static struct { HDC dc; HBITMAP bmp; DWORD *px, *clean; int n; HFONT font; } g_sp;

static int splash_load(int n)
{
    DWORD len = 0;
    const void *png = resource(IDR_SPLASH, &len);
    IWICImagingFactory *f = NULL;
    IWICStream *st = NULL;
    IWICBitmapDecoder *de = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    IWICBitmapScaler *sc = NULL;
    BITMAPINFO bi;
    UINT bytes = (UINT)n * (UINT)n * 4;
    int ok = 0;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = n;
    bi.bmiHeader.biHeight = -n;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    g_sp.dc = CreateCompatibleDC(NULL);
    g_sp.bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&g_sp.px, NULL, 0);
    g_sp.clean = (DWORD *)malloc(bytes);
    if (png && g_sp.bmp && g_sp.clean &&
        SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(f, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(st, (BYTE *)png, len)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)st, NULL, WICDecodeMetadataCacheOnDemand, &de)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(de, 0, &fr)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) &&
        SUCCEEDED(IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)cv, (UINT)n, (UINT)n, WICBitmapInterpolationModeFant)))
        ok = SUCCEEDED(IWICBitmapScaler_CopyPixels(sc, NULL, (UINT)n * 4, bytes, (BYTE *)g_sp.clean));
    if (sc) IWICBitmapScaler_Release(sc);
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (de) IWICBitmapDecoder_Release(de);
    if (st) IWICStream_Release(st);
    if (f) IWICImagingFactory_Release(f);
    if (!ok) return 0;
    g_sp.n = n;
    SelectObject(g_sp.dc, g_sp.bmp);
    g_sp.font = CreateFontW(-n * 31 / 1000, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_NATURAL_QUALITY, 0, L"Segoe UI");
    return 1;
}

static void splash_text(const wchar_t *msg)
{
    if (!g_splash || !g_sp.n) return;
    int n = g_sp.n;
    RECT r = {n * 8 / 100, n * 893 / 1000, n * 92 / 100, n * 945 / 1000};
    memcpy(g_sp.px, g_sp.clean, (size_t)n * (size_t)n * 4);
    SelectObject(g_sp.dc, g_sp.font);
    SetBkMode(g_sp.dc, TRANSPARENT);
    SetTextColor(g_sp.dc, RGB(0xe6, 0xf7, 0xff));
    DrawTextW(g_sp.dc, msg, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    GdiFlush();
    for (int y = r.top; y < r.bottom; y++)                    /* o GDI zera a opacidade onde escreve; ali a imagem é opaca */
        for (int x = r.left; x < r.right; x++) g_sp.px[y * n + x] |= 0xFF000000u;
    POINT src = {0, 0};
    SIZE sz = {n, n};
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(g_splash, NULL, NULL, &sz, g_sp.dc, &src, 0, &bf, ULW_ALPHA);
}

static LRESULT CALLBACK splash_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCHITTEST) return HTCAPTION;                  /* arrastar pela imagem */
    if (m == WM_CLOSE) { DestroyWindow(g_wnd); return 0; }    /* Alt+F4 na abertura encerra o app */
    return DefWindowProcW(h, m, w, l);
}

static void splash_open(HINSTANCE inst, HICON icon)
{
    WNDCLASSW wc;
    RECT wa;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = splash_proc;
    wc.hInstance = inst;
    wc.hIcon = icon;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = APP_ID L"Splash";
    RegisterClassW(&wc);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int n = min(MulDiv(480, (int)GetDpiForSystem(), 96), (int)(wa.bottom - wa.top));
    if (!splash_load(n)) return;
    g_splash = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, wc.lpszClassName, APP_TITLE, WS_POPUP,
                               wa.left + (wa.right - wa.left - n) / 2, wa.top + (wa.bottom - wa.top - n) / 2, n, n, NULL, NULL, inst, NULL);
    if (!g_splash) return;
    splash_text(L"Iniciando…");
    ShowWindow(g_splash, SW_SHOWNORMAL);
    SetForegroundWindow(g_splash);
}

/* Fecha a abertura e devolve a memória da imagem. */
static void splash_close(void)
{
    if (g_splash) DestroyWindow(g_splash);
    g_splash = NULL;
    if (g_sp.dc) DeleteDC(g_sp.dc);
    if (g_sp.bmp) DeleteObject(g_sp.bmp);
    if (g_sp.font) DeleteObject(g_sp.font);
    free(g_sp.clean);
    memset(&g_sp, 0, sizeof g_sp);
}

/* ---------------- leitura do PC ---------------- */
/* Chamado pela thread de leitura: quem desenha é a thread da janela. */
static void on_progress(const char *msg)
{
    wchar_t *w = to_wide(msg);
    if (w && !PostMessageW(g_wnd, WM_STATUS, 0, (LPARAM)w)) free(w);
}

static DWORD WINAPI scan_thread(LPVOID arg)
{
    (void)arg;
    wchar_t dir[MAX_PATH], file[MAX_PATH + 32], part[MAX_PATH + 32];
    temp_dir(dir);
    swprintf(file, MAX_PATH + 32, L"%ls\\scan.json", dir);
    swprintf(part, MAX_PATH + 32, L"%ls\\scan.json.tmp", dir);
    const char *json = scan_run(on_progress);
    if (json) {
        /* grava à parte e troca no fim: o cache nunca fica pela metade */
        if (write_file(part, json, (DWORD)strlen(json))) MoveFileExW(part, file, MOVEFILE_REPLACE_EXISTING);
        g_scan = to_wide(json);
    } else {
        char *old = read_all(file);                   /* leitura falhou: usa a última que deu certo */
        if (old) { g_scan = to_wide(old); free(old); }
    }
    PostMessageW(g_wnd, WM_SCANNED, 0, 0);
    return 0;
}

/* ---------------- COM: respostas do WebView2 ---------------- */
/* Todos os objetos abaixo são estáticos (vivem até o fim do programa), por isso AddRef/Release não contam nada. */
typedef struct { const void *vtbl; const IID *iid; } Handler;

static HRESULT STDMETHODCALLTYPE h_qi(void *self, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, ((Handler *)self)->iid)) { *out = self; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE h_ref(void *self) { (void)self; return 1; }

#define HANDLER(name, a1, a2, ...)                                                        \
    static HRESULT STDMETHODCALLTYPE name##_invoke(void *self, a1 x, a2 y);               \
    static const struct {                                                                 \
        HRESULT (STDMETHODCALLTYPE *qi)(void *, REFIID, void **);                         \
        ULONG (STDMETHODCALLTYPE *add)(void *);                                           \
        ULONG (STDMETHODCALLTYPE *rel)(void *);                                           \
        HRESULT (STDMETHODCALLTYPE *invoke)(void *, a1, a2);                              \
    } name##_vtbl = {h_qi, h_ref, h_ref, name##_invoke};                                  \
    static const IID name##_iid = __VA_ARGS__;                                            \
    static Handler name = {&name##_vtbl, &name##_iid};

HANDLER(on_env, HRESULT, ICoreWebView2Environment *, {0x4e8a3389, 0xc9d8, 0x4bd2, {0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d}})
HANDLER(on_ctl, HRESULT, ICoreWebView2Controller *, {0x6c4819f3, 0xc9b7, 0x4260, {0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c}})
HANDLER(on_script, HRESULT, LPCWSTR, {0xb99369f3, 0x9b11, 0x47b5, {0xbc, 0x6f, 0x8e, 0x78, 0x95, 0xfc, 0xea, 0x17}})
HANDLER(on_request, ICoreWebView2 *, ICoreWebView2WebResourceRequestedEventArgs *, {0xab00b74c, 0x15f1, 0x4646, {0x80, 0xe8, 0xe7, 0x63, 0x41, 0xd2, 0x5d, 0x71}})
HANDLER(on_nav, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *, {0x9adbe429, 0xf36d, 0x432b, {0x9d, 0xdc, 0xf8, 0x88, 0x1f, 0xbd, 0x76, 0xe3}})
HANDLER(on_done, ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *, {0xd33a35bf, 0x1c49, 0x4f98, {0x93, 0xab, 0x00, 0x6e, 0x05, 0x33, 0xfe, 0x1c}})
HANDLER(on_popup, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *, {0xd4c185fe, 0xc81c, 0x4989, {0x97, 0xaf, 0x2d, 0x3f, 0xa7, 0xab, 0x56, 0x51}})
HANDLER(on_crash, ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *, {0x79e0aea4, 0x990b, 0x42d9, {0xaa, 0x1d, 0x0f, 0xcc, 0x2e, 0x5b, 0xc7, 0xf1}})

static void fail(const wchar_t *why)
{
    wchar_t m[512];
    splash_close();
    swprintf(m, 512, L"Não consegui abrir a janela do PresetCerto.\n\n%ls\n\nO app usa o Microsoft Edge WebView2, que já vem no Windows 11 e no Windows 10 atualizado. "
                     L"Abrir a página oficial da Microsoft para instalar?", why);
    if (MessageBoxW(g_wnd, m, APP_TITLE, MB_YESNO | MB_ICONWARNING) == IDYES)
        ShellExecuteW(NULL, L"open", L"https://developer.microsoft.com/microsoft-edge/webview2/", NULL, NULL, SW_SHOWNORMAL);
    DestroyWindow(g_wnd);
}

static void fit(void)
{
    RECT r;
    if (!g_ctl) return;
    GetClientRect(g_wnd, &r);
    ICoreWebView2Controller_put_Bounds(g_ctl, r);
}

/* Só navega quando a leitura E o WebView2 estiverem prontos; a leitura entra na página antes de qualquer script dela. */
static void open_page(void)
{
    if (!g_scanned || !g_web || g_navigated) return;
    g_navigated = 1;
    const wchar_t *scan = g_scan ? g_scan : L"null";        /* null = é o app, mas a leitura falhou */
    {
        size_t n = wcslen(scan) + 64;
        wchar_t *js = (wchar_t *)malloc(n * sizeof *js);
        if (js) {
            wcscpy(js, L"window.__PRESETCERTO_SCAN__=");
            wcscat(js, scan);
            wcscat(js, L";");
            HRESULT hr = ICoreWebView2_AddScriptToExecuteOnDocumentCreated(g_web, js, (void *)&on_script);
            free(js);
            if (SUCCEEDED(hr)) return;                /* on_script navega */
        }
    }
    ICoreWebView2_Navigate(g_web, APP_ORIGIN);
}

static HRESULT STDMETHODCALLTYPE on_script_invoke(void *self, HRESULT hr, LPCWSTR id)
{
    (void)self; (void)hr; (void)id;
    return ICoreWebView2_Navigate(g_web, APP_ORIGIN);
}

static HRESULT STDMETHODCALLTYPE on_env_invoke(void *self, HRESULT hr, ICoreWebView2Environment *env)
{
    (void)self;
    if (FAILED(hr) || !env) { fail(L"O WebView2 não iniciou."); return S_OK; }
    g_env = env;
    ICoreWebView2Environment_AddRef(env);
    hr = ICoreWebView2Environment_CreateCoreWebView2Controller(env, g_wnd, (void *)&on_ctl);
    if (FAILED(hr)) fail(L"O WebView2 não aceitou criar a janela.");
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_ctl_invoke(void *self, HRESULT hr, ICoreWebView2Controller *ctl)
{
    (void)self;
    if (hr == E_ABORT) return S_OK;                   /* a janela foi fechada antes de terminar */
    if (FAILED(hr) || !ctl) { fail(L"O WebView2 não criou a janela."); return S_OK; }
    g_ctl = ctl;
    ICoreWebView2Controller_AddRef(ctl);
    if (FAILED(ICoreWebView2Controller_get_CoreWebView2(ctl, &g_web))) { fail(L"O WebView2 não respondeu."); return S_OK; }
    ICoreWebView2Controller_put_IsVisible(ctl, FALSE);        /* mostra só com a página pronta */
    ICoreWebView2Settings *st = NULL;
    if (SUCCEEDED(ICoreWebView2_get_Settings(g_web, &st)) && st) {
        ICoreWebView2Settings_put_AreDevToolsEnabled(st, FALSE);
        ICoreWebView2Settings_put_IsStatusBarEnabled(st, FALSE);
        ICoreWebView2Settings_put_AreHostObjectsAllowed(st, FALSE);
        ICoreWebView2Settings_put_IsWebMessageEnabled(st, FALSE);
        ICoreWebView2Settings_Release(st);
    }
    EventRegistrationToken tk;
    ICoreWebView2_AddWebResourceRequestedFilter(g_web, APP_ORIGIN L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    ICoreWebView2_add_WebResourceRequested(g_web, (void *)&on_request, &tk);
    ICoreWebView2_add_NavigationStarting(g_web, (void *)&on_nav, &tk);
    ICoreWebView2_add_NavigationCompleted(g_web, (void *)&on_done, &tk);
    ICoreWebView2_add_NewWindowRequested(g_web, (void *)&on_popup, &tk);
    ICoreWebView2_add_ProcessFailed(g_web, (void *)&on_crash, &tk);
    fit();
    open_page();
    return S_OK;
}

/* Entrega a página embutida no .exe; qualquer outro endereço do domínio interno é 404. */
static HRESULT STDMETHODCALLTYPE on_request_invoke(void *self, ICoreWebView2 *web, ICoreWebView2WebResourceRequestedEventArgs *args)
{
    (void)self; (void)web;
    ICoreWebView2WebResourceRequest *rq = NULL;
    LPWSTR uri = NULL;
    int home = 0;
    if (SUCCEEDED(ICoreWebView2WebResourceRequestedEventArgs_get_Request(args, &rq)) && rq) {
        if (SUCCEEDED(ICoreWebView2WebResourceRequest_get_Uri(rq, &uri)) && uri) { home = !wcscmp(uri, APP_ORIGIN); CoTaskMemFree(uri); }
        ICoreWebView2WebResourceRequest_Release(rq);
    }
    DWORD n = 0;
    const void *html = home ? resource(IDR_PAGE, &n) : NULL;
    IStream *s = html ? SHCreateMemStream((const BYTE *)html, n) : NULL;
    ICoreWebView2WebResourceResponse *rs = NULL;
    HRESULT hr = ICoreWebView2Environment_CreateWebResourceResponse(g_env, s, s ? 200 : 404, s ? L"OK" : L"Not Found",
        L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
        L"Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline' https://fonts.googleapis.com; "
        L"font-src https://fonts.gstatic.com; img-src data: https://shared.akamai.steamstatic.com https://cdn2.unrealengine.com https://cmsassets.rgpub.io; base-uri 'none'; form-action 'none'", &rs);
    if (SUCCEEDED(hr) && rs) {
        ICoreWebView2WebResourceRequestedEventArgs_put_Response(args, rs);
        ICoreWebView2WebResourceResponse_Release(rs);
    }
    if (s) IStream_Release(s);
    return S_OK;
}

/* A janela só mostra o próprio app: nenhum outro endereço abre aqui (nem recebe a leitura do PC). */
static HRESULT STDMETHODCALLTYPE on_nav_invoke(void *self, ICoreWebView2 *web, ICoreWebView2NavigationStartingEventArgs *args)
{
    (void)self; (void)web;
    LPWSTR uri = NULL;
    if (SUCCEEDED(ICoreWebView2NavigationStartingEventArgs_get_Uri(args, &uri)) && uri) {
        if (wcsncmp(uri, APP_ORIGIN, wcslen(APP_ORIGIN))) ICoreWebView2NavigationStartingEventArgs_put_Cancel(args, TRUE);
        CoTaskMemFree(uri);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_popup_invoke(void *self, ICoreWebView2 *web, ICoreWebView2NewWindowRequestedEventArgs *args)
{
    (void)self; (void)web;
    return ICoreWebView2NewWindowRequestedEventArgs_put_Handled(args, TRUE);
}

static HRESULT STDMETHODCALLTYPE on_done_invoke(void *self, ICoreWebView2 *web, ICoreWebView2NavigationCompletedEventArgs *args)
{
    (void)self; (void)web; (void)args;
    if (!g_visible) {
        g_visible = 1;
        ShowWindow(g_wnd, g_show);
        fit();
        ICoreWebView2Controller_put_IsVisible(g_ctl, !IsIconic(g_wnd));
        ICoreWebView2Controller_MoveFocus(g_ctl, COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        splash_close();
        SetForegroundWindow(g_wnd);
    }
    return S_OK;
}

/* O WebView2 roda em outros processos: se a página cair, recarrega; se ele inteiro cair, avisa e fecha. Os demais ele mesmo reinicia. */
static HRESULT STDMETHODCALLTYPE on_crash_invoke(void *self, ICoreWebView2 *web, ICoreWebView2ProcessFailedEventArgs *args)
{
    (void)self;
    COREWEBVIEW2_PROCESS_FAILED_KIND kind;
    if (FAILED(ICoreWebView2ProcessFailedEventArgs_get_ProcessFailedKind(args, &kind))) return S_OK;
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) ICoreWebView2_Reload(web);
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
        splash_close();
        MessageBoxW(g_wnd, L"O WebView2, que mostra a tela do app, parou de funcionar. Abra o PresetCerto de novo.", APP_TITLE, MB_OK | MB_ICONWARNING);
        DestroyWindow(g_wnd);
    }
    return S_OK;
}

typedef HRESULT (STDAPICALLTYPE *CreateEnv)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);

static void start_webview(void)
{
    wchar_t dir[MAX_PATH], dll[MAX_PATH + 32], prof[MAX_PATH + 32];
    data_dir(dir);
    swprintf(dll, MAX_PATH + 32, L"%ls\\WebView2Loader.dll", dir);
    swprintf(prof, MAX_PATH + 32, L"%ls\\WebView2", dir);
    DWORD n = 0;
    const void *d = resource(IDR_LOADER, &n);
    if (d) write_file(dll, d, n);
    HMODULE m = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    CreateEnv create = m ? (CreateEnv)(void *)GetProcAddress(m, "CreateCoreWebView2EnvironmentWithOptions") : NULL;
    if (!create) { fail(L"Não consegui preparar o WebView2."); return; }
    SetEnvironmentVariableW(L"WEBVIEW2_DEFAULT_BACKGROUND_COLOR", L"0xFF0E1217");       /* sem clarão branco ao abrir */
    if (FAILED(create(NULL, prof, NULL, (void *)&on_env))) fail(L"O WebView2 não foi encontrado neste PC.");
}

/* ---------------- janela ---------------- */
static LRESULT CALLBACK wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_STATUS:
        splash_text((const wchar_t *)l);
        free((void *)l);
        return 0;
    case WM_SCANNED:
        g_scanned = 1;
        open_page();
        return 0;
    case WM_SIZE:
        if (g_ctl && g_visible) ICoreWebView2Controller_put_IsVisible(g_ctl, w != SIZE_MINIMIZED);      /* minimizado não desenha nada */
        if (w != SIZE_MINIMIZED) fit();
        return 0;
    case WM_MOVE:
        if (g_ctl) ICoreWebView2Controller_NotifyParentWindowPositionChanged(g_ctl);
        return 0;
    case WM_SETFOCUS:
        if (g_ctl && g_visible) ICoreWebView2Controller_MoveFocus(g_ctl, COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 420;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 480;
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)l;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DESTROY:
        if (g_ctl) ICoreWebView2Controller_Close(g_ctl);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* Sai com 0 = leitura completa; 3 = gravou, mas faltou processador ou placa; 1 = não gravou. */
static int only_scan(const wchar_t *path)
{
    int completo = scan_run(NULL) != NULL;
    const char *json = scan_partial();
    if (!json || !write_file(path, json, (DWORD)strlen(json))) return 1;
    return completo ? 0 : 3;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR line, int show)
{
    (void)prev; (void)line;
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc == 3 && !wcscmp(argv[1], L"--scan")) return only_scan(argv[2]);

    CreateMutexW(NULL, FALSE, L"Local\\" APP_ID L"App");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {     /* já aberto: traz a janela para a frente */
        HWND o = FindWindowW(APP_CLASS, NULL);
        if (o) { if (IsIconic(o)) ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); }
        return 0;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hbrBackground = CreateSolidBrush(RGB(0x0e, 0x12, 0x17));
    wc.lpszClassName = APP_CLASS;
    RegisterClassExW(&wc);

    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    UINT dpi = GetDpiForSystem();
    int W = min(MulDiv(1280, (int)dpi, 96), (int)(wa.right - wa.left)), H = min(MulDiv(900, (int)dpi, 96), (int)(wa.bottom - wa.top));
    g_wnd = CreateWindowExW(0, APP_CLASS, APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H, NULL, NULL, inst, NULL);
    if (!g_wnd) return 1;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    g_show = show;                                    /* a janela principal só aparece com a página pronta */
    splash_open(inst, wc.hIcon);

    HANDLE t = CreateThread(NULL, 0, scan_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else PostMessageW(g_wnd, WM_SCANNED, 0, 0);
    start_webview();

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
