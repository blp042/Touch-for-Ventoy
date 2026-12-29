/* Host tests for JsonClearAutoBoot and the JsonSetDefault round trip. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "picker.h"

static int gFails;

void *AllocatePool(UINTN n) { return malloc(n ? n : 1); }
void  FreePool(void *p) { free(p); }
void  CopyMem(void *dst, void *src, UINTN n) { memcpy(dst, src, n); }
void  ZeroMem(void *dst, UINTN n) { memset(dst, 0, n); }
void  SetMem(void *dst, UINTN n, UINT8 v) { memset(dst, v, n); }

UINTN AStrLen(const CHAR8 *s) { UINTN n = 0; while (s && s[n]) n++; return n; }
INTN AMemCmp(const VOID *a, const VOID *b, UINTN n) { return memcmp(a, b, n); }
INTN AStrICmp(const CHAR8 *a, const CHAR8 *b)
{
    while (*a && *b) {
        CHAR8 ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (CHAR8)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (CHAR8)(cb + 32);
        if (ca != cb) return (INTN)(UINT8)ca - (INTN)(UINT8)cb;
        a++; b++;
    }
    return (INTN)(UINT8)*a - (INTN)(UINT8)*b;
}

UINTN SPrint(CHAR16 *buf, UINTN size, const CHAR16 *fmt, ...)
{
    UINTN i = 0;
    UINTN max = size / sizeof(CHAR16);
    if (!max) return 0;
    while (fmt[i] && i + 1 < max) { buf[i] = fmt[i]; i++; }
    buf[i] = 0;
    return i;
}

static int Contains(const char *hay, const char *needle)
{
    return strstr(hay, needle) != NULL;
}

static void Fail(const char *name, const char *why, const char *json)
{
    fprintf(stderr, "FAIL %s: %s\n%s\n", name, why, json ? json : "");
    gFails++;
}

static void ExpectCleared(const char *name, const char *in, int expect_change)
{
    CHAR8 *out = NULL;
    UINTN outlen = 0;
    BOOLEAN changed = FALSE;
    CHAR16 err[80];
    EFI_STATUS st = JsonClearAutoBoot((const CHAR8 *)in, strlen(in), &out, &outlen, &changed, err, sizeof(err));
    if (EFI_ERROR(st)) {
        char msg[160];
        UINTN i;
        for (i = 0; err[i] && i + 1 < sizeof(msg); i++) msg[i] = (char)err[i];
        msg[i] = 0;
        Fail(name, msg[0] ? msg : "JsonClearAutoBoot returned an error", in);
        return;
    }
    if (!expect_change) {
        if (changed || out) Fail(name, "expected no change", out ? (char *)out : in);
        else printf("PASS %s\n", name);
        if (out) FreePool(out);
        return;
    }
    if (!changed || !out) { Fail(name, "expected a rewritten document", in); return; }
    JSON_INFO info;
    JsonInspect(out, outlen, &info);
    if (!info.ok) Fail(name, "result is not valid JSON", (char *)out);
    else if (info.has_default || info.has_timeout) Fail(name, "default or timeout still present", (char *)out);
    else if (Contains((char *)out, "VTOY_DEFAULT_IMAGE") || Contains((char *)out, "VTOY_MENU_TIMEOUT"))
        Fail(name, "a removed key is still in the text", (char *)out);
    else printf("PASS %s\n%s\n", name, (char *)out);

    /* picking an image afterwards must put both keys back */
    if (info.ok && !info.has_default && !info.has_timeout) {
        CHAR8 *set = NULL;
        UINTN setlen = 0;
        st = JsonSetDefault(out, outlen, (CHAR8 *)"/BootImages/next.iso", &set, &setlen, err, sizeof(err));
        if (EFI_ERROR(st)) Fail(name, "JsonSetDefault failed after clear", (char *)out);
        else {
            JsonInspect(set, setlen, &info);
            if (!info.has_default || !info.has_timeout) Fail(name, "JsonSetDefault did not restore both keys", (char *)set);
            else printf("PASS %s then JsonSetDefault\n", name);
            FreePool(set);
        }
    }
    FreePool(out);
}

int main(void)
{
    ExpectCleared("both keys in control_uefi",
        "{\n"
        "    \"control\": [\n"
        "        { \"VTOY_DEFAULT_IMAGE\": \"/old.iso\" },\n"
        "        { \"VTOY_MENU_TIMEOUT\": \"0\" }\n"
        "    ],\n"
        "    \"control_uefi\": [\n"
        "        { \"VTOY_DEFAULT_IMAGE\": \"/BootImages/win.iso\" },\n"
        "        { \"VTOY_MENU_TIMEOUT\": \"0\" },\n"
        "        { \"VTOY_DEFAULT_SEARCH_ROOT\": \"/BootImages\" }\n"
        "    ]\n"
        "}\n", 1);

    ExpectCleared("keys in control only",
        "{\n"
        "    \"control\": [\n"
        "        { \"VTOY_MENU_TIMEOUT\": \"0\" },\n"
        "        { \"VTOY_DEFAULT_IMAGE\": \"/BootImages/linux.iso\" }\n"
        "    ]\n"
        "}\n", 1);

    ExpectCleared("default is the last array element",
        "{\n"
        "    \"control\": [\n"
        "        { \"VTOY_MENU_TIMEOUT\": \"0\" },\n"
        "        { \"VTOY_DEFAULT_SEARCH_ROOT\": \"/BootImages\" },\n"
        "        { \"VTOY_DEFAULT_IMAGE\": \"/BootImages/last.iso\" }\n"
        "    ]\n"
        "}\n", 1);

    ExpectCleared("default only, without a timeout",
        "{\n"
        "    \"control\": [\n"
        "        { \"VTOY_DEFAULT_IMAGE\": \"/BootImages/only.iso\" }\n"
        "    ]\n"
        "}\n", 1);

    ExpectCleared("no control section",
        "{\n"
        "    \"theme\": { \"file\": \"/ventoy/theme.txt\" }\n"
        "}\n", 0);

    ExpectCleared("empty file", "", 0);

    if (gFails) {
        fprintf(stderr, "%d failure(s)\n", gFails);
        return 1;
    }
    printf("all json clear tests passed\n");
    return 0;
}
