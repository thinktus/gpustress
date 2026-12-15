/* gpustress - the mouse front end, and the console tool in the same exe
 * Pure Win32 + GDI + RichEdit (no third-party libs). Compiles with cl.exe alone
 * Started with "--cli" it behaves exactly like the old console binary:/n * same arguments, same output, same exit codes. Without it the window opens.
 *
 * Build:  build.bat
 *
 * Layout, top to bottom / left to right:
 *   header  : title + GPU picker + one-line spec + state pill
 *   left    : test mode (radio) / duration / load & protection / actions
 *   right   : live sensor panel with chart, throttle line and result badge,
 *             then the run log
 *   bottom  : status bar with run timer and progress
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _CRT_SECURE_NO_WARNINGS

/* the console face of this same binary, defined in gpustress.cpp */
int gpustress_cli_main(int argc, char **argv);

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include "resource.h"
#include <richedit.h>
#include <gdiplus.h>
#include <uxtheme.h>
#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>

#include "gui_nvml.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "uxtheme.lib")

/* ---------------- colors / themes ----------------
 * Every drawing routine reads the C_* names below, and those names are just the
 * active theme's slots. Switching a palette is therefore a plain re-assignment:
 * no paint code carries a hard-coded colour of its own. */
struct Theme {
    const wchar_t *name;
    COLORREF bg, card, line, txt, sub;
    COLORREF primary, primary_h, prim_soft;
    COLORREF danger, danger_h;
    COLORREF disabled, dis_txt;
    COLORREF ok, warn, err, run, idle;
    COLORREF on_primary;                        /* text/ink on an accent fill */
    COLORREF card_h, card_h2;                   /* hover tints for flat buttons */
    COLORREF input_line, input_bg;
    COLORREF chart_bg, chart_line, grid, axis, dash;
    COLORREF chk_line, chk_line_h, track;
    COLORREF log_bg, log_txt, log_meta, log_ts, log_ok, log_warn, log_err, log_cmd;
    COLORREF s_temp, s_pwr, s_util, ref_t, ref_p;
};

#define RGBT(r,g,b) RGB(r,g,b)

static const Theme kThemes[] = {
    /* 0 晨雾 — the original light palette */
    { L"晨雾（浅色）",
      RGBT(244,246,249), RGBT(255,255,255), RGBT(226,230,236), RGBT(24,30,40), RGBT(104,112,126),
      RGBT(37,99,235), RGBT(59,130,246), RGBT(238,244,255),
      RGBT(220,38,38), RGBT(239,68,68),
      RGBT(243,244,246), RGBT(158,165,176),
      RGBT(22,163,74), RGBT(202,138,4), RGBT(220,38,38), RGBT(217,119,6), RGBT(120,130,145),
      RGBT(255,255,255),
      RGBT(243,245,248), RGBT(248,250,253),
      RGBT(206,212,222), RGBT(255,255,255),
      RGBT(250,251,253), RGBT(238,241,246), RGBT(233,237,243), RGBT(160,168,180), RGBT(140,148,162),
      RGBT(198,205,216), RGBT(170,178,190), RGBT(233,237,243),
      RGBT(17,20,26), RGBT(226,232,240), RGBT(130,142,158), RGBT(96,110,128),
      RGBT(74,222,128), RGBT(250,204,21), RGBT(248,113,113), RGBT(147,197,253),
      RGBT(248,113,113), RGBT(96,165,250), RGBT(52,211,153), RGBT(252,165,165), RGBT(147,197,253) },

    /* 1 暖沙 — paper-ish light, amber accent, easier at night with low blue */
    { L"暖沙（浅色）",
      RGBT(247,243,235), RGBT(255,252,245), RGBT(232,224,208), RGBT(46,37,25), RGBT(122,108,88),
      RGBT(180,83,9), RGBT(217,119,6), RGBT(253,243,224),
      RGBT(185,28,28), RGBT(220,38,38),
      RGBT(240,234,222), RGBT(158,144,124),
      RGBT(21,128,61), RGBT(180,83,9), RGBT(185,28,28), RGBT(194,65,12), RGBT(138,124,105),
      RGBT(255,252,245),
      RGBT(252,247,236), RGBT(254,250,242),
      RGBT(214,202,182), RGBT(255,252,245),
      RGBT(252,248,240), RGBT(236,228,214), RGBT(234,226,212), RGBT(168,152,130), RGBT(160,144,122),
      RGBT(210,198,178), RGBT(176,162,140), RGBT(234,226,212),
      RGBT(30,25,20), RGBT(240,232,220), RGBT(170,155,135), RGBT(132,118,98),
      RGBT(134,215,120), RGBT(245,190,60), RGBT(250,120,100), RGBT(160,200,240),
      RGBT(243,120,90), RGBT(120,175,240), RGBT(110,205,150), RGBT(250,190,140), RGBT(150,195,245) },

    /* 2 石墨 — neutral dark, the default for long runs in a dim room */
    { L"石墨（深色）",
      RGBT(22,24,28), RGBT(32,35,41), RGBT(52,56,64), RGBT(232,236,242), RGBT(150,158,170),
      RGBT(96,165,250), RGBT(147,197,253), RGBT(30,48,74),
      RGBT(220,60,60), RGBT(235,90,90),
      RGBT(40,44,50), RGBT(110,116,126),
      RGBT(74,222,128), RGBT(250,204,21), RGBT(248,113,113), RGBT(251,191,36), RGBT(130,138,150),
      RGBT(10,12,16),
      RGBT(44,48,56), RGBT(50,55,64),
      RGBT(62,68,78), RGBT(26,29,34),
      RGBT(26,29,34), RGBT(52,56,64), RGBT(44,48,56), RGBT(140,148,160), RGBT(120,128,140),
      RGBT(90,98,110), RGBT(126,134,146), RGBT(44,48,56),
      RGBT(15,17,21), RGBT(222,228,236), RGBT(136,146,158), RGBT(104,114,126),
      RGBT(110,231,150), RGBT(250,210,80), RGBT(250,130,130), RGBT(150,200,250),
      RGBT(250,128,128), RGBT(110,175,250), RGBT(70,215,160), RGBT(250,170,170), RGBT(140,195,250) },

    /* 3 午夜 — deep navy, cyan accent, closest to a "lab instrument" look */
    { L"午夜（深色）",
      RGBT(13,19,32), RGBT(21,29,46), RGBT(37,49,73), RGBT(224,232,245), RGBT(148,166,196),
      RGBT(56,189,248), RGBT(125,211,252), RGBT(22,46,70),
      RGBT(225,70,70), RGBT(240,100,100),
      RGBT(28,37,55), RGBT(108,124,150),
      RGBT(52,211,153), RGBT(251,191,36), RGBT(248,113,113), RGBT(245,158,11), RGBT(120,140,170),
      RGBT(6,12,22),
      RGBT(28,38,58), RGBT(33,45,68),
      RGBT(48,62,88), RGBT(16,23,38),
      RGBT(16,23,38), RGBT(37,49,73), RGBT(31,42,63), RGBT(140,160,192), RGBT(110,130,165),
      RGBT(74,88,115), RGBT(105,122,152), RGBT(31,42,63),
      RGBT(8,12,20), RGBT(218,228,244), RGBT(132,150,180), RGBT(98,114,142),
      RGBT(90,225,170), RGBT(250,205,80), RGBT(250,125,125), RGBT(130,195,250),
      RGBT(250,125,125), RGBT(100,180,250), RGBT(60,220,170), RGBT(250,165,165), RGBT(130,200,250) },

    /* 4 高对比 — pure black, maximal contrast (bright rooms / low vision) */
    { L"高对比（黑）",
      RGBT(0,0,0), RGBT(12,12,12), RGBT(64,64,64), RGBT(255,255,255), RGBT(186,186,186),
      RGBT(0,160,255), RGBT(60,196,255), RGBT(0,34,60),
      RGBT(235,30,30), RGBT(255,80,80),
      RGBT(26,26,26), RGBT(130,130,130),
      RGBT(0,232,118), RGBT(255,214,0), RGBT(255,72,72), RGBT(255,170,0), RGBT(180,180,180),
      RGBT(0,0,0),
      RGBT(26,26,26), RGBT(34,34,34),
      RGBT(96,96,96), RGBT(0,0,0),
      RGBT(0,0,0), RGBT(72,72,72), RGBT(40,40,40), RGBT(200,200,200), RGBT(160,160,160),
      RGBT(104,104,104), RGBT(160,160,160), RGBT(52,52,52),
      RGBT(0,0,0), RGBT(255,255,255), RGBT(200,200,200), RGBT(170,170,170),
      RGBT(0,255,130), RGBT(255,225,0), RGBT(255,80,80), RGBT(0,190,255),
      RGBT(255,80,80), RGBT(0,170,255), RGBT(0,230,140), RGBT(255,160,160), RGBT(120,200,255) },
};

static const int kThemeCount = (int)(sizeof(kThemes) / sizeof(kThemes[0]));
static int g_theme = 0;

static COLORREF C_BG, C_CARD, C_LINE, C_TXT, C_SUB;
static COLORREF C_PRIMARY, C_PRIMARY_H, C_PRIM_SOFT, C_DANGER, C_DANGER_H;
static COLORREF C_DISABLED, C_DIS_TXT, C_OK, C_WARN, C_ERR, C_RUN, C_IDLE, C_ON_PRIMARY;
static COLORREF C_CARD_H, C_CARD_H2, C_INPUT_LINE, C_INPUT_BG;
static COLORREF C_CHART_BG, C_CHART_LINE, C_GRID, C_AXIS, C_DASH;
static COLORREF C_CHK_LINE, C_CHK_LINE_H, C_TRACK;
static COLORREF C_LOG_BG, C_LOG_TXT, C_LOG_META, C_LOG_TS;
static COLORREF C_LOG_OK, C_LOG_WARN, C_LOG_ERR, C_LOG_CMD;
static COLORREF C_S_TEMP, C_S_PWR, C_S_UTIL, C_REF_T, C_REF_P;

static void ApplyTheme(int idx)
{
    if (idx < 0 || idx >= kThemeCount) idx = 0;
    g_theme = idx;
    const Theme &t = kThemes[idx];
    C_BG = t.bg;               C_CARD = t.card;         C_LINE = t.line;
    C_TXT = t.txt;             C_SUB = t.sub;
    C_PRIMARY = t.primary;     C_PRIMARY_H = t.primary_h;  C_PRIM_SOFT = t.prim_soft;
    C_DANGER = t.danger;       C_DANGER_H = t.danger_h;
    C_DISABLED = t.disabled;   C_DIS_TXT = t.dis_txt;
    C_OK = t.ok;               C_WARN = t.warn;          C_ERR = t.err;
    C_RUN = t.run;             C_IDLE = t.idle;          C_ON_PRIMARY = t.on_primary;
    C_CARD_H = t.card_h;       C_CARD_H2 = t.card_h2;
    C_INPUT_LINE = t.input_line;  C_INPUT_BG = t.input_bg;
    C_CHART_BG = t.chart_bg;   C_CHART_LINE = t.chart_line;
    C_GRID = t.grid;           C_AXIS = t.axis;          C_DASH = t.dash;
    C_CHK_LINE = t.chk_line;   C_CHK_LINE_H = t.chk_line_h;  C_TRACK = t.track;
    C_LOG_BG = t.log_bg;       C_LOG_TXT = t.log_txt;
    C_LOG_META = t.log_meta;   C_LOG_TS = t.log_ts;
    C_LOG_OK = t.log_ok;       C_LOG_WARN = t.log_warn;
    C_LOG_ERR = t.log_err;     C_LOG_CMD = t.log_cmd;
    C_S_TEMP = t.s_temp;       C_S_PWR = t.s_pwr;         C_S_UTIL = t.s_util;
    C_REF_T = t.ref_t;         C_REF_P = t.ref_p;
}

/* ---------------- ids / kinds ---------------- */
enum {
    ID_MODE_STRESS = 101, ID_MODE_MEMTEST, ID_MODE_FILL, ID_MODE_BENCH, ID_MODE_GFX,
    ID_DUR_1, ID_DUR_5, ID_DUR_10, ID_DUR_30, ID_DUR_60, ID_DUR_120, ID_DUR_4320,
    ID_START, ID_STOP, ID_PRECHECK, ID_EXPORT, ID_OPEN, ID_SHOT
};

/* button visual kinds */
enum { BTN_SECONDARY = 0, BTN_PRIMARY, BTN_DANGER, BTN_CHIP, BTN_MODE };

/* log line kinds */
enum { LK_NORMAL = 0, LK_META, LK_OK, LK_WARN, LK_ERR, LK_CMD };

/* machine state - exactly the five labels the header pill can show */
enum { ST_IDLE = 0, ST_PRECHECK, ST_RUNNING, ST_DONE, ST_FAIL };

struct Button {
    RECT         rc;
    std::wstring label, sub;
    int          id, kind;
    bool         enabled = true, hover = false, selected = false;
};

struct DevInfo {
    int          idx = 0;
    std::wstring name;
    int          cc = 0;
    int          sm = 0;
    double       mb = 0;
};

struct RunRow {
    int          index = 0;
    std::wstring name;
    double       elapsed = 0, t32 = 0, t64 = 0, gi = 0, bw = 0, mem_bad = 0;
    double       peak_t = 0, peak_p = 0, plim = 0, plim_min = 0;
    double       thr_t = 0, thr_p = 0, best32 = 0, best64 = 0, best_int = 0;
    /* fp16 bf16 tf32 fp8 int8 int4; -1 = that load did not run on this card */
    double       low[6] = { 0, 0, 0, 0, 0, 0 };
    long long    errs = 0;
    bool         pass = false;
    std::wstring mode, errmsg;
};

/* one chart / report sample: one per second */
struct Sample { double temp = 0, power = 0, util = 0, clock = 0; int sec = 0; };

#define WM_APP_LOG    (WM_APP + 1)
#define WM_APP_DONE   (WM_APP + 2)
#define WM_APP_METRIC (WM_APP + 3)

/* ---------------- globals ---------------- */
static HINSTANCE  g_inst = nullptr;
static HWND       g_hwnd = nullptr;
static HWND       g_log = nullptr, g_combo = nullptr, g_comboTemp = nullptr,
                  g_comboPwr = nullptr;
static HWND       g_editMin = nullptr, g_editTemp = nullptr;
static HFONT      g_fTitle = nullptr, g_fH2 = nullptr, g_fUI = nullptr, g_fUIb = nullptr,
                  g_fSmall = nullptr, g_fTiny = nullptr, g_fMono = nullptr, g_fNum = nullptr;
static HBRUSH     g_brLog = nullptr;
static HBRUSH     g_brInput = nullptr;      /* face of EDIT / COMBO, follows the skin */
static std::wstring g_exeDir;
static int        g_dpi = 96;
static ULONG_PTR  g_gdiplus = 0;

static std::vector<Button>  g_btns;
static std::vector<DevInfo> g_devs;
static int        g_selGpu = 0;             /* index into g_devs; == size() means "all" */

/* card frames + hit rects */
static RECT g_rcMonCard{0,0,0,0}, g_rcLogCard{0,0,0,0}, g_rcChart{0,0,0,0};
static RECT g_rcChkFp64{0,0,0,0}, g_rcChkPwr{0,0,0,0}, g_rcChkLowp{0,0,0,0};
static RECT g_rcFp64Note{0,0,0,0}, g_rcTempNote{0,0,0,0}, g_rcPwrNote{0,0,0,0};
static RECT g_rcTempLab{0,0,0,0}, g_rcTempUnit{0,0,0,0};
static RECT g_rcEditMinLab{0,0,0,0}, g_rcEditMinBox{0,0,0,0}, g_rcDurHint{0,0,0,0};
static RECT g_rcTempCombo{0,0,0,0}, g_rcEditTempBox{0,0,0,0}, g_rcEditPwrBox{0,0,0,0};
static RECT g_rcPwrCombo{0,0,0,0};
static RECT g_rcLastResult{0,0,0,0};
static RECT g_rcTheme[8]{0,0,0,0};        /* one hit box per skin swatch */
static int  g_themeHover = -1;

static bool       g_fp64 = false;
/* narrow formats: on by default; the CLI skips whatever the card cannot do */
static bool       g_lowp = true;

/* Per-load switches behind the live-performance strip above the log.
 * g_loadMask is the six narrow formats (bit order = LOW_TYPES order in the CLI);
 * g_lowp above stays in sync with it so the old checkbox never lies. */
static bool       g_f32ON = true, g_i64ON = true;
static unsigned   g_loadMask = 0x3Fu;
static const int  PF_N = 9;
static const wchar_t *kPfName[PF_N] = { L"FP32", L"FP64", L"INT64", L"FP16",
                                        L"BF16", L"TF32", L"FP8", L"INT8", L"INT4" };
static const wchar_t *kPfWire[PF_N] = { L"fp32", L"fp64", L"int64", L"fp16",
                                        L"bf16", L"tf32", L"fp8", L"int8", L"int4" };
/* ...but the progress lines abbreviate: "f32 11.8 TFLOPS ... int 2900 GIOPS" */
static const wchar_t *kPfTok[PF_N]  = { L"f32", L"f64", L"int", L"fp16",
                                        L"bf16", L"tf32", L"fp8", L"int8", L"int4" };
static double     g_perf[PF_N] = { 0 };
static bool       g_perfHave[PF_N] = { false };
static RECT       g_rcPerf{0,0,0,0}, g_rcPerfCell[PF_N];
static int        g_perfHover = -1;
static bool       g_chkFp64Hover = false, g_chkPwrHover = false, g_chkLowpHover = false;
static int        g_mode = 0;                /* 0 stress 1 memtest 2 fill 3 bench 4 gfx */
static int        g_durMin = 10;
static int        g_tempLimit = 85;
static bool       g_powerWarn = false;        /* sustained power-cap alarm */
static int        g_powerWarnSec = 10;
static std::wstring g_durHint;                /* inline validation message */
static ULONGLONG  g_durHintUntil = 0;

static HANDLE     g_hProc = nullptr;
static std::atomic<bool> g_running(false);
static std::mutex g_mu;
static std::string g_pending;               /* raw stdout bytes */
static std::wstring g_lineBuf;              /* partial line */
static int        g_state = ST_IDLE;
static int        g_exitCode = 0;
static bool       g_userStopped = false;

/* why the run ended early. An interrupted run is not a result: no report is
 * written, so nothing may be read back from the previous run's files. */
enum { STOP_NONE, STOP_USER, STOP_TEMP, STOP_ECC };
static int        g_stopReason = STOP_NONE;
static std::wstring g_lastStopNote;

static ULONGLONG  g_runStart = 0;
static int        g_runSeconds = 0;
static int        g_runMode = 0;
/* config snapshot taken when the run starts, for the report */
static int        g_cfgSec = 0, g_cfgMode = 0, g_cfgTemp = 85;
static bool       g_cfgFp64 = false, g_cfgLowp = true;
static std::wstring g_cfgLoads;               /* snapshot of the nine chosen loads */

static int        g_warnedTemp = 0;          /* last warning temperature bucket */
static ULONGLONG  g_lastWarn = 0;
static unsigned long long g_eccSeen = 0;

/* sustained power-cap tracking */
static ULONGLONG  g_pwrSince = 0;
static bool       g_pwrWarned = false;

static Metrics    g_met;
static std::vector<int> g_watch;            /* device indices NVML should sample */
/* batch mode grows the monitor card so every GPU gets its own detail row;
 * 0 on a single-card machine, where the original layout is left untouched */
static int        g_multiRows = 0, g_multiExtra = 0;

static std::vector<Sample> g_hist;
static const size_t HIST_MAX = 900;
static double     g_liveMaxT = 0, g_liveMaxP = 0;
static int        g_thrThermal = 0, g_thrPower = 0;   /* seconds with the bit set */
static int        g_pcieGen = 0, g_pcieWidth = 0;     /* best link seen this run */

/* result of the last finished run, drives the badge under the chart */
static bool       g_resValid = false, g_resPass = false, g_resAborted = false;
static std::wstring g_resNote;                 /* why the run was aborted */
static double     g_resPeakT = 0, g_resPeakP = 0, g_resLimit = 0;

/* A gauge is sampled once a second and the report keeps the maximum of those
 * samples; Nvidia cards overshoot the enforced limit for a fraction of a
 * second while boosting, so a peak a few percent above the cap is expected
 * behaviour, not a bad reading. */
static double PeakRefLimit()
{
    double lim = (g_resValid && g_resLimit > 0) ? g_resLimit : g_met.limit;
    return lim > 0 ? lim : 0;
}
static double PeakRefPower()
{
    return g_resValid ? g_resPeakP : g_liveMaxP;
}
static bool   PowerOvershoot()
{
    double lim = PeakRefLimit();
    return lim > 0 && PeakRefPower() > lim + 1.0;
}
static long long  g_resErrs = 0;
static double     g_resThrT = 0, g_resThrP = 0;
static int        g_resMode = 0;

static std::vector<RunRow> g_rows;

/* preflight */
static bool       g_preOk = true, g_preWarn = false;

/* chart geometry, also used by the hover handler */
static int        g_chartN = 0, g_chartX0 = 0, g_chartW = 0;
static double     g_chartMaxT = 100, g_chartMaxP = 100;
static int        g_hoverIdx = -1;
static POINT      g_hoverPt{0,0};

