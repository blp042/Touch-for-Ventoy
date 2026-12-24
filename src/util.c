/*
 * util.c - string, logging and file helpers for vtoy_picker.efi
 */
#include "picker.h"

/* ------------------------------------------------------------------ */
/* Serial debug log. On QEMU/OVMF this lands in -serial output; on the */
/* Yoga Book there is normally no serial port and this is a no-op.     */
/* ------------------------------------------------------------------ */
static SERIAL_IO_INTERFACE *gSerial = NULL;
static BOOLEAN gSerialTried = FALSE;

VOID LogA(const CHAR8 *s)
{
    if (!gSerialTried) {
        gSerialTried = TRUE;
        EFI_GUID g = SERIAL_IO_PROTOCOL;
        BS->LocateProtocol(&g, NULL, (VOID **)&gSerial);
    }
    if (!gSerial) return;
    UINTN n = AStrLen(s);
    gSerial->Write(gSerial, &n, (VOID *)s);
}

VOID Log(const CHAR16 *fmt, ...)
{
    CHAR16 w[512];
    CHAR8  a[512];
    va_list args;
    va_start(args, fmt);
    VSPrint(w, sizeof(w), (CHAR16 *)fmt, args);
    va_end(args);
    UINTN i;
    for (i = 0; w[i] && i < 510; i++) a[i] = (w[i] < 128) ? (CHAR8)w[i] : '?';
    a[i] = 0;
    LogA((CHAR8 *)"[picker] ");
    LogA(a);
    LogA((CHAR8 *)"\r\n");
}

UINTN AStrLen(const CHAR8 *s) { UINTN n = 0; while (s && s[n]) n++; return n; }

INTN AMemCmp(const VOID *a, const VOID *b, UINTN n)
{
    const UINT8 *x = a, *y = b;
    for (UINTN i = 0; i < n; i++) if (x[i] != y[i]) return (INTN)x[i] - (INTN)y[i];
    return 0;
}

CHAR16 WToLower(CHAR16 c) { return (c >= 'A' && c <= 'Z') ? (CHAR16)(c + 32) : c; }

INTN WStrICmp(const CHAR16 *a, const CHAR16 *b)
{
    while (*a && WToLower(*a) == WToLower(*b)) { a++; b++; }
    return (INTN)WToLower(*a) - (INTN)WToLower(*b);
}

INTN AStrICmp(const CHAR8 *a, const CHAR8 *b)
{
    while (*a && WToLower(*a) == WToLower(*b)) { a++; b++; }
    return (INTN)WToLower(*a) - (INTN)WToLower(*b);
}

BOOLEAN WEndsWithI(const CHAR16 *s, const CHAR16 *suffix)
{
    UINTN n = StrLen(s), m = StrLen(suffix);
    if (m > n) return FALSE;
    return WStrICmp(s + n - m, suffix) == 0;
}

BOOLEAN WContainsI(const CHAR16 *s, const CHAR16 *needle)
{
    UINTN n = StrLen(s), m = StrLen(needle);
    for (UINTN i = 0; i + m <= n; i++) {
        UINTN j = 0;
        while (j < m && WToLower(s[i + j]) == WToLower(needle[j])) j++;
        if (j == m) return TRUE;
    }
    return FALSE;
}

CHAR16 *WStrDup(const CHAR16 *s)
{
    UINTN n = StrLen(s);
    CHAR16 *d = AllocatePool((n + 1) * sizeof(CHAR16));
    if (d) { CopyMem(d, (VOID *)s, n * sizeof(CHAR16)); d[n] = 0; }
    return d;
}

CHAR8 *AStrDup(const CHAR8 *s)
{
    UINTN n = AStrLen(s);
    CHAR8 *d = AllocatePool(n + 1);
    if (d) { CopyMem(d, (VOID *)s, n); d[n] = 0; }
    return d;
}

