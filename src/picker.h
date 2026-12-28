/*
 * picker.h - shared declarations for vtoy_picker.efi
 *
 * vtoy_picker.efi : touch-driven boot image picker for Ventoy (GNU-EFI, x86_64)
 */
#pragma once
#include <efi.h>
#include <efilib.h>

/* ---------- small helpers (implemented in util.c) ---------- */
VOID     LogA(const CHAR8 *s);                    /* raw ASCII to serial port (debug)   */
VOID     Log(const CHAR16 *fmt, ...);             /* printf-style debug log to serial   */
UINTN    AStrLen(const CHAR8 *s);
INTN     AMemCmp(const VOID *a, const VOID *b, UINTN n);
CHAR16   WToLower(CHAR16 c);
INTN     WStrICmp(const CHAR16 *a, const CHAR16 *b);
BOOLEAN  WEndsWithI(const CHAR16 *s, const CHAR16 *suffix);
BOOLEAN  WContainsI(const CHAR16 *s, const CHAR16 *needle);
CHAR16  *WStrDup(const CHAR16 *s);
CHAR8   *AStrDup(const CHAR8 *s);
CHAR8   *Utf16ToUtf8(const CHAR16 *s);            /* AllocatePool'd                    */
CHAR16  *Utf8ToUtf16Display(const CHAR8 *s, UINTN n); /* non-ASCII becomes '?'         */
INTN     AStrICmp(const CHAR8 *a, const CHAR8 *b);

/* ---------- file helpers (util.c) ---------- */
EFI_STATUS ReadWholeFile(EFI_FILE_HANDLE root, const CHAR16 *path, CHAR8 **data, UINTN *len);
EFI_STATUS WriteWholeFile(EFI_FILE_HANDLE root, const CHAR16 *path, const CHAR8 *data, UINTN len);
BOOLEAN    FileExists(EFI_FILE_HANDLE root, const CHAR16 *path, BOOLEAN *is_dir);

/* ---------- ventoy.json editing (json.c) ---------- */
typedef struct {
    BOOLEAN ok;            /* parsed as a JSON object                                  */
    BOOLEAN empty_file;    /* file was empty / whitespace only                         */
    BOOLEAN uses_uefi_sec; /* "control_uefi" exists -> Ventoy (x64 UEFI) uses it        */
    BOOLEAN has_default;   /* VTOY_DEFAULT_IMAGE present in the section Ventoy uses    */
    BOOLEAN has_timeout;   /* VTOY_MENU_TIMEOUT present in that section               */
    CHAR8   cur_default[512];
    /* v3c: scan limits, read like Ventoy does (control_uefi section if it exists, else control) */
    BOOLEAN has_search_root;
    CHAR8   search_root[512];   /* VTOY_DEFAULT_SEARCH_ROOT, decoded */
    BOOLEAN has_max_level;
    CHAR8   max_level[32];      /* VTOY_MAX_SEARCH_LEVEL, decoded ("3", "max", ...) */
} JSON_INFO;

VOID       JsonInspect(const CHAR8 *buf, UINTN len, JSON_INFO *info);
EFI_STATUS JsonSetDefault(const CHAR8 *buf, UINTN len, const CHAR8 *value,
                          CHAR8 **out, UINTN *outlen, CHAR16 *err, UINTN errsz);
/* Remove VTOY_DEFAULT_IMAGE and VTOY_MENU_TIMEOUT from control and control_uefi.
 * *changed is FALSE when neither key is present; *out is then NULL. */
EFI_STATUS JsonClearAutoBoot(const CHAR8 *buf, UINTN len, CHAR8 **out, UINTN *outlen,
                             BOOLEAN *changed, CHAR16 *err, UINTN errsz);
EFI_STATUS JsonFitToSize(CHAR8 **buf, UINTN *len, UINTN target);

/* ---------- raw exFAT in-place rewrite (exfat.c) ---------- */
BOOLEAN    ExfatIsExfat(EFI_HANDLE part);
EFI_STATUS ExfatReadFile(EFI_HANDLE part, const CHAR16 *dir, const CHAR16 *name,
                         CHAR8 **data, UINTN *len, UINTN *capacity, CHAR16 *err, UINTN errsz);
EFI_STATUS ExfatRewriteFile(EFI_HANDLE part, const CHAR16 *dir, const CHAR16 *name,
                            const CHAR8 *data, UINTN len, CHAR16 *err, UINTN errsz);
