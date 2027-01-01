#include "win_browser.h"
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <winhttp.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#define ID_OMNIBOX 1001
#define ID_FINDBOX 1002
#define MAX_TABS 32
#define MAX_BOOKMARKS 32
#define MAX_BLOCKS 512
#define MAX_DRAWER_ITEMS 128
#define MAX_HITBOXES 640
#define EV_QUEUE_CAP 64

typedef struct ICoreWebView2 ICoreWebView2;
typedef struct ICoreWebView2Controller ICoreWebView2Controller;
typedef struct ICoreWebView2Environment ICoreWebView2Environment;

typedef HRESULT (STDAPICALLTYPE *PFN_CreateWebViewEnvironmentWithOptionsInternal)(
    BOOL checkRunningInstance,
    int32_t runtimeType,
    LPCWSTR userDataFolder,
    void* environmentOptions,
    void* environmentCreatedHandler
);

typedef struct { void** lpVtbl; } ComObj;
#define COM_VT(obj) (((ComObj*)(obj))->lpVtbl)

typedef HRESULT (STDMETHODCALLTYPE *PFN_EnvCreateController)(void* This, HWND parentWindow, void* handler);
typedef HRESULT (STDMETHODCALLTYPE *PFN_EnvCreateResponse)(void* This, void* stream, int statusCode, LPCWSTR reason, LPCWSTR headers, void** resp);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CtrlPutVisible)(void* This, BOOL isVisible);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CtrlPutBounds)(void* This, RECT bounds);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CtrlPutZoom)(void* This, double zoom);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CtrlClose)(void* This);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CtrlGetCore)(void* This, ICoreWebView2** webview);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVNavigate)(void* This, LPCWSTR uri);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVExecScript)(void* This, LPCWSTR js, void* handler);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVReload)(void* This);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVGetBool)(void* This, BOOL* val);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVGoBack)(void* This);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVGoForward)(void* This);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVGetSource)(void* This, LPWSTR* uri);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVGetTitle)(void* This, LPWSTR* title);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVOpenDevTools)(void* This);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVAddEvent)(void* This, void* handler, int64_t* token);
typedef HRESULT (STDMETHODCALLTYPE *PFN_WVAddResFilter)(void* This, LPCWSTR uri, int32_t ctx);
typedef HRESULT (STDMETHODCALLTYPE *PFN_ReqArgsGetReq)(void* This, void** req);
typedef HRESULT (STDMETHODCALLTYPE *PFN_ReqArgsPutResp)(void* This, void* resp);
typedef HRESULT (STDMETHODCALLTYPE *PFN_ReqGetUri)(void* This, LPWSTR* uri);

typedef struct {
    uint64_t tab_id;
    int32_t active;
    int32_t is_private;
    char title[128];
} GuiTab;

typedef struct {
    uint64_t tab_id;
    ICoreWebView2Controller* ctrl;
    ICoreWebView2* core;
    char last_url[1024];
    char pending_url[1024];
    double zoom;
    int32_t creating;
    int32_t ready;
} TabWebView;

typedef struct {
    char title[64];
    char url[512];
} GuiBookmark;

typedef struct {
    int32_t kind;
    char text[1024];
    char href[512];
} GuiBlock;

typedef struct {
    int32_t active;
    char title[128];
    char sub[256];
    char action_id[128];
} GuiDrawerItem;

typedef struct {
    RECT rc;
    int32_t ev_type;
    int32_t ev_idx;
    char payload[512];
} Hitbox;

typedef struct {
    int32_t type;
    int32_t idx;
    char text[1024];
} QueuedEvent;

typedef struct {
    HWND hwnd;
    HWND omnibox;
    HWND findbox;
    WNDPROC orig_omnibox_proc;
    WNDPROC orig_findbox_proc;
    HFONT font_ui;
    HFONT font_sm;
    HFONT font_bold;
    HFONT font_h1;
    HFONT font_h2;
    HFONT font_h3;
    HFONT font_mono;
    HBRUSH brush_omnibox_bg;

    HMODULE wv_dll;
    ICoreWebView2Environment* wv_env;
    int32_t wv_env_ready;
    TabWebView tab_views[MAX_TABS];

    int32_t is_dark;
    int32_t is_private;
    int32_t can_back;
    int32_t can_forward;
    int32_t is_bookmarked;
    uint64_t blocked_total;
    uint64_t addons_active;
    int32_t drawer_kind;
    uint64_t active_tab_id;
    int32_t find_open;
    char url[1024];
    char title[256];
    char status[256];
    char hover_url[512];

    GuiTab tabs[MAX_TABS];
    int32_t tab_count;

    GuiBookmark bookmarks[MAX_BOOKMARKS];
    int32_t bookmark_count;

    GuiBlock blocks[MAX_BLOCKS];
    int32_t block_count;

    GuiDrawerItem drawer_items[MAX_DRAWER_ITEMS];
    int32_t drawer_count;

    Hitbox hitboxes[MAX_HITBOXES];
    int32_t hitbox_count;

    int32_t scroll_y;
    int32_t content_height;
    int32_t quit_requested;
    POINT mouse_pt;

    QueuedEvent ev_q[EV_QUEUE_CAP];
    int32_t ev_head;
    int32_t ev_tail;
} WinBrowserState;

static WinBrowserState* g_active_state = NULL;