/* ---------------- helpers ---------------- */
static int S(int v) { return MulDiv(v, g_dpi, 96); }

/* A styled combo that has had its visual style stripped still paints its
 * drop-down arrow with DrawFrameControl, which always uses COLOR_BTNFACE -
 * i.e. a light grey slab glued onto a dark card. Nothing we return from
 * WM_CTLCOLOR* reaches that button, so the arrow strip is repainted here, after
 * the control has finished painting itself. */
struct ComboHook { HWND h; WNDPROC old; };
static ComboHook g_comboHooks[8];
static int      g_comboHookN = 0;

static LRESULT CALLBACK ComboSub(HWND h, UINT m, WPARAM w, LPARAM l)
{
    WNDPROC old = DefWindowProcW;
    for (int i = 0; i < g_comboHookN; ++i)
        if (g_comboHooks[i].h == h) { old = g_comboHooks[i].old; break; }

    /* the drop-down list is a separate "ComboLBox" window whose parent is the
     * combo itself, so its WM_CTLCOLORLISTBOX never reaches the main window */
    if (m == WM_CTLCOLORLISTBOX) {
        HDC dc = (HDC)w;
        SetTextColor(dc, C_TXT);
        SetBkColor(dc, C_INPUT_BG);
        return (LRESULT)g_brInput;
    }

    LRESULT r = CallWindowProcW(old, h, m, w, l);
    if (m != WM_PAINT) return r;

    /* paint the arrow strip over whatever the classic combo just drew */
    HDC dc = GetDC(h);
    RECT rc;
    GetClientRect(h, &rc);
    int aw = S(17);
    if (rc.right - rc.left > aw + S(6) && rc.bottom > rc.top + S(4)) {
        RECT ar = { rc.right - aw, rc.top + 1, rc.right - 1, rc.bottom - 1 };
        HBRUSH b = CreateSolidBrush(C_INPUT_BG);
        FillRect(dc, &ar, b);
        DeleteObject(b);

        HPEN ln = CreatePen(PS_SOLID, 1, C_INPUT_LINE);
        HGDIOBJ ol = SelectObject(dc, ln);
        MoveToEx(dc, ar.left, ar.top, nullptr);
        LineTo(dc, ar.left, ar.bottom);
        SelectObject(dc, ol);
        DeleteObject(ln);

        int cx = (ar.left + ar.right) / 2;
        int cy = (ar.top + ar.bottom) / 2;
        int hw = S(4), hh = S(2);
        POINT tri[3] = { { cx - hw, cy - hh }, { cx + hw, cy - hh }, { cx, cy + hh + 1 } };
        HBRUSH tb = CreateSolidBrush(C_SUB);
        HPEN tp = CreatePen(PS_NULL, 0, C_SUB);
        HGDIOBJ ob = SelectObject(dc, tb);
        HGDIOBJ op = SelectObject(dc, tp);
        Polygon(dc, tri, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(tb);
        DeleteObject(tp);
    }
    ReleaseDC(h, dc);
    return r;
}

static void HookCombo(HWND h)
{
    if (!h || g_comboHookN >= 8) return;
    for (int i = 0; i < g_comboHookN; ++i)
        if (g_comboHooks[i].h == h) return;
    WNDPROC old = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)ComboSub);
    if (!old) return;
    g_comboHooks[g_comboHookN].h = h;
    g_comboHooks[g_comboHookN].old = old;
    ++g_comboHookN;
}

static std::wstring Fmt(const wchar_t *fmt, ...)
{
    wchar_t buf[2048];
    va_list ap; va_start(ap, fmt);
    _vsnwprintf_s(buf, 2048, _TRUNCATE, fmt, ap);
    va_end(ap);
    return buf;
}

static std::wstring ExeDir()
{
    wchar_t buf[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s(buf);
    size_t p = s.find_last_of(L'\\');
    return (p == std::wstring::npos) ? s : s.substr(0, p);}

/* Full path of this exe. The console tool is no longer a second file: the GUI
 * re-launches itself with --cli, so there is nothing to lose on the way to a
 * customer machine. */
static std::wstring SelfExe()
{
    wchar_t buf[2048] = {0};
    DWORD n = GetModuleFileNameW(nullptr, buf, 2048);
    return std::wstring(buf, n);
}

static std::wstring WideFromBytes(const std::string &s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static std::wstring TrimRight(std::wstring s)
{
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\r')) s.pop_back();
    return s;
}

static std::wstring Trim(std::wstring s)
{
    s = TrimRight(s);
    size_t i = 0;
    while (i < s.size() && s[i] == L' ') ++i;
    return s.substr(i);
}

static const wchar_t *ArchName(int cc)
{
    switch (cc) {
    case 35: case 37:            return L"Kepler";
    case 50: case 52: case 53:   return L"Maxwell";
    case 60: case 61: case 62:   return L"Pascal";
    case 70:                     return L"Volta";
    case 75:                     return L"Turing";
    case 80: case 86: case 87:   return L"Ampere";
    case 89:                     return L"Ada Lovelace";
    case 90:                     return L"Hopper";
    case 100: case 101:          return L"Blackwell (数据中心)";
    case 103:                    return L"Blackwell Ultra";
    case 120: case 121:          return L"Blackwell";
    default:                     return L"未知架构";
    }
}

static bool IsDatacenterCard(const std::wstring &n)
{
    static const wchar_t *k[] = { L"A100", L"A800", L"A30", L"H100", L"H800", L"H200",
                                  L"GH200", L"B200", L"GB200", L"B300", L"V100", L"L40",
                                  L"L4 ", L"TESLA", L"Tesla" };
    for (auto s : k)
        if (n.find(s) != std::wstring::npos) return true;
    return false;
}

/* long label (UI) and short tag (command line / report) */
static const wchar_t *ModeName(int m)
{
    static const wchar_t *z[] = { L"算力稳定性烤机", L"显存坏块寻址校验",
                                  L"显存带宽填充测试", L"基准性能跑分（FP32）",
                                  L"3D 图形压力测试" };
    return (m >= 0 && m < 5) ? z[m] : z[0];
}
static const wchar_t *ModeTag(int m)
{
    static const wchar_t *e[] = { L"stress", L"memtest", L"fill", L"bench", L"gfx" };
    return (m >= 0 && m < 5) ? e[m] : e[0];
}

static const wchar_t *StateText(int st)
{
    switch (st) {
    case ST_PRECHECK: return L"前置自检中";
    case ST_RUNNING:  return L"测试运行中";
    case ST_DONE:     return L"\x2713 测试通过";     /* check mark */
    case ST_FAIL:     return L"\x2715 测试失败";     /* multiplication x */
    default:          return L"空闲";
    }
}

static COLORREF StateColor(int st)
{
    switch (st) {
    case ST_PRECHECK: return C_PRIMARY;
    case ST_RUNNING:  return C_RUN;
    case ST_DONE:     return C_OK;
    case ST_FAIL:     return C_ERR;
    default:          return C_IDLE;
    }
}

static COLORREF BlendToWhite(COLORREF c, int keep)   /* keep/8 of the colour, rest = card */
{
    /* blend toward the CARD colour, not toward white: on a dark theme a pill
     * filled with "80% white + accent" is a pastel block with bright text on
     * top of it - unreadable. Against the card colour it stays a tint. */
    int rr = (GetRValue(c) * keep + GetRValue(C_CARD) * (8 - keep)) / 8;
    int gg = (GetGValue(c) * keep + GetGValue(C_CARD) * (8 - keep)) / 8;
    int bb = (GetBValue(c) * keep + GetBValue(C_CARD) * (8 - keep)) / 8;
    return RGB(rr, gg, bb);
}

/* ---------------- process capture ---------------- */
static void LogLine(const std::wstring &text, int kind);   /* fwd: RunCapture waits for it */
static std::string RunCapture(const std::wstring &cmd, DWORD timeoutMs)
{
    /* Output goes straight into a temp file: no pipe, no cmd.exe. Pipes were
     * losing the child's output, and shelling out to cmd.exe got the whole
     * process refused (exit code 5) by the security layer on this box, which
     * made every preflight after the first one report "cannot read output".
     * With a file the child writes and exits on its own, and partial output
     * survives even if it dies. */
    std::string out;
    for (int attempt = 0; attempt < 3; ++attempt) {
        wchar_t dir[MAX_PATH] = { 0 }, tmp[MAX_PATH] = { 0 };
        if (!GetTempPathW(MAX_PATH, dir)) break;
        if (!GetTempFileNameW(dir, L"gps", 0, tmp)) break;
        DeleteFileW(tmp);

        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa); sa.lpSecurityDescriptor = nullptr; sa.bInheritHandle = TRUE;

        HANDLE fo = CreateFileW(tmp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (fo == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); break; }
        HANDLE ni = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                &sa, OPEN_EXISTING, 0, nullptr);

        STARTUPINFOW si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = fo;
        si.hStdError = fo;
        si.hStdInput = (ni == INVALID_HANDLE_VALUE) ? nullptr : ni;

        std::wstring c = cmd;
        std::vector<wchar_t> cmdline(c.begin(), c.end());
        cmdline.push_back(0);

        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));
        if (!CreateProcessW(nullptr, &cmdline[0], nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW, nullptr, g_exeDir.c_str(), &si, &pi)) {
            DWORD e = GetLastError();
            if (ni != INVALID_HANDLE_VALUE) CloseHandle(ni);
            CloseHandle(fo);
            DeleteFileW(tmp);
            LogLine(Fmt(L"[x] 无法启动测试进程（本程序自身，错误码 %lu）", e), LK_ERR);
            break;
        }
        if (ni != INVALID_HANDLE_VALUE) CloseHandle(ni);
        CloseHandle(fo);            /* the child keeps its own handle to the file */

        DWORD ec = 0;
        if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_TIMEOUT)
            TerminateProcess(pi.hProcess, 1);
        GetExitCodeProcess(pi.hProcess, &ec);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        FILE *f = _wfopen(tmp, L"rb");
        if (f) {
            char buf[4096];
            size_t got = 0;
            while ((got = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, got);
            fclose(f);
        }
        DeleteFileW(tmp);

        if (!out.empty()) break;
        if (ec != 0)
            LogLine(Fmt(L"[x] 测试进程启动后立即退出（退出码 %lu），没有任何输出", ec), LK_ERR);
        Sleep(700);
    }
    return out;
}

/* ---------------- log (RichEdit) ---------------- */
static COLORREF LogColor(int kind)
{
    switch (kind) {
    case LK_META: return C_LOG_META;
    case LK_OK:   return C_LOG_OK;
    case LK_WARN: return C_LOG_WARN;
    case LK_ERR:  return C_LOG_ERR;
    case LK_CMD:  return C_LOG_CMD;
    default:      return C_LOG_TXT;
    }
}

static bool LogFollows()
{
    if (!g_log) return true;
    int first = (int)SendMessageW(g_log, EM_GETFIRSTVISIBLELINE, 0, 0);
    int lines = (int)SendMessageW(g_log, EM_GETLINECOUNT, 0, 0);
    RECT rc; GetClientRect(g_log, &rc);
    int lh = S(17);
    int vis = lh > 0 ? rc.bottom / lh : 20;
    return first + vis + 2 >= lines;
}

static void LogInsert(const std::wstring &s, COLORREF col, bool scroll)
{
    if (!g_log || s.empty()) return;

    /* keep the control bounded on a 72-hour run */
    int len = GetWindowTextLengthW(g_log);
    if (len > 420000) {
        CHARRANGE del = { 0, 120000 };
        SendMessageW(g_log, EM_EXSETSEL, 0, (LPARAM)&del);
        SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)L"");
    }

    CHARRANGE end = { -1, -1 };
    SendMessageW(g_log, EM_EXSETSEL, 0, (LPARAM)&end);

    CHARFORMAT2W cf;
    ZeroMemory(&cf, sizeof(cf));
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = col;
    SendMessageW(g_log, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)s.c_str());

    if (scroll) SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
}

static void LogLine(const std::wstring &text, int kind)
{
    if (!g_log) return;
    bool follow = LogFollows();

    time_t t; time(&t);
    struct tm lt;
    localtime_s(&lt, &t);
    wchar_t ts[24];
    swprintf(ts, 24, L"%02d:%02d:%02d  ", lt.tm_hour, lt.tm_min, lt.tm_sec);

    /* Two appends (timestamp, then the coloured body) plus a scroll each time
     * meant the tail of the log visibly hopped twice per line. Redraw is turned
     * off for the whole line and the control is painted once at the end. */
    SendMessageW(g_log, WM_SETREDRAW, FALSE, 0);
    LogInsert(ts, C_LOG_TS, false);
    LogInsert(text + L"\r\n", LogColor(kind), false);
    if (follow) {
        CHARRANGE end = { -1, -1 };
        SendMessageW(g_log, EM_EXSETSEL, 0, (LPARAM)&end);
        SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
    }
    SendMessageW(g_log, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_log, nullptr, FALSE);
}

static void LogText(const std::wstring &text, int kind)
{
    size_t i = 0;
    while (i <= text.size()) {
        size_t j = text.find(L'\n', i);
        std::wstring line = (j == std::wstring::npos) ? text.substr(i) : text.substr(i, j - i);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) LogLine(line, kind);
        if (j == std::wstring::npos) break;
        i = j + 1;
    }
}

/* Classify one line coming from gpustress.exe. The console output was written
 * for a terminal; here the same words decide the colour: white normal, yellow
 * warning, red error. */
static int ClassifyCliLine(const std::wstring &s, int state)
{
    if (s.find(L"FAIL") != std::wstring::npos ||
        s.find(L" BAD ") != std::wstring::npos ||
        s.find(L"mismatch") != std::wstring::npos ||
        s.find(L"failed") != std::wstring::npos ||
        s.find(L"[x]") != std::wstring::npos ||
        s.find(L"FAILED") != std::wstring::npos) return LK_ERR;

    if (s.find(L"preflight:") != std::wstring::npos)
        return s.find(L"all clear") != std::wstring::npos ||
               s.find(L"OK with")   != std::wstring::npos ? LK_OK : LK_ERR;

    if (s.rfind(L"OK   ", 0) == 0 || s.find(L"verdict PASS") != std::wstring::npos ||
        s.rfind(L"[ok]", 0) == 0 || s.find(L"完成：校验通过") != std::wstring::npos)
        return LK_OK;

    if (s.rfind(L"WARN", 0) == 0 || s.find(L"[!]") != std::wstring::npos ||
        s.find(L"skipped") != std::wstring::npos ||
        s.find(L"would not hold") != std::wstring::npos ||
        s.find(L"JIT") != std::wstring::npos ||
        (s.find(L"thermal-throttle") != std::wstring::npos &&
         s.find(L"thermal-throttle 0") == std::wstring::npos) ||
        s.find(L"警告") != std::wstring::npos)
        return LK_WARN;

    if (s.rfind(L"===", 0) == 0) return state == ST_DONE ? LK_OK : LK_WARN;
    return LK_NORMAL;
}

/* CLI prints one progress line per second. Over a 72-hour run that is a quarter
 * of a million lines, so keep at most one every 8 seconds; everything else
 * (pattern results, verdicts, errors) always goes through. */
static ULONGLONG g_lastProgress = 0;
/* the six narrow-format numbers only appear on the "lowp ..." line, and the CLI
 * emits it once every 3 s while the f32 line comes every second - sharing one
 * gate meant f32 always won the slot and the low numbers never showed up in the
 * window. Give them their own bucket. */
static ULONGLONG g_lastLow = 0;

static bool IsProgressLine(const std::wstring &s)
{
    if (s.size() < 4 || s[0] != L'[') return false;
    return s.find(L"f32 ") != std::wstring::npos ||
           s.find(L"lowp ") != std::wstring::npos ||
           s.find(L"memtest pass") != std::wstring::npos ||
           s.find(L"gfx ") != std::wstring::npos ||
           s.find(L"fill ") != std::wstring::npos;
}

static bool LoadOn(int i)
{
    if (i == 0) return g_f32ON;
    if (i == 1) return g_fp64;
    if (i == 2) return g_i64ON;
    return (g_loadMask & (1u << (i - 3))) != 0;
}

/* comma separated wire names of the loads that are on - also the report's
 * "load whitelist" column, so a report always says which nine were selected */
static std::wstring LoadsList()
{
    std::wstring list;
    for (int i = 0; i < PF_N; ++i) {
        if (!LoadOn(i)) continue;
        if (!list.empty()) list += L",";
        list += kPfWire[i];
    }
    return list;
}

static void PerfReset()
{
    for (int i = 0; i < PF_N; ++i) { g_perf[i] = 0; g_perfHave[i] = false; }
}

/* The strip above the log reads the same numbers the log lines carry:
 *   [  2s][0] 65 C 76 W 2415 MHz  f32 11.56 TFLOPS  f64 0.00  int 2772.7 GIOPS  err 0
 *   [  3s][0] lowp fp16 7.55 bf16 9.39 tf32 1.64 fp8 0.76 TFLOPS | int8 13.65 TOPS
 * Walking the tokens keeps it independent of which loads happened to be enabled. */
static void ScanPerf(const std::wstring &line)
{
    if (line.find(L" TFLOPS") == std::wstring::npos &&
        line.find(L" GIOPS")  == std::wstring::npos &&
        line.find(L" TOPS")   == std::wstring::npos)
        return;
    size_t p = 0;
    while (p < line.size()) {
        while (p < line.size() && (line[p] == L' ' || line[p] == L'|' || line[p] == L',')) ++p;
        size_t q = p;
        while (q < line.size() && line[q] != L' ' && line[q] != L'|' && line[q] != L',') ++q;
        if (q == p) break;
        std::wstring tok = line.substr(p, q - p);
        p = q;
        int slot = -1;
        for (int i = 0; i < PF_N; ++i)
            if (tok == kPfTok[i]) { slot = i; break; }
        if (slot < 0) continue;
        while (p < line.size() && line[p] == L' ') ++p;
        if (p >= line.size()) break;
        wchar_t *end = nullptr;
        double v = wcstod(line.c_str() + p, &end);
        if (end == line.c_str() + p) continue;
        g_perf[slot] = v;
        g_perfHave[slot] = true;
        p = (size_t)(end - line.c_str());
    }
}

/* short unit tokens keep nine numbers readable in one row */
static std::wstring PfFmt(int i)
{
    if (i == 2)            return Fmt(L"%.0f GO", g_perf[i]);
    if (i == 7 || i == 8)  return Fmt(L"%.2f TO", g_perf[i]);
    return Fmt(L"%.2f TF", g_perf[i]);
}

static void FeedOutput(const std::string &bytes)
{
    std::wstring w = WideFromBytes(bytes);
    if (w.empty()) return;
    g_lineBuf += w;

    for (;;) {
        size_t nl = g_lineBuf.find(L'\n');
        if (nl == std::wstring::npos) break;
        std::wstring line = g_lineBuf.substr(0, nl);
        g_lineBuf.erase(0, nl + 1);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty()) continue;
        line = TrimRight(line);

        if (IsProgressLine(line)) {
            ULONGLONG now = GetTickCount64();
            if (line.find(L"lowp ") != std::wstring::npos) {
                if (now - g_lastLow < 12000) continue;
                g_lastLow = now;
            } else {
                if (now - g_lastProgress < 8000) continue;
                g_lastProgress = now;
            }
        }
        ScanPerf(line);
        LogLine(line, ClassifyCliLine(line, g_state));
    }
}

static void SetState(int st)
{
    g_state = st;
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

/* ---------------- device discovery ---------------- */
static void ParseGpuList()
{
    g_devs.clear();
    std::string out = RunCapture(L"\"" + SelfExe() + L"\" --cli -l", 8000);
    std::wstring w = WideFromBytes(out);

    size_t i = 0;
    while (i < w.size()) {
        size_t nl = w.find(L'\n', i);
        std::wstring line = (nl == std::wstring::npos) ? w.substr(i) : w.substr(i, nl - i);
        i = (nl == std::wstring::npos) ? w.size() : nl + 1;
        line = Trim(line);

        /* "  [0] NVIDIA GeForce RTX 4060 Laptop GPU  sm_89  24 SM  8188 MB" */
        size_t br = line.find(L"] ");
        if (br == std::wstring::npos || line.find(L'[', 0) != 0) continue;

        DevInfo d;
        d.idx = _wtoi(line.c_str() + 1);
        std::wstring rest = line.substr(br + 2);

        size_t smp = rest.find(L"  sm_");
        if (smp == std::wstring::npos) continue;
        d.name = TrimRight(rest.substr(0, smp));

        std::wstring nums = rest.substr(smp + 2);
        int cc = 0, sm = 0;
        double mb = 0;
        if (swscanf(nums.c_str(), L"sm_%d %d SM %lf MB", &cc, &sm, &mb) >= 2) {
            d.cc = cc; d.sm = sm; d.mb = mb;
            g_devs.push_back(d);
        }
    }

    if (g_devs.empty()) {
        DevInfo d;
        d.idx = 0;
        d.name = L"未检测到显卡";
        g_devs.push_back(d);
    }
    if (g_selGpu > (int)g_devs.size()) g_selGpu = 0;

    /* NVML watch list follows the selection */
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_watch.clear();
        bool all = (g_selGpu >= (int)g_devs.size());
        if (all)
            for (size_t k = 0; k < g_devs.size(); ++k) g_watch.push_back(g_devs[k].idx);
        else
            g_watch.push_back(g_devs[g_selGpu].idx);
    }
}

