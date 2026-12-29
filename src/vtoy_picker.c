/*
 * vtoy_picker.c - touch-driven boot image picker for Ventoy
 *
 *   UEFI firmware ({bootmgr}) -> vtoy_picker.efi -> Ventoy BOOTX64.EFI   (v3d)
 *
 * Target: Lenovo Yoga Book YB1-X91F, where only the main touchscreen
 * (EFI_ABSOLUTE_POINTER_PROTOCOL) may work before an OS is running.
 *
 * What it does:
 *   1. finds the Ventoy data partition (partition 1) and VTOYEFI (partition 2);
 *      if partition 1 is unreadable (exFAT), it loads *.efi drivers from
 *      .\drivers or .\drivers_x64 next to itself (e.g. efifs exfat_x64.efi),
 *      reconnects all controllers and looks again;
 *   2. lists images (*.iso *.wim *.img *.vhd *.vhdx *.efi, recursive) and the
 *      F6 menu entries from \ventoy\ventoy_grub.cfg;
 *   3. shows big touch buttons (GOP), touch via absolute pointer, keyboard as
 *      fallback, with a 3-tap calibration wizard and a crosshair touch test;
 *   4. on selection: backs up ventoy.json, changes ONLY VTOY_DEFAULT_IMAGE,
 *      then chain-loads \EFI\BOOT\BOOTX64.EFI from VTOYEFI.
 *
 * Built with GNU-EFI (see Makefile). License of this file: MIT.
 */
#include "picker.h"
#include "font8x16.h"

/* v4.3.1: version shown on the main screen. Defined here unless the Makefile
 * (VERSION=...) or a CI build passes -DPICKER_VERSION=L"..." on the command line. */
#ifndef PICKER_VERSION
#define PICKER_VERSION L"1.0.1"
#endif

/* ======================= compile-time configuration ======================= */
/* Defaults; everything here except MAX_* can be overridden at runtime by
 * vtoy_picker.cfg next to the .efi (written by the calibration wizard).      */

/* Touch digitizer -> GOP framebuffer mapping (raw axes before rotation)      */
#ifndef SWAP_TOUCH_AXES
#define SWAP_TOUCH_AXES 0      /* 1: digitizer X drives screen Y and vice versa */
#endif
#ifndef INVERT_X
#define INVERT_X 0             /* 1: mirror horizontally (after swap)          */
#endif
#ifndef INVERT_Y
#define INVERT_Y 0             /* 1: mirror vertically (after swap)            */
#endif
/* Rotate the drawn UI: 0, 90, 180 or 270 degrees clockwise. Useful when the
 * firmware framebuffer is the panel's native portrait 1200x1920.             */
#ifndef ROTATE_UI
#define ROTATE_UI 0
#endif
/* 1: draw crosshair + raw/mapped coordinates for every tap on all screens    */
#ifndef TOUCH_DEBUG
#define TOUCH_DEBUG 0
#endif
/* 1: run the 3-tap calibration automatically when no vtoy_picker.cfg exists  */
#ifndef CALIBRATE_ON_FIRST_RUN
#define CALIBRATE_ON_FIRST_RUN 1
#endif
/* 1 (default): some touch firmware (Yoga Book YB1-X91F) reports coordinates but
 *    never sets ActiveButtons; treat any new coordinate report as a touch
 *    (release = RELEASE_QUIET_MS without new reports). Pointers that have
 *    reported ActiveButtons at least once keep the normal press/release logic. */
#ifndef ACCEPT_ZERO_BUTTON_TOUCH
#define ACCEPT_ZERO_BUTTON_TOUCH 1
#endif
#define MAX_SCAN_DEPTH   3     /* folder depth for image search (0 = root only)  */
#define MAX_ITEMS        512
#define MAX_BUTTONS      64
#define MAX_POINTERS     8
#define TICK_MS          20    /* input poll period                              */
#define RELEASE_QUIET_MS 400   /* no reports this long while "down" = released   */
#define CFG_NAME         L"vtoy_picker.cfg"

/* ================================ globals ================================= */
static EFI_HANDLE                gImage;
static EFI_LOADED_IMAGE         *gLoaded;
static CHAR16                    gSelfDir[256];      /* e.g. \EFI\tools          */
static EFI_HANDLE                gSelfDev;           /* volume we were loaded from */
static EFI_GRAPHICS_OUTPUT_PROTOCOL *gGop;
static UINT32 gPW, gPH;           /* physical GOP resolution                     */
static UINT32 gLW, gLH;           /* logical (after rotation) resolution         */
static UINT32 *gBack;             /* logical back buffer, 0x00RRGGBB             */
static UINT32 *gRot;              /* physical buffer for rotated presents        */
static UINTN   gScale = 3;        /* font scale                                  */

typedef struct {
    INTN rotate;                  /* 0/90/180/270                                */
    INTN swap, invx, invy;        /* raw->physical axis mapping                  */
    INTN ax, bx, ay, by;          /* fine linear correction: p = u*a/10000 + b   */
    INTN debug, zerobtn;
    /* v4 */
    INTN autoboot;                /* auto-boot countdown seconds, 0 = off        */
    INTN remember_last;           /* 1: the last booted entry is the default     */
    INTN mode_w, mode_h;          /* saved GOP resolution, 0 = firmware's mode   */
    CHAR8 def[512];               /* starred default: a VTOY_DEFAULT_IMAGE value (old "@windows" = none) */
    CHAR8 last[512];              /* last booted entry, same format              */
    /* v4.3.4 */
    INTN confirm_boot;            /* 1: ask "Set as default and boot?" before booting a picked entry (default) */
    /* v4.4.2 */
    INTN text_size;               /* 0 small, 1 normal (default), 2 large, 3 extra large */
} CONFIG;
static CONFIG gCfg = { ROTATE_UI, SWAP_TOUCH_AXES, INVERT_X, INVERT_Y,
                       10000, 0, 10000, 0, TOUCH_DEBUG, ACCEPT_ZERO_BUTTON_TOUCH,
                       0, 0, 0, 0, "", "", 1, 1 };
static BOOLEAN gCfgLoaded = FALSE;

static EFI_ABSOLUTE_POINTER_PROTOCOL *gPtr[MAX_POINTERS];
static UINTN gNPtr = 0;
static EFI_EVENT gTimer;

/* Ventoy volumes */
static EFI_HANDLE gDataH, gEfiH;  /* partition 1 (data) / partition 2 (VTOYEFI)  */
static EFI_FILE_HANDLE gDataRoot;
static CHAR16 gStatus[160];       /* status line shown in header                 */
static CHAR16 gDrvMsg[160];

typedef struct {
    CHAR16 *label;                /* shown on the button                         */
    CHAR8  *value;                /* VTOY_DEFAULT_IMAGE value (UTF-8)            */
    BOOLEAN f6;                   /* F6 menu entry rather than a file            */
} ITEM;
static ITEM  gItems[MAX_ITEMS];
static UINTN gNItems = 0;
static JSON_INFO gJson;           /* parsed current ventoy.json                  */
static BOOLEAN gJsonPresent = FALSE;

/* ================================ colours ================================= */
#define C_BG       0x101820
#define C_HEAD     0x1E3A5F
#define C_BTN      0x2D3E50
#define C_BTN_DEF  0x1F7A3A       /* current default                             */
#define C_BTN_ACT  0x2E86C1       /* action buttons                              */
#define C_BTN_DIS  0x262B30
#define C_BTN_RED  0x9B2C2C
#define C_PRESS    0xF5B041
#define C_FOCUS    0xF5B041
#define C_TEXT     0xFFFFFF
#define C_TEXT_DIM 0x8899AA
#define C_CROSS    0xFF3030

/* =============================== drawing ================================== */
static VOID Fill(INTN x, INTN y, INTN w, INTN h, UINT32 c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (INTN)gLW) w = gLW - x;
    if (y + h > (INTN)gLH) h = gLH - y;
    if (w <= 0 || h <= 0) return;
    for (INTN j = 0; j < h; j++) {
        UINT32 *p = gBack + (y + j) * gLW + x;
        for (INTN i = 0; i < w; i++) p[i] = c;
    }
}

static VOID Frame(INTN x, INTN y, INTN w, INTN h, INTN t, UINT32 c)
{
    Fill(x, y, w, t, c); Fill(x, y + h - t, w, t, c);
    Fill(x, y, t, h, c); Fill(x + w - t, y, t, h, c);
}

static VOID DrawChar(INTN x, INTN y, CHAR16 ch, UINTN s, UINT32 c)
{
    if (ch < 0x20 || ch > 0x7E) ch = '?';
    const unsigned char *g = font8x16[ch - 0x20];
    for (UINTN row = 0; row < 16; row++)
        for (UINTN col = 0; col < 8; col++)
            if (g[row] & (0x80 >> col)) Fill(x + col * s, y + row * s, s, s, c);
}

/* Draw text clipped to maxw pixels. If it doesn't fit, an ellipsis is used:
 * keep_tail=TRUE keeps the end of the string ("...ages/foo.iso"),
 * otherwise the start ("Windows (intern..."). */
static VOID DrawText(INTN x, INTN y, const CHAR16 *s, UINTN sc, UINT32 c, INTN maxw, BOOLEAN keep_tail)
{
    UINTN n = StrLen(s), cw = 8 * sc;
    UINTN fit = maxw > 0 ? (UINTN)maxw / cw : n;
    if (n <= fit) {
        for (UINTN i = 0; i < n; i++) DrawChar(x + i * cw, y, s[i], sc, c);
        return;
    }
    if (fit < 4) fit = 4;
    UINTN keep = fit - 3;
    if (keep_tail) {
        for (UINTN i = 0; i < 3; i++) DrawChar(x + i * cw, y, '.', sc, c);
        for (UINTN i = 0; i < keep; i++) DrawChar(x + (3 + i) * cw, y, s[n - keep + i], sc, c);
    } else {
        for (UINTN i = 0; i < keep; i++) DrawChar(x + i * cw, y, s[i], sc, c);
        for (UINTN i = 0; i < 3; i++) DrawChar(x + (keep + i) * cw, y, '.', sc, c);
    }
}

static UINTN TextW(const CHAR16 *s, UINTN sc) { return StrLen(s) * 8 * sc; }

static VOID Crosshair(INTN x, INTN y)
{
    Fill(x - 40, y - 2, 80, 5, C_CROSS);
    Fill(x - 2, y - 40, 5, 80, C_CROSS);
    Frame(x - 14, y - 14, 29, 29, 3, C_CROSS);
}

/* logical <-> physical coordinate transforms for the UI rotation */
static VOID LogToPhys(INTN lx, INTN ly, INTN *px, INTN *py)
{
    switch (gCfg.rotate) {
    case 90:  *px = gPW - 1 - ly; *py = lx; break;
    case 180: *px = gPW - 1 - lx; *py = gPH - 1 - ly; break;
    case 270: *px = ly; *py = gPH - 1 - lx; break;
    default:  *px = lx; *py = ly; break;
    }
}
static VOID PhysToLog(INTN px, INTN py, INTN *lx, INTN *ly)
{
    switch (gCfg.rotate) {
    case 90:  *lx = py; *ly = gPW - 1 - px; break;
    case 180: *lx = gPW - 1 - px; *ly = gPH - 1 - py; break;
    case 270: *lx = gPH - 1 - py; *ly = px; break;
    default:  *lx = px; *ly = py; break;
    }
}

static UINTN gBaseScale = 3;      /* v4.4.2: scale from the resolution alone (= v4.4.1 gScale) */
static UINTN gLineScale = 2;      /* v4.4.2: scale of the yellow header line (2 in v4.4.1)     */

/* v4.4.2: the 8x16 bitmap font is drawn in whole-pixel steps only, so the text sizes are
 * neighbouring integer scales: Small = base-1 (min 1), Normal = base, Large = base+1,
 * Extra large = base+2. */
static UINTN TextSizeScale(UINTN base, INTN ts)
{
    INTN sc = (INTN)base + (ts - 1);
    if (sc < 1) sc = 1;
    return (UINTN)sc;
}

static VOID SetupLogical(VOID)
{
    if (gCfg.rotate == 90 || gCfg.rotate == 270) { gLW = gPH; gLH = gPW; }
    else { gLW = gPW; gLH = gPH; }
    UINT32 m = gLW < gLH ? gLW : gLH;
    gBaseScale = m >= 1000 ? 3 : (m >= 600 ? 2 : 1);
    gScale = TextSizeScale(gBaseScale, gCfg.text_size);
    gLineScale = (2 * gScale + gBaseScale / 2) / gBaseScale;   /* Normal: exactly 2 */
    if (gLineScale < 1) gLineScale = 1;
}

/* Copy back buffer to the screen, rotating if needed */
static VOID Present(VOID)
{
    UINT32 *src = gBack;
    if (gCfg.rotate) {
        for (UINT32 ly = 0; ly < gLH; ly++)
            for (UINT32 lx = 0; lx < gLW; lx++) {
                INTN px, py; LogToPhys(lx, ly, &px, &py);
                gRot[py * gPW + px] = gBack[ly * gLW + lx];
            }
        src = gRot;
    }
    /* our 0x00RRGGBB matches EFI_GRAPHICS_OUTPUT_BLT_PIXEL (B,G,R,reserved) */
    gGop->Blt(gGop, (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)src, EfiBltBufferToVideo,
              0, 0, 0, 0, gPW, gPH, 0);
}

/* ============================= config file ================================ */
static VOID KeyLogFlush(VOID);   /* v4.3.1, defined with the input code */

static EFI_FILE_HANDLE SelfRoot(VOID)
{
    EFI_FILE_IO_INTERFACE *fs; EFI_FILE_HANDLE r;
    EFI_GUID g = SIMPLE_FILE_SYSTEM_PROTOCOL;
    if (!gSelfDev || EFI_ERROR(BS->HandleProtocol(gSelfDev, &g, (VOID **)&fs))) return NULL;
    if (EFI_ERROR(fs->OpenVolume(fs, &r))) return NULL;
    return r;
}

static VOID CfgPath(CHAR16 *buf, UINTN sz, const CHAR16 *name) { SPrint(buf, sz, L"%s\\%s", gSelfDir, name); }