static void wv_log(const char* fmt, ...) {
    FILE* f = fopen("C:\\Users\\waiba\\Downloads\\blood-browser\\webview_debug.log", "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    fprintf(f, "\n");
    va_end(ap);
    fclose(f);
}

static void copy_cstr(char* dst, size_t cap, const char* src, size_t len) {
    if (cap == 0) return;
    if (!src || len == 0) { dst[0] = '\0'; return; }
    size_t n = len < (cap - 1) ? len : (cap - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void queue_event(WinBrowserState* st, int32_t type, int32_t idx, const char* text) {
    if (!st) return;
    int next = (st->ev_tail + 1) % EV_QUEUE_CAP;
    if (next == st->ev_head) return;
    st->ev_q[st->ev_tail].type = type;
    st->ev_q[st->ev_tail].idx = idx;
    if (text) snprintf(st->ev_q[st->ev_tail].text, sizeof(st->ev_q[st->ev_tail].text), "%s", text);
    else st->ev_q[st->ev_tail].text[0] = '\0';
    st->ev_tail = next;
}

static TabWebView* find_or_alloc_tv(WinBrowserState* st, uint64_t tab_id) {
    int free_slot = -1;
    for (int i = 0; i < MAX_TABS; i++) {
        if (st->tab_views[i].tab_id == tab_id) return &st->tab_views[i];
        if (st->tab_views[i].tab_id == 0 && free_slot < 0) free_slot = i;
    }
    if (free_slot >= 0) {
        memset(&st->tab_views[free_slot], 0, sizeof(TabWebView));
        st->tab_views[free_slot].tab_id = tab_id;
        st->tab_views[free_slot].zoom = 1.0;
        return &st->tab_views[free_slot];
    }
    return NULL;
}

static TabWebView* find_tv(WinBrowserState* st, uint64_t tab_id) {
    for (int i = 0; i < MAX_TABS; i++) {
        if (st->tab_views[i].tab_id == tab_id) return &st->tab_views[i];
    }
    return NULL;
}

static int str_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return 1;
    }
    return 0;
}

static int is_ad_or_tracker_uri(const char* uri) {
    static const char* patterns[] = {
        "doubleclick.net", "googlesyndication.com", "googleadservices.com",
        "static.doubleclick.net", "tpc.googlesyndication.com", "partner.googleadservices.com",
        "google-analytics.com", "googletagmanager.com", "connect.facebook.net",
        "pixel.facebook.com", "adnxs.com", "criteo.com", "criteo.net",
        "outbrain.com", "taboola.com", "amazon-adsystem.com", "pubmatic.com",
        "rubiconproject.com", "openx.net", "moatads.com", "hotjar.com",
        "mixpanel.com", "segment.io", "amplitude.com", "clarity.ms",
        "scorecardresearch.com", "quantserve.com", "ads.twitter.com",
        "ads.tiktok.com", "analytics.tiktok.com", "ads.reddit.com",
        "ads.linkedin.com", "popads.net", "popcash.net", "propellerads.com",
        "coinhive.com", "cryptoloot.pro", "2mdn.net", "admob.com",
        "applovin.com", "branch.io", "appsflyer.com", "adjust.com",
        "/pagead/", "/ads/", "/adserver", "analytics.js", "gtag/js",
        "/api/stats/ads", "/api/stats/qoe", "/get_midroll_info", "/ptracking",
        "/youtubei/v1/log_event", "jnn-pa.googleapis.com"
    };
    int count = (int)(sizeof(patterns) / sizeof(patterns[0]));
    for (int i = 0; i < count; i++) {
        if (str_contains_ci(uri, patterns[i])) return 1;
    }
    return 0;
}

// ============================================================================
// COM Handlers for Per-Tab WebView2
// ============================================================================
typedef struct {
    void** lpVtbl;
    ULONG ref_count;
    WinBrowserState* st;
    uint64_t tab_id;
} TabComHandler;

static HRESULT STDMETHODCALLTYPE com_qi(void* This, REFIID riid, void** ppv) {
    (void)riid;
    *ppv = This;
    ((TabComHandler*)This)->ref_count++;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE com_addref(void* This) {
    return ++((TabComHandler*)This)->ref_count;
}
static ULONG STDMETHODCALLTYPE com_release(void* This) {
    TabComHandler* h = (TabComHandler*)This;
    if (--h->ref_count == 0) { free(h); return 0; }
    return h->ref_count;
}

static void update_all_webview_bounds(WinBrowserState* st) {
    if (!st || !st->hwnd) return;
    RECT client;
    GetClientRect(st->hwnd, &client);
    int W = client.right - client.left;
    int H = client.bottom - client.top;
    int vp_top = 116;
    int vp_bottom = H - 24;
    int drawer_w = (st->drawer_kind != 0 && W > 720) ? 330 : 0;
    int vp_w = W - drawer_w;
    int is_web = (strncmp(st->url, "http://", 7) == 0 || strncmp(st->url, "https://", 8) == 0);

    for (int i = 0; i < MAX_TABS; i++) {
        TabWebView* tv = &st->tab_views[i];
        if (tv->tab_id == 0 || !tv->ctrl) continue;
        if (tv->tab_id == st->active_tab_id && is_web && vp_w > 0 && vp_bottom > vp_top) {
            RECT r = {0, vp_top, vp_w, vp_bottom};
            ((PFN_CtrlPutBounds)COM_VT(tv->ctrl)[6])(tv->ctrl, r);
            ((PFN_CtrlPutVisible)COM_VT(tv->ctrl)[4])(tv->ctrl, TRUE);
        } else {
            ((PFN_CtrlPutVisible)COM_VT(tv->ctrl)[4])(tv->ctrl, FALSE);
        }
    }
    if (st->findbox) {
        if (st->find_open) {
            MoveWindow(st->findbox, vp_w - 270, vp_top + 10, 240, 24, TRUE);
            ShowWindow(st->findbox, SW_SHOW);
        } else {
            ShowWindow(st->findbox, SW_HIDE);
        }
    }
}

static HRESULT STDMETHODCALLTYPE on_web_resource_requested(void* This, void* sender, void* args) {
    (void)sender;
    TabComHandler* h = (TabComHandler*)This;
    WinBrowserState* st = h->st;
    if (!st || !st->wv_env || !args) return S_OK;

    void* req = NULL;
    if (SUCCEEDED(((PFN_ReqArgsGetReq)COM_VT(args)[3])(args, &req)) && req) {
        LPWSTR wuri = NULL;
        if (SUCCEEDED(((PFN_ReqGetUri)COM_VT(req)[3])(req, &wuri)) && wuri) {
            char uri[1024];
            WideCharToMultiByte(CP_UTF8, 0, wuri, -1, uri, sizeof(uri), NULL, NULL);
            CoTaskMemFree(wuri);
            if (is_ad_or_tracker_uri(uri)) {
                void* resp = NULL;
                if (SUCCEEDED(((PFN_EnvCreateResponse)COM_VT(st->wv_env)[4])(st->wv_env, NULL, 403, L"Blocked by Blood Shield", L"", &resp)) && resp) {
                    ((PFN_ReqArgsPutResp)COM_VT(args)[5])(args, resp);
                    ((ULONG(STDMETHODCALLTYPE*)(void*))COM_VT(resp)[2])(resp);
                }
                queue_event(st, BB_EV_SUBRESOURCE_BLOCKED, 0, uri);
            }
        }
        ((ULONG(STDMETHODCALLTYPE*)(void*))COM_VT(req)[2])(req);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_nav_completed(void* This, void* sender, void* args) {
    (void)sender; (void)args;
    TabComHandler* h = (TabComHandler*)This;
    WinBrowserState* st = h->st;
    if (!st) return S_OK;
    TabWebView* tv = find_tv(st, h->tab_id);
    if (!tv || !tv->core) return S_OK;

    const wchar_t* shield_js =
        L"(function(){"
        L"if(window.__bloodShieldLoaded)return;window.__bloodShieldLoaded=true;"
        L"const s=document.createElement('style');"
        L"s.textContent='[id*=\"ad-\"],[class*=\"ad-banner\"],[class*=\"cookie-banner\"],[id*=\"cookie-consent\"],ins.adsbygoogle,"
        L"ytd-ad-slot-renderer,ytd-in-feed-ad-layout-renderer,ytd-banner-promo-renderer,ytd-statement-banner-renderer,"
        L"ytd-promoted-sparkles-web-renderer,ytd-compact-promoted-video-renderer,ytd-promoted-video-renderer,"
        L"#masthead-ad,#player-ads,.ytp-ad-overlay-container,.ytp-ad-message-container,.video-ads,"
        L"ytd-engagement-panel-section-list-renderer[target-id=\"engagement-panel-ads\"]{display:none!important;}';"
        L"if(document.head)document.head.appendChild(s);"
        L"if(location.hostname.includes('youtube.com')){"
        L"const skip=()=>{"
        L"const btns=document.querySelectorAll('.ytp-skip-ad-button,.ytp-ad-skip-button,.ytp-ad-skip-button-modern,.ytp-ad-overlay-close-button');"
        L"btns.forEach(b=>{try{b.click();}catch(e){}});"
        L"const mp=document.getElementById('movie_player');"
        L"if(mp&&mp.classList.contains('ad-showing')){"
        L"const v=document.querySelector('video');"
        L"if(v){v.muted=true;if(isFinite(v.duration)&&v.duration>0)v.currentTime=v.duration;}"
        L"}};"
        L"setInterval(skip,250);"
        L"new MutationObserver(skip).observe(document.documentElement,{childList:true,subtree:true});"
        L"}"
        L"})();";
    ((PFN_WVExecScript)COM_VT(tv->core)[29])(tv->core, shield_js, NULL);

    char uri_buf[1024] = {0};
    char title_buf[256] = {0};
    LPWSTR wuri = NULL;
    if (SUCCEEDED(((PFN_WVGetSource)COM_VT(tv->core)[4])(tv->core, &wuri)) && wuri) {
        WideCharToMultiByte(CP_UTF8, 0, wuri, -1, uri_buf, sizeof(uri_buf), NULL, NULL);
        snprintf(tv->last_url, sizeof(tv->last_url), "%s", uri_buf);
        CoTaskMemFree(wuri);
    }
    LPWSTR wtitle = NULL;
    if (SUCCEEDED(((PFN_WVGetTitle)COM_VT(tv->core)[48])(tv->core, &wtitle)) && wtitle) {
        WideCharToMultiByte(CP_UTF8, 0, wtitle, -1, title_buf, sizeof(title_buf), NULL, NULL);
        CoTaskMemFree(wtitle);
    }
    BOOL cb = FALSE, cf = FALSE;
    ((PFN_WVGetBool)COM_VT(tv->core)[38])(tv->core, &cb);
    ((PFN_WVGetBool)COM_VT(tv->core)[39])(tv->core, &cf);

    if (tv->tab_id == st->active_tab_id) {
        st->can_back = cb ? 1 : 0;
        st->can_forward = cf ? 1 : 0;
        if (uri_buf[0]) {
            snprintf(st->url, sizeof(st->url), "%s", uri_buf);
            if (st->omnibox && GetFocus() != st->omnibox) {
                int wl = MultiByteToWideChar(CP_UTF8, 0, st->url, -1, NULL, 0);
                wchar_t* wb = (wchar_t*)malloc((size_t)wl * sizeof(wchar_t));
                MultiByteToWideChar(CP_UTF8, 0, st->url, -1, wb, wl);
                SetWindowTextW(st->omnibox, wb);
                free(wb);
            }
        }
    }

    // Notify Blood with "<title>\t<url>"
    char payload[1024];
    snprintf(payload, sizeof(payload), "%s\t%s", title_buf[0] ? title_buf : uri_buf, uri_buf);
    queue_event(st, BB_EV_PAGE_LOADED, (int32_t)tv->tab_id, payload);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE on_ctrl_created(void* This, HRESULT err, ICoreWebView2Controller* ctrl) {
    wv_log("on_ctrl_created: hr=0x%08lx ctrl=%p", (unsigned long)err, (void*)ctrl);
    TabComHandler* h = (TabComHandler*)This;
    WinBrowserState* st = h->st;
    if (SUCCEEDED(err) && ctrl && st) {
        TabWebView* tv = find_tv(st, h->tab_id);
        if (!tv) {
            ((PFN_CtrlClose)COM_VT(ctrl)[24])(ctrl);
            return S_OK;
        }
        tv->ctrl = ctrl;
        tv->creating = 0;
        ((ULONG(STDMETHODCALLTYPE*)(void*))COM_VT(ctrl)[1])(ctrl);

        ICoreWebView2* core = NULL;
        HRESULT hrc = ((PFN_CtrlGetCore)COM_VT(ctrl)[25])(ctrl, &core);
        wv_log("on_ctrl_created: get_CoreWebView2 hr=0x%08lx core=%p", (unsigned long)hrc, (void*)core);
        if (SUCCEEDED(hrc) && core) {
            tv->core = core;
            tv->ready = 1;

            static void* nav_vtbl[4] = {(void*)com_qi, (void*)com_addref, (void*)com_release, (void*)on_nav_completed};
            TabComHandler* nh = (TabComHandler*)calloc(1, sizeof(TabComHandler));
            nh->lpVtbl = nav_vtbl; nh->ref_count = 1; nh->st = st; nh->tab_id = tv->tab_id;
            int64_t tok1 = 0;
            HRESULT hrn = ((PFN_WVAddEvent)COM_VT(core)[15])(core, nh, &tok1);
            wv_log("on_ctrl_created: add_NavigationCompleted hr=0x%08lx", (unsigned long)hrn);

            // Hook WebResourceRequested (slot 55) + filter "*" (slot 57)
            HRESULT hrf = ((PFN_WVAddResFilter)COM_VT(core)[57])(core, L"*", 0);
            static void* res_vtbl[4] = {(void*)com_qi, (void*)com_addref, (void*)com_release, (void*)on_web_resource_requested};
            TabComHandler* rh = (TabComHandler*)calloc(1, sizeof(TabComHandler));
            rh->lpVtbl = res_vtbl; rh->ref_count = 1; rh->st = st; rh->tab_id = tv->tab_id;
            int64_t tok2 = 0;
            HRESULT hrr = ((PFN_WVAddEvent)COM_VT(core)[55])(core, rh, &tok2);
            wv_log("on_ctrl_created: filter hr=0x%08lx add_WebResReq hr=0x%08lx", (unsigned long)hrf, (unsigned long)hrr);

            update_all_webview_bounds(st);
            if (tv->pending_url[0]) {
                snprintf(tv->last_url, sizeof(tv->last_url), "%s", tv->pending_url);
                int wlen = MultiByteToWideChar(CP_UTF8, 0, tv->pending_url, -1, NULL, 0);
                wchar_t* wurl = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
                MultiByteToWideChar(CP_UTF8, 0, tv->pending_url, -1, wurl, wlen);
                HRESULT hrnav = ((PFN_WVNavigate)COM_VT(core)[5])(core, wurl);
                wv_log("on_ctrl_created: Navigate('%s') hr=0x%08lx", tv->pending_url, (unsigned long)hrnav);
                free(wurl);
                tv->pending_url[0] = '\0';
            }
        }
    }
    return S_OK;
}

static void ensure_tab_webview(WinBrowserState* st, uint64_t tab_id, const char* url) {
    if (!st || !st->wv_env_ready || !st->wv_env || tab_id == 0) return;
    TabWebView* tv = find_or_alloc_tv(st, tab_id);
    if (!tv) return;
    if (tv->ready && tv->core) {
        if (strcmp(url, tv->last_url) != 0) {
            snprintf(tv->last_url, sizeof(tv->last_url), "%s", url);
            int wlen = MultiByteToWideChar(CP_UTF8, 0, url, -1, NULL, 0);
            wchar_t* wurl = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
            MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, wlen);
            ((PFN_WVNavigate)COM_VT(tv->core)[5])(tv->core, wurl);
            free(wurl);
        }
    } else {
        snprintf(tv->pending_url, sizeof(tv->pending_url), "%s", url);
        if (!tv->creating) {
            tv->creating = 1;
            static void* ctrl_vtbl[4] = {(void*)com_qi, (void*)com_addref, (void*)com_release, (void*)on_ctrl_created};
            TabComHandler* ch = (TabComHandler*)calloc(1, sizeof(TabComHandler));
            ch->lpVtbl = ctrl_vtbl; ch->ref_count = 1; ch->st = st; ch->tab_id = tab_id;
            ((PFN_EnvCreateController)COM_VT(st->wv_env)[3])(st->wv_env, st->hwnd, ch);
        }
    }
}

static HRESULT STDMETHODCALLTYPE on_env_created(void* This, HRESULT err, ICoreWebView2Environment* env) {
    wv_log("on_env_created: hr=0x%08lx env=%p", (unsigned long)err, (void*)env);
    TabComHandler* h = (TabComHandler*)This;
    WinBrowserState* st = h->st;
    if (SUCCEEDED(err) && env && st) {
        st->wv_env = env;
        st->wv_env_ready = 1;
        ((ULONG(STDMETHODCALLTYPE*)(void*))COM_VT(env)[1])(env);
        if (strncmp(st->url, "http://", 7) == 0 || strncmp(st->url, "https://", 8) == 0) {
            ensure_tab_webview(st, st->active_tab_id, st->url);
        }
    }
    return S_OK;
}

static void init_webview2(WinBrowserState* st) {
    wv_log("init_webview2: start");
    WIN32_FIND_DATAW fd;
    const wchar_t* base_dir = L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\*";
    HANDLE hFind = FindFirstFileW(base_dir, &fd);
    wchar_t dll_path[MAX_PATH] = {0}, runtime_dir[MAX_PATH] = {0};
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] >= L'0' && fd.cFileName[0] <= L'9') {
                swprintf(runtime_dir, MAX_PATH, L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\%s", fd.cFileName);
                swprintf(dll_path, MAX_PATH, L"%s\\EBWebView\\x64\\EmbeddedBrowserWebView.dll", runtime_dir);
                if (GetFileAttributesW(dll_path) != INVALID_FILE_ATTRIBUTES) break;
                dll_path[0] = L'\0';
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    if (!dll_path[0]) {
        wv_log("init_webview2: EmbeddedBrowserWebView.dll NOT FOUND");
        return;
    }
    st->wv_dll = LoadLibraryExW(dll_path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!st->wv_dll) {
        wv_log("init_webview2: LoadLibraryExW failed gle=%lu", GetLastError());
        return;
    }
    PFN_CreateWebViewEnvironmentWithOptionsInternal pCreate =
        (PFN_CreateWebViewEnvironmentWithOptionsInternal)GetProcAddress(st->wv_dll, "CreateWebViewEnvironmentWithOptionsInternal");
    if (!pCreate) {
        wv_log("init_webview2: GetProcAddress failed");
        return;
    }

    wchar_t user_data[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", user_data, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        wcscat_s(user_data, MAX_PATH, L"\\BloodBrowser");
        CreateDirectoryW(user_data, NULL);
        wcscat_s(user_data, MAX_PATH, L"\\WebView2");
        CreateDirectoryW(user_data, NULL);
    } else {
        wcscpy_s(user_data, MAX_PATH, L".\\WebView2Data");
        CreateDirectoryW(user_data, NULL);
    }

    static void* env_vtbl[4] = {(void*)com_qi, (void*)com_addref, (void*)com_release, (void*)on_env_created};
    TabComHandler* eh = (TabComHandler*)calloc(1, sizeof(TabComHandler));
    eh->lpVtbl = env_vtbl; eh->ref_count = 1; eh->st = st; eh->tab_id = 0;
    HRESULT hr = pCreate(TRUE, 0, user_data, NULL, eh);
    wv_log("init_webview2: pCreate returned hr=0x%08lx", (unsigned long)hr);
}

// ============================================================================
// Drawing & UI
// ============================================================================
static void add_hitbox(WinBrowserState* st, RECT rc, int32_t ev_type, int32_t ev_idx, const char* payload) {
    if (st->hitbox_count >= MAX_HITBOXES) return;
    Hitbox* hb = &st->hitboxes[st->hitbox_count++];
    hb->rc = rc; hb->ev_type = ev_type; hb->ev_idx = ev_idx;
    if (payload) snprintf(hb->payload, sizeof(hb->payload), "%s", payload);
    else hb->payload[0] = '\0';
}

static void fill_rect_solid(HDC hdc, RECT rc, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

static void draw_round_rect(HDC hdc, RECT rc, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, old_br); SelectObject(hdc, old_pen);
    DeleteObject(br); DeleteObject(pen);
}

static void draw_line(HDC hdc, int x1, int y1, int x2, int y2, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old_p = SelectObject(hdc, pen);
    MoveToEx(hdc, x1, y1, NULL); LineTo(hdc, x2, y2);
    SelectObject(hdc, old_p); DeleteObject(pen);
}

static void draw_arrow_left(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, cx + 5, cy, NULL); LineTo(hdc, cx - 5, cy);
    MoveToEx(hdc, cx - 1, cy - 4, NULL); LineTo(hdc, cx - 5, cy);
    MoveToEx(hdc, cx - 1, cy + 4, NULL); LineTo(hdc, cx - 5, cy);
    SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_arrow_right(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, cx - 5, cy, NULL); LineTo(hdc, cx + 5, cy);
    MoveToEx(hdc, cx + 1, cy - 4, NULL); LineTo(hdc, cx + 5, cy);
    MoveToEx(hdc, cx + 1, cy + 4, NULL); LineTo(hdc, cx + 5, cy);
    SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_reload_icon(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Arc(hdc, cx - 5, cy - 5, cx + 5, cy + 5, cx + 4, cy - 3, cx + 5, cy + 1);
    MoveToEx(hdc, cx + 2, cy - 6, NULL); LineTo(hdc, cx + 5, cy - 3);
    LineTo(hdc, cx + 1, cy - 2);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_lock_icon(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    // shackle arch
    Arc(hdc, cx - 3, cy - 6, cx + 4, cy + 1, cx + 4, cy - 2, cx - 3, cy - 2);
    // body
    RoundRect(hdc, cx - 5, cy - 1, cx + 5, cy + 6, 3, 3);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_star_icon(HDC hdc, RECT rc, COLORREF col, int filled) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    POINT pts[10] = {
        {cx, cy - 6}, {cx + 2, cy - 2}, {cx + 6, cy - 2}, {cx + 3, cy + 1}, {cx + 4, cy + 6},
        {cx, cy + 3}, {cx - 4, cy + 6}, {cx - 3, cy + 1}, {cx - 6, cy - 2}, {cx - 2, cy - 2}
    };
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HBRUSH br = filled ? CreateSolidBrush(col) : (HBRUSH)GetStockObject(NULL_BRUSH);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, br);
    Polygon(hdc, pts, 10);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(pen);
    if (filled) DeleteObject(br);
}

static void draw_close_icon(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, cx - 3, cy - 3, NULL); LineTo(hdc, cx + 4, cy + 4);
    MoveToEx(hdc, cx + 3, cy - 3, NULL); LineTo(hdc, cx - 4, cy + 4);
    SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_plus_icon(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, cx - 5, cy, NULL); LineTo(hdc, cx + 6, cy);
    MoveToEx(hdc, cx, cy - 5, NULL); LineTo(hdc, cx, cy + 6);
    SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_menu_dots(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HBRUSH br = CreateSolidBrush(col);
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pen);
    Ellipse(hdc, cx - 1, cy - 6, cx + 2, cy - 3);
    Ellipse(hdc, cx - 1, cy - 1, cx + 2, cy + 2);
    Ellipse(hdc, cx - 1, cy + 4, cx + 2, cy + 7);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br); DeleteObject(pen);
}

static void draw_home_icon(HDC hdc, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, cx - 6, cy, NULL); LineTo(hdc, cx, cy - 5); LineTo(hdc, cx + 6, cy);
    MoveToEx(hdc, cx - 4, cy, NULL); LineTo(hdc, cx - 4, cy + 5); LineTo(hdc, cx + 4, cy + 5); LineTo(hdc, cx + 4, cy);
    SelectObject(hdc, op); DeleteObject(pen);
}

static void draw_text_utf8(HDC hdc, const char* utf8, RECT rc, COLORREF color, HFONT font, UINT fmt) {
    if (!utf8 || !utf8[0]) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wlen <= 1) return;
    wchar_t* wbuf = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wbuf) return;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, wlen);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ old_f = SelectObject(hdc, font);
    DrawTextW(hdc, wbuf, -1, &rc, fmt);
    SelectObject(hdc, old_f);
    free(wbuf);
}