static void FillCombo()
{
    if (!g_combo) return;
    SendMessageW(g_combo, CB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_devs.size(); ++i) {
        std::wstring t = Fmt(L"GPU %d ｜ %s", g_devs[i].idx, g_devs[i].name.c_str());
        SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)t.c_str());
    }
    if (g_devs.size() > 1) {
        std::wstring t = Fmt(L"全部 %d 张 GPU ｜ 批量测试", (int)g_devs.size());
        SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)t.c_str());
    }
    SendMessageW(g_combo, CB_SETCURSEL, g_selGpu, 0);
}

/* ---------------- summary parsing (last.csv) ---------------- */
static std::vector<std::wstring> SplitCsv(const std::wstring &line)
{
    std::vector<std::wstring> out;
    std::wstring cur;
    bool q = false;
    for (size_t i = 0; i < line.size(); ++i) {
        wchar_t c = line[i];
        if (q) {
            if (c == L'"') {
                if (i + 1 < line.size() && line[i + 1] == L'"') { cur += L'"'; ++i; }
                else q = false;
            } else cur += c;
        } else if (c == L'"') {
            q = true;
        } else if (c == L',') {
            out.push_back(cur); cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

static void LoadSummary()
{
    g_rows.clear();
    std::wstring path = g_exeDir + L"\\last.csv";
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f) return;

    std::string data;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    fclose(f);

    std::wstring w = WideFromBytes(data);

    std::vector<std::wstring> lines;
    size_t i = 0;
    while (i < w.size()) {
        size_t nl = w.find(L'\n', i);
        std::wstring line = (nl == std::wstring::npos) ? w.substr(i) : w.substr(i, nl - i);
        i = (nl == std::wstring::npos) ? w.size() : nl + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    if (lines.size() < 2) return;

    for (size_t k = 1; k < lines.size(); ++k) {
        auto c = SplitCsv(lines[k]);
        if (c.size() < 23) continue;
        RunRow r;
        r.index  = _wtoi(c[0].c_str());
        r.name   = c[1];
        r.elapsed= _wtof(c[5].c_str());
        r.t32    = _wtof(c[6].c_str());
        r.t64    = _wtof(c[7].c_str());
        r.gi     = _wtof(c[8].c_str());
        r.bw     = _wtof(c[9].c_str());
        r.errs   = _wtoi64(c[10].c_str());
        r.peak_t = _wtof(c[11].c_str());
        r.peak_p = _wtof(c[12].c_str());
        r.plim   = _wtof(c[13].c_str());
        r.plim_min = _wtof(c[14].c_str());
        r.thr_t  = _wtof(c[17].c_str());
        r.thr_p  = _wtof(c[18].c_str());
        r.pass   = (c[20] == L"PASS");
        r.errmsg = (c.size() > 21) ? c[21] : L"";
        r.mode   = (c.size() > 22) ? c[22] : L"";
        r.mem_bad= (c.size() > 23) ? _wtof(c[23].c_str()) : 0;
        r.best32 = (c.size() > 24) ? _wtof(c[24].c_str()) : 0;
        r.best64 = (c.size() > 25) ? _wtof(c[25].c_str()) : 0;
        r.best_int = (c.size() > 26) ? _wtof(c[26].c_str()) : 0;
        for (int q = 0; q < 6; ++q)
            if (c.size() > (size_t)(27 + q)) r.low[q] = _wtof(c[27 + q].c_str());
        g_rows.push_back(r);
    }
}

/* ---------------- metrics thread ---------------- */
static void MetricsLoop()
{
    for (;;) {
        Sleep(1000);
        std::vector<int> idx;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            idx = g_watch;
        }
        Metrics m;
        nvml_snapshot(idx.empty() ? nullptr : idx.data(), (int)idx.size(), m);
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_met = m;
        }
        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_METRIC, 0, 0);
    }
}

/* ---------------- run control ---------------- */
static bool AnyOtherInstance()
{
    static HANDLE once = nullptr;
    if (once) return false;
    once = CreateMutexW(nullptr, TRUE, L"Local\\gpustress_gui_singleton");
    return once && GetLastError() == ERROR_ALREADY_EXISTS;
}

static void SetRunningUI(bool running)
{
    for (size_t i = 0; i < g_btns.size(); ++i) {
        Button &b = g_btns[i];
        if (b.id == ID_STOP)          b.enabled = running;
        else if (b.id == ID_EXPORT || b.id == ID_OPEN || b.id == ID_SHOT ||
                 b.id == ID_PRECHECK) b.enabled = true;
        else                          b.enabled = !running;
    }
    if (g_editMin)  EnableWindow(g_editMin, !running);
    if (g_editTemp) EnableWindow(g_editTemp, !running);
    if (g_comboPwr) EnableWindow(g_comboPwr, !running);
    if (g_combo)     EnableWindow(g_combo, !running);
    if (g_comboTemp) EnableWindow(g_comboTemp, !running);
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

/* ---------------- preflight ---------------- */
static bool RunPreflight(bool verbose)
{
    std::string pre = RunCapture(L"\"" + SelfExe() + L"\" --cli --preflight", 15000);
    if (pre.empty()) {
        /* The check itself failing (child refused to start / output lost) is not
         * the same verdict as a FAIL line: the driver may be perfectly fine and
         * the test itself will report its own errors. Warn instead of blocking,
         * so a flaky spawn does not lock the tool. */
        g_preOk = true; g_preWarn = true;
        if (verbose) {
            LogLine(L"[!] 读不到测试进程的输出（进程可能被安全软件拦下）", LK_WARN);
            LogLine(L"[!] 自检无法完成，但测试仍可继续；若开始后立刻失败，请看返回的错误码", LK_WARN);
        }
        return true;
    }

    std::wstring w = WideFromBytes(pre);
    bool ok = true, warn = false;
    size_t i = 0;
    while (i < w.size()) {
        size_t nl = w.find(L'\n', i);
        std::wstring line = (nl == std::wstring::npos) ? w.substr(i) : w.substr(i, nl - i);
        i = (nl == std::wstring::npos) ? w.size() : nl + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line == L"preflight") continue;

        int k = LK_NORMAL;
        if (line.rfind(L"OK   ", 0) == 0)      k = LK_OK;
        else if (line.rfind(L"WARN", 0) == 0) { k = LK_WARN; warn = true; }
        else if (line.rfind(L"FAIL", 0) == 0) { k = LK_ERR;  ok = false; }
        else if (line.rfind(L"preflight:", 0) == 0) {
            if (line.find(L"all clear") != std::wstring::npos) k = LK_OK;
            else if (line.find(L"OK with") != std::wstring::npos) { k = LK_WARN; warn = true; }
            else { k = LK_ERR; ok = false; }
        }
        if (verbose) LogLine(line, k);
    }

    g_preOk = ok;
    g_preWarn = warn;
    if (verbose) {
        if (!ok)          LogLine(L"前置自检：发现问题，已阻止本次测试", LK_ERR);
        else if (warn)    LogLine(L"前置自检：通过（有告警，见上方 WARN 行）", LK_WARN);
        else              LogLine(L"前置自检：全部通过", LK_OK);
    }
    return ok;
}

static void StartRun(int mode, int seconds)
{
    if (g_running) return;

    /* one file: the console tool is this very exe, re-launched with --cli */
    std::wstring exe = SelfExe();
    if (exe.empty()) {
        MessageBoxW(g_hwnd, L"取不到本程序的路径，无法启动测试。", L"启动失败", MB_ICONERROR);
        return;
    }

    /* preflight gate: a broken driver or a card that cannot load the kernel must
     * be caught here, not 3 minutes into a burn-in */
    {
        SetState(ST_PRECHECK);
        UpdateWindow(g_hwnd);
        LogLine(L"运行前置自检…", LK_META);
        bool ok = RunPreflight(true);
        if (!ok) {
            SetState(ST_FAIL);
            MessageBoxW(g_hwnd,
                        L"前置自检未通过，测试没有开始。\n\n"
                        L"请看日志里的 FAIL 行：常见原因是驱动版本过低、\n"
                        L"显卡被独占（挖矿/渲染进程还在跑），或程序文件被安全软件拦截。",
                        L"前置自检失败", MB_ICONERROR);
            SetState(ST_IDLE);
            return;
        }
    }

    std::wstring cmd = L"\"" + exe + L"\" --cli";
    cmd += Fmt(L" -t %d", seconds);
    /* the 3D mode is Direct3D only: no VRAM reservation and no CUDA loads */
    const bool gfx = (mode == 4);
    if (!gfx) cmd += L" -m 80";
    cmd += Fmt(L" --mode %s", ModeTag(mode));
    /* Nine switches, two ways to say them: keep the old familiar flags while the
     * selection is the usual one, fall back to --loads the moment it is not. */
    if (!gfx) {
        if (g_f32ON && g_i64ON && g_loadMask == 0x3Fu) {
            cmd += g_fp64 ? L" --fp64" : L" --no-fp64";
            cmd += L" --lowp";
        } else {
            cmd += L" --loads " + LoadsList();
        }
    }
    cmd += L" --json report.json --csv last.csv";
    /* a single card: pin it. all cards: let the tool take everything */
    if (g_selGpu < (int)g_devs.size() && g_devs.size() > 1)
        cmd += Fmt(L" -g %d", g_devs[g_selGpu].idx);

    LogLine(L"", LK_NORMAL);
    LogInsert(L"$ " + cmd + L"\r\n", C_LOG_CMD, true);

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa); sa.lpSecurityDescriptor = nullptr; sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        LogLine(L"[x] 创建管道失败", LK_ERR);
        return;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr; si.hStdError = wr; si.hStdInput = nullptr;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    std::vector<wchar_t> cmdline(cmd.begin(), cmd.end());
    cmdline.push_back(0);

    if (!CreateProcessW(nullptr, &cmdline[0], nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW, nullptr, g_exeDir.c_str(), &si, &pi)) {
        CloseHandle(rd); CloseHandle(wr);
        LogLine(Fmt(L"[x] 启动失败，错误码 %lu", GetLastError()), LK_ERR);
        SetState(ST_FAIL);
        return;
    }
    CloseHandle(wr);

    g_hProc = pi.hProcess;
    CloseHandle(pi.hThread);
    g_running = true;
    g_userStopped = false;
    g_stopReason = STOP_NONE;
    g_lastStopNote.clear();
    g_exitCode = 0;
    g_runMode = mode;
    g_runSeconds = seconds;
    g_runStart = GetTickCount64();
    g_lineBuf.clear();
    g_hist.clear();
    g_eccSeen = g_met.ecc_unc;
    g_warnedTemp = 0;
    g_lastWarn = 0;
    g_lastProgress = 0;
    g_lastLow = 0;
    PerfReset();
    g_liveMaxT = g_liveMaxP = 0;
    g_thrThermal = g_thrPower = 0;
    g_pcieGen = g_met.pcie_gen; g_pcieWidth = g_met.pcie_width;
    g_pwrSince = 0;
    g_pwrWarned = false;
    g_hoverIdx = -1;
    g_resValid = false;
    g_resAborted = false;
    g_resNote.clear();
    /* report config snapshot */
    g_cfgSec = seconds;
    g_cfgMode = mode;
    g_cfgFp64 = g_fp64;
    g_cfgLowp = g_lowp;
    g_cfgLoads = LoadsList();
    g_cfgTemp = g_tempLimit;

    SetState(ST_RUNNING);
    SetRunningUI(true);

    std::wstring port = g_selGpu < (int)g_devs.size() && g_devs.size() > 1
                        ? Fmt(L"GPU %d", g_devs[g_selGpu].idx)
                        : Fmt(L"%d 张 GPU", (int)g_devs.size());
    LogLine(Fmt(L"开始%s · %s · %d 分钟 · 温度保护 %d ℃%s",
                ModeName(mode), port.c_str(), (seconds + 59) / 60, g_tempLimit,
                g_powerWarn ? L" · 功耗触顶告警开" : L""), LK_META);

    HANDLE hRead = rd;
    HANDLE hProc = pi.hProcess;
    std::thread([hRead, hProc]() {
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(hRead, buf, sizeof(buf) - 1, &n, nullptr) && n > 0) {
            buf[n] = 0;
            { std::lock_guard<std::mutex> lk(g_mu); g_pending.append(buf, n); }
            PostMessageW(g_hwnd, WM_APP_LOG, 0, 0);
        }
        WaitForSingleObject(hProc, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(hProc, &code);
        CloseHandle(hRead);
        PostMessageW(g_hwnd, WM_APP_DONE, (WPARAM)code, 0);
    }).detach();
}

static void StopRun(int reason = STOP_USER)
{
    if (!g_hProc) return;
    if (g_stopReason == STOP_NONE) g_stopReason = reason;
    g_userStopped = true;
    TerminateProcess(g_hProc, 1);
    if (reason == STOP_USER)
        LogLine(L"[!] 已手动停止（测试未完成，本次不写报告）", LK_WARN);
}

/* ---------------- export ---------------- */
static std::wstring NowStamp(const wchar_t *fmt)
{
    time_t t; time(&t);
    struct tm lt;
    localtime_s(&lt, &t);
    wchar_t b[96] = {0};
    wcsftime(b, 96, fmt, &lt);
    return b;
}

static void Utf8Write(FILE *f, const std::wstring &s)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return;
    std::string o(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &o[0], n, nullptr, nullptr);
    fwrite(o.data(), 1, o.size(), f);
}

static const DevInfo &CurDev()
{
    static DevInfo dummy;
    if (g_devs.empty()) return dummy;
    if (g_selGpu >= (int)g_devs.size()) return g_devs[0];
    return g_devs[g_selGpu];
}

/* One row per card appended to the long-lived ledger. */
static void AppendLedger(const std::wstring &stamp){
    if (g_rows.empty()) return;
    std::wstring path = g_exeDir + L"\\验收记录.csv";
    bool exists = (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES);

    FILE *f = _wfopen(path.c_str(), L"ab");
    if (!f) return;
    if (!exists) {
        const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
        fwrite(bom, 1, 3, f);
        const char *hdr = "时间,显卡,模式,时长s,FP32_TFLOPS,FP64_TFLOPS,INT64_GIOPS,带宽_GBs,"
                          "峰值温度C,本次最高功耗W,本次上限W,热降频秒数,功耗触顶秒数,错误数,显存坏字,结论,FP16_TFLOPS,BF16_TFLOPS,TF32_TFLOPS,FP8_TFLOPS,INT8_TOPS,INT4_TOPS\r\n";
        fwrite(hdr, 1, strlen(hdr), f);
    }
    for (const auto &r : g_rows) {
        char name[512], mode[64], stampA[64] = {0};
        WideCharToMultiByte(CP_UTF8, 0, r.name.c_str(), -1, name, sizeof name, nullptr, nullptr);
        WideCharToMultiByte(CP_UTF8, 0, r.mode.c_str(), -1, mode, sizeof mode, nullptr, nullptr);
        std::wstring sw = stamp.empty() ? NowStamp(L"%Y-%m-%d %H:%M:%S") : stamp;
        WideCharToMultiByte(CP_UTF8, 0, sw.c_str(), -1, stampA, sizeof stampA, nullptr, nullptr);
        char line[1024];
        snprintf(line, sizeof line,
                 "%s,\"%s\",%s,%.0f,%.2f,%.2f,%.1f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%lld,%.0f,%s,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\r\n",
                 stampA, name, mode, r.elapsed, r.t32, r.t64, r.gi, r.bw,
                 r.peak_t, r.peak_p, r.plim, r.thr_t, r.thr_p, r.errs, r.mem_bad,
                 r.pass ? "PASS" : "FAIL",
                 r.low[0], r.low[1], r.low[2], r.low[3], r.low[4], r.low[5]);
        fwrite(line, 1, strlen(line), f);
    }
    fclose(f);
}

/* The four fixed blocks the acceptance report has to contain. */
static std::wstring BuildReportCsv(const std::wstring &stamp, bool appendLedgerAlready)
{
    (void)appendLedgerAlready;
    std::wstring path = g_exeDir + L"\\报告-" +
                        NowStamp(L"%Y%m%d-%H%M%S") + L".csv";
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) return std::wstring();

    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    fwrite(bom, 1, 3, f);

    const DevInfo &d = CurDev();
    Utf8Write(f, L"# 1 显卡基础信息\r\n");
    Utf8Write(f, L"编号,型号,架构,SM数,显存GB,本次上限W,PCIe当前/最大\r\n");
    /* one row per card that took part in the run, same set as "# 3 汇总结果".
     * A batch report must not describe N GPUs with the spec line of just one. */
    std::vector<int> reportIdx;
    if (g_selGpu >= (int)g_devs.size() && g_devs.size() > 1) {
        for (const auto &x : g_devs) reportIdx.push_back(x.idx);
    } else if (!g_devs.empty()) {
        reportIdx.push_back(d.idx);
    }
    for (size_t i = 0; i < reportIdx.size(); ++i) {
        const DevInfo *p = nullptr;
        for (const auto &x : g_devs)
            if (x.idx == reportIdx[i]) { p = &x; break; }
        if (!p) continue;
        double lim = 0;
        int gen = g_pcieGen, width = g_pcieWidth;
        int genMax = g_met.pcie_gen_max, widthMax = g_met.pcie_width_max;
        if (i < g_met.gpu.size()) {
            const CardMet &c = g_met.gpu[i];
            lim = c.limit > 0 ? c.limit : c.def_limit;
            if (c.pcie_gen > 0)  { gen = c.pcie_gen; width = c.pcie_width; }
            if (c.pcie_gen_max > 0) { genMax = c.pcie_gen_max; widthMax = c.pcie_width_max; }
        }
        if (lim <= 0) lim = g_met.limit;
        std::wstring pcieCell = gen > 0 ? Fmt(L"Gen%d x%d", gen, width) : std::wstring(L"—");
        if (genMax > 0) pcieCell += Fmt(L" / Gen%d x%d", genMax, widthMax);
        Utf8Write(f, Fmt(L"%d,\"%s\",%s,%d,%.1f,%.0f,%s\r\n",
                         p->idx, p->name.c_str(), ArchName(p->cc), p->sm,
                         p->mb / 1024.0, lim, pcieCell.c_str()));
    }
    Utf8Write(f, L"\r\n");

    Utf8Write(f, L"# 2 测试配置\r\n");
    Utf8Write(f, L"测试类型,时长s,FP64,低精度负载,负载白名单,温度保护阈值C,功耗触顶告警\r\n");
    Utf8Write(f, Fmt(L"%s,%d,%s,%s,\"%s\",%d,%s\r\n", ModeName(g_cfgMode), g_cfgSec,
                     g_cfgFp64 ? L"是" : L"否", g_cfgLowp ? L"是" : L"否", g_cfgLoads.c_str(), g_cfgTemp,
                     g_powerWarn ? Fmt(L"是（连续 %d 秒）", g_powerWarnSec).c_str() : L"否"));
    Utf8Write(f, L"\r\n");

    Utf8Write(f, L"# 3 汇总结果\r\n");
    Utf8Write(f, L"显卡,峰值温度C,本次最高功耗W,本次上限W,热降频秒数,功耗触顶秒数,错误数,显存坏字,结论\r\n");
    if (!g_rows.empty()) {
        for (const auto &r : g_rows) {
            Utf8Write(f, Fmt(L"\"%s\",%.0f,%.0f,%.0f,%.0f,%.0f,%lld,%.0f,%s\r\n",
                             r.name.c_str(), r.peak_t, r.peak_p, r.plim, r.thr_t, r.thr_p,
                             r.errs, r.mem_bad, r.pass ? L"PASS" : L"FAIL"));
        }
    } else {
        Utf8Write(f, Fmt(L"\"%s\",%.0f,%.0f,%.0f,%.0f,%d,0,0,%s\r\n",
                         d.name.c_str(), g_liveMaxT, g_liveMaxP, g_met.limit,
                         (double)g_thrThermal, g_thrPower, g_resPass ? L"PASS" : L"FAIL"));
    }
    {
        double lim = PeakRefLimit(), pk = PeakRefPower();
        if (lim > 0 && pk > lim + 1.0)
            Utf8Write(f, Fmt(L"# 备注：本次最高功耗为 1 秒采样瞬时最大值，可短时超出本次上限 %.0f W"
                             L"（%.0f%%）——Boost 瞬时超调，不是读数错误\r\n",
                             lim, pk / lim * 100.0));
        if (g_thrPower > 0)
            Utf8Write(f, L"# 备注：功耗触顶秒数 = 采样时功耗贴住本次上限的秒数累计，非故障\r\n");
    }
    Utf8Write(f, L"\r\n");

    Utf8Write(f, L"# 4 时序采样（1 秒 1 点）\r\n");
    Utf8Write(f, L"时间s,温度C,功耗W,占用%,核心频率MHz\r\n");
    for (const auto &s : g_hist) {
        if (s.sec <= 0) continue;
        Utf8Write(f, Fmt(L"%d,%.0f,%.0f,%.0f,%.0f\r\n", s.sec, s.temp, s.power, s.util, s.clock));
    }

    fclose(f);
    (void)stamp;
    return path;
}