static INTN ParseInt(const CHAR8 *s)
{
    INTN v = 0, neg = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

/* v4: keys we do not know (e.g. an older "skip_refind=") are kept verbatim and written back */
#define MAX_EXTRA_CFG 1024
static CHAR8 gCfgExtra[MAX_EXTRA_CFG];
static UINTN gCfgExtraLen = 0;

static VOID KeepExtraLine(const CHAR8 *line)
{
    UINTN n = AStrLen(line);
    if (!n || gCfgExtraLen + n + 2 >= MAX_EXTRA_CFG) return;
    CopyMem(gCfgExtra + gCfgExtraLen, (VOID *)line, n); gCfgExtraLen += n;
    gCfgExtra[gCfgExtraLen++] = '\n'; gCfgExtra[gCfgExtraLen] = 0;
}

static VOID CopyTrimmed(CHAR8 *dst, UINTN sz, const CHAR8 *src)
{
    while (*src == ' ' || *src == '\t') src++;
    UINTN n = AStrLen(src);
    while (n && (src[n - 1] == ' ' || src[n - 1] == '\t' || src[n - 1] == '\r')) n--;
    if (n >= sz) n = sz - 1;
    CopyMem(dst, (VOID *)src, n); dst[n] = 0;
}

static BOOLEAN IsKnownCfgKey(const CHAR8 *k)
{
    static const CHAR8 *keys[] = { (CHAR8 *)"rotate", (CHAR8 *)"swap", (CHAR8 *)"invx", (CHAR8 *)"invy",
        (CHAR8 *)"ax", (CHAR8 *)"bx", (CHAR8 *)"ay", (CHAR8 *)"by", (CHAR8 *)"debug", (CHAR8 *)"zerobtn",
        (CHAR8 *)"autoboot", (CHAR8 *)"remember_last", (CHAR8 *)"default", (CHAR8 *)"last",
        (CHAR8 *)"mode_w", (CHAR8 *)"mode_h", (CHAR8 *)"confirm_boot", (CHAR8 *)"text_size" };
    for (UINTN i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) if (!AStrICmp(k, keys[i])) return TRUE;
    return FALSE;
}

static VOID LoadConfig(VOID)
{
    EFI_FILE_HANDLE r = SelfRoot(); if (!r) return;
    CHAR16 p[300]; CHAR8 *d; UINTN n;
    CfgPath(p, sizeof(p), CFG_NAME);
    if (EFI_ERROR(ReadWholeFile(r, p, &d, &n))) { r->Close(r); return; }
    gCfgLoaded = TRUE;
    gCfgExtraLen = 0; gCfgExtra[0] = 0;
    CHAR8 *line = d;
    while (*line) {
        CHAR8 *e = line; while (*e && *e != '\n') e++;
        CHAR8 save = *e; *e = 0;
        CHAR8 *eq = line; while (*eq && *eq != '=') eq++;
        BOOLEAN known = FALSE;
        if (*eq == '=' && line[0] != '#') {
            *eq = 0; INTN v = ParseInt(eq + 1);
            known = IsKnownCfgKey(line);
            if (!AStrICmp(line, (CHAR8 *)"rotate") && (v == 0 || v == 90 || v == 180 || v == 270)) gCfg.rotate = v;
            else if (!AStrICmp(line, (CHAR8 *)"swap"))    gCfg.swap = v != 0;
            else if (!AStrICmp(line, (CHAR8 *)"invx"))    gCfg.invx = v != 0;
            else if (!AStrICmp(line, (CHAR8 *)"invy"))    gCfg.invy = v != 0;
            else if (!AStrICmp(line, (CHAR8 *)"ax"))      gCfg.ax = v;
            else if (!AStrICmp(line, (CHAR8 *)"bx"))      gCfg.bx = v;
            else if (!AStrICmp(line, (CHAR8 *)"ay"))      gCfg.ay = v;
            else if (!AStrICmp(line, (CHAR8 *)"by"))      gCfg.by = v;
            else if (!AStrICmp(line, (CHAR8 *)"debug"))   gCfg.debug = v != 0;
            else if (!AStrICmp(line, (CHAR8 *)"zerobtn")) gCfg.zerobtn = v != 0;
            /* v4 keys; missing keys keep the defaults (auto-boot off, no default, firmware mode) */
            else if (!AStrICmp(line, (CHAR8 *)"autoboot")) gCfg.autoboot = (v >= 0 && v <= 600) ? v : 0;
            else if (!AStrICmp(line, (CHAR8 *)"remember_last")) gCfg.remember_last = v != 0;
            else if (!AStrICmp(line, (CHAR8 *)"default")) CopyTrimmed(gCfg.def, sizeof(gCfg.def), eq + 1);
            else if (!AStrICmp(line, (CHAR8 *)"last"))    CopyTrimmed(gCfg.last, sizeof(gCfg.last), eq + 1);
            else if (!AStrICmp(line, (CHAR8 *)"mode_w"))  gCfg.mode_w = (v > 0 && v < 16384) ? v : 0;
            else if (!AStrICmp(line, (CHAR8 *)"mode_h"))  gCfg.mode_h = (v > 0 && v < 16384) ? v : 0;
            /* v4.3.4: missing key keeps the default (ask) */
            else if (!AStrICmp(line, (CHAR8 *)"confirm_boot")) gCfg.confirm_boot = v != 0;
            /* v4.4.2: missing or invalid key keeps Normal */
            else if (!AStrICmp(line, (CHAR8 *)"text_size")) gCfg.text_size = (v >= 0 && v <= 3) ? v : 1;
            *eq = '=';
        }
        if (!known && line[0] != '#') {
            CHAR8 *c = line; while (*c == ' ' || *c == '\t' || *c == '\r') c++;
            if (*c) KeepExtraLine(line);
        }
        *e = save; line = *e ? e + 1 : e;
    }
    if (gCfg.ax < 2000 || gCfg.ax > 50000) gCfg.ax = 10000;
    if (gCfg.ay < 2000 || gCfg.ay > 50000) gCfg.ay = 10000;
    FreePool(d); r->Close(r);
    Log(L"config: rotate=%d swap=%d invx=%d invy=%d ax=%d bx=%d ay=%d by=%d",
        gCfg.rotate, gCfg.swap, gCfg.invx, gCfg.invy, gCfg.ax, gCfg.bx, gCfg.ay, gCfg.by);
    Log(L"config v4: autoboot=%d remember_last=%d default='%a' last='%a' mode=%dx%d",
        gCfg.autoboot, gCfg.remember_last, gCfg.def, gCfg.last, gCfg.mode_w, gCfg.mode_h);
    Log(L"config v4.3.4: confirm_boot=%d", gCfg.confirm_boot);
}

static EFI_STATUS SaveConfig(VOID)
{
    EFI_FILE_HANDLE r = SelfRoot(); if (!r) return EFI_NOT_FOUND;
    CHAR16 w[600], p[300];
    SPrint(w, sizeof(w),
           L"# vtoy_picker settings (written by the calibration screen)\n"
           L"rotate=%d\nswap=%d\ninvx=%d\ninvy=%d\nax=%d\nbx=%d\nay=%d\nby=%d\ndebug=%d\nzerobtn=%d\n"
           L"autoboot=%d\nremember_last=%d\nmode_w=%d\nmode_h=%d\nconfirm_boot=%d\ntext_size=%d\n",
           gCfg.rotate, gCfg.swap, gCfg.invx, gCfg.invy, gCfg.ax, gCfg.bx, gCfg.ay, gCfg.by,
           gCfg.debug, gCfg.zerobtn, gCfg.autoboot, gCfg.remember_last, gCfg.mode_w, gCfg.mode_h,
           gCfg.confirm_boot, gCfg.text_size);
    CHAR8 *a = Utf16ToUtf8(w);
    CHAR8 *dw = Utf16ToUtf8(L"default="), *lw = Utf16ToUtf8(L"last=");
    UINTN total = AStrLen(a) + AStrLen(dw) + AStrLen(gCfg.def) + AStrLen(lw) + AStrLen(gCfg.last) + gCfgExtraLen + 4;
    CHAR8 *buf = AllocatePool(total);
    if (!buf) { FreePool(a); FreePool(dw); FreePool(lw); r->Close(r); return EFI_OUT_OF_RESOURCES; }
    UINTN o = 0;
    #define PUT(s) do { UINTN _n = AStrLen(s); CopyMem(buf + o, (s), _n); o += _n; } while (0)
    PUT(a); PUT(dw); PUT(gCfg.def); buf[o++] = '\n'; PUT(lw); PUT(gCfg.last); buf[o++] = '\n';
    if (gCfgExtraLen) { CopyMem(buf + o, gCfgExtra, gCfgExtraLen); o += gCfgExtraLen; }
    #undef PUT
    CfgPath(p, sizeof(p), CFG_NAME);
    EFI_STATUS st = WriteWholeFile(r, p, buf, o);
    FreePool(a); FreePool(dw); FreePool(lw); FreePool(buf); r->Close(r);
    Log(L"save config: %r", st);
    if (!EFI_ERROR(st)) gCfgLoaded = TRUE;
    KeyLogFlush();   /* v4.3.1 */
    return st;
}

/* ===================== v4: GOP resolution modes =========================== */
#define MAX_MODES 48
typedef struct { UINT32 mode, w, h; } GMODE;
static GMODE  gModes[MAX_MODES];
static UINTN  gNModes = 0;
static UINT32 gNativeMode = 0, gNativeW = 0, gNativeH = 0;   /* mode active when the picker started */
static CHAR16 gModeNote[120];                                  /* shown in boot settings */

static VOID EnumModes(VOID)
{
    gNModes = 0;
    UINT32 max = gGop->Mode->MaxMode;
    for (UINT32 m = 0; m < max && gNModes < MAX_MODES; m++) {
        UINTN sz = 0; EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = NULL;
        if (EFI_ERROR(gGop->QueryMode(gGop, m, &sz, &info)) || !info) continue;
        UINT32 w = info->HorizontalResolution, h = info->VerticalResolution;
        BOOLEAN dup = FALSE;
        for (UINTN i = 0; i < gNModes; i++) if (gModes[i].w == w && gModes[i].h == h) dup = TRUE;
        if (!dup && w >= 640 && h >= 480) {
            gModes[gNModes].mode = m; gModes[gNModes].w = w; gModes[gNModes].h = h; gNModes++;
            Log(L"GOP mode %d: %dx%d", m, w, h);
        }
        FreePool(info);
    }
    /* sort by width, then height */
    for (UINTN i = 1; i < gNModes; i++) {
        GMODE t = gModes[i]; UINTN j = i;
        while (j > 0 && (gModes[j - 1].w > t.w || (gModes[j - 1].w == t.w && gModes[j - 1].h > t.h))) { gModes[j] = gModes[j - 1]; j--; }
        gModes[j] = t;
    }
}

static INTN FindMode(UINT32 w, UINT32 h)
{
    for (UINTN i = 0; i < gNModes; i++) if (gModes[i].w == w && gModes[i].h == h) return (INTN)i;
    return -1;
}

/* (Re)allocate the back buffers for the current gPW x gPH */
static BOOLEAN AllocBuffers(VOID)
{
    if (gBack) FreePool(gBack);
    if (gRot) FreePool(gRot);
    gBack = AllocatePool((UINTN)gPW * gPH * 4);
    gRot  = AllocatePool((UINTN)gPW * gPH * 4);
    return gBack && gRot;
}

/* Switch GOP to mode m. Returns FALSE (and keeps/restores the previous mode) on failure. */
static BOOLEAN ApplyModeNumber(UINT32 m)
{
    UINT32 oldMode = gGop->Mode->Mode, oldW = gPW, oldH = gPH;
    if (m == oldMode && gGop->Mode->Info->HorizontalResolution == gPW) return TRUE;
    EFI_STATUS st = gGop->SetMode(gGop, m);
    Log(L"SetMode %d: %r", m, st);
    if (EFI_ERROR(st)) {
        if (gGop->Mode->Mode != oldMode) gGop->SetMode(gGop, oldMode);
        gPW = gGop->Mode->Info->HorizontalResolution; gPH = gGop->Mode->Info->VerticalResolution;
        if (gPW != oldW || gPH != oldH) AllocBuffers();
        SetupLogical();
        return FALSE;
    }
    gPW = gGop->Mode->Info->HorizontalResolution;
    gPH = gGop->Mode->Info->VerticalResolution;
    if (!AllocBuffers()) { Print(L"vtoy_picker: out of memory\n"); return FALSE; }
    SetupLogical();
    Log(L"GOP now %dx%d (mode %d), logical %dx%d, scale %d", gPW, gPH, gGop->Mode->Mode, gLW, gLH, gScale);
    return TRUE;
}

/* Startup: apply the saved resolution if the firmware still offers it; otherwise keep the current mode. */
static VOID ApplySavedMode(VOID)
{
    gModeNote[0] = 0;
    if (!gCfg.mode_w || !gCfg.mode_h) return;
    if ((UINT32)gCfg.mode_w == gPW && (UINT32)gCfg.mode_h == gPH) return;
    INTN i = FindMode((UINT32)gCfg.mode_w, (UINT32)gCfg.mode_h);
    if (i < 0) {
        Log(L"saved mode %dx%d not offered by firmware - keeping %dx%d", gCfg.mode_w, gCfg.mode_h, gPW, gPH);
        SPrint(gModeNote, sizeof(gModeNote), L"Saved resolution %dx%d is not available; using %dx%d.", gCfg.mode_w, gCfg.mode_h, gPW, gPH);
        return;
    }
    if (!ApplyModeNumber(gModes[i].mode))
        SPrint(gModeNote, sizeof(gModeNote), L"Could not switch to %dx%d; using %dx%d.", gCfg.mode_w, gCfg.mode_h, gPW, gPH);
}

/* v4 forward declarations */
static CHAR16 gStarLabel[MAX_BUTTONS];

/* ================================ input =================================== */
typedef enum { EV_NONE, EV_KEY, EV_TAP } EV_TYPE;
typedef struct {
    EV_TYPE type;
    EFI_INPUT_KEY key;
    INTN x, y;                    /* logical coordinates of the tap          */
    UINT64 rawx, rawy;            /* raw digitizer values                    */
    UINTN ptr;                    /* which pointer device                    */
} EVENT;

static VOID InitPointers(VOID)
{
    EFI_GUID g = EFI_ABSOLUTE_POINTER_PROTOCOL_GUID;
    EFI_HANDLE *hb = NULL; UINTN n = 0;
    gNPtr = 0;
    if (EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &g, NULL, &n, &hb))) n = 0;
    for (UINTN i = 0; i < n && gNPtr < MAX_POINTERS; i++) {
        EFI_ABSOLUTE_POINTER_PROTOCOL *p;
        if (EFI_ERROR(BS->HandleProtocol(hb[i], &g, (VOID **)&p))) continue;
        p->Reset(p, FALSE);
        Log(L"abs pointer %d: X %ld..%ld Y %ld..%ld attr %x", gNPtr,
            p->Mode->AbsoluteMinX, p->Mode->AbsoluteMaxX, p->Mode->AbsoluteMinY, p->Mode->AbsoluteMaxY, p->Mode->Attributes);
        gPtr[gNPtr++] = p;
    }
    if (hb) FreePool(hb);
    if (!gTimer) {
        BS->CreateEvent(EVT_TIMER, 0, NULL, NULL, &gTimer);
        BS->SetTimer(gTimer, TimerPeriodic, TICK_MS * 10000);
    }
}

/* raw digitizer value -> 0..65535 */
static UINT32 Norm(UINT64 v, UINT64 mn, UINT64 mx)
{
    if (mx <= mn) return 0;
    if (v < mn) v = mn;
    if (v > mx) v = mx;
    return (UINT32)(((v - mn) * 65535) / (mx - mn));
}

/* Apply swap/invert, giving normalized *physical* coordinates 0..65535 */
static VOID RawToPhysNorm(UINT32 u, UINT32 v, BOOLEAN swap, BOOLEAN ix, BOOLEAN iy, UINT32 *pu, UINT32 *pv)
{
    if (swap) { UINT32 t = u; u = v; v = t; }
    if (ix) u = 65535 - u;
    if (iy) v = 65535 - v;
    *pu = u; *pv = v;
}

static INTN Clamp(INTN v, INTN lo, INTN hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Full mapping raw -> logical pixel using the current config */
static VOID MapTouch(EFI_ABSOLUTE_POINTER_PROTOCOL *p, UINT64 rx, UINT64 ry, INTN *lx, INTN *ly)
{
    UINT32 u = Norm(rx, p->Mode->AbsoluteMinX, p->Mode->AbsoluteMaxX);
    UINT32 v = Norm(ry, p->Mode->AbsoluteMinY, p->Mode->AbsoluteMaxY);
    UINT32 pu, pv;
    RawToPhysNorm(u, v, gCfg.swap, gCfg.invx, gCfg.invy, &pu, &pv);
    INTN fu = Clamp((INTN)pu * gCfg.ax / 10000 + gCfg.bx, 0, 65535);
    INTN fv = Clamp((INTN)pv * gCfg.ay / 10000 + gCfg.by, 0, 65535);
    INTN px = fu * (INTN)(gPW - 1) / 65535, py = fv * (INTN)(gPH - 1) / 65535;
    PhysToLog(px, py, lx, ly);
}

/* Wait for a key or a completed tap (touch + release). timeout_ms 0 = forever.
 *
 * Button-less touch firmware (e.g. the Yoga Book YB1-X91F: the previous boot manager's highlight
 * follows the finger, but ActiveButtons is never set, so nothing is launched):
 * a coordinate report without ActiveButtons is taken as a touch, and the release
 * is assumed when no new report has arrived for RELEASE_QUIET_MS (the finger
 * was lifted) or when a non-timer event arrives but GetState says "no new data"
 * (EFI_NOT_READY). Pointers that do report buttons keep the old behaviour.
 * Every state change is logged to serial when debug is on.                     */
#define ZERO_ARM_MS 1500   /* coordinate reports within this long after startup are ignored */
static BOOLEAN gBtnSeen[MAX_POINTERS];   /* this pointer has reported ActiveButtons */
static UINT64  gTicks;
static UINT64 lastx[MAX_POINTERS], lasty[MAX_POINTERS];
/* ===================== v4.3.1: key diagnostics ============================ */
/* Every key event read from SimpleTextInput (ConIn) or SimpleTextInputEx is
 * kept in memory and written later to vtoy_picker_keys.log next to the cfg on
 * the picker's own volume. Nothing is written to disk while the auto-boot
 * countdown runs; the buffer is flushed when the countdown is cancelled or
 * ends and when the user leaves the picker (boot, restart, power off, settings
 * save). Outside the countdown, pending keys are written once no input has
 * arrived for a moment. A failed write is ignored and never affects booting.
 * The file is appended to and kept at about 8 KB (oldest whole lines dropped). */
#define KEYLOG_CAP    8192
#define KEYLOG_MAXREC 96
typedef struct { UINT32 seq; UINT16 scan; CHAR16 ch; UINT32 shift; UINT8 toggle; BOOLEAN ex; } KEYREC;
static KEYREC  gKeyRec[KEYLOG_MAXREC];
static UINTN   gKeyNRec = 0;
static UINT32  gKeySeq = 0;
static BOOLEAN gKeySeqLoaded = FALSE;
static EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *gConInEx = NULL;

static BOOLEAN gCdArmed = FALSE;   /* defined with the auto-boot code below */

static VOID KeyLogInit(VOID)
{
    EFI_GUID g = EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL_GUID;
    gConInEx = NULL;
    if (ST->ConsoleInHandle &&
        !EFI_ERROR(BS->HandleProtocol(ST->ConsoleInHandle, &g, (VOID **)&gConInEx)) && gConInEx)
        Log(L"SimpleTextInputEx on ConsoleInHandle: yes");
    else if (!EFI_ERROR(BS->LocateProtocol(&g, NULL, (VOID **)&gConInEx)) && gConInEx)
        Log(L"SimpleTextInputEx found via LocateProtocol");
    else { gConInEx = NULL; Log(L"SimpleTextInputEx not available"); }
}

static VOID KeyLogAdd(UINT16 scan, CHAR16 ch, BOOLEAN ex, UINT32 shift, UINT8 toggle)
{
    if (gKeyNRec >= KEYLOG_MAXREC) {          /* full: drop the oldest record */
        CopyMem(gKeyRec, gKeyRec + 1, (KEYLOG_MAXREC - 1) * sizeof(KEYREC));
        gKeyNRec = KEYLOG_MAXREC - 1;
    }
    KEYREC *k = &gKeyRec[gKeyNRec++];
    k->seq = ++gKeySeq; k->scan = scan; k->ch = ch; k->ex = ex; k->shift = shift; k->toggle = toggle;
    if (ex) Log(L"key #%d Ex scan=0x%04x unicode=0x%04x shift=0x%08x toggle=0x%02x", gKeySeq, scan, ch, shift, toggle);
    else    Log(L"key #%d ConIn scan=0x%04x unicode=0x%04x", gKeySeq, scan, ch);
}

static UINTN KeyLogFormat(CHAR8 *out, UINTN cap, UINT32 seq, const KEYREC *k)
{
    CHAR16 w[120];
    if (k->ex) SPrint(w, sizeof(w), L"#%d Ex scan=0x%04x unicode=0x%04x shift=0x%08x toggle=0x%02x\n",
                      seq, k->scan, k->ch, k->shift, k->toggle);
    else       SPrint(w, sizeof(w), L"#%d ConIn scan=0x%04x unicode=0x%04x\n", seq, k->scan, k->ch);
    UINTN n = 0;
    while (w[n] && n < cap) { out[n] = (CHAR8)(w[n] < 128 ? w[n] : '?'); n++; }
    return n;
}

static VOID KeyLogFlush(VOID)
{
    if (!gKeyNRec) return;
    /* v4.3.3: the key log file is written only when Debug is on. The serial
     * log lines are kept either way. */
    if (!gCfg.debug) { gKeyNRec = 0; return; }
    EFI_FILE_HANDLE r = SelfRoot();
    if (!r) return;                       /* keep the records; try again later */
    CHAR16 p[300];
    CfgPath(p, sizeof(p), L"vtoy_picker_keys.log");
    CHAR8 *old = NULL; UINTN oldLen = 0;
    if (EFI_ERROR(ReadWholeFile(r, p, &old, &oldLen))) { old = NULL; oldLen = 0; }
    UINT32 base = 0;
    if (!gKeySeqLoaded) {
        /* first flush of this boot: continue the numbering of the existing file */
        UINTN i = 0;
        while (old && i < oldLen) {
            if ((i == 0 || old[i - 1] == '\n') && old[i] == '#') {
                UINT32 v = 0; UINTN j = i + 1;
                while (j < oldLen && old[j] >= '0' && old[j] <= '9') { v = v * 10 + (UINT32)(old[j] - '0'); j++; }
                if (j > i + 1) base = v;
            }
            i++;
        }
        gKeySeqLoaded = TRUE;
    }
    UINTN cap = oldLen + gKeyNRec * 120 + 4;
    CHAR8 *buf = AllocatePool(cap);
    if (buf) {
        UINTN o = 0;
        if (oldLen) { CopyMem(buf, old, oldLen); o = oldLen; }
        if (o && buf[o - 1] != '\n') { buf[o++] = '\r'; buf[o++] = '\n'; }
        for (UINTN i = 0; i < gKeyNRec; i++)
            o += KeyLogFormat(buf + o, 120, gKeyRec[i].seq + base, &gKeyRec[i]);
        gKeySeq += base;
        UINTN start = 0;
        if (o > KEYLOG_CAP) {
            start = o - KEYLOG_CAP;
            while (start < o && buf[start - 1] != '\n') start++;   /* keep whole lines */
        }
        EFI_STATUS st = WriteWholeFile(r, p, buf + start, o - start);
        if (EFI_ERROR(st)) Log(L"key log write failed: %r (ignored)", st);
        else Log(L"key log: wrote %d record(s), file %d bytes", gKeyNRec, o - start);
        FreePool(buf);
        gKeyNRec = 0;
    }
    if (old) FreePool(old);
    r->Close(r);
}

static EV_TYPE WaitInput(EVENT *ev, UINTN timeout_ms)
{
    static BOOLEAN down[MAX_POINTERS];
    static BOOLEAN zero[MAX_POINTERS];  /* current contact had no button bits */
    static UINTN  quiet[MAX_POINTERS];
    static UINTN  suppress = 0;     /* ms left in which other devices' reports are ignored */
    static UINTN  nlog = 0;
    EFI_EVENT evs[MAX_POINTERS + 3];
    UINTN nev = 0, waited = 0;
    evs[nev++] = gTimer;
    if (ST->ConIn) evs[nev++] = ST->ConIn->WaitForKey;
    if (gConInEx && gConInEx->WaitForKeyEx) evs[nev++] = gConInEx->WaitForKeyEx;   /* v4.3.1 */
    for (UINTN i = 0; i < gNPtr; i++) if (gPtr[i]->WaitForInput) evs[nev++] = gPtr[i]->WaitForInput;

    ZeroMem(ev, sizeof(*ev));
    for (;;) {
        UINTN idx;
        BS->WaitForEvent(nev, evs, &idx);
        if (idx == 0) { gTicks++; waited += TICK_MS; if (suppress) suppress = suppress > TICK_MS ? suppress - TICK_MS : 0; }
        BOOLEAN tick = (idx == 0);

        /* v4.3.1: SimpleTextInputEx first (it reports keys that ConIn does not, such as
         * vendor scan codes), then ConIn. Both are polled on every wake-up, including
         * the 20 ms timer tick, so touch handling is not delayed. */
        if (gConInEx) {
            EFI_KEY_DATA kd;
            ZeroMem(&kd, sizeof(kd));
            if (!EFI_ERROR(gConInEx->ReadKeyStrokeEx(gConInEx, &kd))) {
                ev->key = kd.Key;
                KeyLogAdd(kd.Key.ScanCode, kd.Key.UnicodeChar, TRUE, kd.KeyState.KeyShiftState, kd.KeyState.KeyToggleState);
                ev->type = EV_KEY; return EV_KEY;
            }
        }
        if (ST->ConIn && !EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn, &ev->key))) {
            KeyLogAdd(ev->key.ScanCode, ev->key.UnicodeChar, FALSE, 0, 0);
            ev->type = EV_KEY; return EV_KEY;
        }
        for (UINTN i = 0; i < gNPtr; i++) {
            EFI_ABSOLUTE_POINTER_STATE s;
            /* A successful GetState consumes one new report; EFI_NOT_READY = nothing new.
             * (WaitForInput/CheckEvent cannot be used for this: some drivers do not
             * signal it the way others do.) */
            EFI_STATUS st = gPtr[i]->GetState(gPtr[i], &s);
            BOOLEAN nobtn = gCfg.zerobtn && !gBtnSeen[i];
            BOOLEAN emit = FALSE;
            if (!EFI_ERROR(st)) {
                if (gCfg.debug && nlog < 400) { nlog++; Log(L"ptr%d state x=%ld y=%ld z=%ld btn=%x", i, s.CurrentX, s.CurrentY, s.CurrentZ, s.ActiveButtons); }
                BOOLEAN btn = (s.ActiveButtons & EFI_ABSP_TouchActive) != 0;
                if (btn) {
                    gBtnSeen[i] = TRUE;
                    down[i] = TRUE; zero[i] = FALSE; quiet[i] = 0;
                    lastx[i] = s.CurrentX; lasty[i] = s.CurrentY;
                    continue;
                }
                if (nobtn) {
                    /* new coordinate report without buttons = finger on the screen */
                    if (!down[i] && gTicks * TICK_MS < ZERO_ARM_MS) continue;
                    if (!down[i]) Log(L"ptr%d: button-less touch at %ld,%ld", i, s.CurrentX, s.CurrentY);
                    down[i] = TRUE; zero[i] = TRUE; quiet[i] = 0;
                    lastx[i] = s.CurrentX; lasty[i] = s.CurrentY;
                    continue;
                }
                if (!down[i]) continue;
                if (zero[i]) {
                    /* had no buttons, but this pointer has used buttons before? treat as still down */
                    quiet[i] = 0; lastx[i] = s.CurrentX; lasty[i] = s.CurrentY; continue;
                }
                /* buttons released: report the tap at the last pressed position */
                emit = TRUE;
            } else {
                if (!down[i]) continue;
                if (tick) {
                    quiet[i] += TICK_MS;
                    if (quiet[i] < (zero[i] ? RELEASE_QUIET_MS : 3000)) continue;
                } else continue;
                emit = TRUE;
            }
            if (!emit) continue;
            if (zero[i]) Log(L"ptr%d: button-less release (quiet %d ms)", i, quiet[i]);
            down[i] = FALSE; zero[i] = FALSE; quiet[i] = 0;
            if (suppress) continue;                       /* duplicate of the last tap */
            suppress = 350;
            for (UINTN k = 0; k < gNPtr; k++) if (k != i) { down[k] = FALSE; zero[k] = FALSE; }
            ev->type = EV_TAP; ev->ptr = i;
            ev->rawx = lastx[i]; ev->rawy = lasty[i];
            MapTouch(gPtr[i], ev->rawx, ev->rawy, &ev->x, &ev->y);
            Log(L"tap raw=(%ld,%ld) -> logical (%d,%d)", ev->rawx, ev->rawy, ev->x, ev->y);
            return EV_TAP;
        }
        if (timeout_ms && waited >= timeout_ms) {
            if (!gCdArmed) KeyLogFlush();   /* v4.3.1: idle moment, countdown not running */
            ev->type = EV_NONE; return EV_NONE;
        }
    }
}