static int measure_wrapped_height(HDC hdc, const char* utf8, int width, HFONT font) {
    if (!utf8 || !utf8[0] || width <= 20) return 22;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wlen <= 1) return 22;
    wchar_t* wbuf = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wbuf) return 22;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, wlen);
    HGDIOBJ old_f = SelectObject(hdc, font);
    RECT rc = {0, 0, width, 0};
    DrawTextW(hdc, wbuf, -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(hdc, old_f);
    free(wbuf);
    return rc.bottom > 18 ? rc.bottom : 18;
}

static void paint_browser(WinBrowserState* st, HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc_win = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    int W = client.right - client.left;
    int H = client.bottom - client.top;
    if (W <= 0 || H <= 0) { EndPaint(hwnd, &ps); return; }

    HDC hdc = CreateCompatibleDC(hdc_win);
    HBITMAP bmp = CreateCompatibleBitmap(hdc_win, W, H);
    HGDIOBJ old_bmp = SelectObject(hdc, bmp);
    st->hitbox_count = 0;

    COLORREF c_tabstrip = st->is_private ? RGB(25, 19, 38) : (st->is_dark ? RGB(31, 32, 36) : RGB(222, 225, 230));
    COLORREF c_toolbar  = st->is_private ? RGB(43, 33, 64) : (st->is_dark ? RGB(53, 54, 58) : RGB(255, 255, 255));
    COLORREF c_omni_bg  = st->is_private ? RGB(30, 22, 46) : (st->is_dark ? RGB(32, 33, 36) : RGB(241, 243, 244));
    COLORREF c_bg       = st->is_dark ? RGB(28, 29, 33) : RGB(255, 255, 255);
    COLORREF c_card     = st->is_dark ? RGB(38, 40, 46) : RGB(248, 249, 250);
    COLORREF c_hover    = st->is_dark ? RGB(66, 68, 74) : RGB(232, 234, 237);
    COLORREF c_border   = st->is_dark ? RGB(62, 65, 72) : RGB(218, 220, 224);
    COLORREF c_text     = st->is_dark ? RGB(232, 234, 237) : RGB(32, 33, 36);
    COLORREF c_muted    = st->is_dark ? RGB(154, 160, 166) : RGB(95, 99, 104);
    COLORREF c_accent   = st->is_private ? RGB(175, 122, 255) : RGB(138, 180, 248);
    COLORREF c_link     = st->is_dark ? RGB(138, 180, 248) : RGB(26, 115, 232);
    COLORREF c_shield   = RGB(52, 168, 83);

    fill_rect_solid(hdc, client, c_bg);

    // 1. Single-Row Chrome/Edge Frameless Tab Strip (includes window controls on right)
    RECT r_ts = {0, 0, W, 40};
    fill_rect_solid(hdc, r_ts, c_tabstrip);

    int tx = 8, max_tabs_x = W - 260;
    for (int i = 0; i < st->tab_count; i++) {
        int tw = 210;
        if (st->tab_count > 4) {
            tw = (max_tabs_x - 50) / st->tab_count;
            if (tw > 210) tw = 210;
            if (tw < 95) tw = 95;
        }
        RECT r_tab = {tx, 6, tx + tw, 40};
        int hovered = PtInRect(&r_tab, st->mouse_pt);
        if (st->tabs[i].active) {
            RECT r_top = {tx, 6, tx + tw, 42};
            draw_round_rect(hdc, r_top, 14, c_toolbar, c_toolbar);
            RECT r_bot = {tx, 26, tx + tw, 40};
            fill_rect_solid(hdc, r_bot, c_toolbar);
        } else {
            if (hovered) {
                RECT r_hov = {tx + 2, 8, tx + tw - 2, 36};
                draw_round_rect(hdc, r_hov, 12, c_hover, c_hover);
            } else if (i + 1 < st->tab_count && !st->tabs[i + 1].active) {
                draw_line(hdc, tx + tw, 12, tx + tw, 32, c_border);
            }
        }
        RECT r_dot = {tx + 12, 18, tx + 20, 26};
        draw_round_rect(hdc, r_dot, 8, st->tabs[i].is_private ? c_accent : c_shield, st->tabs[i].is_private ? c_accent : c_shield);

        RECT r_ttxt = {tx + 26, 8, tx + tw - 26, 38};
        const char* ttitle = st->tabs[i].title[0] ? st->tabs[i].title : "New Tab";
        draw_text_utf8(hdc, ttitle, r_ttxt, st->tabs[i].active ? c_text : c_muted, st->font_sm, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        RECT r_close = {tx + tw - 24, 13, tx + tw - 6, 31};
        if (PtInRect(&r_close, st->mouse_pt)) draw_round_rect(hdc, r_close, 16, c_hover, c_hover);
        draw_close_icon(hdc, r_close, c_muted);
        add_hitbox(st, r_close, BB_EV_CLOSE_TAB, i, NULL);

        RECT r_tabsel = {tx, 6, tx + tw - 25, 40};
        add_hitbox(st, r_tabsel, BB_EV_SWITCH_TAB, i, NULL);
        tx += tw + 2;
    }

    RECT r_newtab = {tx + 4, 10, tx + 30, 34};
    if (PtInRect(&r_newtab, st->mouse_pt)) draw_round_rect(hdc, r_newtab, 24, c_hover, c_hover);
    draw_plus_icon(hdc, r_newtab, c_text);
    add_hitbox(st, r_newtab, BB_EV_NEW_TAB, 0, NULL);

    // Right-aligned Private pill + Minimize / Maximize / Close window controls
    RECT r_priv = {W - 246, 8, W - 148, 32};
    draw_round_rect(hdc, r_priv, 18, st->is_private ? RGB(109, 40, 217) : c_toolbar, c_border);
    draw_text_utf8(hdc, st->is_private ? "InPrivate" : "+ Private", r_priv, st->is_private ? RGB(255,255,255) : c_muted, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    add_hitbox(st, r_priv, BB_EV_NEW_PRIVATE_TAB, 0, NULL);

    // Minimize
    RECT r_min = {W - 138, 0, W - 92, 40};
    if (PtInRect(&r_min, st->mouse_pt)) fill_rect_solid(hdc, r_min, c_hover);
    draw_line(hdc, W - 120, 20, W - 110, 20, c_text);
    add_hitbox(st, r_min, BB_WIN_MIN, 0, NULL);

    // Maximize / Restore
    RECT r_max = {W - 92, 0, W - 46, 40};
    if (PtInRect(&r_max, st->mouse_pt)) fill_rect_solid(hdc, r_max, c_hover);
    {
        HPEN pen = CreatePen(PS_SOLID, 1, c_text);
        HGDIOBJ op = SelectObject(hdc, pen);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, W - 74, 15, W - 64, 25);
        SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(pen);
    }
    add_hitbox(st, r_max, BB_WIN_MAX, 0, NULL);

    // Close
    RECT r_x = {W - 46, 0, W, 40};
    if (PtInRect(&r_x, st->mouse_pt)) fill_rect_solid(hdc, r_x, RGB(232, 17, 35));
    draw_close_icon(hdc, r_x, PtInRect(&r_x, st->mouse_pt) ? RGB(255,255,255) : c_text);
    add_hitbox(st, r_x, BB_WIN_CLOSE, 0, NULL);

    // 2. Toolbar
    RECT r_tb = {0, 40, W, 86};
    fill_rect_solid(hdc, r_tb, c_toolbar);

    int nav_evs[4] = {BB_EV_BACK, BB_EV_FORWARD, BB_EV_RELOAD, BB_EV_HOME};
    int bx = 10;
    for (int i = 0; i < 4; i++) {
        RECT rb = {bx, 48, bx + 30, 78};
        if (PtInRect(&rb, st->mouse_pt)) draw_round_rect(hdc, rb, 28, c_hover, c_hover);
        COLORREF tc = c_text;
        if (i == 0 && !st->can_back) tc = c_muted;
        if (i == 1 && !st->can_forward) tc = c_muted;
        if (i == 0) draw_arrow_left(hdc, rb, tc);
        else if (i == 1) draw_arrow_right(hdc, rb, tc);
        else if (i == 2) draw_reload_icon(hdc, rb, tc);
        else draw_home_icon(hdc, rb, tc);
        add_hitbox(st, rb, nav_evs[i], 0, NULL);
        bx += 32;
    }

    int rx = W - 10;
    struct { const char* lbl; int w; int ev; int idx; int active; COLORREF col; } rbtns[5] = {
        {"...", 32, BB_EV_TOGGLE_DRAWER, 6, st->drawer_kind == 6, c_text},
        {"Hist", 44, BB_EV_TOGGLE_DRAWER, 2, st->drawer_kind == 2, c_text},
        {"Marks", 50, BB_EV_TOGGLE_DRAWER, 1, st->drawer_kind == 1, c_text},
        {"Add-ons", 62, BB_EV_TOGGLE_DRAWER, 4, st->drawer_kind == 4, c_accent},
        {"Shield", 76, BB_EV_TOGGLE_DRAWER, 5, st->drawer_kind == 5, c_shield},
    };
    for (int i = 0; i < 5; i++) {
        rx -= rbtns[i].w;
        RECT rb = {rx, 48, rx + rbtns[i].w, 78};
        if (rbtns[i].active || PtInRect(&rb, st->mouse_pt)) {
            draw_round_rect(hdc, rb, 16, rbtns[i].active ? c_omni_bg : c_hover, rbtns[i].active ? rbtns[i].col : c_hover);
        }
        if (i == 0) {
            draw_menu_dots(hdc, rb, rbtns[i].active ? rbtns[i].col : c_text);
        } else if (i == 4) {
            char sbuf[32];
            snprintf(sbuf, sizeof(sbuf), "Shield %llu", (unsigned long long)st->blocked_total);
            draw_text_utf8(hdc, sbuf, rb, c_shield, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            draw_text_utf8(hdc, rbtns[i].lbl, rb, rbtns[i].active ? rbtns[i].col : c_text, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        add_hitbox(st, rb, rbtns[i].ev, rbtns[i].idx, NULL);
        rx -= 4;
    }

    int omni_left = bx + 6, omni_right = rx - 8;
    if (omni_right < omni_left + 140) omni_right = omni_left + 140;
    RECT r_omni = {omni_left, 46, omni_right, 80};
    draw_round_rect(hdc, r_omni, 32, c_omni_bg, c_border);

    RECT r_lock = {omni_left + 10, 53, omni_left + 30, 73};
    int is_https = strncmp(st->url, "https://", 8) == 0 || strncmp(st->url, "about:", 6) == 0;
    draw_lock_icon(hdc, r_lock, is_https ? c_shield : c_muted);

    RECT r_star = {omni_right - 34, 51, omni_right - 8, 75};
    if (PtInRect(&r_star, st->mouse_pt)) draw_round_rect(hdc, r_star, 20, c_hover, c_hover);
    draw_star_icon(hdc, r_star, st->is_bookmarked ? c_accent : c_muted, st->is_bookmarked);
    add_hitbox(st, r_star, BB_EV_TOGGLE_BOOKMARK, 0, NULL);

    if (st->omnibox) {
        int edit_w = (omni_right - 40) - (omni_left + 34);
        if (edit_w < 60) edit_w = 60;
        MoveWindow(st->omnibox, omni_left + 34, 54, edit_w, 20, TRUE);
    }

    // 3. Bookmarks Bar
    RECT r_bbar = {0, 86, W, 116};
    fill_rect_solid(hdc, r_bbar, c_toolbar);
    draw_line(hdc, 0, 115, W, 115, c_border);

    int bmx = 12;
    for (int i = 0; i < st->bookmark_count; i++) {
        int bw = 98;
        if (bmx + bw > W - 12) break;
        RECT rbm = {bmx, 89, bmx + bw, 112};
        if (PtInRect(&rbm, st->mouse_pt)) draw_round_rect(hdc, rbm, 14, c_hover, c_hover);
        draw_text_utf8(hdc, st->bookmarks[i].title, rbm, c_text, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        add_hitbox(st, rbm, BB_EV_NAVIGATE, 0, st->bookmarks[i].url);
        bmx += bw + 4;
    }

    // 4. Viewport (internal pages)
    int vp_top = 116, vp_bottom = H - 24;
    int drawer_w = (st->drawer_kind != 0 && W > 720) ? 330 : 0;
    int vp_w = W - drawer_w;
    int is_web = (strncmp(st->url, "http://", 7) == 0 || strncmp(st->url, "https://", 8) == 0);
    TabWebView* active_tv = find_tv(st, st->active_tab_id);

    if (!is_web || !active_tv || !active_tv->ready) {
        HRGN vp_rgn = CreateRectRgn(0, vp_top, vp_w, vp_bottom);
        SelectClipRgn(hdc, vp_rgn);

        if (strcmp(st->url, "about:home") == 0) {
            int center_w = vp_w > 780 ? 700 : (vp_w - 48);
            int cx = (vp_w - center_w) / 2, cy = vp_top + 44 - st->scroll_y;

            RECT r_hero = {cx, cy, cx + center_w, cy + 44};
            draw_text_utf8(hdc, st->is_private ? "Blood Private" : "Blood Browser", r_hero, c_text, st->font_h1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            cy += 50;

            RECT r_sub = {cx, cy, cx + center_w, cy + 24};
            draw_text_utf8(hdc, "Zero Ads  |  Zero Trackers  |  Blood Core + Live Web Engine  |  reader: for Pure Blood", r_sub, c_muted, st->font_ui, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            cy += 36;

            RECT r_pill = {cx + 40, cy, cx + center_w - 40, cy + 42};
            draw_round_rect(hdc, r_pill, 18, c_card, c_border);
            char stats[160];
            snprintf(stats, sizeof(stats), "Shield Active: %llu blocked   |   Add-ons: %llu   |   Ctrl+L Search   Ctrl+F Find   F12 DevTools",
                     (unsigned long long)st->blocked_total, (unsigned long long)st->addons_active);
            draw_text_utf8(hdc, stats, r_pill, c_shield, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            cy += 64;

            int cols = 4, gap = 14, card_w = (center_w - gap * (cols - 1)) / cols, card_h = 84;
            for (int i = 0; i < st->bookmark_count && i < 8; i++) {
                int row = i / cols, col_i = i % cols;
                int x0 = cx + col_i * (card_w + gap), y0 = cy + row * (card_h + gap);
                RECT r_c = {x0, y0, x0 + card_w, y0 + card_h};
                int hov = PtInRect(&r_c, st->mouse_pt);
                draw_round_rect(hdc, r_c, 12, hov ? c_hover : c_card, hov ? c_accent : c_border);

                RECT r_badge = {x0 + (card_w / 2) - 16, y0 + 14, x0 + (card_w / 2) + 16, y0 + 46};
                draw_round_rect(hdc, r_badge, 32, c_toolbar, c_border);
                char initial[2] = { st->bookmarks[i].title[0] ? st->bookmarks[i].title[0] : 'B', '\0' };
                draw_text_utf8(hdc, initial, r_badge, c_accent, st->font_bold, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                RECT r_lbl = {x0 + 8, y0 + 52, x0 + card_w - 8, y0 + 76};
                draw_text_utf8(hdc, st->bookmarks[i].title, r_lbl, c_text, st->font_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                add_hitbox(st, r_c, BB_EV_NAVIGATE, 0, st->bookmarks[i].url);
            }
            st->content_height = 520;
        } else {
            int pad_x = 40, content_w = vp_w - pad_x * 2;
            if (content_w > 860) content_w = 860;
            int start_x = (vp_w - content_w) / 2;
            if (start_x < 24) start_x = 24;
            int cur_y = vp_top + 24 - st->scroll_y;
            for (int i = 0; i < st->block_count; i++) {
                GuiBlock* blk = &st->blocks[i];
                if (blk->kind == 8) {
                    if (cur_y >= vp_top - 10 && cur_y <= vp_bottom + 10) draw_line(hdc, start_x, cur_y + 6, start_x + content_w, cur_y + 6, c_border);
                    cur_y += 16; continue;
                }
                HFONT f = st->font_ui; COLORREF col = c_text; int extra_gap = 10;
                if (blk->kind == 0) { f = st->font_h1; extra_gap = 14; }
                else if (blk->kind == 1) { f = st->font_h2; extra_gap = 12; }
                else if (blk->kind == 2) { f = st->font_h3; extra_gap = 8; }
                else if (blk->kind == 4) { col = c_link; extra_gap = 8; }
                else if (blk->kind == 6) { f = st->font_mono; extra_gap = 10; }
                else if (blk->kind == 7) { col = c_muted; extra_gap = 10; }

                int bh = measure_wrapped_height(hdc, blk->text, content_w - 16, f);
                if (cur_y + bh >= vp_top && cur_y <= vp_bottom) {
                    RECT r_txt = {start_x, cur_y, start_x + content_w, cur_y + bh};
                    if (blk->kind == 6) {
                        RECT r_code = {start_x - 10, cur_y - 6, start_x + content_w + 10, cur_y + bh + 6};
                        draw_round_rect(hdc, r_code, 8, c_card, c_border);
                    }
                    draw_text_utf8(hdc, blk->text, r_txt, col, f, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
                    if (blk->kind == 4 && blk->href[0]) {
                        RECT r_hit = {start_x, cur_y < vp_top ? vp_top : cur_y, start_x + content_w, (cur_y + bh) > vp_bottom ? vp_bottom : (cur_y + bh)};
                        if (r_hit.bottom > r_hit.top) add_hitbox(st, r_hit, BB_EV_NAVIGATE, 0, blk->href);
                    }
                }
                cur_y += bh + extra_gap;
            }
            st->content_height = cur_y + st->scroll_y - vp_top + 40;
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(vp_rgn);
    }

    // 5. Side Drawer
    if (drawer_w > 0) {
        RECT r_dr = {vp_w, vp_top, W, vp_bottom};
        fill_rect_solid(hdc, r_dr, c_toolbar);
        draw_line(hdc, vp_w, vp_top, vp_w, vp_bottom, c_border);

        const char* dtitle = "Panel";
        if (st->drawer_kind == 1) dtitle = "Bookmarks";
        else if (st->drawer_kind == 2) dtitle = "History";
        else if (st->drawer_kind == 3) dtitle = "Downloads";
        else if (st->drawer_kind == 4) dtitle = "Extensions & Add-ons";
        else if (st->drawer_kind == 5) dtitle = "Ad & Tracker Shield";
        else if (st->drawer_kind == 6) dtitle = "Settings";

        RECT r_dhdr = {vp_w + 16, vp_top + 12, W - 16, vp_top + 40};
        draw_text_utf8(hdc, dtitle, r_dhdr, c_text, st->font_h3, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        int dy = vp_top + 50;
        for (int i = 0; i < st->drawer_count; i++) {
            if (dy + 56 > vp_bottom) break;
            GuiDrawerItem* di = &st->drawer_items[i];
            RECT r_card = {vp_w + 14, dy, W - 14, dy + 50};
            int hov = PtInRect(&r_card, st->mouse_pt);
            draw_round_rect(hdc, r_card, 10, hov ? c_hover : c_card, di->active ? c_shield : c_border);

            RECT r_it = {vp_w + 24, dy + 7, W - 24, dy + 26};
            draw_text_utf8(hdc, di->title, r_it, c_text, st->font_bold, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            RECT r_isub = {vp_w + 24, dy + 26, W - 24, dy + 45};
            draw_text_utf8(hdc, di->sub, r_isub, c_muted, st->font_sm, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            if (st->drawer_kind == 4) add_hitbox(st, r_card, BB_EV_TOGGLE_ADDON, i, di->action_id);
            else if (st->drawer_kind == 6) add_hitbox(st, r_card, BB_EV_TOGGLE_SETTING, i, di->action_id);
            else if ((st->drawer_kind == 1 || st->drawer_kind == 2) && di->action_id[0]) add_hitbox(st, r_card, BB_EV_NAVIGATE, 0, di->action_id);
            dy += 58;
        }
    }

    // 6. Status Bar
    RECT r_sb = {0, H - 24, W, H};
    fill_rect_solid(hdc, r_sb, c_tabstrip);
    draw_line(hdc, 0, H - 24, W, H - 24, c_border);
    RECT r_stxt = {12, H - 22, W - 12, H - 2};
    const char* sb_msg = st->hover_url[0] ? st->hover_url : st->status;
    draw_text_utf8(hdc, sb_msg, r_stxt, c_muted, st->font_sm, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    BitBlt(hdc_win, 0, 0, W, H, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK omnibox_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WinBrowserState* st = g_active_state;
    if (msg == WM_KEYDOWN) {
        int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && wParam == 'A') { SendMessageW(hwnd, EM_SETSEL, 0, -1); return 0; }
        if (wParam == VK_RETURN && st) {
            wchar_t wbuf[1024];
            GetWindowTextW(hwnd, wbuf, 1024);
            char utf8[1024];
            WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, utf8, sizeof(utf8), NULL, NULL);
            queue_event(st, BB_EV_NAVIGATE, 0, utf8);
            return 0;
        }
    }
    return CallWindowProcW(st->orig_omnibox_proc, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK findbox_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WinBrowserState* st = g_active_state;
    if (msg == WM_KEYDOWN && st) {
        int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && wParam == 'A') { SendMessageW(hwnd, EM_SETSEL, 0, -1); return 0; }
        if (wParam == VK_ESCAPE) {
            st->find_open = 0;
            update_all_webview_bounds(st);
            SetFocus(st->hwnd);
            return 0;
        }
        if (wParam == VK_RETURN) {
            wchar_t wq[256];
            GetWindowTextW(hwnd, wq, 256);
            TabWebView* tv = find_tv(st, st->active_tab_id);
            if (tv && tv->ready && tv->core && wq[0]) {
                wchar_t esc[520];
                size_t j = 0;
                for (size_t i = 0; wq[i] && j + 2 < 519; i++) {
                    if (wq[i] == L'\\' || wq[i] == L'\'') esc[j++] = L'\\';
                    esc[j++] = wq[i];
                }
                esc[j] = L'\0';
                wchar_t js[640];
                swprintf(js, 640, L"window.find('%s');", esc);
                ((PFN_WVExecScript)COM_VT(tv->core)[29])(tv->core, js, NULL);
            }
            return 0;
        }
    }
    return CallWindowProcW(st->orig_findbox_proc, hwnd, msg, wParam, lParam);
}

static int handle_browser_shortcut(WinBrowserState* st, WPARAM vk) {
    if (!st) return 0;
    int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    int alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

    if (ctrl && !shift && vk == 'T') { queue_event(st, BB_EV_NEW_TAB, 0, NULL); return 1; }
    if (ctrl && shift && vk == 'N')  { queue_event(st, BB_EV_NEW_PRIVATE_TAB, 0, NULL); return 1; }
    if (ctrl && vk == 'W')           { queue_event(st, BB_EV_CLOSE_TAB, -1, NULL); return 1; }
    if (ctrl && !shift && vk == VK_TAB) { queue_event(st, BB_EV_NEXT_TAB, 0, NULL); return 1; }
    if (ctrl && shift && vk == VK_TAB)  { queue_event(st, BB_EV_PREV_TAB, 0, NULL); return 1; }
    if ((ctrl && vk == 'L') || (alt && vk == 'D') || vk == VK_F6) {
        SetFocus(st->omnibox); SendMessageW(st->omnibox, EM_SETSEL, 0, -1); return 1;
    }
    if (ctrl && vk == 'F') {
        st->find_open = !st->find_open;
        update_all_webview_bounds(st);
        if (st->find_open && st->findbox) { SetFocus(st->findbox); SendMessageW(st->findbox, EM_SETSEL, 0, -1); }
        return 1;
    }
    if (ctrl && (vk == VK_OEM_PLUS || vk == VK_ADD)) {
        TabWebView* tv = find_tv(st, st->active_tab_id);
        if (tv && tv->ctrl) { tv->zoom += 0.1; ((PFN_CtrlPutZoom)COM_VT(tv->ctrl)[8])(tv->ctrl, tv->zoom); }
        return 1;
    }
    if (ctrl && (vk == VK_OEM_MINUS || vk == VK_SUBTRACT)) {
        TabWebView* tv = find_tv(st, st->active_tab_id);
        if (tv && tv->ctrl && tv->zoom > 0.3) { tv->zoom -= 0.1; ((PFN_CtrlPutZoom)COM_VT(tv->ctrl)[8])(tv->ctrl, tv->zoom); }
        return 1;
    }
    if (ctrl && (vk == '0' || vk == VK_NUMPAD0)) {
        TabWebView* tv = find_tv(st, st->active_tab_id);
        if (tv && tv->ctrl) { tv->zoom = 1.0; ((PFN_CtrlPutZoom)COM_VT(tv->ctrl)[8])(tv->ctrl, 1.0); }
        return 1;
    }
    if ((ctrl && vk == 'R') || vk == VK_F5) { queue_event(st, BB_EV_RELOAD, 0, NULL); return 1; }
    if (alt && vk == VK_LEFT)  { queue_event(st, BB_EV_BACK, 0, NULL); return 1; }
    if (alt && vk == VK_RIGHT) { queue_event(st, BB_EV_FORWARD, 0, NULL); return 1; }
    if (alt && vk == VK_HOME)  { queue_event(st, BB_EV_HOME, 0, NULL); return 1; }
    if (ctrl && vk == 'D')     { queue_event(st, BB_EV_TOGGLE_BOOKMARK, 0, NULL); return 1; }
    if (ctrl && vk == 'H')     { queue_event(st, BB_EV_TOGGLE_DRAWER, 2, NULL); return 1; }
    if (ctrl && vk == 'J')     { queue_event(st, BB_EV_TOGGLE_DRAWER, 3, NULL); return 1; }
    if (vk == VK_F12) {
        TabWebView* tv = find_tv(st, st->active_tab_id);
        if (tv && tv->core) ((PFN_WVOpenDevTools)COM_VT(tv->core)[51])(tv->core);
        return 1;
    }
    return 0;
}

static LRESULT CALLBACK browser_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WinBrowserState* st = (WinBrowserState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) {
                if (IsZoomed(hwnd)) {
                    NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lParam;
                    p->rgrc[0].top += 8;
                    p->rgrc[0].left += 8;
                    p->rgrc[0].right -= 8;
                    p->rgrc[0].bottom -= 8;
                }
                return 0;
            }
            break;
        case WM_NCHITTEST:
            if (st) {
                POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                RECT rc;
                GetClientRect(hwnd, &rc);
                int b = 6;
                if (!IsZoomed(hwnd)) {
                    if (pt.y < b && pt.x < b) return HTTOPLEFT;
                    if (pt.y < b && pt.x >= rc.right - b) return HTTOPRIGHT;
                    if (pt.y >= rc.bottom - b && pt.x < b) return HTBOTTOMLEFT;
                    if (pt.y >= rc.bottom - b && pt.x >= rc.right - b) return HTBOTTOMRIGHT;
                    if (pt.y < b) return HTTOP;
                    if (pt.y >= rc.bottom - b) return HTBOTTOM;
                    if (pt.x < b) return HTLEFT;
                    if (pt.x >= rc.right - b) return HTRIGHT;
                }
                if (pt.y >= 0 && pt.y < 40) {
                    int on_btn = 0;
                    for (int i = 0; i < st->hitbox_count; i++) {
                        if (PtInRect(&st->hitboxes[i].rc, pt)) { on_btn = 1; break; }
                    }
                    if (!on_btn) return HTCAPTION;
                }
            }
            break;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: if (st) paint_browser(st, hwnd); return 0;
        case WM_CTLCOLOREDIT:
            if (st) {
                HDC hdc = (HDC)wParam;
                SetTextColor(hdc, st->is_dark ? RGB(232, 234, 237) : RGB(32, 33, 36));
                SetBkColor(hdc, st->is_private ? RGB(30, 22, 46) : (st->is_dark ? RGB(32, 33, 36) : RGB(241, 243, 244)));
                return (LRESULT)st->brush_omnibox_bg;
            }
            break;
        case WM_SIZE:
            if (st) update_all_webview_bounds(st);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_MOUSEWHEEL:
            if (st) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                st->scroll_y -= (delta / 120) * 48;
                if (st->scroll_y < 0) st->scroll_y = 0;
                if (st->content_height > 400 && st->scroll_y > st->content_height - 300) st->scroll_y = st->content_height - 300;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (st) {
                POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                int old_hov = -1, new_hov = -1;
                const char* found_href = "";
                for (int i = 0; i < st->hitbox_count; i++) {
                    if (PtInRect(&st->hitboxes[i].rc, st->mouse_pt)) old_hov = i;
                    if (PtInRect(&st->hitboxes[i].rc, pt)) {
                        new_hov = i;
                        if (st->hitboxes[i].ev_type == BB_EV_NAVIGATE && st->hitboxes[i].payload[0]) found_href = st->hitboxes[i].payload;
                    }
                }
                st->mouse_pt = pt;
                if (old_hov != new_hov || strcmp(st->hover_url, found_href) != 0) {
                    snprintf(st->hover_url, sizeof(st->hover_url), "%s", found_href);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (st) {
                POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                for (int i = 0; i < st->hitbox_count; i++) {
                    if (PtInRect(&st->hitboxes[i].rc, pt)) {
                        int et = st->hitboxes[i].ev_type;
                        if (et == BB_WIN_MIN) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
                        if (et == BB_WIN_MAX) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
                        if (et == BB_WIN_CLOSE) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
                        queue_event(st, et, st->hitboxes[i].ev_idx, st->hitboxes[i].payload);
                        return 0;
                    }
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (handle_browser_shortcut(st, wParam)) return 0;
            break;
        case WM_CLOSE:
            if (st) { st->quit_requested = 1; queue_event(st, BB_EV_QUIT, 0, NULL); }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

uint64_t blood_browser_init_window(const char* title, size_t title_len) {
    SetProcessDPIAware();
    FreeConsole();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WinBrowserState* st = (WinBrowserState*)calloc(1, sizeof(WinBrowserState));
    if (!st) return 0;
    g_active_state = st;
    st->is_dark = 1;
    st->active_tab_id = 1;
    copy_cstr(st->title, sizeof(st->title), title, title_len);

    HINSTANCE hInst = GetModuleHandleW(NULL);
    HICON hAppIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    if (!hAppIcon) {
        hAppIcon = (HICON)LoadImageW(NULL, L"native\\app.ico", IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE);
    }
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = browser_wnd_proc;
    wc.hInstance = hInst;
    wc.hIcon = hAppIcon;
    wc.hIconSm = hAppIcon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"BloodBrowserWnd";
    RegisterClassExW(&wc);

    st->hwnd = CreateWindowExW(0, L"BloodBrowserWnd", L"Blood Browser",
                               WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_VISIBLE,
                               120, 80, 1320, 860, NULL, NULL, hInst, NULL);
    if (!st->hwnd) { free(st); return 0; }
    SetWindowLongPtrW(st->hwnd, GWLP_USERDATA, (LONG_PTR)st);

    BOOL dark = TRUE;
    DwmSetWindowAttribute(st->hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    st->font_ui   = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_sm   = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_bold = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_h1   = CreateFontW(-32, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_h2   = CreateFontW(-20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_h3   = CreateFontW(-16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    st->font_mono = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
    st->brush_omnibox_bg = CreateSolidBrush(RGB(32, 33, 36));

    st->omnibox = CreateWindowExW(0, L"EDIT", L"about:home", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                  170, 54, 600, 19, st->hwnd, (HMENU)ID_OMNIBOX, hInst, NULL);
    SendMessageW(st->omnibox, WM_SETFONT, (WPARAM)st->font_ui, TRUE);
    st->orig_omnibox_proc = (WNDPROC)SetWindowLongPtrW(st->omnibox, GWLP_WNDPROC, (LONG_PTR)omnibox_subclass_proc);

    st->findbox = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
                                  900, 126, 240, 24, st->hwnd, (HMENU)ID_FINDBOX, hInst, NULL);
    SendMessageW(st->findbox, WM_SETFONT, (WPARAM)st->font_ui, TRUE);
    st->orig_findbox_proc = (WNDPROC)SetWindowLongPtrW(st->findbox, GWLP_WNDPROC, (LONG_PTR)findbox_subclass_proc);

    init_webview2(st);
    ShowWindow(st->hwnd, SW_SHOW);
    UpdateWindow(st->hwnd);
    return (uint64_t)(uintptr_t)st;
}

int32_t blood_browser_poll_event(uint64_t handle, int32_t* ev_type, int32_t* ev_idx, char* text_buf, int32_t text_cap, int32_t* text_len) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st) return 0;

    MSG msg;
    while (st->ev_head == st->ev_tail) {
        if (!GetMessageW(&msg, NULL, 0, 0)) {
            queue_event(st, BB_EV_QUIT, 0, NULL);
            break;
        }
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            if (msg.hwnd != st->omnibox && msg.hwnd != st->findbox && handle_browser_shortcut(st, msg.wParam)) {
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    QueuedEvent ev = st->ev_q[st->ev_head];
    st->ev_head = (st->ev_head + 1) % EV_QUEUE_CAP;

    *ev_type = ev.type;
    *ev_idx = ev.idx;
    int32_t n = (int32_t)strlen(ev.text);
    if (n > text_cap) n = text_cap;
    if (n > 0 && text_buf) memcpy(text_buf, ev.text, (size_t)n);
    *text_len = n;
    return (ev.type != BB_EV_QUIT) ? 1 : 0;
}

void blood_browser_begin_frame(
    uint64_t handle,
    int32_t is_dark,
    int32_t is_private,
    int32_t can_back,
    int32_t can_forward,
    int32_t is_bookmarked,
    uint64_t blocked_total,
    uint64_t addons_active,
    int32_t drawer_kind,
    uint64_t active_tab_id,
    const char* url, size_t url_len,
    const char* title, size_t title_len,
    const char* status, size_t status_len
) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st) return;
    if (st->is_dark != is_dark || st->is_private != is_private) {
        st->is_dark = is_dark;
        st->is_private = is_private;
        DeleteObject(st->brush_omnibox_bg);
        st->brush_omnibox_bg = CreateSolidBrush(is_private ? RGB(30, 22, 46) : (is_dark ? RGB(32, 33, 36) : RGB(241, 243, 244)));
    }
    st->can_back = can_back;
    st->can_forward = can_forward;
    st->is_bookmarked = is_bookmarked;
    st->blocked_total = blocked_total;
    st->addons_active = addons_active;
    st->drawer_kind = drawer_kind;
    st->active_tab_id = active_tab_id;
    copy_cstr(st->url, sizeof(st->url), url, url_len);
    copy_cstr(st->title, sizeof(st->title), title, title_len);
    copy_cstr(st->status, sizeof(st->status), status, status_len);

    st->tab_count = 0;
    st->bookmark_count = 0;
    st->block_count = 0;
    st->drawer_count = 0;
    st->scroll_y = 0;

    int is_web = (strncmp(st->url, "http://", 7) == 0 || strncmp(st->url, "https://", 8) == 0);
    if (is_web) {
        ensure_tab_webview(st, active_tab_id, st->url);
        TabWebView* tv = find_tv(st, active_tab_id);
        if (tv && tv->ready && tv->core) {
            BOOL cb = FALSE, cf = FALSE;
            ((PFN_WVGetBool)COM_VT(tv->core)[38])(tv->core, &cb);
            ((PFN_WVGetBool)COM_VT(tv->core)[39])(tv->core, &cf);
            st->can_back = cb ? 1 : 0;
            st->can_forward = cf ? 1 : 0;
        }
    }
    update_all_webview_bounds(st);

    if (st->omnibox && GetFocus() != st->omnibox) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, st->url, -1, NULL, 0);
        if (wlen > 0) {
            wchar_t* wbuf = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
            if (wbuf) {
                MultiByteToWideChar(CP_UTF8, 0, st->url, -1, wbuf, wlen);
                SetWindowTextW(st->omnibox, wbuf);
                free(wbuf);
            }
        }
    }
    if (st->hwnd) {
        char wtitle[320];
        const char* base_t = st->title[0] ? st->title : "New Tab";
        if (strstr(base_t, "Blood Browser")) {
            snprintf(wtitle, sizeof(wtitle), "%s%s", base_t, st->is_private ? " [Private]" : "");
        } else {
            snprintf(wtitle, sizeof(wtitle), "%s - Blood Browser%s", base_t, st->is_private ? " [Private]" : "");
        }
        int wlen = MultiByteToWideChar(CP_UTF8, 0, wtitle, -1, NULL, 0);
        if (wlen > 0) {
            wchar_t* wbuf = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
            if (wbuf) {
                MultiByteToWideChar(CP_UTF8, 0, wtitle, -1, wbuf, wlen);
                SetWindowTextW(st->hwnd, wbuf);
                free(wbuf);
            }
        }
    }
}

void blood_browser_push_tab(uint64_t handle, uint64_t tab_id, int32_t idx, int32_t active, int32_t is_private, const char* title, size_t title_len) {
    (void)idx;
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st || st->tab_count >= MAX_TABS) return;
    GuiTab* t = &st->tabs[st->tab_count++];
    t->tab_id = tab_id; t->active = active; t->is_private = is_private;
    copy_cstr(t->title, sizeof(t->title), title, title_len);
}

void blood_browser_push_bookmark(uint64_t handle, int32_t idx, const char* title, size_t title_len, const char* url, size_t url_len) {
    (void)idx;
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st || st->bookmark_count >= MAX_BOOKMARKS) return;
    GuiBookmark* b = &st->bookmarks[st->bookmark_count++];
    copy_cstr(b->title, sizeof(b->title), title, title_len);
    copy_cstr(b->url, sizeof(b->url), url, url_len);
}

void blood_browser_push_block(uint64_t handle, int32_t kind, const char* text, size_t text_len, const char* href, size_t href_len) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st || st->block_count >= MAX_BLOCKS) return;
    GuiBlock* blk = &st->blocks[st->block_count++];
    blk->kind = kind;
    copy_cstr(blk->text, sizeof(blk->text), text, text_len);
    copy_cstr(blk->href, sizeof(blk->href), href, href_len);
}

void blood_browser_push_drawer_item(uint64_t handle, int32_t idx, int32_t active, const char* title, size_t title_len, const char* sub, size_t sub_len, const char* action_id, size_t action_len) {
    (void)idx;
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st || st->drawer_count >= MAX_DRAWER_ITEMS) return;
    GuiDrawerItem* di = &st->drawer_items[st->drawer_count++];
    di->active = active;
    copy_cstr(di->title, sizeof(di->title), title, title_len);
    copy_cstr(di->sub, sizeof(di->sub), sub, sub_len);
    copy_cstr(di->action_id, sizeof(di->action_id), action_id, action_len);
}

void blood_browser_end_frame(uint64_t handle) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st || !st->hwnd) return;
    InvalidateRect(st->hwnd, NULL, FALSE);
    UpdateWindow(st->hwnd);
}

void blood_browser_close_tab_view(uint64_t handle, uint64_t tab_id) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st) return;
    TabWebView* tv = find_tv(st, tab_id);
    if (tv) {
        if (tv->ctrl) ((PFN_CtrlClose)COM_VT(tv->ctrl)[24])(tv->ctrl);
        memset(tv, 0, sizeof(TabWebView));
    }
}

void blood_browser_wv_back(uint64_t handle, uint64_t tab_id) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    TabWebView* tv = find_tv(st, tab_id);
    if (tv && tv->ready && tv->core) ((PFN_WVGoBack)COM_VT(tv->core)[40])(tv->core);
}

void blood_browser_wv_forward(uint64_t handle, uint64_t tab_id) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    TabWebView* tv = find_tv(st, tab_id);
    if (tv && tv->ready && tv->core) ((PFN_WVGoForward)COM_VT(tv->core)[41])(tv->core);
}

void blood_browser_wv_reload(uint64_t handle, uint64_t tab_id) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    TabWebView* tv = find_tv(st, tab_id);
    if (tv && tv->ready && tv->core) ((PFN_WVReload)COM_VT(tv->core)[31])(tv->core);
}

void blood_browser_close_window(uint64_t handle) {
    WinBrowserState* st = (WinBrowserState*)(uintptr_t)handle;
    if (!st) return;
    for (int i = 0; i < MAX_TABS; i++) {
        if (st->tab_views[i].ctrl) ((PFN_CtrlClose)COM_VT(st->tab_views[i].ctrl)[24])(st->tab_views[i].ctrl);
    }
    if (st->wv_dll) FreeLibrary(st->wv_dll);
    if (st->font_ui) DeleteObject(st->font_ui);
    if (st->font_sm) DeleteObject(st->font_sm);
    if (st->font_bold) DeleteObject(st->font_bold);
    if (st->font_h1) DeleteObject(st->font_h1);
    if (st->font_h2) DeleteObject(st->font_h2);
    if (st->font_h3) DeleteObject(st->font_h3);
    if (st->font_mono) DeleteObject(st->font_mono);
    if (st->brush_omnibox_bg) DeleteObject(st->brush_omnibox_bg);
    free(st);
    g_active_state = NULL;
    CoUninitialize();
}

int32_t blood_browser_http_get(
    const char* url, size_t url_len,
    char* out_buf, int32_t out_cap,
    int32_t* out_len, int32_t* out_status
) {
    *out_len = 0; *out_status = 0;
    if (!url || url_len == 0 || !out_buf || out_cap <= 0) return -1;
    char* u8 = (char*)malloc(url_len + 1);
    if (!u8) return -1;
    memcpy(u8, url, url_len); u8[url_len] = '\0';
    int wlen = MultiByteToWideChar(CP_UTF8, 0, u8, -1, NULL, 0);
    wchar_t* wurl = (wchar_t*)malloc((size_t)wlen * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, wurl, wlen);
    free(u8);
    URL_COMPONENTSW uc = {0};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {0}, path[1024] = {0};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) { free(wurl); return -2; }
    free(wurl);
    HINTERNET hSession = WinHttpOpen(L"BloodBrowser/0.1 (Windows; ZeroAds)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return -3;
    DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(hSession, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return -4; }
    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path[0] ? path : L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return -5; }
    BOOL ok = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (ok) ok = WinHttpReceiveResponse(hRequest, NULL);
    if (!ok) { WinHttpCloseHandle(hRequest); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return -6; }
    DWORD status = 0, ssize = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssize, WINHTTP_NO_HEADER_INDEX);
    *out_status = (int32_t)status;
    int32_t total = 0; DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        int32_t rem = out_cap - total;
        if (rem <= 0) break;
        DWORD to_read = avail < (DWORD)rem ? avail : (DWORD)rem;
        DWORD read = 0;
        if (!WinHttpReadData(hRequest, out_buf + total, to_read, &read) || read == 0) break;
        total += (int32_t)read;
    }
    *out_len = total;
    WinHttpCloseHandle(hRequest); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
    return 0;
}