static std::wstring BuildReportJson()
{
    std::wstring path = g_exeDir + L"\\报告-" + NowStamp(L"%Y%m%d-%H%M%S") + L".json";
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) return std::wstring();

    const DevInfo &d = CurDev();
    std::wstring pcieMax = g_met.pcie_gen_max > 0
                           ? Fmt(L"Gen%d x%d", g_met.pcie_gen_max, g_met.pcie_width_max)
                           : std::wstring(L"—");
    Utf8Write(f, L"{\r\n");
    Utf8Write(f, Fmt(L"  \"device\": {\"index\": %d, \"name\": \"%s\", \"arch\": \"%s\", "
                     L"\"sm\": %d, \"vram_gb\": %.1f, \"power_limit_w\": %.0f, \"pcie\": \"%s\", "
                     L"\"pcie_max\": \"%s\"},\r\n",
                     d.idx, d.name.c_str(), ArchName(d.cc), d.sm, d.mb / 1024.0, g_met.limit,
                     g_pcieGen > 0 ? Fmt(L"Gen%d x%d", g_pcieGen, g_pcieWidth).c_str()
                                   : L"—",
                     pcieMax.c_str()));
    Utf8Write(f, Fmt(L"  \"config\": {\"mode\": \"%s\", \"seconds\": %d, \"fp64\": %s, \"lowp\": %s, \"loads\": \"%s\", "
                     L"\"temp_limit_c\": %d, \"power_warn\": %s},\r\n",
                     ModeTag(g_cfgMode), g_cfgSec, g_cfgFp64 ? L"true" : L"false",
                     g_cfgLowp ? L"true" : L"false", g_cfgLoads.c_str(), g_cfgTemp,
                     g_powerWarn ? L"true" : L"false"));
    Utf8Write(f, L"  \"summary\": [");
    if (!g_rows.empty()) {
        for (size_t i = 0; i < g_rows.size(); ++i) {
            const RunRow &r = g_rows[i];
            Utf8Write(f, Fmt(L"%s\r\n    {\"name\": \"%s\", \"peak_temp_c\": %.0f, \"peak_power_w\": %.0f, "
                             L"\"power_limit_w\": %.0f, \"thermal_throttle\": %.0f, "
                             L"\"power_throttle\": %.0f, \"errors\": %lld, \"mem_bad_words\": %.0f, "
                             L"\"verdict\": \"%s\"}",
                             i ? L"," : L"", r.name.c_str(), r.peak_t, r.peak_p, r.plim,
                             r.thr_t, r.thr_p, r.errs, r.mem_bad, r.pass ? L"PASS" : L"FAIL"));
        }
    } else {
        Utf8Write(f, Fmt(L"\r\n    {\"name\": \"%s\", \"peak_temp_c\": %.0f, \"peak_power_w\": %.0f, "
                         L"\"thermal_throttle\": %d, \"power_throttle\": %d, \"verdict\": \"%s\"}",
                         d.name.c_str(), g_liveMaxT, g_liveMaxP, g_thrThermal, g_thrPower,
                         g_resPass ? L"PASS" : L"FAIL"));
    }
    Utf8Write(f, L"\r\n  ],\r\n  \"samples\": [");

    bool first = true;
    for (const auto &s : g_hist) {
        if (s.sec <= 0) continue;
        Utf8Write(f, Fmt(L"%s\r\n    {\"t\": %d, \"temp_c\": %.0f, \"power_w\": %.0f, "
                         L"\"util_pct\": %.0f, \"clock_mhz\": %.0f}",
                         first ? L"" : L",", s.sec, s.temp, s.power, s.util, s.clock));
        first = false;
    }
    Utf8Write(f, L"\r\n  ]\r\n}\r\n");
    fclose(f);
    return path;
}

static void ExportReport()
{
    if (g_rows.empty() && g_hist.empty()) {
        MessageBoxW(g_hwnd, L"还没有可导出的数据，先跑一次测试。", L"导出 CSV", MB_ICONINFORMATION);
        return;
    }
    std::wstring csv = BuildReportCsv(L"", false);
    std::wstring js  = BuildReportJson();
    AppendLedger(L"");

    if (csv.empty()) {
        MessageBoxW(g_hwnd, L"无法写入报告文件（目录只读或被占用？）", L"导出 CSV", MB_ICONERROR);
        return;
    }
    LogLine(L"已导出报告：" + csv, LK_OK);
    if (!js.empty()) LogLine(L"已导出 JSON：" + js, LK_OK);

    std::wstring msg = L"报告已保存到：\n" + g_exeDir + L"\n\n"
                       L"· 报告-*.csv（显卡信息 / 测试配置 / 汇总 / 时序采样）\n"
                       L"· 报告-*.json\n"
                       L"· 验收记录.csv（一行一卡的台账，已追加）";
    MessageBoxW(g_hwnd, msg.c_str(), L"导出完成", MB_ICONINFORMATION);
}

/* ---------------- screenshot (GDI+ PNG) ---------------- */
static int EncoderClsid(const wchar_t *mime, CLSID *out)
{
    UINT n = 0, size = 0;
    if (Gdiplus::GetImageEncodersSize(&n, &size) != Gdiplus::Ok || size == 0) return 0;
    std::vector<unsigned char> buf(size);
    Gdiplus::ImageCodecInfo *info = (Gdiplus::ImageCodecInfo *)&buf[0];
    if (Gdiplus::GetImageEncoders(n, size, info) != Gdiplus::Ok) return 0;
    for (UINT i = 0; i < n; ++i) {
        if (wcscmp(info[i].MimeType, mime) == 0) { *out = info[i].Clsid; return 1; }
    }
    return 0;
}

static void SaveScreenshot()
{
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;

    HDC wdc = GetDC(g_hwnd);
    HDC mdc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    HGDIOBJ ob = SelectObject(mdc, bmp);

    /* PrintWindow renders the child controls (the log) too, which a plain
     * BitBlt from the window DC would leave blank */
    BOOL okPaint = PrintWindow(g_hwnd, mdc, PW_CLIENTONLY);
    if (!okPaint) BitBlt(mdc, 0, 0, rc.right, rc.bottom, wdc, 0, 0, SRCCOPY);

    SelectObject(mdc, ob);
    DeleteDC(mdc);
    ReleaseDC(g_hwnd, wdc);

    std::wstring path = g_exeDir + L"\\验收截图-" + NowStamp(L"%Y%m%d-%H%M%S") + L".png";
    bool ok = false;
    if (g_gdiplus) {
        Gdiplus::Bitmap img(bmp, nullptr);
        CLSID clsid;
        if (EncoderClsid(L"image/png", &clsid))
            ok = (img.Save(path.c_str(), &clsid, nullptr) == Gdiplus::Ok);
    }
    DeleteObject(bmp);

    if (ok) {
        LogLine(L"验收截图已保存：" + path, LK_OK);
        MessageBoxW(g_hwnd, (L"截图已保存：\n" + path).c_str(), L"保存验收截图",
                    MB_ICONINFORMATION);
    } else {
        LogLine(L"[x] 截图保存失败", LK_ERR);
        MessageBoxW(g_hwnd, L"截图保存失败（GDI+ 未初始化或目录不可写）。", L"保存验收截图",
                    MB_ICONERROR);
    }
}

/* ---------------- layout ---------------- */
static Button &AddBtn(const wchar_t *label, int id, int kind, int x, int y, int w, int h,
                      const wchar_t *sub = nullptr)
{
    Button b;
    b.rc.left = x; b.rc.top = y; b.rc.right = x + w; b.rc.bottom = y + h;
    b.label = label;
    if (sub) b.sub = sub;
    b.id = id; b.kind = kind;
    b.enabled = true;
    b.selected = false;
    g_btns.push_back(b);
    return g_btns.back();
}

static int g_cardModeTop = 0, g_cardDurTop = 0, g_cardOptTop = 0, g_cardOptBot = 0;
static int g_leftW = 0;

/* Repainting the whole window on every sensor tick (and on every mouse move
 * over the chart) is what made the log and the numeric boxes strobe. Callers
 * now say which strips they actually touched; anything else keeps its pixels. */
static void InvalidateStrips(bool header, bool leftCol, bool monitor, bool statusBar)
{
    if (!g_hwnd) return;
    RECT rc; GetClientRect(g_hwnd, &rc);

    if (header) {
        RECT r = { 0, 0, rc.right, S(116) };
        InvalidateRect(g_hwnd, &r, FALSE);
    }
    if (leftCol) {
        RECT r = { 0, S(108), S(20) + g_leftW + S(26),
                   (g_cardOptBot > 0 ? g_cardOptBot : rc.bottom) + S(46) };
        InvalidateRect(g_hwnd, &r, FALSE);
    }
    if (monitor && g_rcMonCard.right > 0) {
        RECT r = g_rcMonCard;
        InflateRect(&r, S(6), S(6));
        InvalidateRect(g_hwnd, &r, FALSE);
    }
    if (statusBar) {
        RECT r = { 0, rc.bottom - S(58), rc.right, rc.bottom };
        InvalidateRect(g_hwnd, &r, FALSE);
    }
}

static void Layout()
{
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int M = S(20);
    int leftW = S(348);
    int x0 = M, x1 = M + leftW + S(16);
    int pad = S(14), innerW = leftW - pad * 2;
    int y = S(116);

    g_leftW = leftW;
    g_btns.clear();

    /* ---- 1 test mode: radio group, one row each ---- */
    g_cardModeTop = y;
    int mh = S(30), mgap = S(3);
    int my = y + S(28);
    static const wchar_t *mlab[5] = { L"算力稳定性烤机（附带校验）", L"显存坏块寻址校验",
                                      L"显存带宽填充测试", L"基准性能跑分（FP32）",
                                      L"3D 图形压力测试（Direct3D）" };
    for (int i = 0; i < 5; ++i)
        AddBtn(mlab[i], ID_MODE_STRESS + i, BTN_MODE, x0 + pad, my + i * (mh + mgap),
               innerW, mh);
    y = my + 5 * mh + 4 * mgap + S(10);

    /* ---- 2 duration ---- */
    g_cardDurTop = y;
    int chipH = S(26);
    int cy = y + S(28);
    int cw4 = (innerW - S(18)) / 4;
    static const wchar_t *d1[] = { L"1 分", L"5 分", L"10 分", L"30 分" };
    static const int id1[] = { ID_DUR_1, ID_DUR_5, ID_DUR_10, ID_DUR_30 };
    for (int i = 0; i < 4; ++i)
        AddBtn(d1[i], id1[i], BTN_CHIP, x0 + pad + i * (cw4 + S(6)), cy, cw4, chipH);
    cy += chipH + S(5);

    int cw3 = (innerW - S(12)) / 3;
    static const wchar_t *d2[] = { L"1 小时", L"2 小时", L"72 小时" };
    static const int id2[] = { ID_DUR_60, ID_DUR_120, ID_DUR_4320 };
    for (int i = 0; i < 3; ++i)
        AddBtn(d2[i], id2[i], BTN_CHIP, x0 + pad + i * (cw3 + S(6)), cy, cw3, chipH);
    cy += chipH + S(7);

    g_rcEditMinLab.left = x0 + pad;
    g_rcEditMinLab.top = cy;
    g_rcEditMinLab.right = x0 + pad + innerW;
    g_rcEditMinLab.bottom = cy + S(26);
    g_rcEditMinBox.left = x0 + pad + S(62);
    g_rcEditMinBox.top = cy + S(1);
    g_rcEditMinBox.right = g_rcEditMinBox.left + S(78);
    g_rcEditMinBox.bottom = cy + S(25);
    if (g_editMin) {
        SetWindowPos(g_editMin, nullptr, g_rcEditMinBox.left + S(2), g_rcEditMinBox.top + S(2),
                     g_rcEditMinBox.right - g_rcEditMinBox.left - S(4),
                     g_rcEditMinBox.bottom - g_rcEditMinBox.top - S(4), SWP_NOZORDER);
    }
    cy += S(26) + S(1);

    g_rcDurHint.left = x0 + pad;
    g_rcDurHint.top = cy;
    g_rcDurHint.right = x0 + pad + innerW;
    g_rcDurHint.bottom = cy + S(14);
    cy += S(14);
    y = cy + S(6);

    /* ---- 3 load & protection ---- */
    g_cardOptTop = y;
    int oy = y + S(26);

    g_rcChkFp64.left = x0 + pad;
    g_rcChkFp64.top = oy;
    g_rcChkFp64.right = x0 + pad + innerW;
    g_rcChkFp64.bottom = oy + S(20);
    oy += S(20) + S(1);

    g_rcFp64Note.left = x0 + pad + S(26);
    g_rcFp64Note.top = oy;
    g_rcFp64Note.right = x0 + pad + innerW;
    g_rcFp64Note.bottom = oy + S(12);
    oy += S(12) + S(6);

    g_rcChkLowp.left = x0 + pad;
    g_rcChkLowp.top = oy;
    g_rcChkLowp.right = x0 + pad + innerW;
    g_rcChkLowp.bottom = oy + S(20);
    oy += S(20) + S(6);

    g_rcTempLab.left = x0 + pad;
    g_rcTempLab.top = oy;
    g_rcTempLab.right = x0 + pad + S(134);
    g_rcTempLab.bottom = oy + S(24);
    g_rcTempCombo.left = x0 + pad + S(134);
    g_rcTempCombo.top = oy;
    g_rcTempCombo.right = g_rcTempCombo.left + S(64);
    g_rcTempCombo.bottom = oy + S(24);
    g_rcEditTempBox.left = g_rcTempCombo.right + S(6);
    g_rcEditTempBox.top = oy + S(1);
    g_rcEditTempBox.right = g_rcEditTempBox.left + S(44);
    g_rcEditTempBox.bottom = oy + S(23);
    g_rcTempUnit.left = g_rcEditTempBox.right + S(4);
    g_rcTempUnit.top = oy;
    g_rcTempUnit.right = x0 + pad + innerW;
    g_rcTempUnit.bottom = oy + S(24);
    if (g_comboTemp) {
        SetWindowPos(g_comboTemp, nullptr, g_rcTempCombo.left + S(4), g_rcTempCombo.top + S(3),
                     g_rcTempCombo.right - g_rcTempCombo.left - S(8), S(120), SWP_NOZORDER);
    }
    if (g_editTemp) {
        SetWindowPos(g_editTemp, nullptr, g_rcEditTempBox.left + S(2), g_rcEditTempBox.top + S(2),
                     g_rcEditTempBox.right - g_rcEditTempBox.left - S(4),
                     g_rcEditTempBox.bottom - g_rcEditTempBox.top - S(4), SWP_NOZORDER);
    }
    oy += S(24) + S(1);

    g_rcTempNote.left = x0 + pad + S(26);
    g_rcTempNote.top = oy;
    g_rcTempNote.right = x0 + pad + innerW;
    g_rcTempNote.bottom = oy + S(12);
    oy += S(12) + S(6);

    g_rcChkPwr.left = x0 + pad;
    g_rcChkPwr.top = oy;
    g_rcChkPwr.right = x0 + pad + innerW;
    g_rcChkPwr.bottom = oy + S(24);
    g_rcPwrCombo.left = x0 + pad + S(150);
    g_rcPwrCombo.top = oy + S(1);
    g_rcPwrCombo.right = g_rcPwrCombo.left + S(66);
    g_rcPwrCombo.bottom = oy + S(23);
    g_rcEditPwrBox = g_rcPwrCombo;
    if (g_comboPwr) {
        SetWindowPos(g_comboPwr, nullptr, g_rcPwrCombo.left, g_rcPwrCombo.top,
                     g_rcPwrCombo.right - g_rcPwrCombo.left, S(150), SWP_NOZORDER);
    }
    oy += S(24) + S(1);

    g_rcPwrNote.left = x0 + pad + S(26);
    g_rcPwrNote.top = oy;
    g_rcPwrNote.right = x0 + pad + innerW;
    g_rcPwrNote.bottom = oy + S(12);
    oy += S(12) + S(6);

    g_cardOptBot = oy;
    y = oy + S(13);

    /* ---- 4 actions ---- */
    AddBtn(L"开始测试", ID_START, BTN_PRIMARY, x0, y, leftW, S(38));
    y += S(38) + S(6);

    int half = (leftW - S(8)) / 2;
    AddBtn(L"停止测试", ID_STOP, BTN_DANGER, x0, y, half, S(30));
    AddBtn(L"前置硬件自检", ID_PRECHECK, BTN_SECONDARY, x0 + half + S(8), y, half, S(30));
    y += S(30) + S(6);

    int th = (leftW - S(16)) / 3;
    AddBtn(L"导出 CSV", ID_EXPORT, BTN_SECONDARY, x0, y, th, S(26));
    AddBtn(L"打开报告文件夹", ID_OPEN, BTN_SECONDARY, x0 + th + S(8), y, th, S(26));
    AddBtn(L"保存验收截图", ID_SHOT, BTN_SECONDARY, x0 + (th + S(8)) * 2, y, th, S(26));
    y += S(26) + S(4);

    g_rcLastResult.left = x0;
    g_rcLastResult.top = y;
    g_rcLastResult.right = x0 + leftW;
    g_rcLastResult.bottom = y + S(14);

    /* ---- right column ---- */
    g_rcMonCard.left = x1;
    g_rcMonCard.top = S(116);
    g_rcMonCard.right = W - M;

    /* Batch mode: one extra line per card, so "all N GPUs" really shows N cards
     * instead of hiding them behind a hottest/summed total. Clamp the growth to
     * the room the window can spare for the log and the performance strip. */
    g_multiRows = 0;
    g_multiExtra = 0;
    if (g_selGpu >= (int)g_devs.size() && g_devs.size() > 1) {
        int want = (int)g_devs.size() * S(17) + S(24);
        int room = H - S(50) - (g_rcMonCard.top + S(384)) - S(12) - S(60) - S(12) - S(110);
        if (room < 0) room = 0;
        g_multiExtra = std::min(want, room);
        g_multiRows  = (g_multiExtra - S(24)) / S(17);
        if (g_multiRows < 0) g_multiRows = 0;
        if (g_multiRows > (int)g_devs.size()) g_multiRows = (int)g_devs.size();
    }
    g_rcMonCard.bottom = g_rcMonCard.top + S(384) + g_multiExtra;

    /* ---- live performance strip: nine loads, one cell each, sits above the log ---- */
    g_rcPerf.left  = x1;
    g_rcPerf.top   = g_rcMonCard.bottom + S(12);
    g_rcPerf.right = W - M;
    {
        /* never let the strip eat the log: shrink it instead of pushing the log off
         * the window on a short screen */
        int availH = H - S(50) - g_rcPerf.top;
        int perfH  = S(84);
        if (availH < perfH + S(12) + S(110))
            perfH = std::max<int>(S(60), availH - S(12) - S(110));
        g_rcPerf.bottom = g_rcPerf.top + perfH;

        int pad2   = S(14);
        int innerL = g_rcPerf.left + pad2;
        int innerR = g_rcPerf.right - pad2;
        int cw     = (innerR - innerL) / PF_N;
        int top2   = g_rcPerf.top + S(27);
        int h2     = std::max<int>(S(26), perfH - S(33));
        for (int i = 0; i < PF_N; ++i) {
            RECT c = { innerL + i * cw, top2, innerL + (i + 1) * cw - S(5), top2 + h2 };
            g_rcPerfCell[i] = c;
        }
    }

    g_rcLogCard.left = x1;
    g_rcLogCard.top = g_rcPerf.bottom + S(12);
    g_rcLogCard.right = W - M;
    g_rcLogCard.bottom = H - S(50);
    if (g_rcLogCard.bottom < g_rcLogCard.top + S(110))
        g_rcLogCard.bottom = g_rcLogCard.top + S(110);

    if (g_log) {
        SetWindowPos(g_log, nullptr,
                     g_rcLogCard.left + S(1), g_rcLogCard.top + S(28),
                     g_rcLogCard.right - g_rcLogCard.left - S(2),
                     g_rcLogCard.bottom - g_rcLogCard.top - S(29),
                     SWP_NOZORDER);
        /* word wrap off. EM_SETTARGETDEVICE(0, 0) is ignored by RichEdit 5, so push
         * the target width past any realistic line instead - that is what actually
         * stops it wrapping. Re-applied on every layout because a resize resets it. */
        SendMessageW(g_log, EM_SETTARGETDEVICE, 0, 0x7FFFFFFF);
    }
    if (g_combo) {
        SetWindowPos(g_combo, nullptr, S(20) + S(16), S(58), S(336), S(240), SWP_NOZORDER);
    }

    /* selection flags */
    for (auto &b : g_btns) {
        if (b.id >= ID_MODE_STRESS && b.id <= ID_MODE_GFX)
            b.selected = (b.id - ID_MODE_STRESS == g_mode);
        else if (b.id >= ID_DUR_1 && b.id <= ID_DUR_4320) {
            int k = b.id - ID_DUR_1;
            int mins[7] = { 1, 5, 10, 30, 60, 120, 4320 };
            b.selected = (k >= 0 && k < 7 && mins[k] == g_durMin);
        }
    }

    /* Layout rebuilds the button list, so the enable state has to be reapplied
     * here - otherwise Stop comes back enabled and Start enabled while running */
    SetRunningUI(g_running.load());
}