/* ============================== UI buttons ================================ */
typedef struct {
    INTN x, y, w, h;
    INTN id;
    const CHAR16 *label;
    UINT32 color;
    BOOLEAN enabled, keep_tail, left;
    UINTN tscale;                 /* v4.2: label scale, 0 = gScale */
    BOOLEAN checkrow;             /* v4.3.4: draw as a checkbox row (box + label)  */
    BOOLEAN checked;              /* v4.3.4: check mark shown in the box           */
} BUTTON;
static BUTTON gBtn[MAX_BUTTONS];
static UINTN  gNBtn;
static INTN   gFocus = 0;          /* keyboard focus index                    */
static BOOLEAN gFocusVisible = FALSE; /* yellow ring only after keyboard navigation */
static BOOLEAN gReportMiss = FALSE; /* RunButtons returns ID_MISS for taps outside buttons */
#define ID_MISS (-2)
/* v4: while the auto-boot countdown runs, any tap (or key) cancels it; returns ID_CANCELLED */
static BOOLEAN gCancelAnyTap = FALSE;
#define ID_CANCELLED (-4)
#define ID_TIMEOUT   (-3)
static INTN   gDbgX = -1, gDbgY = -1; static UINT64 gDbgRX, gDbgRY;

static VOID AddBtn(INTN x, INTN y, INTN w, INTN h, INTN id, const CHAR16 *label, UINT32 color, BOOLEAN en, BOOLEAN tail)
{
    if (gNBtn >= MAX_BUTTONS) return;
    BUTTON *b = &gBtn[gNBtn++];
    b->x = x; b->y = y; b->w = w; b->h = h; b->id = id; b->label = label;
    b->color = en ? color : C_BTN_DIS; b->enabled = en; b->keep_tail = tail; b->left = FALSE;
    b->tscale = 0;
    b->checkrow = FALSE; b->checked = FALSE;
}

/* v4.3.4: a checkbox row: a large square box at the left, the label beside it.
 * The whole row is the touch target. */
#define C_CHECK 0x4CD97B
static VOID DrawCheckRow(BUTTON *b, BOOLEAN pressed, BOOLEAN focus)
{
    Fill(b->x, b->y, b->w, b->h, pressed ? 0x3D5166 : C_BTN);
    Frame(b->x - 4, b->y - 4, b->w + 8, b->h + 8, 4, focus ? C_FOCUS : C_BG);
    INTN bs = b->h * 2 / 3; if (bs < 24) bs = 24;
    INTN bx = b->x + b->h / 3, by = b->y + (b->h - bs) / 2;
    INTN t = bs / 12; if (t < 2) t = 2;
    Fill(bx, by, bs, bs, 0xFFFFFF);
    Fill(bx + t, by + t, bs - 2 * t, bs - 2 * t, pressed ? 0x3D5166 : C_BG);
    if (b->checked) {
        /* check mark: short stroke down-right, then long stroke up-right */
        INTN th = bs / 8; if (th < 3) th = 3;
        INTN x0 = bx + bs * 18 / 100, y0 = by + bs * 50 / 100;
        INTN x1 = bx + bs * 40 / 100, y1 = by + bs * 72 / 100;
        INTN x2 = bx + bs * 82 / 100, y2 = by + bs * 26 / 100;
        for (INTN i = 0; i <= x1 - x0; i++) Fill(x0 + i, y0 + (y1 - y0) * i / (x1 - x0) - th / 2, th, th, C_CHECK);
        for (INTN i = 0; i <= x2 - x1; i++) Fill(x1 + i, y1 + (y2 - y1) * i / (x2 - x1) - th / 2, th, th, C_CHECK);
    }
    UINTN sc = b->tscale ? b->tscale : gScale;
    INTN tx = bx + bs + b->h / 3;
    DrawText(tx, b->y + (b->h - 16 * (INTN)sc) / 2, b->label, sc, C_TEXT, b->x + b->w - tx - 8, FALSE);
}

static VOID DrawBtn(BUTTON *b, BOOLEAN pressed, BOOLEAN focus)
{
    if (b->checkrow) { DrawCheckRow(b, pressed, focus); return; }
    Fill(b->x, b->y, b->w, b->h, pressed ? C_PRESS : b->color);
    Frame(b->x - 4, b->y - 4, b->w + 8, b->h + 8, 4, focus ? C_FOCUS : C_BG);  /* erase old focus ring */
    UINT32 tc = b->enabled ? C_TEXT : C_TEXT_DIM;
    UINTN sc = b->tscale ? b->tscale : gScale;
    if (b->left || b->keep_tail || TextW(b->label, sc) > (UINTN)b->w - 16) {
        DrawText(b->x + 8, b->y + (b->h - 16 * (INTN)sc) / 2, b->label, sc, tc, b->w - 16, b->keep_tail);
    } else {
        INTN tw = TextW(b->label, sc);
        DrawText(b->x + (b->w - tw) / 2, b->y + (b->h - 16 * (INTN)sc) / 2, b->label, sc, tc, b->w - 8, FALSE);
    }
}

static VOID DrawAllBtns(VOID)
{
    if (gFocus >= (INTN)gNBtn) gFocus = gNBtn ? gNBtn - 1 : 0;
    /* never leave the keyboard focus on a disabled button */
    for (UINTN k = 0; gNBtn && k < gNBtn && !gBtn[gFocus].enabled; k++) gFocus = (gFocus + 1) % gNBtn;
    for (UINTN i = 0; i < gNBtn; i++) DrawBtn(&gBtn[i], FALSE, gFocusVisible && (INTN)i == gFocus);
}

static BOOLEAN gInSettings = FALSE;

static VOID DebugOverlay(VOID)
{
    if (!gCfg.debug || gDbgX < 0) return;
    CHAR16 t[120];
    Crosshair(gDbgX, gDbgY);
    SPrint(t, sizeof(t), L"raw %ld,%ld -> %d,%d", gDbgRX, gDbgRY, gDbgX, gDbgY);
    /* On Settings the readout is the status line under the title, so don't cover Save/Back. */
    if (!gInSettings)
        DrawText(8, gLH - 16 * 2 - 8, t, 2, C_CROSS, gLW - 16, FALSE);
}

/* Run the event loop for the current button set; returns the button id, or
 * -1 for Esc / timeout. A tap gives brief "pressed" visual feedback.        */
static INTN RunButtons(UINTN timeout_ms)
{
    for (;;) {
        EVENT ev;
        EV_TYPE t = WaitInput(&ev, timeout_ms);
        if (t == EV_NONE) return timeout_ms ? ID_TIMEOUT : -1;
        if (gCancelAnyTap && (t == EV_TAP || t == EV_KEY)) {
            if (t == EV_TAP) { gDbgX = ev.x; gDbgY = ev.y; gDbgRX = ev.rawx; gDbgRY = ev.rawy; }
            return ID_CANCELLED;
        }
        if (t == EV_KEY) {
            UINT16 sc = ev.key.ScanCode; CHAR16 ch = ev.key.UnicodeChar;
            INTN old = gFocus;
            if (sc == SCAN_ESC) return -1;
            if (ch == CHAR_CARRIAGE_RETURN || ch == ' ') {
                if (gNBtn && gBtn[gFocus].enabled) {
                    DrawBtn(&gBtn[gFocus], TRUE, TRUE); Present(); BS->Stall(120000);
                    return gBtn[gFocus].id;
                }
                continue;
            }
            if (sc == SCAN_DOWN || sc == SCAN_RIGHT || ch == CHAR_TAB) {
                gFocusVisible = TRUE;
                do { gFocus = (gFocus + 1) % gNBtn; } while (!gBtn[gFocus].enabled && gFocus != old);
            } else if (sc == SCAN_UP || sc == SCAN_LEFT) {
                gFocusVisible = TRUE;
                do { gFocus = (gFocus + gNBtn - 1) % gNBtn; } while (!gBtn[gFocus].enabled && gFocus != old);
            } else if (sc == SCAN_PAGE_DOWN) return 9001;  /* next page */
            else if (sc == SCAN_PAGE_UP) return 9000;       /* prev page */
            else continue;
            DrawBtn(&gBtn[old], FALSE, FALSE);
            DrawBtn(&gBtn[gFocus], FALSE, TRUE);
            Present();
            continue;
        }
        /* tap */
        gFocusVisible = FALSE;
        gDbgX = ev.x; gDbgY = ev.y; gDbgRX = ev.rawx; gDbgRY = ev.rawy;
        for (UINTN i = 0; i < gNBtn; i++) {
            BUTTON *b = &gBtn[i];
            if (b->enabled && ev.x >= b->x && ev.x < b->x + b->w && ev.y >= b->y && ev.y < b->y + b->h) {
                gFocus = i;
                DrawBtn(b, TRUE, FALSE);
                if (gCfg.debug) DebugOverlay();
                Present(); BS->Stall(150000);
                return b->id;
            }
        }
        if (gReportMiss) return ID_MISS;
        if (gCfg.debug) { DebugOverlay(); Present(); }
    }
}

/* ============================ message screens ============================= */
/* Show a title + up to 6 lines and buttons. Returns chosen id. */
static INTN MessageBox(const CHAR16 *title, const CHAR16 **lines, UINTN nlines,
                       const CHAR16 *b1, UINT32 c1, const CHAR16 *b2, UINT32 c2)
{
    UINTN s = gScale, pad = 8 * s;
    Fill(0, 0, gLW, gLH, C_BG);
    Fill(0, 0, gLW, 16 * s + 2 * pad, C_HEAD);
    DrawText(pad, pad, title, s, C_TEXT, gLW - 2 * pad, FALSE);
    INTN y = 16 * s + 3 * pad;
    for (UINTN i = 0; i < nlines; i++) {
        /* wrap long lines on the logical width */
        const CHAR16 *l = lines[i];
        UINTN per = (gLW - 2 * pad) / (8 * (s > 1 ? s - 1 : 1)); /* slightly smaller text */
        UINTN ts = s > 1 ? s - 1 : 1;
        UINTN n = StrLen(l), off = 0;
        do {
            CHAR16 seg[256]; UINTN k = n - off; if (k > per) k = per; if (k > 255) k = 255;
            CopyMem(seg, (VOID *)(l + off), k * sizeof(CHAR16)); seg[k] = 0;
            DrawText(pad, y, seg, ts, C_TEXT, gLW - 2 * pad, FALSE);
            y += 16 * ts + pad; off += k;
        } while (off < n);
    }
    gNBtn = 0;
    INTN bh = gLH / 4; if (bh < 120) bh = 120;
    INTN by = gLH - bh - pad;
    if (b2) {
        INTN bw = (gLW - 3 * pad) / 2;
        AddBtn(pad, by, bw, bh, 1, b1, c1, TRUE, FALSE);
        AddBtn(2 * pad + bw, by, bw, bh, 2, b2, c2, TRUE, FALSE);
    } else {
        AddBtn(pad, by, gLW - 2 * pad, bh, 1, b1, c1, TRUE, FALSE);
    }
    gFocus = 0;
    DrawAllBtns(); Present();
    INTN r;
    while ((r = RunButtons(0)) >= 9000) ;
    return r;
}

static VOID ErrorBox(const CHAR16 *title, const CHAR16 *msg)
{
    const CHAR16 *l[1] = { msg };
    Log(L"ERROR: %s: %s", title, msg);
    MessageBox(title, l, 1, L"OK", C_BTN_ACT, NULL, 0);
}

/* ============================= calibration ================================ */
/* Three targets in logical coordinates (fractions of the logical screen).
 * For each we record the raw sample, then try all 8 swap/invert combos and
 * keep the one that maps the samples closest to the targets; finally a
 * per-axis linear fit corrects digitizers whose Min/Max don't match the
 * visible area.                                                            */
static VOID DrawTarget(INTN x, INTN y, UINTN step, const CHAR16 *info)
{
    CHAR16 t[100];
    Fill(0, 0, gLW, gLH, C_BG);
    SPrint(t, sizeof(t), L"Touch setup %d/3: tap the centre of the red target", step);
    DrawText(16, gLH / 2 - 60, t, gScale > 1 ? gScale - 1 : 1, C_TEXT, gLW - 32, FALSE);
    DrawText(16, gLH / 2, L"(Esc = cancel, 60 s timeout keeps old settings)", gScale > 1 ? gScale - 1 : 1, C_TEXT_DIM, gLW - 32, FALSE);
    if (info) DrawText(16, gLH / 2 + 60, info, 2, C_TEXT_DIM, gLW - 32, FALSE);
    Fill(x - 30, y - 30, 61, 61, 0x601010);
    Crosshair(x, y);
    Present();
}

static VOID TouchTest(VOID);

static BOOLEAN Calibrate(VOID)
{
    static const INTN fx[3] = { 12, 88, 12 }, fy[3] = { 15, 15, 85 };   /* percent */
    UINT32 su[3], sv[3];       /* raw normalized samples */
    INTN   tx[3], ty[3];       /* targets in normalized physical coordinates */
    CHAR16 info[100]; info[0] = 0;
    if (gNPtr == 0) { ErrorBox(L"Touch setup", L"No touchscreen (absolute pointer) was found by the firmware."); return FALSE; }
    EFI_ABSOLUTE_POINTER_PROTOCOL *p = gPtr[0];
    for (UINTN i = 0; i < 3; i++) {
        INTN lx = gLW * fx[i] / 100, ly = gLH * fy[i] / 100, px, py;
        DrawTarget(lx, ly, i + 1, info[0] ? info : NULL);
        EVENT ev;
        for (;;) {
            EV_TYPE t = WaitInput(&ev, 60000);
            if (t == EV_NONE) return FALSE;
            if (t == EV_KEY && ev.key.ScanCode == SCAN_ESC) return FALSE;
            if (t == EV_TAP) break;
        }
        p = gPtr[ev.ptr];
        su[i] = Norm(ev.rawx, p->Mode->AbsoluteMinX, p->Mode->AbsoluteMaxX);
        sv[i] = Norm(ev.rawy, p->Mode->AbsoluteMinY, p->Mode->AbsoluteMaxY);
        LogToPhys(lx, ly, &px, &py);
        tx[i] = px * 65535 / (INTN)(gPW - 1); ty[i] = py * 65535 / (INTN)(gPH - 1);
        SPrint(info, sizeof(info), L"last raw: %ld, %ld", ev.rawx, ev.rawy);
        BS->Stall(250000);
    }
    /* choose the best orientation */
    INTN best = -1; UINT64 besterr = (UINT64)-1;
    for (INTN c = 0; c < 8; c++) {
        UINT64 e = 0;
        for (UINTN i = 0; i < 3; i++) {
            UINT32 a, b; RawToPhysNorm(su[i], sv[i], c & 1, (c >> 1) & 1, (c >> 2) & 1, &a, &b);
            INT64 dx = (INT64)a - tx[i], dy = (INT64)b - ty[i];
            e += (UINT64)(dx * dx + dy * dy);
        }
        if (e < besterr) { besterr = e; best = c; }
    }
    gCfg.swap = best & 1; gCfg.invx = (best >> 1) & 1; gCfg.invy = (best >> 2) & 1;
    /* linear fit per axis from the sample pair that differs most in that axis */
    UINT32 a[3], b[3];
    for (UINTN i = 0; i < 3; i++) RawToPhysNorm(su[i], sv[i], gCfg.swap, gCfg.invx, gCfg.invy, &a[i], &b[i]);
    gCfg.ax = 10000; gCfg.bx = 0; gCfg.ay = 10000; gCfg.by = 0;
    for (UINTN axis = 0; axis < 2; axis++) {
        INTN bi = 0, bj = 1, bd = -1;
        for (UINTN i = 0; i < 3; i++) for (UINTN j = i + 1; j < 3; j++) {
            INTN d = axis ? ty[j] - ty[i] : tx[j] - tx[i]; if (d < 0) d = -d;
            if (d > bd) { bd = d; bi = i; bj = j; }
        }
        INTN du = axis ? (INTN)b[bj] - (INTN)b[bi] : (INTN)a[bj] - (INTN)a[bi];
        INTN dt = axis ? ty[bj] - ty[bi] : tx[bj] - tx[bi];
        if (du == 0) continue;
        INTN scale = dt * 10000 / du;
        if (scale < 5000 || scale > 20000) continue;   /* implausible: keep 1:1 */
        INTN off = (axis ? ty[bi] : tx[bi]) - (INTN)(axis ? b[bi] : a[bi]) * scale / 10000;
        if (axis) { gCfg.ay = scale; gCfg.by = off; } else { gCfg.ax = scale; gCfg.bx = off; }
    }
    Log(L"calibrated: swap=%d invx=%d invy=%d ax=%d bx=%d ay=%d by=%d (err %ld)",
        gCfg.swap, gCfg.invx, gCfg.invy, gCfg.ax, gCfg.bx, gCfg.ay, gCfg.by, besterr);
    return TRUE;
}

