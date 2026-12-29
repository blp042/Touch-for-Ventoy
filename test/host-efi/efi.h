/* Host stubs so src/json.c can be unit-tested without gnu-efi. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef uint8_t   BOOLEAN;
typedef long      INTN;
typedef uint64_t  UINTN;
typedef uint8_t   UINT8;
typedef char      CHAR8;
typedef unsigned short CHAR16;
typedef UINTN     EFI_STATUS;
typedef void      VOID;
typedef void     *EFI_HANDLE;
typedef void     *EFI_FILE_HANDLE;

#define TRUE  1
#define FALSE 0
#define EFI_SUCCESS            0
#define EFI_INVALID_PARAMETER  2
#define EFI_BUFFER_TOO_SMALL   5
#define EFI_ABORTED            21
#define EFI_ERROR(s)           ((s) != EFI_SUCCESS)

void *AllocatePool(UINTN n);
void  FreePool(void *p);
void  CopyMem(void *dst, void *src, UINTN n);
void  ZeroMem(void *dst, UINTN n);
void  SetMem(void *dst, UINTN n, UINT8 v);