/* UCS-2/UTF-16 -> UTF-8 (surrogate pairs handled). */
CHAR8 *Utf16ToUtf8(const CHAR16 *s)
{
    UINTN n = StrLen(s);
    CHAR8 *d = AllocatePool(n * 4 + 1), *p = d;
    if (!d) return NULL;
    for (UINTN i = 0; i < n; i++) {
        UINT32 c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && s[i+1] >= 0xDC00 && s[i+1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i+1] - 0xDC00); i++;
        }
        if (c < 0x80) *p++ = (CHAR8)c;
        else if (c < 0x800) { *p++ = 0xC0 | (c >> 6); *p++ = 0x80 | (c & 0x3F); }
        else if (c < 0x10000) { *p++ = 0xE0 | (c >> 12); *p++ = 0x80 | ((c >> 6) & 0x3F); *p++ = 0x80 | (c & 0x3F); }
        else { *p++ = 0xF0 | (c >> 18); *p++ = 0x80 | ((c >> 12) & 0x3F); *p++ = 0x80 | ((c >> 6) & 0x3F); *p++ = 0x80 | (c & 0x3F); }
    }
    *p = 0;
    return d;
}

/* UTF-8 -> CHAR16 for on-screen display only; our bitmap font is ASCII,
 * so every multi-byte sequence is shown as a single '?'. */
CHAR16 *Utf8ToUtf16Display(const CHAR8 *s, UINTN n)
{
    CHAR16 *d = AllocatePool((n + 1) * sizeof(CHAR16));
    UINTN j = 0;
    if (!d) return NULL;
    for (UINTN i = 0; i < n; i++) {
        UINT8 c = (UINT8)s[i];
        if (c < 0x80) d[j++] = c;
        else if ((c & 0xC0) == 0xC0) d[j++] = '?';  /* lead byte; continuation bytes skipped */
    }
    d[j] = 0;
    return d;
}

/* ------------------------------------------------------------------ */
/* File helpers on top of EFI_SIMPLE_FILE_SYSTEM                       */
/* ------------------------------------------------------------------ */
BOOLEAN FileExists(EFI_FILE_HANDLE root, const CHAR16 *path, BOOLEAN *is_dir)
{
    EFI_FILE_HANDLE f;
    if (EFI_ERROR(root->Open(root, &f, (CHAR16 *)path, EFI_FILE_MODE_READ, 0))) return FALSE;
    if (is_dir) {
        EFI_FILE_INFO *fi = LibFileInfo(f);
        *is_dir = fi ? ((fi->Attribute & EFI_FILE_DIRECTORY) != 0) : FALSE;
        if (fi) FreePool(fi);
    }
    f->Close(f);
    return TRUE;
}

EFI_STATUS ReadWholeFile(EFI_FILE_HANDLE root, const CHAR16 *path, CHAR8 **data, UINTN *len)
{
    EFI_FILE_HANDLE f;
    EFI_STATUS st = root->Open(root, &f, (CHAR16 *)path, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(st)) return st;
    EFI_FILE_INFO *fi = LibFileInfo(f);
    if (!fi) { f->Close(f); return EFI_DEVICE_ERROR; }
    UINTN size = (UINTN)fi->FileSize;
    FreePool(fi);
    if (size > 4 * 1024 * 1024) { f->Close(f); return EFI_BAD_BUFFER_SIZE; }
    CHAR8 *buf = AllocatePool(size + 1);
    if (!buf) { f->Close(f); return EFI_OUT_OF_RESOURCES; }
    UINTN got = size;
    st = f->Read(f, &got, buf);
    f->Close(f);
    if (EFI_ERROR(st)) { FreePool(buf); return st; }
    buf[got] = 0;
    *data = buf; *len = got;
    return EFI_SUCCESS;
}

/* Create or overwrite a file and make sure its size is exactly len
 * (write from offset 0, then shrink via SetInfo so no stale tail remains). */
EFI_STATUS WriteWholeFile(EFI_FILE_HANDLE root, const CHAR16 *path, const CHAR8 *data, UINTN len)
{
    EFI_FILE_HANDLE f;
    EFI_STATUS st = root->Open(root, &f, (CHAR16 *)path,
                               EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
    if (EFI_ERROR(st)) return st;
    f->SetPosition(f, 0);
    UINTN n = len;
    st = f->Write(f, &n, (VOID *)data);
    if (!EFI_ERROR(st) && n != len) st = EFI_DEVICE_ERROR;
    if (!EFI_ERROR(st)) {
        EFI_FILE_INFO *fi = LibFileInfo(f);
        if (fi) {
            if (fi->FileSize != len) {
                fi->FileSize = len;
                EFI_GUID g = EFI_FILE_INFO_ID;
                st = f->SetInfo(f, &g, fi->Size, fi);
            }
            FreePool(fi);
        }
    }
    EFI_STATUS st2 = f->Flush(f);
    f->Close(f);
    if (!EFI_ERROR(st) && EFI_ERROR(st2)) st = st2;
    return st;
}