static BOOLEAN gCdDone = FALSE;
/* v4.3.2: the auto-boot countdown runs at most once per boot. Set when it first
 * starts or when the first chance to start it is skipped; never cleared. */
static BOOLEAN gCountdownUsed = FALSE;
static VOID UpdateDefNote(VOID);
static const INTN kTimers[] = { 0, 3, 5, 10, 20, 30 };

static VOID RestoreEntryMode(UINT32 entryMode)
{
    if (gGop->Mode->Mode == entryMode) return;
    if (!ApplyModeNumber(entryMode))
        Log(L"could not restore mode %d", entryMode);
}

/* v4.2: one Settings screen. Touch test (tap anywhere for a crosshair), Calibrate,
 * Debug and Undo, plus the auto-boot timer, Remember last boot option, rotation
 * and the resolution list. One Save and one Back. Edits are previewed live and
 * written only by Save. Back / Esc discard them, including calibration and debug. */
#define ID_TIMER_BASE 300
#define ID_REMEMBER   400
#define ID_MODE_BASE  500
#define ID_MODE_NATIVE 560
#define ID_MODE_PREV  561
#define ID_MODE_NEXT  562
#define ID_SET_SAVE   1
#define ID_SET_CAL    2
#define ID_SET_DEBUG  4
#define ID_SET_UNDO   5
#define ID_SET_BACK   6
#define ID_ROTATE_BS  571
#define ID_ASKBOOT    572   /* v4.3.4: "Ask before booting" toggle */
#define ID_TEXT_BASE  580   /* v4.4.2: Text size buttons 580..583 */

static BOOLEAN SettingsDirty(const CONFIG *saved)
{
    return saved->autoboot != gCfg.autoboot || saved->remember_last != gCfg.remember_last ||
           saved->rotate != gCfg.rotate || saved->mode_w != gCfg.mode_w || saved->mode_h != gCfg.mode_h ||
           saved->debug != gCfg.debug || saved->swap != gCfg.swap || saved->invx != gCfg.invx ||
           saved->invy != gCfg.invy || saved->ax != gCfg.ax || saved->bx != gCfg.bx ||
           saved->ay != gCfg.ay || saved->by != gCfg.by ||
           saved->confirm_boot != gCfg.confirm_boot ||   /* v4.3.4 */
           saved->text_size != gCfg.text_size;           /* v4.4.2 */
}

static VOID RestoreSettings(const CONFIG *saved, UINT32 entryMode)
{
    CHAR8 def[512], last[512];
    CopyMem(def, gCfg.def, sizeof(def));
    CopyMem(last, gCfg.last, sizeof(last));
    gCfg = *saved;
    /* stars and last-booted are saved immediately elsewhere; do not roll them back */
    CopyMem(gCfg.def, def, sizeof(def));
    CopyMem(gCfg.last, last, sizeof(last));
    RestoreEntryMode(entryMode);
    SetupLogical();
}

static UINTN FitLabelScale(const CHAR16 *label, INTN w)
{
    UINTN sc = gScale;
    while (sc > 1 && TextW(label, sc) > (UINTN)(w - 12)) sc--;
    return sc;
}

/* v4.4.2: Settings scale. Starts at the chosen text size and is lowered (never below the
 * Normal scale of this resolution, and never below 1) until the fixed rows, both label lines,
 * the Text size row, the resolution label and at least one row of resolution buttons fit
 * above Undo/Save/Back. So every control stays on screen and Normal is always reachable. */
static UINTN SettingsScale(VOID)
{
    BOOLEAN landscape = gLW >= gLH;
    UINTN floor = gBaseScale;
    if (gScale < floor) floor = gScale;          /* Small may be below Normal */
    for (UINTN s = gScale; s > floor; s--) {
        UINTN pad = landscape ? 4 * s : 5 * s;
        if (pad < 6) pad = 6;
        INTN bh = landscape ? (16 * (INTN)s + 18) : (16 * (INTN)s + 28);
        if (bh < 52) bh = 52;
        if (gLH < 700 && bh > 56) bh = 56;
        INTN ts = s > 1 ? s - 1 : 1;
        INTN y = 16 * (INTN)s + 2 * (INTN)pad + (INTN)pad;          /* header + pad */
        if (gCfg.debug) y += 2 * (16 * ts + (INTN)pad / 2);          /* worst case: two debug lines */
        y += (landscape ? 2 : 3) * (bh + (INTN)pad);                /* Remember/Rotate + Verify row */
        y += 2 * (16 * ts + (INTN)pad / 2) + 2 * (bh + (INTN)pad);  /* auto-boot + text size label/row */
        y += 16 * ts + (INTN)pad / 2;                               /* resolution label */
        /* bottom row + unsaved line + the resolution nav row (always reserved, harmless if not needed) */
        INTN bottom = bh + (INTN)pad + 16 * ts + (INTN)pad / 2 + (INTN)pad + bh + (INTN)pad;
        if (y + bh + (INTN)pad <= (INTN)gLH - bottom) return s;
    }
    return floor;
}

