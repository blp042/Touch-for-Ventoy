#pragma once
#include <efi.h>
#include <stdarg.h>

UINTN SPrint(CHAR16 *buf, UINTN size, const CHAR16 *fmt, ...);