/* ---------------- painting helpers ---------------- */
static void FillRound(HDC dc, const RECT &r, COLORREF fill, COLORREF border, int rad)
{
    HBRUSH b = CreateSolidBrush(fill);
    HPEN   p = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b);
    HGDIOBJ op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

static void DrawCheck(HDC dc, const RECT &box, bool on, bool hover)
{
    FillRound(dc, box, on ? C_PRIMARY : C_CARD,
              on ? C_PRIMARY : (hover ? C_CHK_LINE_H : C_CHK_LINE), S(5));
    if (!on) return;
    HPEN p = CreatePen(PS_SOLID, S(2), C_ON_PRIMARY);
    HGDIOBJ op = SelectObject(dc, p);
    MoveToEx(dc, box.left + S(4), box.top + S(9), nullptr);
    LineTo(dc, box.left + S(7), box.top + S(13));
    LineTo(dc, box.right - S(4), box.top + S(5));
    SelectObject(dc, op);
    DeleteObject(p);
}

static void DrawButton(HDC dc, const Button &b)
{
    COLORREF fill, txt, border;
    if (!b.enabled) {
        fill = C_DISABLED; txt = C_DIS_TXT; border = C_LINE;
    } else if (b.kind == BTN_PRIMARY) {
        fill = b.hover ? C_PRIMARY_H : C_PRIMARY; txt = C_ON_PRIMARY; border = fill;
    } else if (b.kind == BTN_DANGER) {
        fill = b.hover ? C_DANGER_H : C_DANGER; txt = C_ON_PRIMARY; border = fill;
    } else if (b.kind == BTN_CHIP) {
        if (b.selected) { fill = C_PRIM_SOFT; txt = C_PRIMARY; border = C_PRIMARY; }
        else { fill = b.hover ? C_CARD_H : C_CARD; txt = C_TXT; border = C_LINE; }
    } else if (b.kind == BTN_MODE) {
        if (b.selected) { fill = C_PRIM_SOFT; txt = C_PRIMARY; border = C_PRIMARY; }
        else { fill = b.hover ? C_CARD_H2 : C_CARD; txt = C_TXT; border = C_LINE; }
    } else {
        fill = b.hover ? C_CARD_H : C_CARD; txt = C_TXT; border = C_LINE;
    }

    FillRound(dc, b.rc, fill, border, S(10));
    SetBkMode(dc, TRANSPARENT);

    if (b.kind == BTN_MODE) {
        /* radio dot + left aligned label: a radio group reads better than a grid
         * of equal blocks once there are four two-line choices */
        int cy = (b.rc.top + b.rc.bottom) / 2;
        int cx = b.rc.left + S(16);
        int r = S(7);
        COLORREF ring = b.selected ? C_PRIMARY : (b.enabled ? C_CHK_LINE : C_DIS_TXT);
        HBRUSH br = CreateSolidBrush(b.selected ? C_PRIMARY : C_CARD);
        HPEN pn = CreatePen(PS_SOLID, S(2), ring);
        HGDIOBJ ob = SelectObject(dc, br);
        HGDIOBJ op = SelectObject(dc, pn);
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(br);
        DeleteObject(pn);
        if (b.selected) {
            HBRUSH in = CreateSolidBrush(C_ON_PRIMARY);
            HGDIOBJ ob2 = SelectObject(dc, in);
            Ellipse(dc, cx - S(3), cy - S(3), cx + S(3), cy + S(3));
            SelectObject(dc, ob2);
            DeleteObject(in);
        }

        SelectObject(dc, g_fUI);
        SetTextColor(dc, txt);
        RECT tr = { cx + S(10), b.rc.top, b.rc.right - S(8), b.rc.bottom };
        DrawTextW(dc, b.label.c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        return;
    }

    SetTextColor(dc, txt);
    HGDIOBJ of = SelectObject(dc, g_fUI);
    RECT r = b.rc;
    DrawTextW(dc, b.label.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);
}

static void DrawPill(HDC dc, int x, int y, const std::wstring &text, COLORREF color,
                     int minW = 0)
{
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ of = SelectObject(dc, g_fTiny);
    SIZE sz;
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &sz);
    int w = sz.cx + S(22);
    if (w < minW) w = minW;
    RECT r = { x, y, x + w, y + S(24) };

    /* blend the accent toward white for the fill. Doing it byte-wise matters:
     * RGB() truncates each component, so a naive "+240" on 104 wraps to 257 and
     * carries into the next channel - which is how a grey pill turned red. */
    FillRound(dc, r, BlendToWhite(color, 1), color, S(12));

    SetTextColor(dc, color);
    RECT tr = r;
    DrawTextW(dc, text.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);
}