static VOID TouchTest(VOID)
{
    UINTN mpage = 0;
    gInSettings = TRUE;
    CONFIG saved = gCfg;
    UINT32 entryMode = gGop->Mode->Mode;
    BOOLEAN justSaved = FALSE;
    for (;;) {
        BOOLEAN dirty = SettingsDirty(&saved);
        BOOLEAN landscape = gLW >= gLH;
        gScale = TextSizeScale(gBaseScale, gCfg.text_size);   /* v4.4.2: uncapped chosen scale */
        UINTN s = SettingsScale();
        gScale = s;                       /* button labels and FitLabelScale follow the Settings scale */
        UINTN pad = landscape ? 4 * s : 5 * s;
        if (pad < 6) pad = 6;
        INTN bh = landscape ? (16 * (INTN)s + 18) : (16 * (INTN)s + 28);
        if (bh < 52) bh = 52;
        if (gLH < 700 && bh > 56) bh = 56;
        INTN head = 16 * s + 2 * pad;
        INTN ts = s > 1 ? s - 1 : 1;

        Fill(0, 0, gLW, gLH, C_BG);
        Fill(0, 0, gLW, head, C_HEAD);
        DrawText(pad, pad, L"Settings", s, C_TEXT, gLW - 2 * pad, FALSE);
        gNBtn = 0; ZeroMem(gStarLabel, sizeof(gStarLabel));

        INTN y = head + pad;
        /* v4.2: no dedicated touch-test area. Debug shows a small status line and tap marker. */
        if (gCfg.debug) {
            CHAR16 l1[200], l2[80];
            l2[0] = 0;
            SPrint(l1, sizeof(l1), L"Debug: GOP %dx%d rotate %d swap %d invX %d invY %d",
                   gPW, gPH, gCfg.rotate, gCfg.swap, gCfg.invx, gCfg.invy);
            if (gDbgX >= 0)
                SPrint(l2, sizeof(l2), L"raw %ld,%ld -> %d,%d", gDbgRX, gDbgRY, gDbgX, gDbgY);
            else
                SPrint(l2, sizeof(l2), L"pointers %d", gNPtr);
            CHAR16 one[280];
            SPrint(one, sizeof(one), L"%s  %s", l1, l2);
            if (TextW(one, ts) <= (UINTN)(gLW - 2 * pad)) {
                DrawText(pad, y, one, ts, C_TEXT_DIM, gLW - 2 * pad, FALSE);
                y += 16 * ts + pad / 2;
            } else {
                DrawText(pad, y, l1, ts, C_TEXT_DIM, gLW - 2 * pad, FALSE);
                y += 16 * ts + 2;
                DrawText(pad, y, l2, ts, C_TEXT_DIM, gLW - 2 * pad, FALSE);
                y += 16 * ts + pad / 2;
            }
        }

        static CHAR16 rls[2][48] = { L"Remember last boot option: off", L"Remember last boot option: on" };
        static CHAR16 rotl[4][44];
        INTN ri = gCfg.rotate == 90 ? 1 : gCfg.rotate == 180 ? 2 : gCfg.rotate == 270 ? 3 : 0;
        SPrint(rotl[ri], sizeof(rotl[ri]), L"Rotate screen: %d degrees (tap to turn)", gCfg.rotate);
        if (landscape) {
            INTN hw = (gLW - 3 * pad) / 2;
            AddBtn(pad, y, hw, bh, ID_REMEMBER, rls[gCfg.remember_last ? 1 : 0],
                   gCfg.remember_last ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(rls[gCfg.remember_last ? 1 : 0], hw);
            AddBtn(2 * pad + hw, y, gLW - 3 * pad - hw, bh, ID_ROTATE_BS, rotl[ri],
                   gCfg.rotate ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(rotl[ri], gLW - 3 * pad - hw);
            y += bh + pad;
        } else {
            AddBtn(pad, y, gLW - 2 * pad, bh, ID_REMEMBER, rls[gCfg.remember_last ? 1 : 0],
                   gCfg.remember_last ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(rls[gCfg.remember_last ? 1 : 0], gLW - 2 * pad);
            y += bh + pad;
            AddBtn(pad, y, gLW - 2 * pad, bh, ID_ROTATE_BS, rotl[ri],
                   gCfg.rotate ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(rotl[ri], gLW - 2 * pad);
            y += bh + pad;
        }

        /* v4.3.8: row of three equal buttons directly under Remember/Rotate: Verify boot, Calibrate, Debug */
        {
            INTN cw3 = (gLW - 4 * pad) / 3;
            static CHAR16 askl[2][24] = { L"Verify boot: off", L"Verify boot: on" };
            const CHAR16 *askt = askl[gCfg.confirm_boot ? 1 : 0];
            AddBtn(pad, y, cw3, bh, ID_ASKBOOT, askt, gCfg.confirm_boot ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(askt, cw3);
            AddBtn(2 * pad + cw3, y, cw3, bh, ID_SET_CAL, L"Calibrate", C_BTN, gNPtr > 0, FALSE);   /* v4.3.9: same background as the other ordinary buttons */
            gBtn[gNBtn - 1].tscale = FitLabelScale(L"Calibrate", cw3);
            AddBtn(3 * pad + 2 * cw3, y, gLW - 4 * pad - 2 * cw3, bh, ID_SET_DEBUG, gCfg.debug ? L"Debug: on" : L"Debug: off", C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(gCfg.debug ? L"Debug: on" : L"Debug: off", gLW - 4 * pad - 2 * cw3);
            y += bh + pad;
        }

        /* v4.3.9: auto-boot countdown label and timer buttons moved below the Verify/Calibrate/Debug row */
        DrawText(pad, y, L"Auto-boot countdown (boots the starred default; any tap or key cancels)", ts, C_TEXT, gLW - 2 * pad, FALSE);
        y += 16 * ts + pad / 2;
        INTN tw = (gLW - 7 * pad) / 6;
        static CHAR16 *tl[6] = { L"Off", L"3 s", L"5 s", L"10 s", L"20 s", L"30 s" };
        for (INTN i = 0; i < 6; i++) {
            AddBtn(pad + i * (tw + pad), y, tw, bh, ID_TIMER_BASE + i, tl[i],
                   gCfg.autoboot == kTimers[i] ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(tl[i], tw);
        }
        y += bh + pad;

        /* v4.4.2: Text size label and a row of four buttons, right after the auto-boot timer row */
        DrawText(pad, y, L"Text size", ts, C_TEXT, gLW - 2 * pad, FALSE);
        y += 16 * ts + pad / 2;
        {
            INTN xw = (gLW - 5 * pad) / 4;
            static CHAR16 *xl[4] = { L"Small", L"Normal", L"Large", L"Extra large" };
            for (INTN i = 0; i < 4; i++) {
                INTN x = pad + i * (xw + pad);
                INTN w = (i == 3) ? (INTN)gLW - (INTN)pad - x : xw;
                AddBtn(x, y, w, bh, ID_TEXT_BASE + i, xl[i], gCfg.text_size == i ? C_BTN_DEF : C_BTN, TRUE, FALSE);
                UINTN ls = FitLabelScale(xl[i], w);
                while (ls > 1 && TextW(xl[i], ls) > (UINTN)(w - 16)) ls--;   /* DrawBtn ellipsizes past w - 16 */
                gBtn[gNBtn - 1].tscale = ls;
            }
            y += bh + pad;
        }

        /* v4.3.8: bottom row holds Undo changes, Save, Back */
        INTN backH = bh, backY = gLH - backH - pad;
        INTN indH = 16 * ts + pad / 2;
        INTN indY = backY - indH;
        INTN toolY = indY;   /* resolution nav / notes sit above the unsaved-changes line */
        INTN navH = bh;

        /* space left for the resolution list, reserving a nav row first */
        INTN listTop = y + 16 * ts + pad / 2;
        INTN avail = toolY - pad - navH - pad - listTop;
        /* The firmware mode that matches the startup (native) size is the Default button.
         * Do not list that same size again. */
        UINTN nShown = 0;
        static UINTN shown[MAX_MODES];
        for (UINTN i = 0; i < gNModes; i++) {
            if (gModes[i].w == gNativeW && gModes[i].h == gNativeH) continue;
            shown[nShown++] = i;
        }
        UINTN total = nShown + 1;
        INTN cols;
        if (landscape) cols = gLW >= 1600 ? 6 : (gLW >= 1100 ? 5 : 4);
        else cols = gLW >= 1000 ? 4 : (gLW >= 700 ? 3 : 2);
        /* Yoga Book firmware offers only a handful of modes. Use fewer, wider
         * columns so "1920x1200 (native)" stays at the normal label size. */
        if (total <= 9) cols = (gLW >= 700) ? 3 : 2;
        if (cols < 2) cols = 2;
        INTN rws = avail / (bh + pad); if (rws < 1) rws = 1;
        UINTN per = (UINTN)cols * (UINTN)rws;
        UINTN pages = (total + per - 1) / per; if (!pages) pages = 1;
        BOOLEAN needNav = pages > 1;
        if (!needNav) {
            avail += navH + pad;
            rws = avail / (bh + pad); if (rws < 1) rws = 1;
            per = (UINTN)cols * (UINTN)rws;
            pages = (total + per - 1) / per; if (!pages) pages = 1;
            needNav = pages > 1;
        }
        if (mpage >= pages) mpage = pages - 1;

        CHAR16 t[200];
        if (pages > 1)
            SPrint(t, sizeof(t), L"Resolution: now %dx%d   (page %d/%d)", gPW, gPH, mpage + 1, pages);
        else
            SPrint(t, sizeof(t), L"Resolution: now %dx%d", gPW, gPH);
        DrawText(pad, y, t, ts, C_TEXT, gLW - 2 * pad, FALSE);
        y += 16 * ts + pad / 2;

        INTN mw = (gLW - (cols + 1) * pad) / cols;
        static CHAR16 ml[MAX_MODES + 1][40];
        for (UINTN k = 0; k < per; k++) {
            UINTN idx = mpage * per + k;
            if (idx >= total) break;
            INTN cx = pad + (INTN)(k % (UINTN)cols) * (mw + pad);
            INTN cy = y + (INTN)(k / (UINTN)cols) * (bh + pad);
            if (idx == 0) {
                SPrint(ml[0], sizeof(ml[0]), L"%dx%d (native)", gNativeW, gNativeH);
                BOOLEAN cur = (gPW == gNativeW && gPH == gNativeH);
                AddBtn(cx, cy, mw, bh, ID_MODE_NATIVE, ml[0], cur ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            } else {
                UINTN mi = shown[idx - 1];
                GMODE *m = &gModes[mi];
                BOOLEAN cur = m->w == gPW && m->h == gPH;
                SPrint(ml[idx], sizeof(ml[idx]), L"%dx%d", m->w, m->h);
                AddBtn(cx, cy, mw, bh, ID_MODE_BASE + (INTN)mi, ml[idx], cur ? C_BTN_DEF : C_BTN, TRUE, FALSE);
            }
            gBtn[gNBtn - 1].tscale = FitLabelScale(gBtn[gNBtn - 1].label, mw);
        }

        if (gModeNote[0])
            DrawText(pad, toolY - 16 * ts - 2, gModeNote, ts, C_PRESS, gLW - 2 * pad, FALSE);
        if (needNav) {
            INTN ny = toolY - navH - pad, nw = (gLW - 3 * pad) / 2;
            if (gModeNote[0]) ny -= 16 * ts;
            AddBtn(pad, ny, nw, navH, ID_MODE_PREV, L"< Prev resolutions", C_BTN_ACT, mpage > 0, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(L"< Prev resolutions", nw);
            AddBtn(2 * pad + nw, ny, nw, navH, ID_MODE_NEXT, L"More resolutions >", C_BTN_ACT, mpage + 1 < pages, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(L"More resolutions >", nw);
        }

        if (dirty)
            DrawText(pad, indY, L"Unsaved changes - tap Save to keep them, Back to discard", ts, C_PRESS, gLW - 2 * pad, FALSE);
        else if (justSaved)
            DrawText(pad, indY, L"Saved.", ts, C_BTN_DEF, gLW - 2 * pad, FALSE);
        {
            /* v4.3.8: Undo changes, Save, Back */
            INTN bw3 = (gLW - 4 * pad) / 3;
            AddBtn(pad, backY, bw3, backH, ID_SET_UNDO, L"Undo changes", C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = FitLabelScale(L"Undo changes", bw3);
            AddBtn(2 * pad + bw3, backY, bw3, backH, ID_SET_SAVE, L"Save", dirty ? C_BTN_DEF : C_BTN_ACT, TRUE, FALSE);
            AddBtn(3 * pad + 2 * bw3, backY, gLW - 4 * pad - 2 * bw3, backH, ID_SET_BACK, L"Back", C_BTN_RED, TRUE, FALSE);
        }
        DrawAllBtns();
        if (gCfg.debug && gDbgX >= 0) Crosshair(gDbgX, gDbgY);  /* overlay, after the buttons */
        Present();

        gReportMiss = TRUE;
        INTN r = RunButtons(0);
        gReportMiss = FALSE;

        if (r >= ID_TIMER_BASE && r < ID_TIMER_BASE + 6) {
            gCfg.autoboot = kTimers[r - ID_TIMER_BASE];   /* v4.3.2: never restarts the countdown */
        } else if (r == ID_ROTATE_BS) {
            gCfg.rotate = (gCfg.rotate + 90) % 360;
            SetupLogical();
            mpage = 0;
            Log(L"rotate set to %d, logical %dx%d", gCfg.rotate, gLW, gLH);
        } else if (r == ID_REMEMBER) {
            gCfg.remember_last = !gCfg.remember_last;     /* v4.3.2: never restarts the countdown */
        } else if (r == ID_ASKBOOT) {
            gCfg.confirm_boot = !gCfg.confirm_boot;       /* v4.3.4: saved by Save, like the others */
        } else if (r == ID_MODE_NATIVE || (r >= ID_MODE_BASE && r < ID_MODE_BASE + MAX_MODES)) {
            UINT32 m, w, h;
            if (r == ID_MODE_NATIVE) { m = gNativeMode; w = 0; h = 0; }
            else { GMODE *g = &gModes[r - ID_MODE_BASE]; m = g->mode; w = g->w; h = g->h; }
            gModeNote[0] = 0;
            if (ApplyModeNumber(m)) { gCfg.mode_w = w; gCfg.mode_h = h; mpage = 0; }
            else SPrint(gModeNote, sizeof(gModeNote), L"The firmware refused that resolution; keeping %dx%d.", gPW, gPH);
        } else if (r == ID_MODE_PREV) { if (mpage) mpage--; }
        else if (r == ID_MODE_NEXT) { mpage++; }
        else if (r == ID_SET_CAL) { Calibrate(); gDbgX = -1; }
        else if (r == ID_SET_DEBUG) { gCfg.debug = !gCfg.debug; }
        else if (r == ID_SET_UNDO) {
            RestoreSettings(&saved, entryMode);
            gDbgX = -1;
            justSaved = FALSE;
            Log(L"settings undo: rotate=%d mode=%dx%d", gCfg.rotate, gCfg.mode_w, gCfg.mode_h);
        } else if (r == ID_SET_SAVE) {
            if (EFI_ERROR(SaveConfig())) {
                ErrorBox(L"Save failed", L"Could not write vtoy_picker.cfg next to the picker (read-only volume?).");
            } else {
                saved = gCfg;
                entryMode = gGop->Mode->Mode;
                Log(L"settings saved: autoboot=%d remember_last=%d rotate=%d mode=%dx%d confirm_boot=%d",
                    gCfg.autoboot, gCfg.remember_last, gCfg.rotate, gCfg.mode_w, gCfg.mode_h, gCfg.confirm_boot);
                /* v4.3.2: Save closes Settings and returns to the main screen.
                 * Resolution and rotation changes were already applied when tapped. */
                gInSettings = FALSE;
                gScale = TextSizeScale(gBaseScale, gCfg.text_size);   /* v4.4.2: undo the Settings cap */
                return;
            }
        } else if (r >= ID_TEXT_BASE && r < ID_TEXT_BASE + 4) {
            gCfg.text_size = r - ID_TEXT_BASE;    /* v4.4.2: applied at once, saved by Save */
            SetupLogical();
            mpage = 0;
            Log(L"text size set to %d, scale %d (base %d)", gCfg.text_size, gScale, gBaseScale);
        } else if (r == ID_SET_BACK || r == -1) {
            if (dirty) {
                RestoreSettings(&saved, entryMode);
                Log(L"settings discarded: rotate=%d mode=%dx%d, GOP %dx%d",
                    gCfg.rotate, gCfg.mode_w, gCfg.mode_h, gPW, gPH);
            }
            gInSettings = FALSE;
            gScale = TextSizeScale(gBaseScale, gCfg.text_size);   /* v4.4.2: undo the Settings cap */
            return;
        }
        if (r != ID_SET_SAVE) justSaved = FALSE;
        UpdateDefNote();
    }
}

/* ============================ volume discovery ============================ */
static EFI_FILE_HANDLE OpenRoot(EFI_HANDLE h)
{
    EFI_FILE_IO_INTERFACE *fs; EFI_FILE_HANDLE r;
    EFI_GUID g = SIMPLE_FILE_SYSTEM_PROTOCOL;
    if (EFI_ERROR(BS->HandleProtocol(h, &g, (VOID **)&fs))) return NULL;
    if (EFI_ERROR(fs->OpenVolume(fs, &r))) return NULL;
    return r;
}

/* Find the hard-drive (partition) node; return byte length of the disk prefix */
static UINTN DiskPrefix(EFI_DEVICE_PATH *dp, UINT32 *partno)
{
    EFI_DEVICE_PATH *n = dp; UINTN pre = 0; BOOLEAN found = FALSE;
    *partno = 0;
    while (!IsDevicePathEnd(n)) {
        if (DevicePathType(n) == MEDIA_DEVICE_PATH && DevicePathSubType(n) == MEDIA_HARDDRIVE_DP) {
            pre = (UINT8 *)n - (UINT8 *)dp;
            *partno = ((HARDDRIVE_DEVICE_PATH *)n)->PartitionNumber;
            found = TRUE;
        }
        n = NextDevicePathNode(n);
    }
    return found ? pre : 0;
}

static BOOLEAN SameDisk(EFI_HANDLE a, EFI_HANDLE b, UINT32 *pa, UINT32 *pb)
{
    EFI_DEVICE_PATH *da = DevicePathFromHandle(a), *db = DevicePathFromHandle(b);
    if (!da || !db) return FALSE;
    UINTN la = DiskPrefix(da, pa), lb = DiskPrefix(db, pb);
    return la && la == lb && AMemCmp(da, db, la) == 0;
}

static BOOLEAN IsVtoyEfi(EFI_FILE_HANDLE r)
{
    BOOLEAN d;
    return FileExists(r, L"\\EFI\\BOOT\\BOOTX64.EFI", NULL) &&
           (FileExists(r, L"\\grub\\grub.cfg", NULL) || (FileExists(r, L"\\ventoy", &d) && d));
}

/* Locate VTOYEFI and the Ventoy data partition. Returns TRUE if both found. */
static BOOLEAN FindVentoy(VOID)
{
    EFI_GUID g = SIMPLE_FILE_SYSTEM_PROTOCOL;
    EFI_HANDLE *hb = NULL; UINTN n = 0;
    gDataH = gEfiH = NULL;
    if (EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &g, NULL, &n, &hb))) return FALSE;
    Log(L"%d SimpleFileSystem volumes", n);
    /* pass 1: VTOYEFI candidates */
    for (UINTN i = 0; i < n && !gEfiH; i++) {
        EFI_FILE_HANDLE r = OpenRoot(hb[i]); if (!r) continue;
        if (IsVtoyEfi(r)) gEfiH = hb[i];
        r->Close(r);
    }
    /* pass 2: data partition, scored */
    INTN bestscore = 0;
    for (UINTN i = 0; i < n; i++) {
        if (hb[i] == gEfiH) continue;
        EFI_FILE_HANDLE r = OpenRoot(hb[i]); if (!r) continue;
        INTN score = 0; BOOLEAN d = FALSE; UINT32 pa, pb;
        if (IsVtoyEfi(r)) { r->Close(r); continue; }
        if (FileExists(r, L"\\ventoy\\ventoy.json", NULL)) score += 4;
        if (FileExists(r, L"\\ventoy\\ventoy_grub.cfg", NULL)) score += 2;
        if (score == 0 && FileExists(r, L"\\ventoy", &d) && d) score += 1;
        if (gEfiH && SameDisk(hb[i], gEfiH, &pa, &pb)) { score += 8; if (pa == 1 && pb == 2) score += 8; }
        if (hb[i] == gSelfDev && score < 4) score = 0;   /* our own ESP */
        Log(L"volume %d score %d", i, score);
        if (score > bestscore) { bestscore = score; gDataH = hb[i]; }
        r->Close(r);
    }
    FreePool(hb);
    return gEfiH && gDataH;
}

/* Connect every controller recursively so all disks/partitions/file systems
 * appear (boot managers or a fast-boot firmware may only have
 * connected the boot device). */
static VOID ConnectAll(VOID)
{
    EFI_HANDLE *hb = NULL; UINTN n = 0;
    if (EFI_ERROR(BS->LocateHandleBuffer(AllHandles, NULL, NULL, &n, &hb))) return;
    for (UINTN i = 0; i < n; i++) BS->ConnectController(hb[i], NULL, NULL, TRUE);
    FreePool(hb);
}

/* Load every *.efi in <selfdir>\drivers and <selfdir>\drivers_x64, then
 * reconnect all controllers so new file systems appear. */
static BOOLEAN gDriversTried = FALSE;   /* v4.3: extra drivers are loaded at most once */

static UINTN LoadDrivers(VOID)
{
    gDriversTried = TRUE;
    static const CHAR16 *subs[2] = { L"drivers", L"drivers_x64" };
    EFI_FILE_HANDLE r = SelfRoot(); UINTN loaded = 0;
    if (!r) return 0;
    gDrvMsg[0] = 0;
    for (UINTN s = 0; s < 2; s++) {
        CHAR16 dpath[300]; EFI_FILE_HANDLE d;
        SPrint(dpath, sizeof(dpath), L"%s\\%s", gSelfDir, subs[s]);
        if (EFI_ERROR(r->Open(r, &d, dpath, EFI_FILE_MODE_READ, 0))) continue;
        UINT8 buf[1024];
        for (;;) {
            UINTN sz = sizeof(buf);
            if (EFI_ERROR(d->Read(d, &sz, buf)) || sz == 0) break;
            EFI_FILE_INFO *fi = (EFI_FILE_INFO *)buf;
            if ((fi->Attribute & EFI_FILE_DIRECTORY) || !WEndsWithI(fi->FileName, L".efi")) continue;
            CHAR16 fp[400]; EFI_HANDLE ih;
            SPrint(fp, sizeof(fp), L"%s\\%s", dpath, fi->FileName);
            EFI_DEVICE_PATH *dp = FileDevicePath(gSelfDev, fp);
            EFI_STATUS st = BS->LoadImage(FALSE, gImage, dp, NULL, 0, &ih);
            if (!EFI_ERROR(st)) st = BS->StartImage(ih, NULL, NULL);
            Log(L"driver %s: %r", fp, st);
            {
                CHAR16 one[120];
                if (!EFI_ERROR(st)) { loaded++; SPrint(one, sizeof(one), L"%s%s", gDrvMsg[0] ? L", " : L"Loaded: ", fi->FileName); }
                else SPrint(one, sizeof(one), L"%s%s FAILED (%r)", gDrvMsg[0] ? L", " : L"", fi->FileName, st);
                if (StrLen(gDrvMsg) + StrLen(one) < sizeof(gDrvMsg) / sizeof(CHAR16) - 1) StrCat(gDrvMsg, one);
            }
            if (dp) FreePool(dp);
        }
        d->Close(d);
    }
    r->Close(r);
    if (loaded) ConnectAll();
    return loaded;
}

/* ============================== item listing ============================== */
/* v3e: Ventoy only lists .wim files when its WIM boot plugin is installed
 * (grub.cfg: "if [ -f $vtoy_iso_part/ventoy/ventoy_wimboot.img ]; then vt_load_wimboot ...",
 * and a .wim is collected only if "g_wimboot_enable"). Likewise .vhd/.vhdx need
 * ventoy_vhdboot.img. Without the plugin Ventoy does not know the file, the
 * VTOY_DEFAULT_IMAGE written for it matches nothing and, with menu timeout 0,
 * Ventoy silently boots its first entry instead. So such files are listed only
 * when Ventoy would list them too. */
static BOOLEAN gWimSupported = FALSE, gVhdSupported = FALSE;
static BOOLEAN gHidWim = FALSE, gHidVhd = FALSE;

static BOOLEAN VentoyPluginPresent(const CHAR16 *name)
{
    EFI_HANDLE hs[2] = { gDataH, gEfiH };
    for (UINTN i = 0; i < 2; i++) {
        if (!hs[i]) continue;
        EFI_FILE_HANDLE r = OpenRoot(hs[i]);
        if (!r) continue;
        CHAR16 p[80]; SPrint(p, sizeof(p), L"\\ventoy\\%s", name);
        BOOLEAN ok = FileExists(r, p, NULL);
        r->Close(r);
        if (ok) return TRUE;
    }
    return FALSE;
}

static VOID DetectVentoyPlugins(VOID)
{
    gWimSupported = VentoyPluginPresent(L"ventoy_wimboot.img");
    gVhdSupported = VentoyPluginPresent(L"ventoy_vhdboot.img");
    Log(L"Ventoy WIM plugin (ventoy_wimboot.img): %s; VHD plugin (ventoy_vhdboot.img): %s",
        gWimSupported ? L"yes" : L"no - .wim files not listed", gVhdSupported ? L"yes" : L"no - .vhd/.vhdx files not listed");
}

static BOOLEAN IsImage(const CHAR16 *n)
{
    if (WEndsWithI(n, L".iso") || WEndsWithI(n, L".img") || WEndsWithI(n, L".efi")) return TRUE;
    if (WEndsWithI(n, L".wim")) { if (gWimSupported) return TRUE; gHidWim = TRUE; return FALSE; }
    if (WEndsWithI(n, L".vhd") || WEndsWithI(n, L".vhdx")) { if (gVhdSupported) return TRUE; gHidVhd = TRUE; return FALSE; }
    return FALSE;
}

static VOID AddItem(CHAR16 *label, CHAR8 *value, BOOLEAN f6)
{
    if (gNItems >= MAX_ITEMS) return;
    gItems[gNItems].label = label; gItems[gNItems].value = value; gItems[gNItems].f6 = f6;
    gNItems++;
}

/* v3c: Ventoy's scan limits from ventoy.json */
static VOID ScanDir(EFI_FILE_HANDLE dir, const CHAR16 *path, UINTN depth);
static UINTN gMaxLevel = MAX_SCAN_DEPTH;   /* directory levels below the scan start */

/* TRUE if dir contains a file named .ventoyignore (Ventoy skips such a folder and everything below it) */
static BOOLEAN DirHasIgnore(EFI_FILE_HANDLE dir)
{
    EFI_FILE_HANDLE f;
    if (EFI_ERROR(dir->Open(dir, &f, L".ventoyignore", EFI_FILE_MODE_READ, 0))) return FALSE;
    f->Close(f);
    return TRUE;
}

/*
 * Start the image scan like Ventoy: at VTOY_DEFAULT_SEARCH_ROOT if it is set
 * and that folder opens, otherwise at the partition root. Item paths always
 * stay relative to the partition root (/BootImages/x.iso), which is what
 * Ventoy expects in VTOY_DEFAULT_IMAGE. max_root_level: levels allowed below
 * the root when scanning from the root (kept as before, MAX_SCAN_DEPTH).
 */
static VOID ScanImages(VOID)
{
    EFI_FILE_HANDLE start = NULL;
    CHAR16 prefix[512] = L"";
    UINTN maxlevel = MAX_SCAN_DEPTH;

    if (gJson.has_max_level) {
        const CHAR8 *v = gJson.max_level;
        if (AStrICmp(v, "max") == 0) maxlevel = 1000;
        else {
            UINTN n = 0; BOOLEAN digits = v[0] != 0;
            for (const CHAR8 *p = v; *p; p++) { if (*p < '0' || *p > '9') { digits = FALSE; break; } n = n * 10 + (*p - '0'); }
            if (digits) maxlevel = n > 1000 ? 1000 : n;
            else Log(L"WARNING: VTOY_MAX_SEARCH_LEVEL '%a' not understood, keeping depth %d", v, MAX_SCAN_DEPTH);
        }
        Log(L"VTOY_MAX_SEARCH_LEVEL '%a' -> max folder depth %d", v, maxlevel);
    }
    gMaxLevel = maxlevel;

    if (gJson.has_search_root && gJson.search_root[0]) {
        CHAR16 *r16 = Utf8ToUtf16Display((const CHAR8 *)gJson.search_root, AStrLen(gJson.search_root));
        if (r16[0] != '/') {
            Log(L"WARNING: VTOY_DEFAULT_SEARCH_ROOT '%s' does not start with '/', scanning from root", r16);
        } else {
            /* normalize: '/' -> '\', collapse repeats, drop trailing slash */
            CHAR16 norm[512]; UINTN k = 0;
            for (UINTN i = 0; r16[i] && k < 510; i++) {
                CHAR16 c = (r16[i] == '/') ? '\\' : r16[i];
                if (c == '\\' && k > 0 && norm[k - 1] == '\\') continue;
                norm[k++] = c;
            }
            while (k > 1 && norm[k - 1] == '\\') k--;
            norm[k] = 0;
            if (k <= 1) {
                Log(L"VTOY_DEFAULT_SEARCH_ROOT '%s' is the root", r16);
            } else {
                EFI_FILE_HANDLE d;
                EFI_STATUS st = gDataRoot->Open(gDataRoot, &d, norm + 1, EFI_FILE_MODE_READ, 0);
                BOOLEAN isdir = FALSE;
                if (!EFI_ERROR(st)) {
                    EFI_FILE_INFO *fi = LibFileInfo(d);
                    isdir = fi && (fi->Attribute & EFI_FILE_DIRECTORY);
                    if (fi) FreePool(fi);
                    if (!isdir) d->Close(d);
                }
                if (!EFI_ERROR(st) && isdir) {
                    start = d;
                    StrCpy(prefix, norm);
                    Log(L"VTOY_DEFAULT_SEARCH_ROOT '%s' -> scanning %s", r16, prefix);
                } else {
                    Log(L"WARNING: VTOY_DEFAULT_SEARCH_ROOT '%s' cannot be opened (%r), scanning from root", r16,
                        EFI_ERROR(st) ? st : EFI_NOT_FOUND);
                }
            }
        }
        FreePool(r16);
    }
    if (start) {
        ScanDir(start, prefix, 0);
        start->Close(start);
    } else {
        ScanDir(gDataRoot, L"", 0);
    }
}

static VOID ScanDir(EFI_FILE_HANDLE dir, const CHAR16 *path, UINTN depth)
{
    if (DirHasIgnore(dir)) { Log(L"skip '%s': contains .ventoyignore", path[0] ? path : L"/"); return; }
    UINTN bsz = 2048; UINT8 *buf = AllocatePool(bsz);
    for (;;) {
        UINTN sz = bsz;
        EFI_STATUS st = dir->Read(dir, &sz, buf);
        if (st == EFI_BUFFER_TOO_SMALL) { FreePool(buf); bsz = sz; buf = AllocatePool(bsz); continue; }
        if (EFI_ERROR(st) || sz == 0) break;
        EFI_FILE_INFO *fi = (EFI_FILE_INFO *)buf;
        const CHAR16 *nm = fi->FileName;
        if (nm[0] == '.' || (fi->Attribute & EFI_FILE_HIDDEN) || (fi->Attribute & EFI_FILE_SYSTEM)) continue;
        CHAR16 full[512];
        SPrint(full, sizeof(full), L"%s\\%s", path, nm);
        if (fi->Attribute & EFI_FILE_DIRECTORY) {
            if (depth >= gMaxLevel) continue;
            if (!WStrICmp(path, L"") && (!WStrICmp(nm, L"ventoy") || !WStrICmp(nm, L"System Volume Information") ||
                               !WStrICmp(nm, L"$RECYCLE.BIN") || !WStrICmp(nm, L"EFI"))) continue;
            EFI_FILE_HANDLE sub;
            if (!EFI_ERROR(dir->Open(dir, &sub, (CHAR16 *)nm, EFI_FILE_MODE_READ, 0))) {
                ScanDir(sub, full, depth + 1);
                sub->Close(sub);
            }
        } else if (IsImage(nm)) {
            /* value: path from partition root with forward slashes */
            CHAR16 v[512]; UINTN k;
            for (k = 0; full[k] && k < 511; k++) v[k] = full[k] == '\\' ? '/' : full[k];
            v[k] = 0;
            AddItem(WStrDup(v + 1), Utf16ToUtf8(v), FALSE);
        }
    }
    FreePool(buf);
}

/* Parse top-level  menuentry "Title" { ... }  lines of ventoy_grub.cfg */
static VOID ParseGrubCfg(VOID)
{
    CHAR8 *d; UINTN n;
    if (EFI_ERROR(ReadWholeFile(gDataRoot, L"\\ventoy\\ventoy_grub.cfg", &d, &n))) return;
    INTN depth = 0;
    UINTN i = 0;
    while (i < n) {
        UINTN ls = i; while (i < n && d[i] != '\n') i++;
        UINTN le = i; i++;
        UINTN p = ls; while (p < le && (d[p] == ' ' || d[p] == '\t')) p++;
        if (depth == 0 && le - p > 9 && AMemCmp(d + p, "menuentry", 9) == 0 && (d[p+9] == ' ' || d[p+9] == '\t')) {
            UINTN q = p + 9; while (q < le && d[q] != '"' && d[q] != '\'') q++;
            if (q < le) {
                CHAR8 quote = d[q]; UINTN ts = ++q;
                while (q < le && d[q] != quote) q++;
                UINTN tl = q - ts;
                CHAR8 *title = AllocatePool(tl + 1); CopyMem(title, d + ts, tl); title[tl] = 0;
                CHAR16 *disp = Utf8ToUtf16Display(title, tl);
                BOOLEAN skip = WContainsI(disp, L"back to") || WContainsI(disp, L"return to") || tl == 0;
                if (!skip) {
                    CHAR8 *val = AllocatePool(tl + 4);
                    val[0] = 'F'; val[1] = '6'; val[2] = '>'; CopyMem(val + 3, title, tl + 1);
                    CHAR16 *lab = AllocatePool((StrLen(disp) + 5) * sizeof(CHAR16));
                    SPrint(lab, (StrLen(disp) + 5) * sizeof(CHAR16), L"F6: %s", disp);
                    AddItem(lab, val, TRUE);
                    Log(L"F6 entry: %s", disp);
                }
                FreePool(disp); FreePool(title);
            }
        }
        /* brace depth (ignoring braces inside quotes) */
        BOOLEAN inq = FALSE; CHAR8 qc = 0;
        for (UINTN k = p; k < le; k++) {
            if (inq) { if (d[k] == qc) inq = FALSE; continue; }
            if (d[k] == '"' || d[k] == '\'') { inq = TRUE; qc = d[k]; continue; }
            if (d[k] == '#') break;
            if (d[k] == '{') depth++;
            if (d[k] == '}' && depth > 0) depth--;
        }
    }
    FreePool(d);
}

static VOID SortFiles(UINTN from)
{
    for (UINTN i = from + 1; i < gNItems; i++) {
        ITEM t = gItems[i]; UINTN j = i;
        while (j > from && WStrICmp(gItems[j - 1].label, t.label) > 0) { gItems[j] = gItems[j - 1]; j--; }
        gItems[j] = t;
    }
}

static VOID LoadJsonInfo(VOID)
{
    CHAR8 *d; UINTN n;
    gJsonPresent = !EFI_ERROR(ReadWholeFile(gDataRoot, L"\\ventoy\\ventoy.json", &d, &n));
    if (gJsonPresent) { JsonInspect(d, n, &gJson); FreePool(d); }
    else ZeroMem(&gJson, sizeof(gJson));
}

/* v4.3.6: IsDefault (Ventoy current default) removed; it was only used for the green highlight and the start page */

/* ======================== apply selection & boot ========================== */
static EFI_STATUS ChainloadVentoy(VOID)
{
    KeyLogFlush();   /* v4.3.1 */
    EFI_DEVICE_PATH *dp = FileDevicePath(gEfiH, L"\\EFI\\BOOT\\BOOTX64.EFI");
    EFI_HANDLE ih;
    EFI_STATUS st = BS->LoadImage(FALSE, gImage, dp, NULL, 0, &ih);
    Log(L"LoadImage Ventoy: %r", st);
    if (EFI_ERROR(st)) {
        CHAR16 m[160]; SPrint(m, sizeof(m), L"LoadImage(\\EFI\\BOOT\\BOOTX64.EFI) failed: %r%s", st,
                              st == EFI_SECURITY_VIOLATION ? L" (Secure Boot?)" : L"");
        ErrorBox(L"Cannot start Ventoy", m);
        return st;
    }
    /* hand the screen back in text mode */
    Fill(0, 0, gLW, gLH, 0); Present();
    ST->ConOut->SetAttribute(ST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
    ST->ConOut->ClearScreen(ST->ConOut);
    st = BS->StartImage(ih, NULL, NULL);
    Log(L"Ventoy returned: %r", st);
    CHAR16 m[120]; SPrint(m, sizeof(m), L"Ventoy exited with status %r", st);
    ErrorBox(L"Back from Ventoy", m);
    return st;
}

/* Remove the default image and menu timeout so Ventoy opens its menu and waits.
 * Same write path as ApplyDefault. Missing file or neither key: change nothing.
 * A failed write shows an error; the caller still chainloads Ventoy. */
static EFI_STATUS ClearVentoyAutoBoot(VOID)
{
    CHAR16 err[200]; err[0] = 0;
    CHAR8 *orig = NULL, *out = NULL; UINTN olen = 0, outlen = 0, cap = 0;
    EFI_STATUS st;
    BOOLEAN raw = FALSE, changed = FALSE;
    EFI_FILE_HANDLE f;

    if (!gJsonPresent) {
        Log(L"Ventoy: ventoy.json not present, leaving it unchanged");
        return EFI_SUCCESS;
    }

    st = gDataRoot->Open(gDataRoot, &f, L"\\ventoy\\ventoy.json", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (!EFI_ERROR(st)) {
        f->Close(f);
        st = ReadWholeFile(gDataRoot, L"\\ventoy\\ventoy.json", &orig, &olen);
    } else if (ExfatIsExfat(gDataH)) {
        raw = TRUE;
        st = ExfatReadFile(gDataH, L"ventoy", L"ventoy.json", &orig, &olen, &cap, err, sizeof(err));
    } else {
        SPrint(err, sizeof(err), L"ventoy.json is read-only (%r) and the partition is not exFAT.", st);
    }
    Log(L"Ventoy clear: raw=%d read=%r len=%d cap=%d", raw, st, olen, cap);
    if (EFI_ERROR(st)) { if (!err[0]) SPrint(err, sizeof(err), L"Cannot read ventoy.json: %r", st); goto fail; }

    st = JsonClearAutoBoot(orig, olen, &out, &outlen, &changed, err, sizeof(err));
    if (EFI_ERROR(st)) goto fail;
    if (!changed) {
        Log(L"Ventoy: ventoy.json has no VTOY_DEFAULT_IMAGE or VTOY_MENU_TIMEOUT, unchanged");
        FreePool(orig);
        return EFI_SUCCESS;
    }

    {
        CHAR16 bp[300]; EFI_STATUS bst = EFI_UNSUPPORTED;
        if (!raw && olen) bst = WriteWholeFile(gDataRoot, L"\\ventoy\\ventoy.json.pickerbak", orig, olen);
        if (EFI_ERROR(bst) && olen) {
            EFI_FILE_HANDLE r = SelfRoot();
            CfgPath(bp, sizeof(bp), L"ventoy.json.pickerbak");
            if (r) { bst = WriteWholeFile(r, bp, orig, olen); r->Close(r); }
        }
        Log(L"backup: %r", bst);
        if (EFI_ERROR(bst) && olen) {
            SPrint(err, sizeof(err), L"Could not write a backup of ventoy.json (%r); nothing changed.", bst);
            st = bst; goto fail;
        }
    }

    if (!raw) {
        st = WriteWholeFile(gDataRoot, L"\\ventoy\\ventoy.json", out, outlen);
        if (EFI_ERROR(st)) { SPrint(err, sizeof(err), L"Writing ventoy.json failed: %r", st); goto fail; }
    } else {
        if (EFI_ERROR(JsonFitToSize(&out, &outlen, olen)))
            Log(L"cannot keep size (%d -> %d), will update exFAT length", olen, outlen);
        st = ExfatRewriteFile(gDataH, L"ventoy", L"ventoy.json", out, outlen, err, sizeof(err));
        if (EFI_ERROR(st)) goto fail;
    }
    Log(L"Ventoy: removed VTOY_DEFAULT_IMAGE and VTOY_MENU_TIMEOUT (%d bytes)", outlen);
    FreePool(orig); FreePool(out);
    return EFI_SUCCESS;
fail:
    if (orig) FreePool(orig);
    if (out) FreePool(out);
    ErrorBox(L"Could not clear Ventoy default", err);
    return st;
}

static EFI_STATUS ApplyDefault(ITEM *it)
{
    CHAR16 err[200]; err[0] = 0;
    CHAR8 *orig = NULL, *out = NULL; UINTN olen = 0, outlen = 0, cap = 0;
    EFI_STATUS st;
    BOOLEAN raw = FALSE;
    EFI_FILE_HANDLE f;

    /* Is ventoy.json writable through the file system driver? (efifs is read-only) */
    st = gDataRoot->Open(gDataRoot, &f, L"\\ventoy\\ventoy.json", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (!EFI_ERROR(st)) {
        f->Close(f);
        st = ReadWholeFile(gDataRoot, L"\\ventoy\\ventoy.json", &orig, &olen);
    } else if (st == EFI_NOT_FOUND && !gJsonPresent) {
        orig = AllocateZeroPool(1); olen = 0; st = EFI_SUCCESS;   /* will be created */
    } else if (ExfatIsExfat(gDataH)) {
        raw = TRUE;
        st = ExfatReadFile(gDataH, L"ventoy", L"ventoy.json", &orig, &olen, &cap, err, sizeof(err));
    } else {
        SPrint(err, sizeof(err), L"ventoy.json is read-only (%r) and the partition is not exFAT.", st);
    }
    Log(L"apply %a: raw=%d read=%r len=%d cap=%d", it->value, raw, st, olen, cap);
    if (EFI_ERROR(st)) { if (!err[0]) SPrint(err, sizeof(err), L"Cannot read ventoy.json: %r", st); goto fail; }

    st = JsonSetDefault(orig, olen, it->value, &out, &outlen, err, sizeof(err));
    if (EFI_ERROR(st)) goto fail;

    /* backup first. Data partition if writable, else next to the picker. */
    {
        CHAR16 bp[300]; EFI_STATUS bst = EFI_UNSUPPORTED;
        if (!raw && olen) bst = WriteWholeFile(gDataRoot, L"\\ventoy\\ventoy.json.pickerbak", orig, olen);
        if (EFI_ERROR(bst) && olen) {
            EFI_FILE_HANDLE r = SelfRoot();
            CfgPath(bp, sizeof(bp), L"ventoy.json.pickerbak");
            if (r) { bst = WriteWholeFile(r, bp, orig, olen); r->Close(r); }
        }
        Log(L"backup: %r", bst);
        if (EFI_ERROR(bst) && olen) {
            SPrint(err, sizeof(err), L"Could not write a backup of ventoy.json (%r); nothing changed.", bst);
            st = bst; goto fail;
        }
    }

    if (!raw) {
        st = WriteWholeFile(gDataRoot, L"\\ventoy\\ventoy.json", out, outlen);
        if (EFI_ERROR(st)) { SPrint(err, sizeof(err), L"Writing ventoy.json failed: %r", st); goto fail; }
    } else {
        /* keep the size identical if at all possible (no exFAT metadata change) */
        if (EFI_ERROR(JsonFitToSize(&out, &outlen, olen)))
            Log(L"cannot keep size (%d -> %d), will update exFAT length", olen, outlen);
        st = ExfatRewriteFile(gDataH, L"ventoy", L"ventoy.json", out, outlen, err, sizeof(err));
        if (EFI_ERROR(st)) goto fail;
    }
    Log(L"ventoy.json updated (%d bytes)", outlen);
    FreePool(orig); FreePool(out);
    return EFI_SUCCESS;
fail:
    if (orig) FreePool(orig);
    if (out) FreePool(out);
    ErrorBox(L"Could not set default", err);
    return st;
}

#define ID_DONTASK 3

/* v4.3.4: the "Set as default and boot?" screen, laid out like MessageBox, plus a
 * "Don't ask again" checkbox row above the two big buttons. Returns 1 for
 * "Yes, boot it", anything else for Cancel / Esc. *dontask = state of the checkbox. */
static INTN ConfirmBox(const CHAR16 *title, const CHAR16 **lines, UINTN nlines, BOOLEAN *dontask)
{
    BOOLEAN checked = FALSE;
    for (;;) {
        UINTN s = gScale, pad = 8 * s;
        Fill(0, 0, gLW, gLH, C_BG);
        Fill(0, 0, gLW, 16 * s + 2 * pad, C_HEAD);
        DrawText(pad, pad, title, s, C_TEXT, gLW - 2 * pad, FALSE);
        INTN y = 16 * s + 3 * pad;
        for (UINTN i = 0; i < nlines; i++) {
            const CHAR16 *l = lines[i];
            UINTN per = (gLW - 2 * pad) / (8 * (s > 1 ? s - 1 : 1));
            UINTN ts = s > 1 ? s - 1 : 1;
            UINTN n = StrLen(l), off = 0;
            do {
                CHAR16 seg[256]; UINTN k = n - off; if (k > per) k = per; if (k > 255) k = 255;
                CopyMem(seg, (VOID *)(l + off), k * sizeof(CHAR16)); seg[k] = 0;
                DrawText(pad, y, seg, ts, C_TEXT, gLW - 2 * pad, FALSE);
                y += 16 * ts + pad; off += k;
            } while (off < n);
        }
        gNBtn = 0;
        INTN bh = gLH / 4; if (bh < 120) bh = 120;
        INTN by = gLH - bh - pad;
        INTN bw = (gLW - 3 * pad) / 2;
        AddBtn(pad, by, bw, bh, 1, L"Yes, boot it", C_BTN_DEF, TRUE, FALSE);
        AddBtn(2 * pad + bw, by, bw, bh, 2, L"Cancel", C_BTN_RED, TRUE, FALSE);

        /* checkbox row: large enough to tap, never over the text */
        INTN ch = bh / 2; if (ch < 72) ch = 72; if (ch > 160) ch = 160;
        INTN cy = by - 2 * (INTN)pad - ch;
        if (cy < y) { ch = by - 2 * (INTN)pad - y; cy = y; }
        if (ch >= 32) {
            AddBtn(pad, cy, gLW - 2 * pad, ch, ID_DONTASK, L"Don't ask again", C_BTN, TRUE, FALSE);
            gBtn[gNBtn - 1].checkrow = TRUE;
            gBtn[gNBtn - 1].checked = checked;
        }
        if (gFocus >= (INTN)gNBtn) gFocus = 0;
        DrawAllBtns(); Present();
        INTN r;
        while ((r = RunButtons(0)) >= 9000) ;
        if (r == ID_DONTASK) { checked = !checked; continue; }
        *dontask = checked;
        return r;
    }
}

static BOOLEAN Confirm(ITEM *it)
{
    /* v4.3.4: "Don't ask again" was chosen earlier (or "Ask before booting" turned off) */
    if (!gCfg.confirm_boot) { Log(L"confirm skipped (confirm_boot=0)"); return TRUE; }
    CHAR16 *v = Utf8ToUtf16Display(it->value, AStrLen(it->value));
    CHAR16 l2[600];
    SPrint(l2, sizeof(l2), L"VTOY_DEFAULT_IMAGE = %s", v);
    const CHAR16 *lines[3] = { it->label, l2,
        L"ventoy.json is backed up first. Ventoy is set to boot it right away, with no countdown and no second menu." };
    BOOLEAN dontask = FALSE;
    INTN r = ConfirmBox(L"Set as default and boot?", lines, 3, &dontask);
    FreePool(v);
    if (r == 1 && dontask) {
        /* save only when booting; Cancel never changes the setting */
        gCfg.confirm_boot = 0;
        if (EFI_ERROR(SaveConfig())) {
            gCfg.confirm_boot = 1;
            ErrorBox(L"Save failed", L"Could not save 'Don't ask again' to vtoy_picker.cfg. Booting anyway; the question will be asked again next time.");
        } else {
            Log(L"confirm_boot=0 saved (Don't ask again)");
        }
    }
    return r == 1;
}


/* ===================== v4: defaults, auto-boot, boot settings ============== */
/* v4.3.4: the "Start Windows" button is gone. "@windows" was the saved default value
 * meaning Start Windows; an old cfg that still has it is treated as "no default". */
#define DEF_WINDOWS_OLD ((CHAR8 *)"@windows")
enum { ID_STAR_BASE = 10000, ID_CANCEL = 11001, ID_BOOTSET = 11002 };
#define DEF_NONE    (-1)
#define DEF_MISSING (-3)

static UINT64  gCdStart = 0;         /* gTicks when the countdown (re)started       */
static CHAR16  gDefNote[200];        /* e.g. missing default                        */

static BOOLEAN SameValue(const CHAR8 *a, const CHAR8 *b) { return AStrICmp(a, b) == 0; }

/* The default entry for auto-boot: DEF_NONE, DEF_MISSING, or an item index */
static INTN ResolveDefault(const CHAR8 **val_out)
{
    const CHAR8 *v = gCfg.remember_last ? gCfg.last : gCfg.def;
    if (val_out) *val_out = v;
    if (!v[0]) return DEF_NONE;
    if (SameValue(v, DEF_WINDOWS_OLD)) return DEF_NONE;   /* v4.3.4: old Start Windows default */
    for (UINTN i = 0; i < gNItems; i++) if (SameValue(gItems[i].value, v)) return (INTN)i;
    return DEF_MISSING;
}

static VOID UpdateDefNote(VOID)
{
    const CHAR8 *v; INTN d = ResolveDefault(&v);
    gDefNote[0] = 0;
    if (d == DEF_MISSING) {
        CHAR16 *w = Utf8ToUtf16Display(v, AStrLen(v));
        SPrint(gDefNote, sizeof(gDefNote), L"Default %s not found - auto-boot skipped", w);
        FreePool(w);
        Log(L"default '%a' not in the list - no auto-boot", v);
    }
}

static VOID RememberBooted(const CHAR8 *v)
{
    if (SameValue(gCfg.last, v)) return;
    CHAR8 old[512]; CopyMem(old, gCfg.last, sizeof(old));
    CopyTrimmed(gCfg.last, sizeof(gCfg.last), v);
    if (EFI_ERROR(SaveConfig())) CopyMem(gCfg.last, old, sizeof(old));
}

/* Boot an item: remember it, set Ventoy's default, chain-load Ventoy. confirm=FALSE for auto-boot. */
static VOID BootItem(ITEM *it, BOOLEAN confirm)
{
    if (!gEfiH) { ErrorBox(L"VTOYEFI not found", L"Cannot find \\EFI\\BOOT\\BOOTX64.EFI on the Ventoy stick."); return; }
    if (confirm && !Confirm(it)) return;
    if (EFI_ERROR(ApplyDefault(it))) return;
    RememberBooted(it->value);
    LoadJsonInfo();
    ChainloadVentoy();
}

static VOID FireAutoBoot(VOID)
{
    const CHAR8 *v; INTN d = ResolveDefault(&v);
    gCdArmed = FALSE; gCdDone = TRUE;
    Log(L"auto-boot: countdown finished, default '%a' -> %d", v, d);
    if (d >= 0) BootItem(&gItems[d], FALSE);
    UpdateDefNote();
}

/* Star tapped: toggle this entry as the default (turns "remember last" off) */
static VOID ToggleStar(const CHAR8 *v)
{
    if (!gCfg.remember_last && gCfg.def[0] && SameValue(gCfg.def, v)) gCfg.def[0] = 0;
    else CopyTrimmed(gCfg.def, sizeof(gCfg.def), v);
    gCfg.remember_last = 0;
    if (EFI_ERROR(SaveConfig())) ErrorBox(L"Save failed", L"Could not write vtoy_picker.cfg next to the picker.");
    UpdateDefNote();
    /* v4.3.2: starring a default never starts a countdown */
}

/* Draw a 5-point star centred at cx,cy */
static VOID DrawStarShape(INTN cx, INTN cy, INTN R, UINT32 c)
{
    static const INTN cs[20] = { 1000, 0, 809, 588, 309, 951, -309, 951, -809, 588, -1000, 0, -809, -588, -309, -951, 309, -951, 809, -588 };
    INTN px[10], py[10];
    INTN r = R * 42 / 100;
    for (INTN k = 0; k < 10; k++) {
        INTN rr = (k & 1) ? r : R;
        px[k] = cx + (-cs[2 * k] * rr) / 1000;        /* rotate so a point is on top */
        py[k] = cy + (-cs[2 * k + 1] * rr) / 1000;
    }
    /* even-odd scanline fill */
    for (INTN y = cy - R; y <= cy + R; y++) {
        INTN xs[10], n = 0;
        for (INTN k = 0; k < 10; k++) {
            INTN j = (k + 1) % 10;
            INTN y0 = py[k], y1 = py[j];
            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y))
                xs[n++] = px[k] + (y - y0) * (px[j] - px[k]) / (y1 - y0);
        }
        for (INTN a = 0; a < n; a++) for (INTN b = a + 1; b < n; b++) if (xs[b] < xs[a]) { INTN t = xs[a]; xs[a] = xs[b]; xs[b] = t; }
        for (INTN a = 0; a + 1 < n; a += 2) Fill(xs[a], y, xs[a + 1] - xs[a] + 1, 1, c);
    }
}

/* Star toggle button at the right end of an entry row */
static VOID AddStar(INTN x, INTN y, INTN w, INTN h, INTN id, BOOLEAN on)
{
    if (gNBtn >= MAX_BUTTONS) return;
    AddBtn(x, y, w, h, id, L"", on ? 0xC8961E : 0x232F3B, TRUE, FALSE);
    gStarLabel[gNBtn - 1] = on ? 2 : 1;      /* 1 = outline star, 2 = filled star */
}

static VOID DrawStarBtn(BUTTON *b, UINTN i, BOOLEAN pressed)
{
    Fill(b->x, b->y, b->w, b->h, pressed ? C_PRESS : b->color);
    INTN R = (b->h < b->w ? b->h : b->w) * 36 / 100;
    INTN cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    if (gStarLabel[i] == 2) DrawStarShape(cx, cy, R, 0xFFF4C2);
    else {
        DrawStarShape(cx, cy, R, 0x9AAABB);
        DrawStarShape(cx, cy, R * 72 / 100, b->color);
    }
}

static VOID DrawAllBtnsStar(VOID)
{
    if (gFocus >= (INTN)gNBtn) gFocus = gNBtn ? gNBtn - 1 : 0;
    for (UINTN k = 0; gNBtn && k < gNBtn && !gBtn[gFocus].enabled; k++) gFocus = (gFocus + 1) % gNBtn;
    for (UINTN i = 0; i < gNBtn; i++) {
        if (gStarLabel[i]) DrawStarBtn(&gBtn[i], i, FALSE);
        else DrawBtn(&gBtn[i], FALSE, gFocusVisible && (INTN)i == gFocus);
    }
}


/* ================= v4.4.0: Firmware setup and UEFI shell =================== */
/* "Firmware setup": ask the firmware to open its setup screen on the next boot.
 * Shown only when OsIndicationsSupported has EFI_OS_INDICATIONS_BOOT_TO_FW_UI. */
static BOOLEAN gFwSetupOk = FALSE;

static VOID DetectFwSetup(VOID)
{
    UINT64 ind = 0; UINTN sz = sizeof(ind);
    EFI_STATUS st = RT->GetVariable(L"OsIndicationsSupported", &gEfiGlobalVariableGuid, NULL, &sz, &ind);
    gFwSetupOk = !EFI_ERROR(st) && sz >= sizeof(UINT64) && (ind & EFI_OS_INDICATIONS_BOOT_TO_FW_UI);
    Log(L"OsIndicationsSupported: %r size %d value 0x%lx -> firmware setup button %s", st, sz, ind,
        gFwSetupOk ? L"shown" : L"hidden");
}

static VOID FirmwareSetup(VOID)
{
    const CHAR16 *lines[2] = {
        L"The computer will restart and open the firmware (BIOS/UEFI) settings screen.",
        L"Cancel stays in the picker." };
    if (MessageBox(L"Restart into firmware setup?", lines, 2, L"Restart", C_BTN_ACT, L"Cancel", C_BTN_RED) != 1) {
        Log(L"firmware setup cancelled");
        return;
    }
    UINT64 ind = 0; UINTN sz = sizeof(ind);
    EFI_STATUS st = RT->GetVariable(L"OsIndications", &gEfiGlobalVariableGuid, NULL, &sz, &ind);
    if (st == EFI_NOT_FOUND) { ind = 0; sz = sizeof(ind); }
    else if (EFI_ERROR(st) || sz < sizeof(UINT64)) {
        CHAR16 m[160]; SPrint(m, sizeof(m), L"Could not read OsIndications (%r). Not restarting.", st);
        ErrorBox(L"Firmware setup failed", m);
        return;
    }
    ind |= EFI_OS_INDICATIONS_BOOT_TO_FW_UI;
    st = RT->SetVariable(L"OsIndications", &gEfiGlobalVariableGuid,
                         EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                         sizeof(ind), &ind);
    Log(L"SetVariable OsIndications = 0x%lx: %r", ind, st);
    if (EFI_ERROR(st)) {
        CHAR16 m[160]; SPrint(m, sizeof(m), L"Could not set OsIndications (%r). Not restarting.", st);
        ErrorBox(L"Firmware setup failed", m);
        return;
    }
    Fill(0, 0, gLW, gLH, 0); Present(); KeyLogFlush();
    RT->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, NULL);
}

/* "UEFI shell": look for a shell binary on the picker's own device first, then on
 * every other Simple File System volume, in this order of paths:
 *   \EFI\tools\Shell.efi, \EFI\tools\shellx64.efi, \shellx64.efi, \EFI\BOOT\shellx64.efi */
static const CHAR16 *kShellPaths[] = {
    L"\\EFI\\tools\\Shell.efi", L"\\EFI\\tools\\shellx64.efi", L"\\shellx64.efi", L"\\EFI\\BOOT\\shellx64.efi" };
static EFI_HANDLE gShellDev = NULL;
static CHAR16     gShellPath[64];

static BOOLEAN ShellOnVolume(EFI_HANDLE h)
{
    EFI_FILE_HANDLE r = OpenRoot(h);
    if (!r) return FALSE;
    BOOLEAN found = FALSE;
    for (UINTN i = 0; i < sizeof(kShellPaths) / sizeof(kShellPaths[0]) && !found; i++) {
        BOOLEAN dir = FALSE;
        if (FileExists(r, kShellPaths[i], &dir) && !dir) { StrCpy(gShellPath, kShellPaths[i]); found = TRUE; }
    }
    r->Close(r);
    return found;
}

static VOID FindShell(VOID)
{
    gShellDev = NULL; gShellPath[0] = 0;
    if (gSelfDev && ShellOnVolume(gSelfDev)) gShellDev = gSelfDev;
    else {
        EFI_GUID g = SIMPLE_FILE_SYSTEM_PROTOCOL;
        EFI_HANDLE *hb = NULL; UINTN n = 0;
        if (!EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &g, NULL, &n, &hb))) {
            for (UINTN i = 0; i < n && !gShellDev; i++)
                if (hb[i] != gSelfDev && ShellOnVolume(hb[i])) gShellDev = hb[i];
            FreePool(hb);
        }
    }
    if (gShellDev) Log(L"UEFI shell found: %s (device %x%s)", gShellPath, gShellDev, gShellDev == gSelfDev ? L", own device" : L"");
    else Log(L"UEFI shell not found - shell button hidden");
}

static VOID LaunchShell(VOID)
{
    if (!gShellDev) return;
    const CHAR16 *lines[3] = {
        L"The UEFI shell is a command line.",
        L"It needs a USB keyboard to type commands.",
        L"Type exit in the shell to come back to the picker." };
    if (MessageBox(L"Start the UEFI shell?", lines, 3, L"Start shell", C_BTN_ACT, L"Cancel", C_BTN_RED) != 1) {
        Log(L"UEFI shell cancelled");
        return;
    }
    EFI_DEVICE_PATH *dp = FileDevicePath(gShellDev, gShellPath);
    EFI_HANDLE ih;
    EFI_STATUS st = BS->LoadImage(FALSE, gImage, dp, NULL, 0, &ih);
    if (dp) FreePool(dp);
    Log(L"LoadImage shell %s: %r", gShellPath, st);
    if (EFI_ERROR(st)) {
        CHAR16 m[160]; SPrint(m, sizeof(m), L"LoadImage(%s) failed: %r%s", gShellPath, st,
                              st == EFI_SECURITY_VIOLATION ? L" (Secure Boot?)" : L"");
        ErrorBox(L"Cannot start the UEFI shell", m);
        FindShell();
        return;
    }
    KeyLogFlush();
    Fill(0, 0, gLW, gLH, 0); Present();
    ST->ConOut->SetAttribute(ST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
    ST->ConOut->ClearScreen(ST->ConOut);
    ST->ConOut->EnableCursor(ST->ConOut, TRUE);
    UINT32 mode = gGop->Mode->Mode;
    st = BS->StartImage(ih, NULL, NULL);
    Log(L"UEFI shell returned: %r", st);
    ST->ConOut->EnableCursor(ST->ConOut, FALSE);
    /* the shell may have changed the graphics mode or resolution */
    if (gGop->Mode->Mode != mode ||
        gGop->Mode->Info->HorizontalResolution != gPW || gGop->Mode->Info->VerticalResolution != gPH) {
        Log(L"restoring GOP mode %d after the shell", mode);
        gGop->SetMode(gGop, mode);
        gPW = gGop->Mode->Info->HorizontalResolution; gPH = gGop->Mode->Info->VerticalResolution;
        AllocBuffers();
        SetupLogical();
    }
    if (EFI_ERROR(st)) {
        CHAR16 m[120]; SPrint(m, sizeof(m), L"The UEFI shell exited with status %r", st);
        ErrorBox(L"Back from the UEFI shell", m);
    }
}

/* ================================ main list =============================== */
static BOOLEAN gFirstShow = TRUE;   /* keyboard focus starts on the starred entry (v4.3.6) */
enum { ID_PREV = 9000, ID_NEXT = 9001, ID_ASIS = 9002, ID_SETUP = 9003, ID_ROTATE = 9004,
       ID_RESTART = 9007, ID_POWEROFF = 9008,
       ID_RESCAN = 9009,            /* v4.3: "Rescan for Ventoy" */
       ID_FWSETUP = 9010, ID_SHELL = 9011 };   /* v4.4.0: Firmware setup / UEFI shell */
static BOOLEAN gNoVentoy = FALSE;

static BOOLEAN gCdCancelBtn = FALSE;   /* v4.3.5 */
static INTN gCdCancelRect[4];

/* v4.3.5: height of the CANCEL button on the yellow header line while counting */
static INTN CancelBtnH(VOID)
{
    INTN h = 20 * (INTN)gScale + 8; if (h < 48) h = 48;
    return h;
}

/* v4: number of list rows on the main screen (must match MainScreen) */
static INTN MainRows(BOOLEAN counting)
{
    UINTN s = gScale, pad = 6 * s;
    INTN bh = 16 * s + 48; if (bh < 96) bh = 96;
    INTN head = 16 * s + 32 + 4 * pad;   /* v4.3.6: title + yellow line (no "Current default" line) */
    /* v4.3.5: no separate countdown row; while counting the header grows a little for the CANCEL button */
    if (counting) {
        INTN y3 = 2 * (INTN)pad + 16 * (INTN)s, cbh = CancelBtnH();
        INTN h2 = y3 - 4 + cbh + (INTN)pad;
        if (h2 > head) head = h2;
    }
    INTN listTop = head + pad, listBot = gLH - 2 * (bh + pad) - pad;   /* v4.3.4: no Start Windows row */
    INTN rows = (listBot - listTop) / (bh + pad); if (rows < 1) rows = 1;
    return rows;
}

static INTN MainScreen(UINTN *page)
{
    UINTN s = gScale, pad = 6 * s;
    INTN bh = 16 * s + 48; if (bh < 96) bh = 96;
    INTN head = 16 * s + 32 + 4 * pad;   /* v4.3.6: title + yellow line (no "Current default" line) */
    BOOLEAN counting = gCdArmed;
    INTN y3 = 2 * (INTN)pad + 16 * (INTN)s;       /* top of the yellow (third) header line */
    INTN cbh = CancelBtnH();
    if (counting) {                                    /* v4.3.5: taller header line for CANCEL */
        INTN h2 = y3 - 4 + cbh + (INTN)pad;
        if (h2 > head) head = h2;
    }
    INTN listTop = head + pad, listBot = gLH - 2 * (bh + pad) - pad;   /* v4.3.4: no Start Windows row */
    INTN rows = (listBot - listTop) / (bh + pad); if (rows < 1) rows = 1;
    UINTN pages = gNItems ? (gNItems + rows - 1) / rows : 1;
    if (*page >= pages) *page = pages - 1;
    const CHAR8 *dv; INTN def = ResolveDefault(&dv);
    INTN starW = bh + 8;

    Fill(0, 0, gLW, gLH, C_BG);
    Fill(0, 0, gLW, head, C_HEAD);
    CHAR16 t[300];
    /* v4.3.1: version right beside the name. The page indicator keeps its place:
     * it is drawn separately, starting where "Ventoy Touch Picker   page" began,
     * or further right if the version text is long. */
    {
        const CHAR16 *ver = PICKER_VERSION;
        if (ver[0] == 'v' || ver[0] == 'V') ver++;          /* accept "4.3.1" or "v4.3.1" */
        SPrint(t, sizeof(t), L"Ventoy Touch Picker v%s", ver);
        DrawText(pad, pad, t, s, C_TEXT, gLW - 2 * pad, FALSE);
        INTN px = pad + (INTN)TextW(L"Ventoy Touch Picker   ", s);
        INTN after = pad + (INTN)TextW(t, s) + (INTN)TextW(L"  ", s);
        if (after > px) px = after;
        SPrint(t, sizeof(t), L"page %d/%d", *page + 1, pages);
        if (px < gLW - (INTN)pad) DrawText(px, pad, t, s, C_TEXT, gLW - pad - px, FALSE);
    }
    /* v4.3.6: the "Current default: ..." line (Ventoy VTOY_DEFAULT_IMAGE) is no longer shown */
    {
        /* v4: third status line shows the auto-boot default (or why there is none) */
        CHAR16 d[300]; d[0] = 0;
        if (gNoVentoy) { }   /* v4.3: show the "not found" status line instead of the default */
        else if (gDefNote[0]) SPrint(d, sizeof(d), L"%s", gDefNote);
        else if (def >= 0) {
            const CHAR16 *nm = gItems[def].label;
            if (gCfg.autoboot > 0)
                SPrint(d, sizeof(d), L"Auto-boot default: %s%s", nm, gCfg.remember_last ? L" (last choice)" : L"");
            else
                SPrint(d, sizeof(d), L"Starred default: %s%s", nm, gCfg.remember_last ? L" (last choice)" : L"");
        }
        if (counting && d[0] && !gDefNote[0] && def >= 0) {
            /* v4.3.5: the countdown and CANCEL are on the yellow header line (no separate row) */
            INTN left = gCfg.autoboot - (INTN)((gTicks - gCdStart) * TICK_MS / 1000);
            if (left < 0) left = 0;
            INTN cbw = (INTN)TextW(L"CANCEL", s) + 4 * (INTN)pad;
            if (cbw < (INTN)gLW / 5) cbw = gLW / 5;
            if (cbw > (INTN)gLW / 3) cbw = gLW / 3;
            INTN cbx = (INTN)gLW - (INTN)pad - cbw;
            INTN cby = y3 - 4;
            INTN ty = cby + (cbh - 32) / 2;
            /* revised v4.3.5: "Boot in N s" just left of CANCEL, same scale as the CANCEL label (gScale),
             * vertically centered with the button. Width reserved for the widest value this countdown shows. */
            UINTN bs = s;
            CHAR16 wide[32]; SPrint(wide, sizeof(wide), L"Boot in %d s", gCfg.autoboot > 99 ? gCfg.autoboot : 99);
            INTN slotW = (INTN)TextW(wide, bs);
            CHAR16 bt[32]; SPrint(bt, sizeof(bt), L"Boot in %d s", left);
            INTN slotR = cbx - (INTN)pad;                  /* right edge of the reserved slot */
            INTN slotL = slotR - slotW;
            INTN bty = cby + (cbh - 16 * (INTN)bs) / 2;
            INTN btw = (INTN)TextW(bt, bs);
            DrawText(slotR - btw, bty, bt, bs, 0xFFD966, btw + 2, FALSE);   /* right-aligned beside CANCEL */
            INTN avail = slotL - (INTN)pad - (INTN)pad;
            if (avail < 0) avail = 0;
            DrawText(pad, ty, d, gLineScale, 0xFFD966, avail, FALSE);
            gCdCancelBtn = TRUE;
            gCdCancelRect[0] = cbx; gCdCancelRect[1] = cby; gCdCancelRect[2] = cbw; gCdCancelRect[3] = cbh;
        } else if (d[0]) DrawText(pad, y3, d, gLineScale, gDefNote[0] ? C_PRESS : 0xFFD966, gLW - 2 * pad, FALSE);
        else DrawText(pad, y3, gStatus, gLineScale, C_TEXT_DIM, gLW - 2 * pad, FALSE);
    }

    gNBtn = 0;
    ZeroMem(gStarLabel, sizeof(gStarLabel));
    if (gCdCancelBtn) {
        AddBtn(gCdCancelRect[0], gCdCancelRect[1], gCdCancelRect[2], gCdCancelRect[3], ID_CANCEL, L"CANCEL", C_BTN_RED, TRUE, FALSE);
        gCdCancelBtn = FALSE;
    }

    for (INTN r = 0; r < rows; r++) {
        UINTN idx = *page * rows + r;
        if (idx >= gNItems) break;
        ITEM *it = &gItems[idx];
        BOOLEAN sd = def == (INTN)idx;
        INTN y = listTop + r * (bh + pad);
        AddBtn(pad, y, gLW - 2 * pad - starW - pad, bh, (INTN)idx, it->label,
               C_BTN, TRUE, !it->f6);   /* v4.3.6: no green fill for Ventoy current default */
        gBtn[gNBtn - 1].left = TRUE;               /* list entries are left-aligned */
        if (sd && gFirstShow) gFocus = gNBtn - 1;   /* v4.3.6: keyboard focus starts on the starred entry */
        if (sd) Frame(pad - 4, y - 4, gLW - 2 * pad - starW - pad + 8, bh + 8, 4, 0xF2C230);
        AddStar(gLW - pad - starW, y, starW, bh, ID_STAR_BASE + (INTN)idx, sd);
    }
    gFirstShow = FALSE;
    if (gNItems == 0) {
        DrawText(pad, listTop, gNoVentoy ? L"Ventoy stick not found." : L"No images or F6 entries found.", s, C_TEXT, gLW - 2 * pad, FALSE);
        DrawText(pad, listTop + 16 * s + pad,
                 gNoVentoy ? L"Plug in the Ventoy stick and tap \"Rescan for Ventoy\", or use Restart / Power off."
                           : L"Use Restart / Power off.",
                 s > 1 ? s - 1 : 1, C_TEXT_DIM, gLW - 2 * pad, FALSE);
        if (gNoVentoy) {
            /* v4.3: large touch button in the empty list area */
            INTN ty = listTop + 2 * (16 * s + pad) + pad;
            INTN th = 2 * bh; if (th > listBot - ty - (INTN)pad) th = listBot - ty - (INTN)pad;
            INTN tw = (gLW - 2 * (INTN)pad) * 3 / 4;
            if (th >= bh / 2)
                AddBtn((gLW - tw) / 2, ty, tw, th, ID_RESCAN, L"Rescan for Ventoy", C_BTN_ACT, TRUE, FALSE);
        }
    }

    INTN bw = (gLW - 4 * pad) / 3, y1 = gLH - 2 * (bh + pad), y2 = gLH - bh - pad;
    AddBtn(pad,              y1, bw, bh, ID_PREV,   L"< Prev",        C_BTN_ACT, *page > 0, FALSE);
    AddBtn(2 * pad + bw,     y1, bw, bh, ID_NEXT,   L"Next >",        C_BTN_ACT, *page + 1 < pages, FALSE);
    if (gNoVentoy)
        AddBtn(3 * pad + 2 * bw, y1, bw, bh, ID_RESTART, L"Restart",    C_BTN_ACT, TRUE, FALSE);
    else
        AddBtn(3 * pad + 2 * bw, y1, bw, bh, ID_ASIS,   L"Ventoy",  C_BTN_ACT, gEfiH != NULL, FALSE);
    /* v4.1: Rotate moved to Settings -> Boot & display */
    /* v3d: no Exit button - firmware starts the picker directly, so returning would dead-end.
     * Restart / Power off are always offered instead. */
    if (!gFwSetupOk && !gShellDev) {
        /* neither extra button: bottom row as before v4.4.0 */
        AddBtn(pad,              y2, 2 * bw + pad, bh, ID_SETUP,  L"Settings",      C_BTN, TRUE, FALSE);
        if (gNoVentoy)   /* Restart is already in the row above */
            AddBtn(3 * pad + 2 * bw, y2, bw, bh, ID_POWEROFF, L"Power off", C_BTN_RED, TRUE, FALSE);
        else {
            INTN hw = (bw - pad) / 2;
            AddBtn(3 * pad + 2 * bw,      y2, hw, bh, ID_RESTART,  L"Restart",   C_BTN_ACT, TRUE, FALSE);
            AddBtn(3 * pad + 2 * bw + hw + pad, y2, bw - hw - pad, bh, ID_POWEROFF, L"Power off", C_BTN_RED, TRUE, FALSE);
        }
    } else {
        /* v4.4.1: bottom row Settings | Firmware setup | UEFI shell | Restart | Power off.
         * Hidden buttons are left out and the others share the row equally. All labels of the
         * row use one scale, lowered until the longest label fits its button. */
        INTN ids[5]; const CHAR16 *labs[5]; UINT32 cols[5]; INTN n = 0;
        ids[n] = ID_SETUP;   labs[n] = L"Settings";       cols[n++] = C_BTN;
        if (gFwSetupOk) { ids[n] = ID_FWSETUP; labs[n] = L"Firmware setup"; cols[n++] = C_BTN; }
        if (gShellDev)  { ids[n] = ID_SHELL;   labs[n] = L"UEFI shell";     cols[n++] = C_BTN; }
        if (!gNoVentoy) { ids[n] = ID_RESTART; labs[n] = L"Restart";        cols[n++] = C_BTN_ACT; }
        ids[n] = ID_POWEROFF; labs[n] = L"Power off"; cols[n++] = C_BTN_RED;
        INTN avail = gLW - (n + 1) * (INTN)pad;
        INTN wdt = avail / n;
        INTN ww[5];
        UINTN sc = gScale;
        for (;;) {
            BOOLEAN equal = TRUE;
            for (INTN i = 0; i < n; i++) if (TextW(labs[i], sc) > (UINTN)(wdt - 12)) equal = FALSE;
            if (equal) { for (INTN i = 0; i < n; i++) ww[i] = wdt; break; }
            /* equal buttons too narrow: give each button the width its label needs */
            INTN need = 0, mn[5];
            for (INTN i = 0; i < n; i++) { mn[i] = (INTN)TextW(labs[i], sc) + 16; need += mn[i]; }
            if (need <= avail) {
                INTN extra = avail - need;
                for (INTN i = 0; i < n; i++) ww[i] = mn[i] + extra / n;
                break;
            }
            if (sc <= 1) { for (INTN i = 0; i < n; i++) ww[i] = wdt; break; }
            sc--;
        }
        if (sc <= 1)   /* still too narrow: shorten "Firmware setup" to "Firmware" */
            for (INTN i = 0; i < n; i++)
                if (ids[i] == ID_FWSETUP && TextW(labs[i], 1) > (UINTN)(ww[i] - 12)) labs[i] = L"Firmware";
        INTN x = pad;
        for (INTN i = 0; i < n; i++) {
            INTN w = (i == n - 1) ? gLW - (INTN)pad - x : ww[i];
            AddBtn(x, y2, w, bh, ids[i], labs[i], cols[i], TRUE, FALSE);
            gBtn[gNBtn - 1].tscale = sc;
            x += w + pad;
        }
    }

    DrawAllBtnsStar();
    /* gold frames again on top of the focus-ring erase done by DrawBtn */
    for (UINTN i = 0; i < gNBtn; i++) {
        BUTTON *b = &gBtn[i];
        BOOLEAN sd = (b->id >= ID_STAR_BASE && b->id < ID_STAR_BASE + MAX_ITEMS && def == b->id - ID_STAR_BASE);
        if (sd) Frame(b->x - 4, b->y - 4, b->w + 8, b->h + 8, 4, 0xF2C230);
    }
    for (UINTN i = 0; i < gNBtn; i++) {
        BUTTON *b = &gBtn[i];
        if (b->id >= 0 && b->id < (INTN)gNItems && def == b->id)
            Frame(b->x - 4, b->y - 4, b->w + 8, b->h + 8, 4, 0xF2C230);
    }
    DebugOverlay();
    Present();
    gCancelAnyTap = counting;
    INTN r = RunButtons(counting ? 250 : 0);
    gCancelAnyTap = FALSE;
    return r;
}

/* ===================== v4.3: Ventoy detection and init ==================== */
static BOOLEAN gNoAutoBoot = FALSE;   /* v4.3: Ventoy missing at startup -> no auto-boot this session */

/* Find Ventoy; if not found, load the extra drivers (once per session) and look again. */
static VOID LocateVentoy(VOID)
{
    if (FindVentoy()) return;
    if (gDriversTried) return;
    UINTN nd = LoadDrivers();
    Log(L"loaded %d driver(s), rescanning", nd);
    FindVentoy();
    if (nd) InitPointers();          /* a driver may have added a pointer device */
}

/* Open the found Ventoy partitions, build the status line and the item list.
 * Used at startup and after a successful "Rescan for Ventoy". */
static VOID InitVentoy(VOID)
{
    UINTN nf6 = 0;
    /* drop anything from an earlier (partial) scan */
    for (UINTN i = 0; i < gNItems; i++) {
        if (gItems[i].label) FreePool(gItems[i].label);
        if (gItems[i].value) FreePool(gItems[i].value);
    }
    gNItems = 0;
    gHidWim = gHidVhd = FALSE;
    if (gDataRoot) { gDataRoot->Close(gDataRoot); gDataRoot = NULL; }

    gNoVentoy = FALSE;
    if (!gDataH) {
        gNoVentoy = TRUE;
        Log(L"Ventoy data partition not found - showing the not-found screen");
        SPrint(gStatus, sizeof(gStatus), L"Ventoy stick not found%s%s", gDrvMsg[0] ? L"  |  " : L"", gDrvMsg);
    } else
        gDataRoot = OpenRoot(gDataH);
    if (gNoVentoy) { }
    else if (!gEfiH) SPrint(gStatus, sizeof(gStatus), L"WARNING: VTOYEFI partition (\\EFI\\BOOT\\BOOTX64.EFI) not found");
    else SPrint(gStatus, sizeof(gStatus), L"%s%s%s", gDrvMsg, gDrvMsg[0] ? L"  |  " : L"",
                gNPtr ? L"Touch ready" : L"No touchscreen found - keyboard only");

    if (!gNoVentoy && gDataRoot) {
        LoadJsonInfo();
        DetectVentoyPlugins();
        ParseGrubCfg();
        nf6 = gNItems;
        ScanImages();
        SortFiles(nf6);
    }
    Log(L"%d items (%d F6), default '%a'", gNItems, nf6, gJson.cur_default);
    if (gHidWim || gHidVhd)
        Log(L"hidden because Ventoy cannot list them without its plugin:%s%s",
            gHidWim ? L" .wim" : L"", gHidVhd ? L" .vhd/.vhdx" : L"");
    UpdateDefNote();
}

/* "Rescan for Ventoy" tapped: ask the firmware to connect every controller (so a
 * USB stick plugged in after boot gets enumerated), wait a little, look again,
 * and retry once. Returns TRUE if the Ventoy data partition is now found. */
static BOOLEAN RescanVentoy(VOID)
{
    Log(L"rescan for Ventoy requested");
    Fill(0, 0, gLW, gLH, C_BG);
    DrawText(20, 20, L"Looking for Ventoy...", gScale, C_TEXT, gLW - 40, FALSE);
    Present();

    for (UINTN attempt = 0; attempt < 2 && !gDataH; attempt++) {
        ConnectAll();
        BS->Stall(attempt ? 2000000 : 1500000);
        gDataH = gEfiH = NULL;
        if (gDataRoot) { gDataRoot->Close(gDataRoot); gDataRoot = NULL; }
        LocateVentoy();
        FindShell();   /* v4.4.0: a stick plugged in later may carry a shell */
        Log(L"rescan attempt %d: data=%x vtoyefi=%x", attempt + 1, gDataH, gEfiH);
    }
    if (gDataH) {
        InitVentoy();
        gNoAutoBoot = TRUE;          /* the user is present: just show the list */
        gCdArmed = FALSE; gCdDone = TRUE;
        gFirstShow = TRUE;
        Log(L"rescan: Ventoy found");
        return TRUE;
    }
    gNoVentoy = TRUE;
    SPrint(gStatus, sizeof(gStatus), L"Ventoy stick still not found%s%s", gDrvMsg[0] ? L"  |  " : L"", gDrvMsg);
    Log(L"rescan: Ventoy stick still not found");
    return FALSE;
}

/* =============================== entry point ============================== */
static VOID SelfDirFromLoadedImage(VOID)
{
    /* concatenate all file-path nodes of our own image path, then strip the name */
    CHAR16 p[256]; p[0] = 0;
    EFI_DEVICE_PATH *n = gLoaded ? gLoaded->FilePath : NULL;
    while (n && !IsDevicePathEnd(n)) {
        if (DevicePathType(n) == MEDIA_DEVICE_PATH && DevicePathSubType(n) == MEDIA_FILEPATH_DP) {
            FILEPATH_DEVICE_PATH *fp = (FILEPATH_DEVICE_PATH *)n;
            if (StrLen(p) + StrLen(fp->PathName) + 2 < 256) {
                if (p[0] && p[StrLen(p) - 1] != '\\' && fp->PathName[0] != '\\') StrCat(p, L"\\");
                StrCat(p, fp->PathName);
            }
        }
        n = NextDevicePathNode(n);
    }
    for (UINTN i = 0; p[i]; i++) if (p[i] == '/') p[i] = '\\';
    INTN last = -1;
    for (UINTN i = 0; p[i]; i++) if (p[i] == '\\') last = i;
    if (last <= 0) StrCpy(gSelfDir, L"");
    else { p[last] = 0; StrCpy(gSelfDir, p); }
    if (gSelfDir[0] && gSelfDir[0] != '\\') { CHAR16 t[256]; SPrint(t, sizeof(t), L"\\%s", gSelfDir); StrCpy(gSelfDir, t); }
}

/* Some loaders hand us an empty LoadedImage->FilePath (and occasionally no
 * DeviceHandle). Fall back to probing the usual places for vtoy_picker.efi. */
static VOID ProbeSelfLocation(VOID)
{
    static const CHAR16 *dirs[] = { L"\\EFI\\tools", L"\\EFI\\BOOT", L"" };
    EFI_GUID g = SIMPLE_FILE_SYSTEM_PROTOCOL;
    EFI_HANDLE *hb = NULL; UINTN n = 0;
    if (gSelfDir[0] && gSelfDev) return;
    if (EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &g, NULL, &n, &hb))) return;
    /* our own device first, then every volume */
    for (INTN pass = 0; pass < 2; pass++) {
        for (UINTN i = 0; i < n; i++) {
            if ((pass == 0) != (hb[i] == gLoaded->DeviceHandle)) continue;
            EFI_FILE_HANDLE r = OpenRoot(hb[i]); if (!r) continue;
            for (UINTN d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
                CHAR16 p[300]; SPrint(p, sizeof(p), L"%s\\vtoy_picker.efi", dirs[d]);
                if (FileExists(r, p, NULL)) {
                    gSelfDev = hb[i]; StrCpy(gSelfDir, dirs[d]);
                    r->Close(r); FreePool(hb);
                    Log(L"self location probed: dir '%s'", gSelfDir);
                    return;
                }
            }
            r->Close(r);
        }
    }
    FreePool(hb);
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *systab)
{
    InitializeLib(image, systab);
    gImage = image;
    BS->SetWatchdogTimer(0, 0, 0, NULL);
    EFI_GUID lig = LOADED_IMAGE_PROTOCOL, gg = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    BS->HandleProtocol(image, &lig, (VOID **)&gLoaded);
    gSelfDev = gLoaded ? gLoaded->DeviceHandle : NULL;
    SelfDirFromLoadedImage();
    {
        CHAR16 *fp = (gLoaded && gLoaded->FilePath) ? DevicePathToStr(gLoaded->FilePath) : NULL;
        Log(L"vtoy_picker starting, loaded=%x dev=%x image path %s, self dir %s", gLoaded, gSelfDev, fp ? fp : L"(null)", gSelfDir);
        if (fp) FreePool(fp);
    }

    if (EFI_ERROR(BS->LocateProtocol(&gg, NULL, (VOID **)&gGop))) {
        Print(L"vtoy_picker: no graphics output (GOP) available.\n");
        BS->Stall(5000000);
        return EFI_UNSUPPORTED;
    }
    gPW = gGop->Mode->Info->HorizontalResolution;
    gPH = gGop->Mode->Info->VerticalResolution;
    gNativeMode = gGop->Mode->Mode; gNativeW = gPW; gNativeH = gPH;
    ConnectAll();
    ProbeSelfLocation();
    LoadConfig();
    /* v4: saved resolution, only if the firmware still offers it */
    EnumModes();
    ApplySavedMode();
    if (!gBack || !gRot) {
        if (!AllocBuffers()) { Print(L"vtoy_picker: out of memory\n"); return EFI_OUT_OF_RESOURCES; }
    }
    SetupLogical();
    ST->ConOut->EnableCursor(ST->ConOut, FALSE);
    if (ST->ConIn) ST->ConIn->Reset(ST->ConIn, FALSE);
    KeyLogInit();   /* v4.3.1 */
    if (gConInEx) gConInEx->Reset(gConInEx, FALSE);
    Log(L"vtoy_picker version %s", PICKER_VERSION);
    InitPointers();
    Log(L"GOP %dx%d, logical %dx%d, scale %d, %d pointer(s)", gPW, gPH, gLW, gLH, gScale, gNPtr);

    /* "Loading" splash */
    Fill(0, 0, gLW, gLH, C_BG);
    DrawText(20, 20, L"Looking for Ventoy...", gScale, C_TEXT, gLW - 40, FALSE);
    Present();

    LocateVentoy();
    DetectFwSetup();   /* v4.4.0 */
    FindShell();       /* v4.4.0 */
    InitVentoy();
    /* v4.3: if Ventoy was not found at startup, never auto-boot in this session
     * (not even to Windows, and not after a later successful rescan). */
    if (gNoVentoy) { gNoAutoBoot = TRUE; Log(L"Ventoy not found at startup - auto-boot disabled for this session"); }

    if (CALIBRATE_ON_FIRST_RUN && !gCfgLoaded && gNPtr) {
        if (Calibrate()) TouchTest();
    }

    UINTN page = 0;
    /* v4.3.6: start on the page with the starred default (was Ventoy current default) */
    { INTN sd0 = ResolveDefault(NULL); if (sd0 >= 0) page = (UINTN)sd0; }
    BOOLEAN first = TRUE;
    for (;;) {
        /* v4: arm the auto-boot countdown when it is enabled and a default exists */
        if (!gCountdownUsed && !gNoAutoBoot && !gCdDone && !gCdArmed && gCfg.autoboot > 0) {
            INTN d = ResolveDefault(NULL);
            if (d >= 0) {
                gCdArmed = TRUE; gCdStart = gTicks;
                Log(L"auto-boot countdown started: %d s", gCfg.autoboot);
                if (d >= 0) { page = d; first = TRUE; }   /* show the default's page */
            }
        }
        if (!gCountdownUsed) {   /* v4.3.2: first pass done; the countdown never starts again this boot */
            gCountdownUsed = TRUE;
            if (!gCdArmed) Log(L"auto-boot countdown not started on this boot - it will not start later");
        }
        if (first) {   /* convert item index to page once layout is known */
            page = page / MainRows(gCdArmed); first = FALSE;
        }
        INTN id = MainScreen(&page);
        if (id == ID_TIMEOUT) {
            if (gCdArmed && (INTN)((gTicks - gCdStart) * TICK_MS / 1000) >= gCfg.autoboot) { FireAutoBoot(); KeyLogFlush(); }
            continue;
        }
        if (id == ID_CANCELLED || id == ID_CANCEL) {
            if (gCdArmed) { gCdArmed = FALSE; gCdDone = TRUE; Log(L"auto-boot countdown cancelled"); }
            KeyLogFlush();   /* v4.3.1 */
            continue;
        }
        if (id >= ID_STAR_BASE && id < ID_STAR_BASE + MAX_ITEMS) {
            UINTN k = id - ID_STAR_BASE;
            if (k < gNItems) ToggleStar(gItems[k].value);
            continue;
        }
        if (id == ID_PREV) { if (page) page--; }
        else if (id == ID_NEXT) page++;
        else if (id == ID_RESCAN) {
            if (gNoVentoy && RescanVentoy()) {
                page = 0; first = TRUE;
                INTN sd0 = ResolveDefault(NULL); if (sd0 >= 0) page = (UINTN)sd0;   /* v4.3.6 */
            }
        }
        else if (id == ID_SETUP) TouchTest();
        else if (id == ID_ASIS) {
            if (gEfiH) {
                gCdArmed = FALSE; gCdDone = TRUE;
                ClearVentoyAutoBoot();   /* error box on failure; still open Ventoy */
                ChainloadVentoy();
            }
        }
        else if (id == ID_RESTART) { Fill(0, 0, gLW, gLH, 0); Present(); KeyLogFlush(); RT->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, NULL); }
        else if (id == ID_FWSETUP) { if (gFwSetupOk) FirmwareSetup(); }
        else if (id == ID_SHELL) { LaunchShell(); FindShell(); }
        else if (id == ID_POWEROFF) { Fill(0, 0, gLW, gLH, 0); Present(); KeyLogFlush(); RT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL); }
        else if (id == -1) { }   /* Esc: ignored in v3d (no Exit; returning to firmware would dead-end) */
        else if (id >= 0 && id < (INTN)gNItems) {
            gCdArmed = FALSE; gCdDone = TRUE;
            BootItem(&gItems[id], TRUE);
        }
    }
    Fill(0, 0, gLW, gLH, 0); Present();
    ST->ConOut->ClearScreen(ST->ConOut);
    return EFI_SUCCESS;
}
