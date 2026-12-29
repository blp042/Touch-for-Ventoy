/*
 * json.c - minimal, non-destructive editor for Ventoy's ventoy.json
 *
 * We do NOT rebuild the JSON. We scan it just far enough to find the byte
 * span of the VTOY_DEFAULT_IMAGE string value and splice in the new value,
 * so every other key, section, comment-free formatting and ordering is kept
 * byte-for-byte.
 *
 * Which section? Ventoy (grub-core/ventoy/ventoy_plugin.c,
 * ventoy_parse_plugin_config) first looks for "<plugin>_<arch>" and only
 * falls back to "<plugin>". On x86_64 UEFI the suffix is "uefi", so if a
 * "control_uefi" section exists it wins over "control". We edit the section
 * Ventoy will actually use.
 */
#include "picker.h"

static BOOLEAN IsWs(CHAR8 c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static UINTN SkipWs(const CHAR8 *b, UINTN n, UINTN i) { while (i < n && IsWs(b[i])) i++; return i; }

static BOOLEAN SkipString(const CHAR8 *b, UINTN n, UINTN *pi)
{
    UINTN i = *pi;
    if (i >= n || b[i] != '"') return FALSE;
    for (i++; i < n; i++) {
        if (b[i] == '\\') { i++; continue; }
        if (b[i] == '"') { *pi = i + 1; return TRUE; }
    }
    return FALSE;
}

static BOOLEAN SkipValue(const CHAR8 *b, UINTN n, UINTN *pi, int depth)
{
    UINTN i = SkipWs(b, n, *pi);
    if (i >= n || depth > 64) return FALSE;
    if (b[i] == '"') { if (!SkipString(b, n, &i)) return FALSE; *pi = i; return TRUE; }
    if (b[i] == '{' || b[i] == '[') {
        BOOLEAN obj = (b[i] == '{');
        CHAR8 close = obj ? '}' : ']';
        i = SkipWs(b, n, i + 1);
        if (i < n && b[i] == close) { *pi = i + 1; return TRUE; }
        for (;;) {
            if (obj) {
                i = SkipWs(b, n, i);
                if (!SkipString(b, n, &i)) return FALSE;
                i = SkipWs(b, n, i);
                if (i >= n || b[i] != ':') return FALSE;
                i++;
            }
            if (!SkipValue(b, n, &i, depth + 1)) return FALSE;
            i = SkipWs(b, n, i);
            if (i >= n) return FALSE;
            if (b[i] == ',') { i++; continue; }
            if (b[i] == close) { *pi = i + 1; return TRUE; }
            return FALSE;
        }
    }
    /* number / true / false / null */
    UINTN s = i;
    while (i < n && b[i] != ',' && b[i] != '}' && b[i] != ']' && !IsWs(b[i])) i++;
    if (i == s) return FALSE;
    *pi = i;
    return TRUE;
}

/* ks points at the opening quote of a key, ke just past its closing quote */
static BOOLEAN KeyIs(const CHAR8 *b, UINTN ks, UINTN ke, const char *k)
{
    UINTN kl = AStrLen((const CHAR8 *)k);
    return (ke - ks - 2 == kl) && AMemCmp(b + ks + 1, k, kl) == 0;
}

typedef struct {
    BOOLEAN found;
    UINTN   arr_open;   /* index of '[' */
    BOOLEAN arr_empty;
    BOOLEAN has_def;
    UINTN   def_vs, def_ve; /* span of the default value string, quotes included */
    BOOLEAN has_timeout;
    UINTN   to_vs, to_ve;   /* span of the VTOY_MENU_TIMEOUT value, quotes included if a string */
    BOOLEAN has_secmenu;
    UINTN   sm_vs, sm_ve;   /* span of the VTOY_SECONDARY_BOOT_MENU value */
    BOOLEAN has_root;
    UINTN   rt_vs, rt_ve;   /* span of the VTOY_DEFAULT_SEARCH_ROOT value */
    BOOLEAN has_level;
    UINTN   lv_vs, lv_ve;   /* span of the VTOY_MAX_SEARCH_LEVEL value */
} SECTION;

typedef struct {
    BOOLEAN ok, empty;
    UINTN   top_open;   /* index of top-level '{' */
    BOOLEAN top_empty;
    SECTION sec[2];     /* 0 = "control", 1 = "control_uefi" */
} SCAN;

static VOID ScanSection(const CHAR8 *b, UINTN n, UINTN vs, SECTION *s)
{
    UINTN i = SkipWs(b, n, vs);
    s->found = TRUE;
    if (i >= n || b[i] != '[') { s->found = FALSE; return; }  /* not an array: ignore */
    s->arr_open = i;
    i = SkipWs(b, n, i + 1);
    s->arr_empty = (i < n && b[i] == ']');
    while (i < n && b[i] != ']') {
        i = SkipWs(b, n, i);
        if (b[i] == '{') {
            UINTN j = SkipWs(b, n, i + 1);
            while (j < n && b[j] != '}') {
                UINTN ks = j;
                if (!SkipString(b, n, &j)) return;
                UINTN ke = j;
                j = SkipWs(b, n, j);
                if (j >= n || b[j] != ':') return;
                UINTN v0 = SkipWs(b, n, j + 1), v1 = v0;
                if (!SkipValue(b, n, &v1, 0)) return;
                if (KeyIs(b, ks, ke, "VTOY_DEFAULT_IMAGE") && b[v0] == '"') {
                    s->has_def = TRUE; s->def_vs = v0; s->def_ve = v1;
                }
                if (KeyIs(b, ks, ke, "VTOY_MENU_TIMEOUT") && !s->has_timeout) {
                    s->has_timeout = TRUE; s->to_vs = v0; s->to_ve = v1;
                }
                if (KeyIs(b, ks, ke, "VTOY_DEFAULT_SEARCH_ROOT") && !s->has_root) {
                    s->has_root = TRUE; s->rt_vs = v0; s->rt_ve = v1;
                }
                if (KeyIs(b, ks, ke, "VTOY_MAX_SEARCH_LEVEL") && !s->has_level) {
                    s->has_level = TRUE; s->lv_vs = v0; s->lv_ve = v1;
                }
                if (KeyIs(b, ks, ke, "VTOY_SECONDARY_BOOT_MENU") && !s->has_secmenu) {
                    s->has_secmenu = TRUE; s->sm_vs = v0; s->sm_ve = v1;
                }
                j = SkipWs(b, n, v1);
                if (j < n && b[j] == ',') j = SkipWs(b, n, j + 1);
            }
            i = j + 1;
        } else {
            if (!SkipValue(b, n, &i, 0)) return;
        }
        i = SkipWs(b, n, i);
        if (i < n && b[i] == ',') i++;
        i = SkipWs(b, n, i);
    }
}

static VOID Scan(const CHAR8 *b, UINTN n, SCAN *sc)
{
    ZeroMem(sc, sizeof(*sc));
    UINTN i = 0;
    if (n >= 3 && (UINT8)b[0] == 0xEF && (UINT8)b[1] == 0xBB && (UINT8)b[2] == 0xBF) i = 3;
    i = SkipWs(b, n, i);
    if (i >= n) { sc->empty = TRUE; return; }
    /* validate the whole document first: we refuse to edit broken JSON */
    UINTN chk = i;
    if (b[i] != '{' || !SkipValue(b, n, &chk, 0)) return;
    sc->top_open = i;
    i = SkipWs(b, n, i + 1);
    sc->top_empty = (b[i] == '}');
    while (i < n && b[i] != '}') {
        UINTN ks = i;
        if (!SkipString(b, n, &i)) return;
        UINTN ke = i;
        i = SkipWs(b, n, i);
        if (b[i] != ':') return;
        UINTN vs = i + 1, ve = vs;
        if (!SkipValue(b, n, &ve, 0)) return;
        if (KeyIs(b, ks, ke, "control"))      ScanSection(b, n, vs, &sc->sec[0]);
        if (KeyIs(b, ks, ke, "control_uefi")) ScanSection(b, n, vs, &sc->sec[1]);
        i = SkipWs(b, n, ve);
        if (b[i] == ',') i = SkipWs(b, n, i + 1);
    }
    sc->ok = TRUE;
}

static VOID DecodeJsonString(const CHAR8 *b, UINTN vs, UINTN ve, CHAR8 *out, UINTN outsz)
{
    UINTN o = 0;
    for (UINTN i = vs + 1; i + 1 < ve && o + 1 < outsz; i++) {
        CHAR8 c = b[i];
        if (c == '\\' && i + 2 < ve) {
            c = b[++i];
            if (c == 'n') c = '\n'; else if (c == 't') c = '\t';
        }
        out[o++] = c;
    }
    out[o] = 0;
}

VOID JsonInspect(const CHAR8 *buf, UINTN len, JSON_INFO *info)
{
    SCAN sc;
    ZeroMem(info, sizeof(*info));
    Scan(buf, len, &sc);
    info->ok = sc.ok;
    info->empty_file = sc.empty;
    if (!sc.ok) return;
    SECTION *s = sc.sec[1].found ? &sc.sec[1] : &sc.sec[0];
    info->uses_uefi_sec = sc.sec[1].found;
    info->has_timeout = s->has_timeout;
    info->has_default = s->has_def;
    if (s->has_def) DecodeJsonString(buf, s->def_vs, s->def_ve, info->cur_default, sizeof(info->cur_default));
    info->has_search_root = s->has_root;
    if (s->has_root) {
        if (buf[s->rt_vs] == '"') DecodeJsonString(buf, s->rt_vs, s->rt_ve, info->search_root, sizeof(info->search_root));
        else info->has_search_root = FALSE;
    }
    info->has_max_level = s->has_level;
    if (s->has_level) {
        if (buf[s->lv_vs] == '"') DecodeJsonString(buf, s->lv_vs, s->lv_ve, info->max_level, sizeof(info->max_level));
        else {  /* bare number */
            UINTN k = 0;
            for (UINTN i = s->lv_vs; i < s->lv_ve && k + 1 < sizeof(info->max_level); i++) info->max_level[k++] = buf[i];
            info->max_level[k] = 0;
        }
    }
}

/* JSON-escape value into a new quoted string */
static CHAR8 *Quote(const CHAR8 *v)
{
    UINTN n = AStrLen(v);
    CHAR8 *q = AllocatePool(n * 6 + 3), *p = q;
    *p++ = '"';
    for (UINTN i = 0; i < n; i++) {
        UINT8 c = (UINT8)v[i];
        if (c == '"' || c == '\\') { *p++ = '\\'; *p++ = c; }
        else if (c < 0x20) { static const char hx[] = "0123456789abcdef";
            *p++ = '\\'; *p++ = 'u'; *p++ = '0'; *p++ = '0'; *p++ = hx[c >> 4]; *p++ = hx[c & 15]; }
        else *p++ = c;
    }
    *p++ = '"'; *p = 0;
    return q;
}

/* out = b[0..at) + ins + b[at+cut..n) */
static CHAR8 *Splice(const CHAR8 *b, UINTN n, UINTN at, UINTN cut, const CHAR8 *ins, UINTN *outlen)
{
    UINTN il = AStrLen(ins);
    UINTN ol = n - cut + il;
    CHAR8 *o = AllocatePool(ol + 1);
    CopyMem(o, (VOID *)b, at);
    CopyMem(o + at, (VOID *)ins, il);
    CopyMem(o + at + il, (VOID *)(b + at + cut), n - at - cut);
    o[ol] = 0;
    *outlen = ol;
    return o;
}

static VOID ACat(CHAR8 *d, const CHAR8 *s) { d += AStrLen(d); while ((*d++ = *s++)); }

EFI_STATUS JsonSetDefault(const CHAR8 *buf, UINTN len, const CHAR8 *value,
                          CHAR8 **out, UINTN *outlen, CHAR16 *err, UINTN errsz)
{
    SCAN sc;
    CHAR8 *q = Quote(value);
    CHAR8 *ins = AllocatePool(AStrLen(q) + 256);
    ins[0] = 0;
    Scan(buf, len, &sc);

    if (sc.empty) {                       /* empty/missing file: write a fresh one */
        ACat(ins, (CHAR8 *)"{\n    \"control\": [\n        { \"VTOY_DEFAULT_IMAGE\": ");
        ACat(ins, q);
        ACat(ins, (CHAR8 *)" },\n        { \"VTOY_MENU_TIMEOUT\": \"0\" }\n    ]\n}\n");
        *out = Splice((CHAR8 *)"", 0, 0, 0, ins, outlen);
    } else if (!sc.ok) {
        SPrint(err, errsz, L"ventoy.json is not valid JSON - not touching it.");
        FreePool(q); FreePool(ins);
        return EFI_INVALID_PARAMETER;
    } else {
        SECTION *s = sc.sec[1].found ? &sc.sec[1] : (sc.sec[0].found ? &sc.sec[0] : NULL);
        if (s && s->has_def) {
            /* the common case: replace just the value string */
            *out = Splice(buf, len, s->def_vs, s->def_ve - s->def_vs, q, outlen);
            if (!s->has_timeout) {        /* no timeout at all -> add one so it auto-boots */
                CHAR8 *tmp = *out; UINTN tl = *outlen;
                *out = Splice(tmp, tl, s->arr_open + 1, 0,
                              (CHAR8 *)"\n        { \"VTOY_MENU_TIMEOUT\": \"0\" },", outlen);
                FreePool(tmp);
            }
        } else if (s) {
            /* section exists but has no default: insert entry at start of array */
            ACat(ins, (CHAR8 *)"\n        { \"VTOY_DEFAULT_IMAGE\": ");
            ACat(ins, q);
            ACat(ins, (CHAR8 *)" }");
            if (!s->has_timeout) ACat(ins, (CHAR8 *)",\n        { \"VTOY_MENU_TIMEOUT\": \"0\" }");
            if (!s->arr_empty) ACat(ins, (CHAR8 *)",");
            *out = Splice(buf, len, s->arr_open + 1, 0, ins, outlen);
        } else {
            /* no control section at all: add one at the start of the object */
            ACat(ins, (CHAR8 *)"\n    \"control\": [\n        { \"VTOY_DEFAULT_IMAGE\": ");
            ACat(ins, q);
            ACat(ins, (CHAR8 *)" },\n        { \"VTOY_MENU_TIMEOUT\": \"0\" }\n    ]");
            if (!sc.top_empty) ACat(ins, (CHAR8 *)",");
            *out = Splice(buf, len, sc.top_open + 1, 0, ins, outlen);
        }
    }
    FreePool(q); FreePool(ins);

    /* v3b: Ventoy must boot the chosen image without a countdown. grub.cfg does
     *   if [ -n "$VTOY_MENU_TIMEOUT" ]; then set timeout=$VTOY_MENU_TIMEOUT; else unset timeout; fi
     * and for "F6>..." defaults the same with "set timeout=0" when unset. In GRUB,
     * timeout 0 boots the default entry immediately, while an unset timeout waits
     * forever, so "0" is the right value (removing the key would wait forever).
     * Force VTOY_MENU_TIMEOUT to "0" in the section Ventoy uses (control_uefi if
     * present, else control) and in "control" too. */
    {
        CHAR8 *cur = *out; UINTN curl = *outlen;
        for (int pass = 0; pass < 2; pass++) {
            SCAN s2; Scan(cur, curl, &s2);
            if (!s2.ok) break;
            SECTION *t = &s2.sec[pass];
            if (!t->found) continue;
            CHAR8 *nw; UINTN nl;
            if (t->has_timeout) {
                if (t->to_ve - t->to_vs == 3 && AMemCmp(cur + t->to_vs, "\"0\"", 3) == 0) continue;
                nw = Splice(cur, curl, t->to_vs, t->to_ve - t->to_vs, (CHAR8 *)"\"0\"", &nl);
            } else {
                nw = Splice(cur, curl, t->arr_open + 1, 0,
                            t->arr_empty ? (CHAR8 *)" { \"VTOY_MENU_TIMEOUT\": \"0\" } "
                                         : (CHAR8 *)"\n        { \"VTOY_MENU_TIMEOUT\": \"0\" },", &nl);
            }
            FreePool(cur); cur = nw; curl = nl;
        }
        /* v3b: skip Ventoy's secondary boot menu (normal/grub2/wimboot/memdisk).
         * grub.cfg: "if vt_need_secondary_menu ..." and that command reports
         * "not needed" when VTOY_SECONDARY_BOOT_MENU is exactly "0"; normal mode
         * is then used. VTOY_SECONDARY_TIMEOUT only matters while that menu is
         * shown, so it is left as it is. */
        for (int pass = 0; pass < 2; pass++) {
            SCAN s2; Scan(cur, curl, &s2);
            if (!s2.ok) break;
            SECTION *t = &s2.sec[pass];
            if (!t->found) continue;
            CHAR8 *nw; UINTN nl;
            if (t->has_secmenu) {
                if (t->sm_ve - t->sm_vs == 3 && AMemCmp(cur + t->sm_vs, "\"0\"", 3) == 0) continue;
                nw = Splice(cur, curl, t->sm_vs, t->sm_ve - t->sm_vs, (CHAR8 *)"\"0\"", &nl);
            } else {
                nw = Splice(cur, curl, t->arr_open + 1, 0,
                            t->arr_empty ? (CHAR8 *)" { \"VTOY_SECONDARY_BOOT_MENU\": \"0\" } "
                                         : (CHAR8 *)"\n        { \"VTOY_SECONDARY_BOOT_MENU\": \"0\" },", &nl);
            }
            FreePool(cur); cur = nw; curl = nl;
        }
        *out = cur; *outlen = curl;
    }

    /* sanity: re-parse what we produced */
    JSON_INFO chk;
    JsonInspect(*out, *outlen, &chk);
    if (!chk.ok || !chk.has_default || AStrICmp(chk.cur_default, value) != 0) {
        SPrint(err, errsz, L"Internal error: edited ventoy.json failed self-check.");
        FreePool(*out); *out = NULL;
        return EFI_ABORTED;
    }
    return EFI_SUCCESS;
}

static BOOLEAN KeyIsClear(const CHAR8 *b, UINTN ks, UINTN ke)
{
    return KeyIs(b, ks, ke, "VTOY_DEFAULT_IMAGE") || KeyIs(b, ks, ke, "VTOY_MENU_TIMEOUT");
}

static VOID AppendBytes(CHAR8 **buf, UINTN *len, UINTN *cap, const CHAR8 *src, UINTN n)
{
    if (*len + n + 1 > *cap) {
        UINTN ncap = (*cap ? *cap * 2 : 64);
        while (ncap < *len + n + 1) ncap *= 2;
        CHAR8 *nb = AllocatePool(ncap);
        if (*buf) { CopyMem(nb, *buf, *len); FreePool(*buf); }
        *buf = nb;
        *cap = ncap;
    }
    CopyMem(*buf + *len, (VOID *)src, n);
    *len += n;
    (*buf)[*len] = 0;
}

/* Copy one object, dropping VTOY_DEFAULT_IMAGE and VTOY_MENU_TIMEOUT.
 * Returns FALSE if the object cannot be walked. *kept is FALSE when every key was removed. */
static BOOLEAN CopyObjectWithoutClearKeys(const CHAR8 *b, UINTN n, UINTN start, UINTN *end,
                                          CHAR8 **dst, UINTN *dlen, UINTN *dcap, BOOLEAN *kept)
{
    UINTN i = start;
    if (i >= n || b[i] != '{') return FALSE;
    UINTN keys = 0, kept_keys = 0;
    CHAR8 *obj = NULL; UINTN olen = 0, ocap = 0;
    AppendBytes(&obj, &olen, &ocap, (CHAR8 *)"{", 1);
    i = SkipWs(b, n, i + 1);
    while (i < n && b[i] != '}') {
        UINTN ks = i;
        if (!SkipString(b, n, &i)) { FreePool(obj); return FALSE; }
        UINTN ke = i;
        i = SkipWs(b, n, i);
        if (i >= n || b[i] != ':') { FreePool(obj); return FALSE; }
        UINTN v1 = SkipWs(b, n, i + 1);
        if (!SkipValue(b, n, &v1, 0)) { FreePool(obj); return FALSE; }
        keys++;
        if (!KeyIsClear(b, ks, ke)) {
            if (kept_keys) AppendBytes(&obj, &olen, &ocap, (CHAR8 *)", ", 2);
            AppendBytes(&obj, &olen, &ocap, b + ks, v1 - ks);
            kept_keys++;
        }
        i = SkipWs(b, n, v1);
        if (i < n && b[i] == ',') i = SkipWs(b, n, i + 1);
    }
    if (i >= n || b[i] != '}') { FreePool(obj); return FALSE; }
    *end = i + 1;
    *kept = kept_keys > 0 || keys == 0;
    if (*kept) {
        AppendBytes(&obj, &olen, &ocap, (CHAR8 *)"}", 1);
        AppendBytes(dst, dlen, dcap, obj, olen);
    }
    FreePool(obj);
    return TRUE;
}

/* Rebuild one control array without the auto-boot keys. The '[' and ']' stay. */
static BOOLEAN RebuildControlArray(const CHAR8 *b, UINTN n, UINTN arr_open,
                                   CHAR8 **dst, UINTN *dlen, UINTN *dcap, UINTN *arr_close)
{
    UINTN i = SkipWs(b, n, arr_open + 1);
    UINTN kept = 0;
    AppendBytes(dst, dlen, dcap, (CHAR8 *)"[", 1);
    while (i < n && b[i] != ']') {
        UINTN elem_end = i;
        BOOLEAN keep = TRUE;
        CHAR8 *piece = NULL; UINTN plen = 0, pcap = 0;
        if (b[i] == '{') {
            if (!CopyObjectWithoutClearKeys(b, n, i, &elem_end, &piece, &plen, &pcap, &keep)) {
                if (piece) FreePool(piece);
                return FALSE;
            }
        } else {
            if (!SkipValue(b, n, &elem_end, 0)) return FALSE;
            AppendBytes(&piece, &plen, &pcap, b + i, elem_end - i);
        }
        if (keep) {
            if (kept) AppendBytes(dst, dlen, dcap, (CHAR8 *)", ", 2);
            if (kept == 0) AppendBytes(dst, dlen, dcap, (CHAR8 *)"\n        ", 9);
            else AppendBytes(dst, dlen, dcap, (CHAR8 *)"\n        ", 9);
            AppendBytes(dst, dlen, dcap, piece, plen);
            kept++;
        }
        if (piece) FreePool(piece);
        i = SkipWs(b, n, elem_end);
        if (i < n && b[i] == ',') i = SkipWs(b, n, i + 1);
    }
    if (i >= n || b[i] != ']') return FALSE;
    if (kept) AppendBytes(dst, dlen, dcap, (CHAR8 *)"\n    ", 5);
    AppendBytes(dst, dlen, dcap, (CHAR8 *)"]", 1);
    *arr_close = i;
    return TRUE;
}

static BOOLEAN SectionStillHasClearKeys(const CHAR8 *b, UINTN n)
{
    SCAN sc;
    Scan(b, n, &sc);
    if (!sc.ok) return TRUE;
    for (int k = 0; k < 2; k++) {
        if (sc.sec[k].found && (sc.sec[k].has_def || sc.sec[k].has_timeout)) return TRUE;
    }
    return FALSE;
}

/*
 * Remove VTOY_DEFAULT_IMAGE and VTOY_MENU_TIMEOUT from "control" and
 * "control_uefi". Ventoy on x64 UEFI reads control_uefi when that section
 * exists, otherwise control. JsonSetDefault writes the timeout into both, so
 * both are cleared. Other keys stay. An array that becomes empty stays [].
 * *changed is FALSE when there is nothing to remove.
 */
EFI_STATUS JsonClearAutoBoot(const CHAR8 *buf, UINTN len, CHAR8 **out, UINTN *outlen,
                             BOOLEAN *changed, CHAR16 *err, UINTN errsz)
{
    SCAN sc;
    *out = NULL;
    *outlen = 0;
    *changed = FALSE;
    Scan(buf, len, &sc);
    if (sc.empty) return EFI_SUCCESS;
    if (!sc.ok) {
        SPrint(err, errsz, L"ventoy.json is not valid JSON - not touching it.");
        return EFI_INVALID_PARAMETER;
    }
    if (!sc.sec[0].has_def && !sc.sec[0].has_timeout &&
        !sc.sec[1].has_def && !sc.sec[1].has_timeout)
        return EFI_SUCCESS;

    /* Rebuild from the later array first so the earlier offsets stay valid. */
    CHAR8 *cur = AllocatePool(len + 1);
    CopyMem(cur, (VOID *)buf, len);
    cur[len] = 0;
    UINTN curl = len;
    for (int k = 1; k >= 0; k--) {
        SCAN now;
        Scan(cur, curl, &now);
        if (!now.ok || !now.sec[k].found) continue;
        if (!now.sec[k].has_def && !now.sec[k].has_timeout) continue;
        CHAR8 *arr = NULL; UINTN alen = 0, acap = 0, close = 0;
        if (!RebuildControlArray(cur, curl, now.sec[k].arr_open, &arr, &alen, &acap, &close)) {
            if (arr) FreePool(arr);
            FreePool(cur);
            SPrint(err, errsz, L"ventoy.json control section could not be edited.");
            return EFI_INVALID_PARAMETER;
        }
        CHAR8 *nw; UINTN nl;
        nw = Splice(cur, curl, now.sec[k].arr_open, close - now.sec[k].arr_open + 1, arr, &nl);
        FreePool(arr);
        FreePool(cur);
        cur = nw;
        curl = nl;
    }
    if (SectionStillHasClearKeys(cur, curl)) {
        SPrint(err, errsz, L"Internal error: edited ventoy.json failed self-check.");
        FreePool(cur);
        return EFI_ABORTED;
    }
    *out = cur;
    *outlen = curl;
    *changed = TRUE;
    return EFI_SUCCESS;
}

/*
 * Make the edited JSON exactly 'target' bytes long, using only JSON
 * whitespace placed right before the final '}' (always legal JSON, and
 * Ventoy's parser skips it). Used for the in-place exFAT rewrite, where we
 * prefer not to change the file's size/allocation at all.
 */
EFI_STATUS JsonFitToSize(CHAR8 **pbuf, UINTN *plen, UINTN target)
{
    CHAR8 *b = *pbuf; UINTN n = *plen;
    if (n == target) return EFI_SUCCESS;
    UINTN last = n;
    while (last > 0 && b[last - 1] != '}') last--;
    if (last == 0) return EFI_INVALID_PARAMETER;
    UINTN brace = last - 1;                 /* index of final '}' */
    if (n < target) {
        UINTN pad = target - n;
        CHAR8 *o = AllocatePool(target + 1);
        CopyMem(o, b, brace);
        SetMem(o + brace, pad, ' ');
        CopyMem(o + brace + pad, b + brace, n - brace);
        o[target] = 0;
        FreePool(b); *pbuf = o; *plen = target;
        return EFI_SUCCESS;
    }
    /* too long: remove spaces (only spaces) directly before the final '}' */
    UINTN excess = n - target, run = 0;
    while (run < brace && b[brace - 1 - run] == ' ') run++;
    if (run < excess) return EFI_BUFFER_TOO_SMALL;
    CopyMem(b + brace - excess, b + brace, n - brace);
    *plen = target; b[target] = 0;
    return EFI_SUCCESS;
}