static void Cell(HDC dc, int x, int y, int w, const wchar_t *label,
                 const std::wstring &value, COLORREF col)
{
    SelectObject(dc, g_fTiny);
    SetTextColor(dc, C_SUB);
    RECT lr = { x, y, x + w, y + S(15) };
    DrawTextW(dc, label, -1, &lr, DT_LEFT | DT_TOP | DT_SINGLELINE);

    SelectObject(dc, g_fUIb);
    SetTextColor(dc, col);
    RECT vr = { x, y + S(15), x + w, y + S(37) };
    DrawTextW(dc, value.c_str(), -1, &vr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* ---------------- chart ---------------- */
static void DrawChart(HDC dc, RECT r)
{
    if (r.bottom - r.top < S(40)) return;

    HBRUSH bg = CreateSolidBrush(C_CHART_BG);
    HGDIOBJ ob = SelectObject(dc, bg);
    HPEN pn = CreatePen(PS_SOLID, 1, C_CHART_LINE);
    HGDIOBJ op = SelectObject(dc, pn);
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(bg); DeleteObject(pn);

    /* grid */
    HPEN grid = CreatePen(PS_SOLID, 1, C_GRID);
    HGDIOBJ og = SelectObject(dc, grid);
    for (int i = 1; i <= 3; ++i) {
        int y = r.top + (r.bottom - r.top) * i / 4;
        MoveToEx(dc, r.left + 1, y, nullptr);
        LineTo(dc, r.right - 1, y);
    }
    SelectObject(dc, og);
    DeleteObject(grid);

    size_t n = g_hist.size();
    if (n < 2) {
        g_rcChart = r;
        g_chartN = 0;
        SetBkMode(dc, TRANSPARENT);
        SelectObject(dc, g_fSmall);
        SetTextColor(dc, C_AXIS);
        RECT cr = r;
        DrawTextW(dc, L"等待数据…（每秒采样一次）", -1, &cr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    /* Y axis adapts to what actually happened: a 45 W card should not be drawn
     * against a fixed 600 W ceiling, and a card that spikes past its limit needs
     * room above the reference line */
    double maxT = g_tempLimit > 0 ? g_tempLimit + 10.0 : 100.0;
    if (maxT < 100) maxT = 100;
    double maxP = g_met.limit > 0 ? g_met.limit * 1.15 : 100.0;
    if (maxP < 60) maxP = 60;
    for (const auto &s : g_hist) {
        if (s.temp + 6 > maxT) maxT = s.temp + 6;
        if (s.power * 1.05 > maxP) maxP = s.power * 1.05;
    }
    maxT = ceil(maxT / 10.0) * 10.0;

    int w = r.right - r.left - S(8);
    int h = r.bottom - r.top - S(12);
    int bx = r.left + S(4), by = r.top + S(6);

    g_rcChart = r;
    g_chartN = (int)n;
    g_chartX0 = bx;
    g_chartW = w;
    g_chartMaxT = maxT;
    g_chartMaxP = maxP;

    auto px = [&](size_t i) { return bx + (int)((double)i * w / (double)(n - 1)); };
    auto plot = [&](int which, COLORREF col) {
        HPEN pen = CreatePen(PS_SOLID, S(2), col);
        HGDIOBJ opn = SelectObject(dc, pen);
        POINT prev;
        bool have = false;
        for (size_t i = 0; i < n; ++i) {
            double v = which == 0 ? g_hist[i].temp / maxT
                     : which == 1 ? g_hist[i].power / maxP
                     : g_hist[i].util / 100.0;
            if (v > 1.0) v = 1.0;
            if (v < 0) v = 0;
            POINT p;
            p.x = px(i);
            p.y = by + h - (int)(v * h);
            if (have) {
                MoveToEx(dc, prev.x, prev.y, nullptr);
                LineTo(dc, p.x, p.y);
            }
            prev = p;
            have = true;
        }
        SelectObject(dc, opn);
        DeleteObject(pen);
    };

    /* reference lines first, so the series stay on top of them */
    auto refLine = [&](double v01, COLORREF col) {
        if (v01 <= 0 || v01 > 1.02) return;
        if (v01 > 1.0) v01 = 1.0;
        HPEN pen = CreatePen(PS_DOT, 1, col);
        HGDIOBJ opn = SelectObject(dc, pen);
        int y = by + h - (int)(v01 * h);
        MoveToEx(dc, r.left + 1, y, nullptr);
        LineTo(dc, r.right - 1, y);
        SelectObject(dc, opn);
        DeleteObject(pen);
    };
    refLine(g_chartMaxT > 0 ? (double)g_tempLimit / maxT : 0, C_REF_T);
    if (g_met.limit > 0) refLine(g_met.limit / maxP, C_REF_P);

    plot(0, C_S_TEMP);
    plot(1, C_S_PWR);
    plot(2, C_S_UTIL);

    /* axis hints */
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, g_fTiny);
    SetTextColor(dc, C_AXIS);
    RECT t1 = { r.left + S(6), r.top + S(2), r.left + S(110), r.top + S(16) };
    DrawTextW(dc, Fmt(L"温度 0~%.0f ℃", maxT).c_str(), -1, &t1, DT_LEFT | DT_TOP | DT_SINGLELINE);
    RECT t2 = { r.right - S(110), r.top + S(2), r.right - S(6), r.top + S(16) };
    DrawTextW(dc, Fmt(L"功耗 0~%.0f W", maxP).c_str(), -1, &t2,
              DT_RIGHT | DT_TOP | DT_SINGLELINE);

    /* hover: crosshair + one tooltip with every series at that second */
    if (g_hoverIdx >= 0 && (size_t)g_hoverIdx < n) {
        const Sample &s = g_hist[g_hoverIdx];
        int hx = px((size_t)g_hoverIdx);
        HPEN hp = CreatePen(PS_DOT, 1, C_DASH);
        HGDIOBJ ohp = SelectObject(dc, hp);
        MoveToEx(dc, hx, by, nullptr);
        LineTo(dc, hx, by + h);
        SelectObject(dc, ohp);
        DeleteObject(hp);

        auto dot = [&](double v01, COLORREF col) {
            if (v01 < 0) v01 = 0;
            if (v01 > 1) v01 = 1;
            int cy = by + h - (int)(v01 * h);
            HBRUSH b = CreateSolidBrush(col);
            HGDIOBJ o = SelectObject(dc, b);
            HPEN p = CreatePen(PS_SOLID, 1, C_CHART_BG);
            HGDIOBJ o2 = SelectObject(dc, p);
            Ellipse(dc, hx - S(3), cy - S(3), hx + S(3), cy + S(3));
            SelectObject(dc, o); SelectObject(dc, o2);
            DeleteObject(b); DeleteObject(p);
        };
        dot(s.temp / maxT, C_S_TEMP);
        dot(s.power / maxP, C_S_PWR);
        dot(s.util / 100.0, C_S_UTIL);

        std::wstring l[5] = {
            Fmt(L"时间 %02d:%02d", s.sec / 60, s.sec % 60),
            Fmt(L"温度 %.0f ℃", s.temp),
            Fmt(L"功耗 %.0f W", s.power),
            Fmt(L"频率 %.0f MHz", s.clock),
            Fmt(L"占用 %.0f%%", s.util)
        };
        int tw = S(104), th = S(76);
        int tx = hx + S(10);
        if (tx + tw > r.right - S(4)) tx = hx - S(10) - tw;
        if (tx < r.left + S(2)) tx = r.left + S(2);
        int ty = r.top + S(18);
        if (ty + th > r.bottom - S(4)) ty = r.bottom - S(4) - th;

        RECT box = { tx, ty, tx + tw, ty + th };
        FillRound(dc, box, C_CARD, C_CHART_LINE, S(6));
        SelectObject(dc, g_fTiny);
        for (int i = 0; i < 5; ++i) {
            SetTextColor(dc, i == 0 ? C_SUB : C_TXT);
            RECT lr = { box.left + S(7), box.top + S(4) + i * S(14),
                        box.right - S(5), box.top + S(4) + (i + 1) * S(14) };
            DrawTextW(dc, l[i].c_str(), -1, &lr, DT_LEFT | DT_TOP | DT_SINGLELINE);
        }
    }
}

/* ---------------- result badge ---------------- */
static void DrawBadge(HDC dc, const RECT &r)
{
    bool running = g_running.load();
    bool have = g_resValid && !running;
    bool aborted = g_resAborted && !running;

    COLORREF accent = running ? C_RUN
                    : have ? (g_resPass ? C_OK : C_ERR)
                    : aborted ? C_WARN : C_IDLE;
    FillRound(dc, r, BlendToWhite(accent, 1), accent, S(10));

    std::wstring head = running ? L"\x25CF 测试中"
                      : have ? (g_resPass ? L"\x2713 PASS" : L"\x2715 FAIL")
                      : aborted ? L"\x2715 已中断"
                             : L"未测试";
    SelectObject(dc, g_fUIb);
    SetTextColor(dc, accent);
    RECT hr = { r.left + S(14), r.top, r.left + S(150), r.bottom };
    DrawTextW(dc, head.c_str(), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    std::wstring detail;
    if (running) {
        detail = Fmt(L"本次最高 %.0f ℃ ｜ %.0f W ｜ 触顶 %d 秒 ｜ 错误 —",
                     g_liveMaxT, g_liveMaxP, g_thrPower);
    } else if (aborted) {
        detail = g_resNote.empty() ? L"测试未完成，没有报告；峰值取自中断前"
                                   : (g_resNote + L" ｜ 测试未完成，峰值取自中断前");
    } else if (have) {
        std::wstring thr = (g_resThrT > 0) ? Fmt(L"检测到降频 %.0f 次", g_resThrT)
                                           : std::wstring(L"无降频");
        if (g_resPass)
            detail = Fmt(L"峰值温度 %.0f ℃ ｜ 本次最高功耗 %.0f W ｜ %s ｜ 错误 %lld",
                         g_resPeakT, g_resPeakP, thr.c_str(), g_resErrs);
        else
            detail = Fmt(L"峰值温度 %.0f ℃ ｜ %s ｜ 存在报错 %lld",
                         g_resPeakT, thr.c_str(), g_resErrs);
    } else {
        detail = L"跑完一次测试后，这里给出一句话结论";
    }

    SelectObject(dc, g_fSmall);
    SetTextColor(dc, C_TXT);
    RECT dr = { r.left + S(132), r.top, r.right - S(14), r.bottom };
    DrawTextW(dc, detail.c_str(), -1, &dr,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* ---------------- full repaint ---------------- */
static void PaintAll(HDC target)
{
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    int W = rc.right, H = rc.bottom;

    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, W, H);
    HGDIOBJ ob = SelectObject(dc, bmp);

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    int pad = S(14);

    /* ---- header ---- */
    RECT hc = { S(20), S(12), W - S(20), S(108) };
    FillRound(dc, hc, C_CARD, C_LINE, S(12));

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, C_TXT);
    SelectObject(dc, g_fTitle);
    RECT tr = { hc.left + S(18), hc.top + S(8), hc.right - S(240), hc.top + S(38) };
    DrawTextW(dc, L"GPU 压力测试", -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE);

    /* state pill on the right */
    RECT pillRect = { 0, 0, 0, 0 };
    {
        std::wstring s = StateText(g_state);
        HGDIOBJ o2 = SelectObject(dc, g_fTiny);
        SIZE sz; GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);

        /* reserve the width of the longest state label: otherwise every state
         * change resizes the pill and the swatch row slides sideways under the
         * cursor, which reads as a twitch */
        int pw = sz.cx;
        for (int st = ST_IDLE; st <= ST_FAIL; ++st) {
            std::wstring t = StateText(st);
            SIZE q; GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &q);
            if (q.cx > pw) pw = q.cx;
        }
        SelectObject(dc, o2);

        int pillW = pw + S(22);
        int px = hc.right - S(18) - pillW;
        DrawPill(dc, px, hc.top + S(12), s, StateColor(g_state), pillW);
        pillRect = { px, hc.top + S(12), px + pillW, hc.top + S(12) + S(24) };
    }

    /* skin swatches, immediately left of the state pill: a row of dots that
     * previews each palette (ring colour + inner accent) and switches on click */
    {
        int r = S(7), gap = S(9);
        int total = kThemeCount * (r * 2) + (kThemeCount - 1) * gap;
        int x0 = pillRect.left - S(14) - total;
        int cy = (pillRect.top + pillRect.bottom) / 2;

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT lbl = { x0 - S(34), cy - S(9), x0 - S(7), cy + S(9) };
        DrawTextW(dc, L"主题", -1, &lbl, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

        /* GDI has no anti-aliasing, and a 7 px circle at 250% DPI looks like a
         * cog wheel; GDI+ smooths it cheaply since the DLL is already loaded */
        Gdiplus::Graphics gfx(dc);
        gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        auto gd = [](COLORREF c, BYTE a) {
            return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
        };

        for (int i = 0; i < kThemeCount; ++i) {
            int cx = x0 + r + i * (r * 2 + gap);
            bool cur = (i == g_theme);
            bool hot = (i == g_themeHover);
            int rr = hot ? r + S(1) : r;

            g_rcTheme[i] = { cx - r - S(4), cy - r - S(4), cx + r + S(4), cy + r + S(4) };

            /* half card colour / half accent: one glance tells you both what
             * the canvas looks like and what the highlight colour is */
            Gdiplus::SolidBrush fb(gd(kThemes[i].bg, 255));
            gfx.FillPie(&fb, (Gdiplus::REAL)(cx - rr), (Gdiplus::REAL)(cy - rr),
                        (Gdiplus::REAL)(rr * 2), (Gdiplus::REAL)(rr * 2),
                        (Gdiplus::REAL)180, (Gdiplus::REAL)180);
            Gdiplus::SolidBrush sb(gd(kThemes[i].primary, 255));
            gfx.FillPie(&sb, (Gdiplus::REAL)(cx - rr), (Gdiplus::REAL)(cy - rr),
                        (Gdiplus::REAL)(rr * 2), (Gdiplus::REAL)(rr * 2),
                        (Gdiplus::REAL)0, (Gdiplus::REAL)180);

            COLORREF rc = cur ? C_TXT : (hot ? kThemes[i].primary_h : kThemes[i].primary);
            Gdiplus::Pen pen(gd(rc, 255), (Gdiplus::REAL)(cur ? S(2) : S(1) + (hot ? S(1) : 0)));
            gfx.DrawEllipse(&pen, (Gdiplus::REAL)(cx - rr), (Gdiplus::REAL)(cy - rr),
                            (Gdiplus::REAL)(rr * 2), (Gdiplus::REAL)(rr * 2));


        }

        if (g_themeHover >= 0 && g_themeHover < kThemeCount) {
            /* tooltip-ish label so the palettes have names, not just hues */
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, C_SUB);
            RECT nr = { x0 - S(150), cy + S(11), pillRect.left, cy + S(30) };
            DrawTextW(dc, kThemes[g_themeHover].name, -1, &nr,
                      DT_RIGHT | DT_TOP | DT_SINGLELINE);
        }
    }

    /* one-line spec right of the GPU picker */
    {
        std::wstring spec;
        bool all = (g_selGpu >= (int)g_devs.size() && g_devs.size() > 1);
        if (!g_devs.empty()) {
            const DevInfo &d = CurDev();
            if (all) {
                /* list every card and its own enforced limit - not one merged number */
                spec = Fmt(L"批量 %d 张 GPU", (int)g_devs.size());
                for (int i = 0; i < (int)g_devs.size(); ++i) {
                    double lim = 0;
                    if (i < (int)g_met.gpu.size()) {
                        const CardMet &c = g_met.gpu[i];
                        lim = c.limit > 0 ? c.limit : c.def_limit;
                    }
                    spec += Fmt(L" ｜ GPU %d：%s", g_devs[i].idx,
                                lim > 0 ? Fmt(L"%.0f W", lim).c_str() : L"—");
                }
                spec += L"（型号与读数见下方逐卡明细）";
            } else {
                spec = Fmt(L"sm_%d ｜ %s ｜ %d SM ｜ %.0f GB ｜ 本次上限 %.0f W",
                           d.cc, ArchName(d.cc), d.sm, d.mb / 1024.0,
                           g_met.limit > 0 ? g_met.limit : g_met.def_limit);
            }
        } else {
            spec = L"正在读取显卡信息…";
        }
        SelectObject(dc, g_fSmall);
        SetTextColor(dc, C_SUB);
        RECT sr = { hc.left + S(18) + S(360), hc.top + S(62), hc.right - S(18), hc.top + S(84) };
        DrawTextW(dc, spec.c_str(), -1, &sr,
                  DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
    }

    /* ---- left cards: frames + titles ---- */
    {
        RECT m = { S(20), g_cardModeTop, S(20) + g_leftW, g_cardDurTop - S(10) };
        FillRound(dc, m, C_CARD, C_LINE, S(12));
        RECT d = { S(20), g_cardDurTop, S(20) + g_leftW, g_cardOptTop - S(10) };
        FillRound(dc, d, C_CARD, C_LINE, S(12));
        RECT o = { S(20), g_cardOptTop, S(20) + g_leftW, g_cardOptBot };
        FillRound(dc, o, C_CARD, C_LINE, S(12));
    }

    auto title = [&](int top, const wchar_t *text) {
        SelectObject(dc, g_fUIb);
        SetTextColor(dc, C_TXT);
        RECT lr = { S(20) + pad, top + S(9), S(20) + g_leftW - pad, top + S(28) };
        DrawTextW(dc, text, -1, &lr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    };
    title(g_cardModeTop, L"1 · 测试模式");
    title(g_cardDurTop,  L"2 · 测试时长");
    title(g_cardOptTop,  L"3 · 负载与保护");

    /* custom minutes row + inline validation */
    {
        SelectObject(dc, g_fUI);
        SetTextColor(dc, C_TXT);
        RECT lab = { g_rcEditMinLab.left, g_rcEditMinLab.top + S(3),
                     g_rcEditMinLab.left + S(64), g_rcEditMinLab.top + S(26) };
        DrawTextW(dc, L"自定义", -1, &lab, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(dc, g_fSmall);
        SetTextColor(dc, C_SUB);
        RECT unit = { g_rcEditMinBox.right + S(6), g_rcEditMinLab.top + S(3),
                      g_rcEditMinLab.right, g_rcEditMinLab.top + S(26) };
        DrawTextW(dc, L"分钟（1 ~ 10080，即最长 7 天）", -1, &unit,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (!g_durHint.empty()) {
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, C_ERR);
            RECT hr = g_rcDurHint;
            DrawTextW(dc, g_durHint.c_str(), -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    /* input boxes behind the edit controls */
    FillRound(dc, g_rcEditMinBox, C_INPUT_BG, C_INPUT_LINE, S(7));
    FillRound(dc, g_rcEditTempBox, C_INPUT_BG, C_INPUT_LINE, S(7));
    FillRound(dc, g_rcEditPwrBox, C_INPUT_BG, C_INPUT_LINE, S(7));

    /* ---- options block ---- */
    {
        int box = S(18);
        const int bx = g_rcChkFp64.left;

        RECT cb = { bx, g_rcChkFp64.top + S(3), bx + box, g_rcChkFp64.top + S(3) + box };
        DrawCheck(dc, cb, g_fp64, g_chkFp64Hover);
        SelectObject(dc, g_fUI);
        SetTextColor(dc, C_TXT);
        RECT lr = { cb.right + S(8), g_rcChkFp64.top, g_rcChkFp64.right, g_rcChkFp64.top + S(22) };
        DrawTextW(dc, L"启用 FP64 双精度负载", -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT nr = g_rcFp64Note;
        DrawTextW(dc, L"游戏卡 / 移动端卡 FP64 性能极低，负载大概率拉不满", -1, &nr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        /* narrow formats: FP16 BF16 TF32 FP8 INT8 INT4 */
        {
            RECT lc = { bx, g_rcChkLowp.top + S(3), bx + box, g_rcChkLowp.top + S(3) + box };
            DrawCheck(dc, lc, g_lowp, g_chkLowpHover);
            SelectObject(dc, g_fUI);
            SetTextColor(dc, C_TXT);
            RECT lt = { lc.right + S(8), g_rcChkLowp.top, g_rcChkLowp.right,
                        g_rcChkLowp.top + S(22) };
            const wchar_t *lp = L"低精度负载";
            DrawTextW(dc, lp, -1, &lt,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SIZE ls = { 0, 0 };
            GetTextExtentPoint32W(dc, lp, (int)wcslen(lp), &ls);
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, C_SUB);
            RECT lf = { lt.left + ls.cx + S(6), g_rcChkLowp.top, g_rcChkLowp.right,
                        g_rcChkLowp.top + S(22) };
            DrawTextW(dc, L"FP16 BF16 TF32 FP8 INT8 INT4", -1, &lf,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        /* temperature protection: dropdown 80/85/90 + manual box */
        SelectObject(dc, g_fUI);
        SetTextColor(dc, C_TXT);
        RECT tl = g_rcTempLab;
        DrawTextW(dc, L"自动停止阈值", -1, &tl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, g_fUI);
        RECT tu = g_rcTempUnit;
        DrawTextW(dc, L"℃", -1, &tu, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT tn = g_rcTempNote;
        DrawTextW(dc, L"核心温度达到该值立即停止测试（可手输 40 ~ 110）", -1, &tn,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        /* sustained power-cap alarm */
        RECT pb = { bx, g_rcChkPwr.top + S(3), bx + box, g_rcChkPwr.top + S(3) + box };
        DrawCheck(dc, pb, g_powerWarn, g_chkPwrHover);
        SelectObject(dc, g_fUI);
        SetTextColor(dc, C_TXT);
        RECT pl = { pb.right + S(8), g_rcChkPwr.top, g_rcPwrCombo.left - S(4),
                    g_rcChkPwr.top + S(22) };
        DrawTextW(dc, L"功耗连续触顶", -1, &pl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT pu = { g_rcEditPwrBox.right + S(4), g_rcChkPwr.top, g_rcChkPwr.right,
                    g_rcChkPwr.top + S(22) };
        SelectObject(dc, g_fUI);
        DrawTextW(dc, L"秒即告警", -1, &pu, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT pn = g_rcPwrNote;
        DrawTextW(dc, L"触顶 = 功耗贴住本次上限；只记黄色警告，不停止测试", -1, &pn,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    /* ---- buttons ---- */
    for (size_t i = 0; i < g_btns.size(); ++i) {
        const Button &b = g_btns[i];
        if (b.id == ID_START) {
            Button bb = b;
            bb.label = g_running ? L"测试进行中…" : L"开始测试";
            DrawButton(dc, bb);
            continue;
        }
        DrawButton(dc, b);
    }

    /* result line under the actions: turns red the moment a run fails and always
     * names the mode, so a screenshot of it is self-explanatory */
    {
        std::wstring last;
        COLORREF lastCol = C_SUB;
        bool verdict = false;
        if (g_running) {
            last = L"正在测试，结束后自动生成报告";
        } else if (!g_lastStopNote.empty()) {
            last = g_lastStopNote;
            lastCol = C_WARN;
            verdict = true;
        } else if (g_resValid) {
            last = Fmt(L"上次结果：%s ｜ %s ｜ 峰值 %.0f ℃ ｜ 峰值 %.0f W",
                       ModeName(g_resMode), g_resPass ? L"PASS" : L"FAIL",
                       g_resPeakT, g_resPeakP);
            lastCol = g_resPass ? C_OK : C_ERR;
            verdict = true;
        } else {
            last = L"上次结果：尚无记录";
        }

        SelectObject(dc, g_fTiny);
        RECT lr = g_rcLastResult;
        if (verdict) {
            RECT m = lr;
            DrawTextW(dc, last.c_str(), -1, &m, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_CALCRECT);
            if (m.right > lr.left) {
                RECT pill = { lr.left - S(3), lr.top - S(2), m.right + S(7), lr.bottom + S(2) };
                FillRound(dc, pill, BlendToWhite(lastCol, 2), lastCol, S(7));
            }
        }
        SetTextColor(dc, lastCol);
        DrawTextW(dc, last.c_str(), -1, &lr,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    /* ---- monitor card ---- */
    FillRound(dc, g_rcMonCard, C_CARD, C_LINE, S(12));
    {
        int x = g_rcMonCard.left + pad;
        int y = g_rcMonCard.top + S(10);
        int cw = g_rcMonCard.right - g_rcMonCard.left - pad * 2;

        SelectObject(dc, g_fUIb);
        SetTextColor(dc, C_TXT);
        int titleW = std::min(S(340), cw - S(280));
        RECT tr2 = { x, y, x + titleW, y + S(18) };
        DrawTextW(dc, g_multiRows > 0 ? L"实时监控面板（汇总：温度取最热 · 功耗取合计）"
                                      : L"实时监控面板",
                  -1, &tr2, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

        /* legend */
        SelectObject(dc, g_fTiny);
        int lx = g_rcMonCard.right - pad - S(268);
        const wchar_t *names[3] = { L"温度", L"功耗", L"GPU 占用" };
        COLORREF cols[3] = { C_S_TEMP, C_S_PWR, C_S_UTIL };
        for (int i = 0; i < 3; ++i) {
            HBRUSH br = CreateSolidBrush(cols[i]);
            RECT dot = { lx, y + S(5), lx + S(10), y + S(9) };
            FillRect(dc, &dot, br);
            DeleteObject(br);
            SetTextColor(dc, C_SUB);
            RECT nr = { lx + S(14), y + S(1), lx + S(90), y + S(17) };
            DrawTextW(dc, names[i], -1, &nr, DT_LEFT | DT_TOP | DT_SINGLELINE);
            lx += S(88);
        }

        y += S(26);

        /* nine metric cells, 3 x 3 */
        int sw = cw / 3;

        std::wstring temp = g_met.temp >= 0 ? Fmt(L"%.0f ℃", g_met.temp) : L"—";
        COLORREF tc = C_TXT;
        if (g_met.temp >= g_tempLimit) tc = C_ERR;
        else if (g_met.temp >= g_tempLimit - 8) tc = C_WARN;

        std::wstring pw = g_met.limit > 0 ? Fmt(L"%.0f / %.0f W", g_met.power, g_met.limit)
                                          : (g_met.power > 0 ? Fmt(L"%.0f W", g_met.power) : L"—");
        std::wstring ut = g_met.valid ? Fmt(L"%.0f %%", g_met.util) : L"—";
        std::wstring vram = g_met.vram_total > 0
                            ? Fmt(L"%.1f / %.0f GB", g_met.vram_used, g_met.vram_total) : L"—";
        std::wstring csm = g_met.clock > 0 ? Fmt(L"%.0f MHz", g_met.clock) : L"—";
        std::wstring cmem = g_met.clock_mem > 0 ? Fmt(L"%.0f MHz", g_met.clock_mem) : L"—";
        std::wstring pcie = g_met.pcie_gen > 0
                            ? Fmt(L"Gen%d x%d", g_met.pcie_gen, g_met.pcie_width) : L"—";
        if (g_met.pcie_gen_max > 0)
            pcie += Fmt(L" / Gen%d x%d", g_met.pcie_gen_max, g_met.pcie_width_max);
        std::wstring fan = g_met.fan >= 0 ? Fmt(L"%.0f %%", g_met.fan) : L"无传感器";
        std::wstring ecc = g_met.has_ecc
                           ? (g_met.ecc_unc ? Fmt(L"%llu 错误", g_met.ecc_unc) : std::wstring(L"0"))
                           : std::wstring(L"不支持");

        Cell(dc, x,          y, sw, L"核心温度", temp, tc);
        Cell(dc, x + sw,     y, sw, L"功耗 / 本次上限", pw,
             (g_met.limit > 0 && g_met.power > g_met.limit + 1.0) ? C_WARN : C_PRIMARY);
        Cell(dc, x + sw * 2, y, sw, L"GPU 占用", ut, C_OK);
        y += S(40);
        Cell(dc, x,          y, sw, L"显存占用", vram, C_TXT);
        Cell(dc, x + sw,     y, sw, L"GPU 核心频率", csm, C_TXT);
        Cell(dc, x + sw * 2, y, sw, L"显存频率", cmem, C_TXT);
        y += S(40);
        Cell(dc, x,          y, sw, L"PCIe 链路 当前/最大", pcie, C_TXT);
        Cell(dc, x + sw,     y, sw, L"风扇转速", fan,
             g_met.fan < 0 ? C_SUB : C_TXT);
        Cell(dc, x + sw * 2, y, sw, L"ECC 状态", ecc,
             g_met.ecc_unc ? C_ERR : (g_met.has_ecc ? C_TXT : C_SUB));
        y += S(40);

        /* unsupported-sensor notes, only when they apply */
        {
            std::wstring note;
            if (g_met.temp_mem < 0) note += L"显存温度：该硬件无独立传感器";
            if (!g_met.has_ecc) {
                if (!note.empty()) note += L"   ·   ";
                note += L"ECC：仅专业数据中心显卡支持";
            }
            if (!note.empty()) {
                SelectObject(dc, g_fTiny);
                SetTextColor(dc, C_SUB);
                RECT nr = { x, y, x + cw, y + S(15) };
                DrawTextW(dc, note.c_str(), -1, &nr,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
            y += S(18);
        }

        /* ---- per-card detail rows (batch mode only) ----
         * The nine cells above are a merged view: hottest temperature, summed
         * power, max utilization. That is fine for the chart but it hides which
         * card is actually hot, so on a multi-GPU run every watched card also
         * gets its own row with its own sensors. */
        if (g_multiRows > 0) {
            std::wstring head = L"逐卡明细   GPU ｜ 型号 ｜ 温度 ｜ 功耗/上限 ｜ 占用 ｜ 频率 ｜ 状态";
            if (g_multiRows < (int)g_devs.size())
                head += Fmt(L"（空间有限，列前 %d 张；完整数据见报告 CSV）", g_multiRows);
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, C_SUB);
            RECT hr = { x, y, x + cw, y + S(16) };
            DrawTextW(dc, head.c_str(), -1, &hr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            y += S(18);

            const int colGPU = S(56), colName = S(190), colTemp = S(58),
                      colPwr = S(96), colUtil = S(52), colClk = S(86);
            const int fixedW = colGPU + colName + colTemp + colPwr + colUtil + colClk;
            for (int i = 0; i < g_multiRows; ++i) {
                const bool have = i < (int)g_met.gpu.size();
                const CardMet *c = have ? &g_met.gpu[i] : nullptr;
                std::wstring nm = (i < (int)g_devs.size()) ? g_devs[i].name : std::wstring();
                if (nm.empty() && c && c->name[0])
                    nm = WideFromBytes(std::string(c->name));
                if (nm.empty()) nm = L"—";

                int cx = x;
                auto put = [&](int w, const std::wstring &s, COLORREF col) {
                    if (w <= 0) return;
                    RECT rr = { cx, y, cx + w, y + S(17) };
                    SetTextColor(dc, col);
                    DrawTextW(dc, s.c_str(), -1, &rr,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                    cx += w;
                };
                SelectObject(dc, g_fMono);

                const int idx = (i < (int)g_devs.size()) ? g_devs[i].idx : i;
                put(colGPU, Fmt(L"GPU %d", idx), C_SUB);
                put(colName, nm, C_TXT);

                std::wstring t = (c && c->temp >= 0) ? Fmt(L"%.0f ℃", c->temp) : L"—";
                COLORREF tc2 = C_TXT;
                if (c && c->temp >= g_tempLimit) tc2 = C_ERR;
                else if (c && c->temp >= g_tempLimit - 8) tc2 = C_WARN;
                put(colTemp, t, tc2);

                std::wstring p = L"—";
                COLORREF pc = C_TXT;
                if (c && c->power > 0)
                    p = c->limit > 0 ? Fmt(L"%.0f/%.0f W", c->power, c->limit)
                                     : Fmt(L"%.0f W", c->power);
                if (c && c->limit > 0 && c->power > c->limit + 1.0) pc = C_WARN;
                put(colPwr, p, pc);

                put(colUtil, (c && c->util > 0) ? Fmt(L"%.0f %%", c->util) : L"—", C_TXT);
                put(colClk,  (c && c->clock > 0) ? Fmt(L"%.0f MHz", c->clock) : L"—", C_TXT);

                std::wstring st = L"读取中…";
                COLORREF sc = C_SUB;
                if (c && c->valid) {
                    if (c->thr_thermal)      { st = L"热降频"; sc = C_WARN; }
                    else if (c->thr_power)   { st = L"功耗触顶"; sc = C_WARN; }
                    else                     { st = L"正常";   sc = C_OK; }
                }
                put(cw - fixedW, st, sc);
                y += S(17);
            }
        }

        int badgeH = S(52), noteH = S(16);
        bool over = PowerOvershoot();
        int noteH2 = over ? S(15) : 0;
        int badgeTop = g_rcMonCard.bottom - S(12) - badgeH;

        RECT chart = { x, y, g_rcMonCard.right - pad, badgeTop - noteH - noteH2 - S(8) };
        DrawChart(dc, chart);

        /* throttling summary line under the chart */
        {
            std::wstring note;
            COLORREF col = C_SUB;
            bool any = g_running.load() || g_resValid;
            if (!any) {
                note = L"降频检测：等待测试";
            } else if (g_thrThermal > 0 || (g_resValid && g_resThrT > 0)) {
                note = Fmt(L"检测到热降频 %d 秒（thermal throttle）· 功耗触顶累计 %d 秒",
                           g_thrThermal, g_thrPower);
                col = C_WARN;
            } else if (g_thrPower > 0 || (g_resValid && g_resThrP > 0)) {
                note = Fmt(L"未检测到热降频 · 功耗触顶累计 %d 秒（贴住上限属正常）", g_thrPower);
                col = C_OK;
            } else {
                note = L"未检测到降频（thermal / power throttle 均为 0）";
                col = C_OK;
            }
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, col);
            RECT nr = { x, badgeTop - noteH - noteH2 - S(2),
                        g_rcMonCard.right - pad, badgeTop - noteH2 - S(2) };
            DrawTextW(dc, note.c_str(), -1, &nr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }

        /* why a peak can be a few percent above the nominal cap */
        if (over) {
            std::wstring o = Fmt(L"峰值 %.0f W = 上限的 %.0f%%（Boost 瞬时超调，非读数错误）",
                                 PeakRefPower(), PeakRefPower() / PeakRefLimit() * 100.0);
            SelectObject(dc, g_fTiny);
            SetTextColor(dc, C_WARN);
            RECT orc = { x, badgeTop - noteH2, g_rcMonCard.right - pad, badgeTop - S(1) };
            DrawTextW(dc, o.c_str(), -1, &orc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }

        RECT badge = { x - S(2), badgeTop, g_rcMonCard.right - pad + S(2), badgeTop + badgeH };
        DrawBadge(dc, badge);
    }

    /* ---- live performance strip (above the log) ---- */
    {
        FillRound(dc, g_rcPerf, C_CARD, C_LINE, S(12));
        SelectObject(dc, g_fUIb);
        SetTextColor(dc, C_TXT);
        RECT lr = { g_rcPerf.left + pad, g_rcPerf.top + S(4),
                    g_rcPerf.right - pad, g_rcPerf.top + S(24) };
        DrawTextW(dc, L"实时算力", -1, &lr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT hr = { g_rcPerf.left + pad + S(78), g_rcPerf.top + S(4),
                    g_rcPerf.right - pad, g_rcPerf.top + S(24) };
        DrawTextW(dc, L"点格子 = 本次跑不跑这一项（灰色为不参与，TF=TFLOPS，GO=GIOPS，TO=TOPS）",
                  -1, &hr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

        int box = S(15);
        for (int i = 0; i < PF_N; ++i) {
            const RECT &c = g_rcPerfCell[i];
            const bool on = LoadOn(i);
            if (g_perfHover == i && !g_running.load())
                FillRound(dc, c, C_CARD_H, C_CARD_H, S(8));

            RECT cb = { c.left, c.top + S(4), c.left + box, c.top + S(4) + box };
            DrawCheck(dc, cb, on, false);

            SelectObject(dc, g_fUI);
            SetTextColor(dc, on ? C_TXT : C_SUB);
            RECT nr = { cb.right + S(6), c.top, c.right, c.top + S(22) };
            DrawTextW(dc, kPfName[i], -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            std::wstring val = L"\u2014";
            if (on) val = g_perfHave[i] ? PfFmt(i) : L"\u2026";
            SelectObject(dc, g_fSmall);
            SetTextColor(dc, (on && g_perfHave[i]) ? C_PRIMARY : C_SUB);
            RECT vr = { c.left + S(2), c.top + S(22), c.right, c.bottom };
            DrawTextW(dc, val.c_str(), -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    /* ---- log card ---- */
    {
        FillRound(dc, g_rcLogCard, C_CARD, C_LINE, S(12));
        SelectObject(dc, g_fUIb);
        SetTextColor(dc, C_TXT);
        RECT lr = { g_rcLogCard.left + pad, g_rcLogCard.top + S(5),
                    g_rcLogCard.right - pad, g_rcLogCard.top + S(26) };
        DrawTextW(dc, L"运行日志", -1, &lr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        SelectObject(dc, g_fTiny);
        SetTextColor(dc, C_SUB);
        RECT hr = { g_rcLogCard.left + pad + S(70), g_rcLogCard.top + S(5),
                    g_rcLogCard.right - pad, g_rcLogCard.top + S(26) };
        DrawTextW(dc, L"带时间戳 · 自动跟随底部 · 可选中复制（白=信息  黄=警告  红=错误）", -1, &hr,
                  DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }

    /* ---- status bar ---- */
    {
        RECT sb = { S(20), H - S(50), W - S(20), H - S(14) };
        FillRound(dc, sb, C_CARD, C_LINE, S(10));

        COLORREF col = StateColor(g_state);
        HBRUSH dot = CreateSolidBrush(col);
        RECT dr = { sb.left + S(16), sb.top + S(16), sb.left + S(24), sb.top + S(24) };
        FillRect(dc, &dr, dot);
        DeleteObject(dot);

        SelectObject(dc, g_fSmall);
        SetTextColor(dc, C_TXT);
        RECT st = { sb.left + S(32), sb.top, sb.left + S(260), sb.bottom };
        DrawTextW(dc, StateText(g_state), -1, &st, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        std::wstring extra;
        if (g_running && g_runSeconds > 0) {
            ULONGLONG el = (GetTickCount64() - g_runStart) / 1000;
            int left = g_runSeconds - (int)el;
            if (left < 0) left = 0;
            extra = Fmt(L"已运行 %02d:%02d:%02d · 剩余 %02d:%02d:%02d · 保护 %d ℃",
                        (int)el / 3600, (int)(el / 60) % 60, (int)el % 60,
                        left / 3600, (left / 60) % 60, left % 60, g_tempLimit);
        } else if (g_state == ST_PRECHECK) {
            extra = L"正在检查驱动 / NVML / 显卡与内核镜像…";
        } else if (!g_lastStopNote.empty()) {
            extra = g_lastStopNote;
        } else if (g_resValid) {
            extra = Fmt(L"上次结果：%s · 峰值 %.0f ℃ / %.0f W",
                        g_resPass ? L"通过" : L"未通过", g_resPeakT, g_resPeakP);
        }
        bool bad = (!g_running && g_resValid && !g_resPass);
        SetTextColor(dc, bad ? C_ERR : C_SUB);
        RECT er = { sb.left + S(148), sb.top, sb.right - S(140), sb.bottom };
        DrawTextW(dc, extra.c_str(), -1, &er, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (g_running && g_runSeconds > 0) {
            double p = (double)(GetTickCount64() - g_runStart) / 1000.0 / (double)g_runSeconds;
            if (p > 1) p = 1;
            RECT pb = { sb.right - S(132), sb.top + S(16), sb.right - S(16), sb.top + S(20) };
            HBRUSH bgB = CreateSolidBrush(C_TRACK);
            FillRect(dc, &pb, bgB);
            DeleteObject(bgB);
            RECT fg = pb;
            fg.right = pb.left + (int)((pb.right - pb.left) * p);
            HBRUSH fB = CreateSolidBrush(C_PRIMARY);
            FillRect(dc, &fg, fB);
            DeleteObject(fB);
        }
    }

    BitBlt(target, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bmp);
    DeleteDC(dc);
}

/* ---------------- hit testing ---------------- */
static Button *HitTest(POINT pt)
{
    for (size_t i = 0; i < g_btns.size(); ++i)
        if (PtInRect(&g_btns[i].rc, pt)) return &g_btns[i];
    return nullptr;
}

static void Layout();

/* ---------------- skin switch ---------------- */
static std::wstring IniPath()
{
    return g_exeDir + L"\\gpustress-gui.ini";
}

static void SaveThemePref()
{
    WritePrivateProfileStringW(L"gui", L"theme", Fmt(L"%d", g_theme).c_str(),
                               IniPath().c_str());
}

/* the narrow-format switch is a preference too: an operator testing 8-bit
 * formats every day should not have to tick the box every morning */
static void SaveLowpPref()
{
    WritePrivateProfileStringW(L"gui", L"lowp", g_lowp ? L"1" : L"0", IniPath().c_str());
}

static void LoadLowpPref()
{
    g_lowp = GetPrivateProfileIntW(L"gui", L"lowp", 1, IniPath().c_str()) != 0;
}

/* nine flags, one character each: fp32 fp64 int64 fp16 bf16 tf32 fp8 int8 int4.
 * The per-load strip is the detailed view of exactly the same state. */
static void SaveLoadsPref()
{
    wchar_t buf[12];
    int k = 0;
    buf[k++] = g_f32ON ? L'1' : L'0';
    buf[k++] = g_fp64  ? L'1' : L'0';
    buf[k++] = g_i64ON ? L'1' : L'0';
    for (int i = 0; i < 6; ++i) buf[k++] = (g_loadMask & (1u << i)) ? L'1' : L'0';
    buf[k] = 0;
    WritePrivateProfileStringW(L"gui", L"loads", buf, IniPath().c_str());
    SaveLowpPref();   /* keeps the old key truthful for anyone reading it */
}

static void LoadLoadsPref()
{
    wchar_t buf[12] = { 0 };
    GetPrivateProfileStringW(L"gui", L"loads", L"", buf, 12, IniPath().c_str());
    if (wcslen(buf) != 9) {
        /* first run, or an ini written before the strip existed: the old lowp
         * flag is the only thing we know about the narrow formats */
        g_loadMask = g_lowp ? 0x3Fu : 0u;
        return;
    }
    g_f32ON = buf[0] == L'1';
    g_fp64  = buf[1] == L'1';
    g_i64ON = buf[2] == L'1';
    g_loadMask = 0;
    for (int i = 0; i < 6; ++i)
        if (buf[3 + i] == L'1') g_loadMask |= 1u << i;
    g_lowp = (g_loadMask & 0x3Fu) == 0x3Fu;
}

static bool AnyLoadOn()
{
    return g_f32ON || g_fp64 || g_i64ON || g_loadMask != 0;
}

/* one click on a cell = include or exclude that load for the next run */
static void ToggleLoad(int i)
{
    if (g_running.load()) return;

    if (i == 0)      g_f32ON = !g_f32ON;
    else if (i == 1) g_fp64  = !g_fp64;
    else if (i == 2) g_i64ON = !g_i64ON;
    else             g_loadMask ^= 1u << (i - 3);

    if (!AnyLoadOn()) {                      /* refuse to leave nothing selected */
        if (i == 0)      g_f32ON = true;
        else if (i == 1) g_fp64  = true;
        else if (i == 2) g_i64ON = true;
        else             g_loadMask |= 1u << (i - 3);
        LogLine(L"至少要留一项负载，最后一项不能取消", LK_WARN);
        return;
    }
    g_lowp = (g_loadMask & 0x3Fu) == 0x3Fu;
    SaveLoadsPref();
    LogLine(LoadOn(i) ? Fmt(L"已加入 %s 负载（本次参与测试）", kPfName[i])
                      : Fmt(L"已去掉 %s 负载（本次不跑）", kPfName[i]),
            LK_META);
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void LoadThemePref()
{
    /* GetPrivateProfileIntW returns the default when the file is missing, so a
     * first run silently lands on 晨雾 without any error handling */
    int v = (int)GetPrivateProfileIntW(L"gui", L"theme", 0, IniPath().c_str());
    ApplyTheme(v);
}

/* recreate the brushes the theme owns and push the log background colour */
static void RefreshThemeSurfaces()
{
    if (g_brLog)   { DeleteObject(g_brLog);   g_brLog = nullptr; }
    if (g_brInput) { DeleteObject(g_brInput); g_brInput = nullptr; }
    g_brLog   = CreateSolidBrush(C_LOG_BG);
    g_brInput = CreateSolidBrush(C_INPUT_BG);
    if (g_log) SendMessageW(g_log, EM_SETBKGNDCOLOR, 0, (LPARAM)C_LOG_BG);

    /* native controls repaint through WM_CTLCOLOR*, so they need to be told */
    HWND kids[5] = { g_editMin, g_editTemp, g_combo, g_comboTemp, g_comboPwr };
    for (HWND h : kids)
        if (h) InvalidateRect(h, nullptr, TRUE);
}

static void SetTheme(int idx)
{
    if (idx == g_theme) return;
    ApplyTheme(idx);
    RefreshThemeSurfaces();
    SaveThemePref();
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
    LogLine(Fmt(L"[i] 配色切换为「%s」", kThemes[g_theme].name), LK_META);
}

static void SetDurHint(const std::wstring &msg)
{
    g_durHint = msg;
    g_durHintUntil = msg.empty() ? 0 : GetTickCount64() + 6000;
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

/* ---------------- window proc ---------------- */
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        /* set both sizes explicitly: the big one is what the taskbar and
         * Alt+Tab show, the small one is the title bar / caption button */
        HICON icoBig = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_GPUSTRESS),
                                         IMAGE_ICON,
                                         GetSystemMetrics(SM_CXICON),
                                         GetSystemMetrics(SM_CYICON),
                                         LR_DEFAULTCOLOR);
        HICON icoSmall = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_GPUSTRESS),
                                           IMAGE_ICON,
                                           GetSystemMetrics(SM_CXSMICON),
                                           GetSystemMetrics(SM_CYSMICON),
                                           LR_DEFAULTCOLOR);
        if (icoBig)   SendMessageW(hwnd, WM_SETICON, ICON_BIG,   (LPARAM)icoBig);
        if (icoSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icoSmall);

        g_fTitle = CreateFontW(-S(22), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fH2    = CreateFontW(-S(18), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fUI    = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fUIb   = CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fSmall = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fTiny  = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fNum   = CreateFontW(-S(24), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Microsoft YaHei UI");
        g_fMono  = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               FIXED_PITCH | FF_MODERN, L"Consolas");

        g_brLog   = CreateSolidBrush(C_LOG_BG);
        g_brInput = CreateSolidBrush(C_INPUT_BG);

        g_log = CreateWindowExW(0, L"RICHEDIT50W", L"",
                                WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE |
                                ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_READONLY | ES_NOHIDESEL,
                                0, 0, 10, 10, hwnd, (HMENU)9001, g_inst, nullptr);
        if (g_log) {
            SendMessageW(g_log, WM_SETFONT, (WPARAM)g_fMono, TRUE);
            /* a progress line is ~110 characters; soft-wrapping it drops the unit
             * ("TOPS") onto its own line and makes the log unreadable at a glance,
             * so turn word wrap off and let long lines scroll sideways */
            SendMessageW(g_log, EM_SETTARGETDEVICE, 0, 0);
            SendMessageW(g_log, EM_SETBKGNDCOLOR, 0, (LPARAM)C_LOG_BG);
            SendMessageW(g_log, EM_SETLIMITTEXT, (WPARAM)0x7FFFFFFE, 0);
            SendMessageW(g_log, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELONG(S(10), S(8)));

            CHARFORMAT2W cf;
            ZeroMemory(&cf, sizeof cf);
            cf.cbSize = sizeof cf;
            cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
            cf.yHeight = 13 * 15;      /* twips are DPI independent: 195 = 9.75 pt */
            cf.crTextColor = C_LOG_TXT;
            wcscpy_s(cf.szFaceName, L"Consolas");
            SendMessageW(g_log, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
        }

        g_combo = CreateWindowExW(0, L"COMBOBOX", L"",
                                  WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST |
                                  WS_TABSTOP,
                                  0, 0, 10, 200, hwnd, (HMENU)9002, g_inst, nullptr);
        SendMessageW(g_combo, WM_SETFONT, (WPARAM)g_fUI, TRUE);

        g_comboTemp = CreateWindowExW(0, L"COMBOBOX", L"",
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST |
                                      WS_TABSTOP,
                                      0, 0, 10, 200, hwnd, (HMENU)9006, g_inst, nullptr);
        SendMessageW(g_comboTemp, WM_SETFONT, (WPARAM)g_fUI, TRUE);
        SendMessageW(g_comboTemp, CB_ADDSTRING, 0, (LPARAM)L"80");
        SendMessageW(g_comboTemp, CB_ADDSTRING, 0, (LPARAM)L"85");
        SendMessageW(g_comboTemp, CB_ADDSTRING, 0, (LPARAM)L"90");
        SendMessageW(g_comboTemp, CB_ADDSTRING, 0, (LPARAM)L"自定义");
        SendMessageW(g_comboTemp, CB_SETCURSEL, 1, 0);

        g_editMin = CreateWindowExW(0, L"EDIT", L"10",
                                    WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER |
                                    ES_AUTOHSCROLL | WS_TABSTOP,
                                    0, 0, 10, 10, hwnd, (HMENU)9003, g_inst, nullptr);
        SendMessageW(g_editMin, WM_SETFONT, (WPARAM)g_fUI, TRUE);
        SendMessageW(g_editMin, EM_SETLIMITTEXT, 5, 0);

        /* A themed EDIT ignores the brush returned by WM_CTLCOLOREDIT and keeps
         * its own near-white face, which looks like a hole punched in a dark
         * skin. Dropping the visual style makes it a plain classic control that
         * obeys the theme; the flat look also sits better with the hand-drawn
         * cards around it. */
        for (HWND h : { g_editMin, g_editTemp })
            if (h) SetWindowTheme(h, L"", L"");

        /* combos drop the visual style too, so their face follows the skin;
         * the little arrow button the classic combo draws is overpainted by
         * ComboSub below (the themed one ignores every brush we hand it) */
        for (HWND h : { g_comboTemp, g_combo, g_comboPwr })
            if (h) SetWindowTheme(h, L"", L"");

        g_editTemp = CreateWindowExW(0, L"EDIT", L"85",
                                     WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER |
                                     ES_AUTOHSCROLL | WS_TABSTOP,
                                     0, 0, 10, 10, hwnd, (HMENU)9004, g_inst, nullptr);
        SendMessageW(g_editTemp, WM_SETFONT, (WPARAM)g_fUI, TRUE);
        SendMessageW(g_editTemp, EM_SETLIMITTEXT, 3, 0);

        /* editable dropdown: pick a preset or just type the seconds */
        g_comboPwr = CreateWindowExW(0, L"COMBOBOX", L"",
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWN |
                                     CBS_AUTOHSCROLL | WS_TABSTOP,
                                     0, 0, 10, 200, hwnd, (HMENU)9007, g_inst, nullptr);
        SendMessageW(g_comboPwr, WM_SETFONT, (WPARAM)g_fUI, TRUE);
        SendMessageW(g_comboPwr, CB_ADDSTRING, 0, (LPARAM)L"5");
        SendMessageW(g_comboPwr, CB_ADDSTRING, 0, (LPARAM)L"10");
        SendMessageW(g_comboPwr, CB_ADDSTRING, 0, (LPARAM)L"30");
        SendMessageW(g_comboPwr, CB_ADDSTRING, 0, (LPARAM)L"60");
        SetWindowTextW(g_comboPwr, L"10");

        /* created after the batch above, so strip its style here */
        SetWindowTheme(g_comboPwr, L"", L"");

        HookCombo(g_combo);
        HookCombo(g_comboTemp);
        HookCombo(g_comboPwr);

        /* the editable combo grabs focus during creation and shows its text
         * selected, which paints a bright blue block on a dark skin */
        SetFocus(hwnd);

        Layout();
        SetRunningUI(false);
        return 0;
    }

    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) { Layout(); InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int mw = S(1080), mh = S(820);
        if (mw > wa.right - wa.left - S(16)) mw = wa.right - wa.left - S(16);
        if (mh > wa.bottom - wa.top - S(16)) mh = wa.bottom - wa.top - S(16);
        mm->ptMinTrackSize.x = mw;
        mm->ptMinTrackSize.y = mh;
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        PaintAll(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        /* native EDIT / COMBO controls are not theme aware; paint their face
         * with the skin's input colours so a dark skin does not turn into a
         * row of glaring white boxes */
        HDC dc = (HDC)wp;
        SetTextColor(dc, C_TXT);
        SetBkColor(dc, C_INPUT_BG);
        return (LRESULT)g_brInput;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);

        if (id == 9002 && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                g_selGpu = sel;
                ParseGpuList();
                Layout();   /* batch mode changes the monitor card height */
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (id == 9006 && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_comboTemp, CB_GETCURSEL, 0, 0);
            static const int tv[3] = { 80, 85, 90 };
            if (sel >= 0 && sel < 3) {
                g_tempLimit = tv[sel];
                SetWindowTextW(g_editTemp, Fmt(L"%d", g_tempLimit).c_str());
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (sel == 3) {
                SetFocus(g_editTemp);
                SendMessageW(g_editTemp, EM_SETSEL, 0, -1);
            }
            return 0;
        }
        if (id == 9003 && code == EN_KILLFOCUS) {
            wchar_t b[16] = {0};
            GetWindowTextW(g_editMin, b, 16);
            std::wstring s = Trim(b);
            bool digits = !s.empty();
            for (wchar_t c : s) if (c < L'0' || c > L'9') digits = false;
            int m = digits ? _wtoi(s.c_str()) : 0;
            if (!digits || m < 1 || m > 10080) {
                SetDurHint(L"时长需为 1 ~ 10080 分钟（7 天）");
            } else {
                SetDurHint(L"");
                g_durMin = m;
                for (auto &bt : g_btns) {
                    if (bt.id >= ID_DUR_1 && bt.id <= ID_DUR_4320) {
                        int mins[7] = { 1, 5, 10, 30, 60, 120, 4320 };
                        bt.selected = (mins[bt.id - ID_DUR_1] == g_durMin);
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (id == 9007 && (code == CBN_SELCHANGE || code == CBN_KILLFOCUS)) {
            wchar_t b[8] = {0};
            GetWindowTextW(g_comboPwr, b, 8);
            int sec = _wtoi(b);
            if (code == CBN_SELCHANGE) {
                static const int pv[4] = { 5, 10, 30, 60 };
                int sel = (int)SendMessageW(g_comboPwr, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < 4) {
                    sec = pv[sel];
                    SetWindowTextW(g_comboPwr, Fmt(L"%d", sec).c_str());
                }
            }
            if (sec < 3 || sec > 300) {
                if (code == CBN_KILLFOCUS) {
                    SetDurHint(L"触顶告警时长需在 3 ~ 300 秒之间");
                    /* CB_SETCURSEL(-1) would wipe an editable combo's text, so
                     * drop the stale selection first and put the last good
                     * value back afterwards */
                    SendMessageW(g_comboPwr, CB_SETCURSEL, (WPARAM)-1, 0);
                    SetWindowTextW(g_comboPwr, Fmt(L"%d", g_powerWarnSec).c_str());
                }
                return 0;
            }
            g_powerWarnSec = sec;
            SetDurHint(L"");
            if (code == CBN_KILLFOCUS) {
                SetWindowTextW(g_comboPwr, Fmt(L"%d", g_powerWarnSec).c_str());
                int sel = (sec == 5) ? 0 : (sec == 10) ? 1 : (sec == 30) ? 2 : (sec == 60) ? 3 : -1;
                if (sel >= 0) SendMessageW(g_comboPwr, CB_SETCURSEL, (WPARAM)sel, 0);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (id == 9004 && code == EN_KILLFOCUS) {
            wchar_t b[8] = {0};
            GetWindowTextW(g_editTemp, b, 8);
            int t = _wtoi(b);
            if (t < 40 || t > 110) {
                SetDurHint(L"温度阈值需在 40 ~ 110 ℃ 之间");
                SetWindowTextW(g_editTemp, Fmt(L"%d", g_tempLimit).c_str());
            } else {
                SetDurHint(L"");
                g_tempLimit = t;
                int sel = (t == 80) ? 0 : (t == 85) ? 1 : (t == 90) ? 2 : 3;
                SendMessageW(g_comboTemp, CB_SETCURSEL, (WPARAM)sel, 0);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        bool need = false;
        Button *b = HitTest(pt);
        for (size_t i = 0; i < g_btns.size(); ++i) {
            bool h = (b == &g_btns[i]) && g_btns[i].enabled;
            if (g_btns[i].hover != h) { g_btns[i].hover = h; need = true; }
        }
        bool ch1 = PtInRect(&g_rcChkFp64, pt) != FALSE;
        bool ch3 = PtInRect(&g_rcChkLowp, pt) != FALSE;
        if (ch3 != g_chkLowpHover) { g_chkLowpHover = ch3; need = true; }
        bool ch2 = PtInRect(&g_rcChkPwr, pt) != FALSE;
        if (ch1 != g_chkFp64Hover) { g_chkFp64Hover = ch1; need = true; }
        if (ch2 != g_chkPwrHover) { g_chkPwrHover = ch2; need = true; }

        bool perfDirty = false;
        int ph = -1;
        for (int i = 0; i < PF_N; ++i)
            if (PtInRect(&g_rcPerfCell[i], pt)) { ph = i; break; }
        if (ph != g_perfHover) { g_perfHover = ph; need = true; perfDirty = true; }

        int th = -1;
        for (int i = 0; i < kThemeCount; ++i)
            if (PtInRect(&g_rcTheme[i], pt)) { th = i; break; }
        if (th != g_themeHover) { g_themeHover = th; need = true; }

        /* chart hover: nearest sample to the cursor */
        int hi = -1;
        if (g_chartN >= 2 && PtInRect(&g_rcChart, pt) && g_chartW > 0) {
            int rel = pt.x - g_chartX0;
            hi = (int)((double)rel * (double)(g_chartN - 1) / (double)g_chartW + 0.5);
            if (hi < 0) hi = 0;
            if (hi > g_chartN - 1) hi = g_chartN - 1;
            g_hoverPt = pt;
        }
        if (hi != g_hoverIdx) { g_hoverIdx = hi; need = true; }

        if (need) InvalidateStrips(true, true, true, false);
        if (perfDirty) InvalidateRect(hwnd, &g_rcPerf, FALSE);

        TRACKMOUSEEVENT tme;
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        tme.dwHoverTime = 0;
        TrackMouseEvent(&tme);
        return 0;
    }

    case WM_MOUSELEAVE:
        for (size_t i = 0; i < g_btns.size(); ++i) g_btns[i].hover = false;
        g_chkFp64Hover = g_chkPwrHover = g_chkLowpHover = false;
        g_perfHover = -1;
        g_hoverIdx = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_SETCURSOR: {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        Button *b = HitTest(pt);
        if ((b && b->enabled) || PtInRect(&g_rcChkFp64, pt) || PtInRect(&g_rcChkPwr, pt) ||
            PtInRect(&g_rcChkLowp, pt)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        if (g_chartN >= 2 && PtInRect(&g_rcChart, pt)) {
            SetCursor(LoadCursorW(nullptr, IDC_CROSS));
            return TRUE;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };

        for (int i = 0; i < kThemeCount; ++i) {
            if (PtInRect(&g_rcTheme[i], pt)) {
                SetTheme(i);
                return 0;
            }
        }

        /* the nine cells of the live strip double as the load picker */
        for (int i = 0; i < PF_N; ++i) {
            if (PtInRect(&g_rcPerfCell[i], pt)) {
                ToggleLoad(i);
                return 0;
            }
        }

        Button *b = HitTest(pt);
        if (b && b->enabled) {
            if (b->id >= ID_MODE_STRESS && b->id <= ID_MODE_GFX) {
                g_mode = b->id - ID_MODE_STRESS;
                for (auto &x : g_btns)
                    if (x.id >= ID_MODE_STRESS && x.id <= ID_MODE_GFX)
                        x.selected = (x.id == b->id);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (b->id >= ID_DUR_1 && b->id <= ID_DUR_4320) {
                int mins[7] = { 1, 5, 10, 30, 60, 120, 4320 };
                g_durMin = mins[b->id - ID_DUR_1];
                SetWindowTextW(g_editMin, Fmt(L"%d", g_durMin).c_str());
                SetDurHint(L"");
                for (auto &x : g_btns)
                    if (x.id >= ID_DUR_1 && x.id <= ID_DUR_4320)
                        x.selected = (x.id == b->id);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            switch (b->id) {
            case ID_START: {
                wchar_t buf[16] = {0};
                GetWindowTextW(g_editMin, buf, 16);
                int m = _wtoi(buf);
                if (m < 1 || m > 10080) {
                    SetDurHint(L"时长需为 1 ~ 10080 分钟（7 天）");
                    SetFocus(g_editMin);
                    return 0;
                }
                g_durMin = m;
                if (g_durMin >= 240) {
                    std::wstring q = Fmt(L"即将连续压测 %d 小时（%d 分钟）。\n期间显卡会持续满载，确定开始吗？",
                                         g_durMin / 60, g_durMin);
                    if (MessageBoxW(hwnd, q.c_str(), L"长时老化测试",
                                    MB_YESNO | MB_ICONQUESTION) != IDYES)
                        return 0;
                }
                StartRun(g_mode, g_durMin * 60);
                return 0;
            }
            case ID_STOP:
                StopRun();
                return 0;
            case ID_PRECHECK: {
                SetState(ST_PRECHECK);
                UpdateWindow(hwnd);
                LogLine(L"手动运行前置硬件自检…", LK_META);
                bool ok = RunPreflight(true);
                SetState(ok ? ST_IDLE : ST_FAIL);
                if (ok) {
                    MessageBoxW(hwnd,
                                g_preWarn ? L"自检通过（有告警，见日志 WARN 行）。\n\n"
                                            L"CUDA 环境、NVML 读传感器、显卡状态、内核镜像均可用。"
                                          : L"自检全部通过。\n\n"
                                            L"CUDA 环境、NVML 读传感器、显卡状态、内核镜像均可用。",
                                L"前置硬件自检", MB_ICONINFORMATION);
                } else {
                    MessageBoxW(hwnd,
                                L"自检未通过，测试不应开始。\n\n请看日志里的 FAIL 行。",
                                L"前置硬件自检", MB_ICONERROR);
                }
                if (ok) SetState(ST_IDLE);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            case ID_EXPORT:
                ExportReport();
                return 0;
            case ID_OPEN:
                ShellExecuteW(hwnd, L"open", g_exeDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            case ID_SHOT:
                SaveScreenshot();
                return 0;
            default:
                break;
            }
        }

        if (!g_running.load()) {
            if (PtInRect(&g_rcChkFp64, pt)) {
                g_fp64 = !g_fp64;
                if (g_fp64) {
                    LogLine(L"已启用 FP64 双精度负载", LK_META);
                    if (!IsDatacenterCard(CurDev().name)) {
                        LogLine(L"提示：这块卡的 FP64 只有 FP32 的 1/64 速率，"
                                L"那段负载很轻、几乎不发热，本次最高功耗会明显偏低", LK_WARN);
                    }
                } else {
                    LogLine(L"已关闭 FP64 双精度负载", LK_META);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&g_rcChkLowp, pt)) {
                g_lowp = !g_lowp;
                /* this checkbox is the "all six or none" shortcut for the six cells
                 * in the live strip - keep the two views of the same state in step */
                g_loadMask = g_lowp ? 0x3Fu : 0u;
                if (!AnyLoadOn()) g_loadMask = 0x3Fu;   /* never leave nothing on */
                g_lowp = (g_loadMask & 0x3Fu) == 0x3Fu;
                SaveLoadsPref();
                LogLine(g_lowp ? Fmt(L"已启用低精度负载：FP16 / BF16 / TF32 / FP8 / INT8 / INT4"
                                     L"（%s 不支持的型号会自动跳过）", CurDev().name.c_str())
                               : std::wstring(L"已关闭低精度负载"),
                        LK_META);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&g_rcChkPwr, pt)) {
                g_powerWarn = !g_powerWarn;
                LogLine(g_powerWarn ? Fmt(L"功耗触顶告警已开启（连续 %d 秒贴住上限即告警）", g_powerWarnSec)
                                    : std::wstring(L"功耗触顶告警已关闭"),
                        g_powerWarn ? LK_META : LK_META);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        return 0;
    }

    case WM_APP_LOG: {
        std::string s;
        { std::lock_guard<std::mutex> lk(g_mu); s.swap(g_pending); }
        if (!s.empty()) FeedOutput(s);
        return 0;
    }

    case WM_APP_METRIC: {
        Metrics m;
        { std::lock_guard<std::mutex> lk(g_mu); m = g_met; }

        bool running = g_running.load();
        Sample s;
        s.temp = m.temp >= 0 ? m.temp : 0;
        s.power = m.power;
        s.util = m.util;
        s.clock = m.clock;
        s.sec = running ? (int)((GetTickCount64() - g_runStart) / 1000) : 0;
        g_hist.push_back(s);
        if (g_hist.size() > HIST_MAX) g_hist.erase(g_hist.begin());
        if (g_hoverIdx >= (int)g_hist.size()) g_hoverIdx = -1;

        if (running) {
            if (s.temp > g_liveMaxT) g_liveMaxT = s.temp;
            if (s.power > g_liveMaxP) g_liveMaxP = s.power;
            if (m.thr_thermal) ++g_thrThermal;
            if (m.thr_power)   ++g_thrPower;
            if (m.pcie_gen > g_pcieGen) g_pcieGen = m.pcie_gen;
            if (m.pcie_width > g_pcieWidth) g_pcieWidth = m.pcie_width;

            /* ECC is fatal: stop at once and say why */
            if (m.ecc_unc > g_eccSeen) {
                LogLine(Fmt(L"[!] ECC 不可纠正错误增加：%llu（此前 %llu）——显存可能已损坏",
                            m.ecc_unc, g_eccSeen), LK_ERR);
                g_eccSeen = m.ecc_unc;
                LogLine(L"[!] 自动停止：ECC 告警", LK_ERR);
                StopRun(STOP_ECC);
            }

            /* temperature protection: always stops, threshold is configurable */
            if (g_tempLimit > 0 && m.temp >= g_tempLimit) {
                LogLine(Fmt(L"[!] 温度 %.0f ℃ 已达阈值 %d ℃，自动停止（阈值可在左侧修改）",
                            m.temp, g_tempLimit), LK_ERR);
                StopRun(STOP_TEMP);
            } else if (g_tempLimit > 0 && m.temp >= g_tempLimit - 8 &&
                       (int)m.temp / 5 != g_warnedTemp / 5) {
                g_warnedTemp = (int)m.temp;
                if (GetTickCount64() - g_lastWarn > 30000) {
                    g_lastWarn = GetTickCount64();
                    LogLine(Fmt(L"温度偏高：%.0f ℃（保护阈值 %d ℃）", m.temp, g_tempLimit), LK_WARN);
                }
            }

            /* sustained power-cap alarm: the bit is sampled once a second, so a
             * run of N samples means "it has been pinned for N seconds" */
            if (g_powerWarn) {
                if (m.thr_power) {
                    if (!g_pwrSince) g_pwrSince = GetTickCount64();
                    else if (!g_pwrWarned &&
                             GetTickCount64() - g_pwrSince >= (ULONGLONG)g_powerWarnSec * 1000) {
                        g_pwrWarned = true;
                        LogLine(Fmt(L"[!] 功耗已连续 %d 秒贴住上限 %.0f W（power limit）——散热或供电余量不足时会长期顶在这里；仅告警，不停机",
                                    g_powerWarnSec, m.limit), LK_WARN);
                    }
                } else {
                    g_pwrSince = 0;
                    g_pwrWarned = false;
                }
            }

            /* a full sensor snapshot every 30 s keeps the log self-contained */
            static ULONGLONG lastSnap = 0;
            if (GetTickCount64() - lastSnap >= 30000) {
                lastSnap = GetTickCount64();
                std::wstring pcieNow = m.pcie_gen > 0
                                       ? Fmt(L"Gen%d x%d", m.pcie_gen, m.pcie_width) : L"—";
                if (m.pcie_gen_max > 0)
                    pcieNow += Fmt(L"（最大 Gen%d x%d）", m.pcie_gen_max, m.pcie_width_max);
                LogLine(Fmt(L"[监控] 温度 %.0f ℃ · 功耗 %.0f/%.0f W · 占用 %.0f%% · "
                            L"显存 %.1f/%.0f GB · 核心 %.0f MHz · 显存 %.0f MHz · 风扇 %s · "
                            L"PCIe %s · ECC %s · 降频 %s",
                            m.temp, m.power, m.limit, m.util, m.vram_used, m.vram_total,
                            m.clock, m.clock_mem,
                            m.fan >= 0 ? Fmt(L"%.0f%%", m.fan).c_str() : L"—",
                            pcieNow.c_str(),
                            m.has_ecc ? Fmt(L"%llu", m.ecc_unc).c_str() : L"—",
                            m.thr_thermal ? L"热降频" : (m.thr_power ? L"功耗墙" : L"无")), LK_META);
            }
        }

        InvalidateStrips(true, false, true, true);
        return 0;
    }

    case WM_APP_DONE: {
        int code = (int)wp;
        g_exitCode = code;
        g_running = false;
        g_hProc = nullptr;
        {
            std::string s;
            { std::lock_guard<std::mutex> lk(g_mu); s.swap(g_pending); }
            if (!s.empty()) FeedOutput(s);
        }
        if (!g_lineBuf.empty()) {
            LogLine(g_lineBuf, ClassifyCliLine(g_lineBuf, g_state));
            g_lineBuf.clear();
        }

        if (g_stopReason == STOP_TEMP) {
            LogLine(L"=== 已停止：触发温度保护（测试未完成，未生成报告）===", LK_ERR);
            g_lastStopNote = Fmt(L"上次测试：%s ｜ 温度保护中断 · 未生成报告", ModeName(g_runMode));
            SetState(ST_FAIL);
        } else if (g_stopReason == STOP_ECC) {
            LogLine(L"=== 已停止：ECC 告警（测试未完成，未生成报告）===", LK_ERR);
            g_lastStopNote = Fmt(L"上次测试：%s ｜ ECC 告警中断 · 未生成报告", ModeName(g_runMode));
            SetState(ST_FAIL);
        } else if (g_stopReason == STOP_USER) {
            LogLine(L"=== 已手动停止（测试未完成，未生成报告）===", LK_WARN);
            g_lastStopNote = Fmt(L"上次测试：%s ｜ 手动中断 · 未生成报告", ModeName(g_runMode));
            SetState(ST_IDLE);
        } else if (code == 0) {
            LogLine(L"=== 完成：校验通过（退出码 0）===", LK_OK);
            SetState(ST_DONE);
        } else if (code == 2) {
            LogLine(L"=== 完成：未通过 / 环境问题（退出码 2）===", LK_ERR);
            SetState(ST_FAIL);
        } else {
            LogLine(Fmt(L"=== 结束：退出码 %d ===", code), LK_ERR);
            SetState(ST_FAIL);
        }

        g_resMode = g_runMode;
        if (g_stopReason == STOP_NONE) {
            /* only a completed run has a report to read */
            LoadSummary();
            g_resValid = true;
            g_resPass = (code == 0);
            if (!g_rows.empty()) {
                const RunRow *worst = &g_rows[0];
                for (const auto &r : g_rows) {
                    if (r.errs > worst->errs || r.peak_t > worst->peak_t) worst = &r;
                    if (!r.pass) g_resPass = false;
                }
                g_resPeakT = worst->peak_t;
                g_resPeakP = worst->peak_p;
                g_resLimit = worst->plim;
                g_resErrs  = worst->errs;
                g_resThrT  = worst->thr_t;
                g_resThrP  = worst->thr_p;
                LogLine(Fmt(L"结果：峰值 %.0f ℃ / %.0f W · 错误 %lld · %s",
                            worst->peak_t, worst->peak_p, worst->errs,
                            g_resPass ? L"PASS" : L"FAIL"),
                        g_resPass ? LK_OK : LK_ERR);
            } else {
                g_resPeakT = g_liveMaxT;
                g_resPeakP = g_liveMaxP;
                g_resLimit = g_met.limit;
                g_resErrs  = 0;
                g_resThrT  = g_thrThermal;
                g_resThrP  = g_thrPower;
            }
            if (g_resLimit > 0 && g_resPeakP > g_resLimit + 1.0) {
                LogLine(Fmt(L"[i] 本次最高功耗 %.0f W = 本次上限 %.0f W 的 %.0f%%：功耗表按 1 秒采样取最大值，"
                            L"Boost 瞬时超调属正常，不是读数错误",
                            g_resPeakP, g_resLimit, g_resPeakP / g_resLimit * 100.0), LK_META);
            }
            LogLine(L"报告已写入工具目录：report.json · last.csv", LK_META);
        } else {
            /* report.json / last.csv still hold the PREVIOUS run - never surface
             * them as this run's result */
            g_rows.clear();
            g_resValid = false;
            g_resPass = false;
            g_resAborted = true;
            g_resNote = (g_stopReason == STOP_TEMP) ? L"温度保护触发"
                      : (g_stopReason == STOP_ECC)  ? L"ECC 告警"
                                                    : L"手动停止";
            g_resPeakT = g_liveMaxT;
            g_resPeakP = g_liveMaxP;
            g_resErrs = 0;
            g_resThrT = g_thrThermal;
            g_resThrP = g_thrPower;
        }

        SetRunningUI(false);
        Layout();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_TIMER: {
        if (wp == 1) {
            if (!g_durHint.empty() && GetTickCount64() > g_durHintUntil) SetDurHint(L"");
            if (g_running) InvalidateStrips(false, false, true, true);
        }
        return 0;
    }

    case WM_CLOSE:
        if (g_running) {
            int r = MessageBoxW(hwnd, L"压测还在运行，确定要停止并退出吗？", L"确认退出",
                                MB_YESNO | MB_ICONQUESTION);
            if (r != IDYES) return 0;
            StopRun();
            Sleep(150);
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* The console tool lives in the same binary now (see gpustress.cpp), so the
 * entry point has to decide which face to show before touching GDI, themes or
 * NVML. A GUI-subsystem process inherits no console, so borrow the parent's. */
static int RunCliMode()
{
    /* A GUI-subsystem process usually comes up with no usable stdout. Only take
     * over the handles when there really is nothing to write to - redirecting to
     * CONOUT$ would otherwise throw away a pipe or a file the caller set up. */
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  type = (hOut && hOut != INVALID_HANDLE_VALUE)
                    ? GetFileType(hOut) : FILE_TYPE_UNKNOWN;
    if (type == FILE_TYPE_UNKNOWN) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS) && !AllocConsole())
            return 2;
        FILE *f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
        freopen_s(&f, "CONIN$",  "r", stdin);
    }
    SetConsoleOutputCP(CP_UTF8);

    int wa = 0;
    LPWSTR *wv = CommandLineToArgvW(GetCommandLineW(), &wa);
    std::vector<std::string> store;
    std::vector<char *> av;
    if (wv) {
        for (int i = 0; i < wa; ++i) {
            if (i > 0 && !wcscmp(wv[i], L"--cli")) continue;
            char buf[4096];
            if (!WideCharToMultiByte(CP_ACP, 0, wv[i], -1, buf, sizeof buf, nullptr, nullptr))
                buf[0] = 0;
            store.push_back(buf);
        }
        LocalFree(wv);
    }
    for (size_t i = 0; i < store.size(); ++i) av.push_back(const_cast<char *>(store[i].c_str()));
    if (av.empty()) av.push_back(const_cast<char *>("gpustress"));

    int rc = gpustress_cli_main((int)av.size(), av.data());
    return rc;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int)
{
    {
        int wa = 0;
        LPWSTR *wv = CommandLineToArgvW(GetCommandLineW(), &wa);
        bool cli = false;
        for (int i = 1; wv && i < wa; ++i)
            if (!wcscmp(wv[i], L"--cli") || !wcscmp(wv[i], L"-cli")) cli = true;
        if (wv) LocalFree(wv);
        if (cli) return RunCliMode();
    }

    g_inst = inst;
    g_exeDir = ExeDir();

    /* skin first: every painter reads the C_* slots, and the window is created
     * further down, so the very first paint is already in the right colours */
    LoadThemePref();
    LoadLowpPref();
    LoadLoadsPref();

    /* DPI awareness has to come first: querying the DPI before the process is
     * marked aware returns a virtualised 96 and the whole layout ends up half
     * size on a 200% display */
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    if (g_dpi < 96) g_dpi = 96;

    if (AnyOtherInstance()) {
        MessageBoxW(nullptr, L"GPU 压力测试已经在运行。\n同时开两个会抢同一张显卡，"
                             L"压测结果和日志都会乱掉。", L"已在运行", MB_ICONINFORMATION);
        return 1;
    }

    {
        Gdiplus::GdiplusStartupInput in;
        if (Gdiplus::GdiplusStartup(&g_gdiplus, &in, nullptr) != Gdiplus::Ok) g_gdiplus = 0;
    }

    LoadLibraryW(L"Msftedit.dll");
    nvml_open();

    /* uxtheme's undocumented SetPreferredAppMode(ForceDark): without it the
     * "DarkMode_CFD" combo theme is ignored and native scrollbars stay light.
     * Ordinal 135 is stable from Win10 1903 through Win11; if it is missing
     * this simply does nothing and the light fallback stays in place. */
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) {
        typedef int (WINAPI *SetPreferredAppMode_t)(int);
        if (auto fn = (SetPreferredAppMode_t)GetProcAddress(ux, MAKEINTRESOURCEA(135)))
            fn(2 /* ForceDark */);
    }

    ParseGpuList();
    g_selGpu = 0;

    /* default FP64 on datacenter cards, same policy as the console tool */
    if (!g_devs.empty() && IsDatacenterCard(g_devs[0].name)) g_fp64 = true;

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"GpuStressGuiWnd";
    wc.hIcon         = LoadIconW(inst, MAKEINTRESOURCEW(IDI_GPUSTRESS));
    wc.hIconSm       = LoadIconW(inst, MAKEINTRESOURCEW(IDI_GPUSTRESS));
    RegisterClassExW(&wc);

    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = S(1200), h = S(880);
    int maxW = wa.right - wa.left - S(24);
    int maxH = wa.bottom - wa.top - S(24);
    if (w > maxW) w = maxW;
    if (h > maxH) h = maxH;
    int sx = wa.left + (wa.right - wa.left - w) / 2;
    int sy = wa.top + (wa.bottom - wa.top - h) / 2;
    if (sx < wa.left) sx = wa.left;
    if (sy < wa.top) sy = wa.top;

    /* WS_CLIPCHILDREN is what keeps the picture still: without it every paint
     * of the parent's full-client bitmap lands on top of the log and the edit
     * boxes, and they only repaint when something else pokes them - which the
     * eye reads as a constant flicker. */
    HWND hwnd = CreateWindowExW(0, L"GpuStressGuiWnd", L"GPU 压力测试",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                sx, sy, w, h,
                                nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetTimer(hwnd, 1, 1000, nullptr);

    /* start the sensor thread before anything is printed, so the panel fills in */
    std::thread(MetricsLoop).detach();

    FillCombo();
    Layout();

    LogText(L"GPU 压力测试工具 · 鼠标点击即用", LK_NORMAL);
    LogLine(L"工具目录：" + g_exeDir, LK_META);
    RunPreflight(true);
    LogLine(L"准备就绪：选模式、选时长，点「开始测试」。", LK_META);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_gdiplus) Gdiplus::GdiplusShutdown(g_gdiplus);
    return 0;
}
