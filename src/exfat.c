/*
 * exfat.c - tiny, careful in-place file rewriter for exFAT
 *
 * Why this exists: UEFI firmware has no exFAT driver, and the free efifs
 * exfat_x64.efi driver (pbatard/efifs) that we load to *read* the Ventoy
 * partition is READ-ONLY. So to update \ventoy\ventoy.json we locate the
 * file's existing data clusters ourselves and overwrite them through
 * EFI_DISK_IO_PROTOCOL.
 *
 * Safety rules:
 *   - never allocate or free clusters, never create files, never touch the
 *     FAT/bitmap/boot region;
 *   - the caller first pads/shrinks the new content to the SAME byte size as
 *     the old file (JsonFitToSize), so normally only data bytes change;
 *   - only if that is impossible and the new content still fits inside the
 *     clusters already allocated to the file, we update DataLength and
 *     ValidDataLength in its Stream Extension entry and recompute the
 *     entry-set checksum (exFAT spec 6.3.3 / 7.6);
 *   - everything written is read back and compared.
 */
#include "picker.h"

typedef struct {
    EFI_DISK_IO  *dio;
    EFI_BLOCK_IO *bio;
    UINT32 media;
    UINT32 bps, cs;               /* bytes per sector, bytes per cluster */
    UINT64 fat_off, heap_off;     /* byte offsets inside the partition   */
    UINT32 cluster_count, root_cluster;
} EXFAT;

typedef struct {                  /* a cluster chain, read into memory   */
    UINT32 *cl; UINTN ncl;
} CHAIN;

static EFI_STATUS Rd(EXFAT *v, UINT64 off, UINTN n, VOID *buf) { return v->dio->ReadDisk(v->dio, v->media, off, n, buf); }
static EFI_STATUS Wr(EXFAT *v, UINT64 off, UINTN n, VOID *buf) { return v->dio->WriteDisk(v->dio, v->media, off, n, buf); }
static UINT64 ClOff(EXFAT *v, UINT32 c) { return v->heap_off + (UINT64)(c - 2) * v->cs; }
static UINT16 Le16(const UINT8 *p) { return (UINT16)(p[0] | (p[1] << 8)); }
static UINT32 Le32(const UINT8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((UINT32)p[3] << 24); }
static UINT64 Le64(const UINT8 *p) { return Le32(p) | ((UINT64)Le32(p + 4) << 32); }
static VOID   Put64(UINT8 *p, UINT64 x) { for (int i = 0; i < 8; i++) p[i] = (UINT8)(x >> (8 * i)); }

static EFI_STATUS Mount(EFI_HANDLE part, EXFAT *v)
{
    EFI_GUID dg = DISK_IO_PROTOCOL, bg = BLOCK_IO_PROTOCOL;
    UINT8 bs[512];
    ZeroMem(v, sizeof(*v));
    if (EFI_ERROR(BS->HandleProtocol(part, &dg, (VOID **)&v->dio))) return EFI_UNSUPPORTED;
    if (EFI_ERROR(BS->HandleProtocol(part, &bg, (VOID **)&v->bio))) return EFI_UNSUPPORTED;
    v->media = v->bio->Media->MediaId;
    if (EFI_ERROR(Rd(v, 0, 512, bs))) return EFI_DEVICE_ERROR;
    if (AMemCmp(bs + 3, "EXFAT   ", 8) != 0) return EFI_UNSUPPORTED;
    UINT8 bpss = bs[108], spcs = bs[109];
    if (bpss < 9 || bpss > 12 || bpss + spcs > 25) return EFI_VOLUME_CORRUPTED;
    v->bps = 1u << bpss;
    v->cs  = v->bps << spcs;
    UINT32 fat_len = Le32(bs + 84);
    UINT16 flags = Le16(bs + 106);
    UINT8  nfats = bs[110];
    v->fat_off  = (UINT64)Le32(bs + 80) * v->bps;
    if (nfats == 2 && (flags & 1)) v->fat_off += (UINT64)fat_len * v->bps;  /* ActiveFat = 2nd */
    v->heap_off = (UINT64)Le32(bs + 88) * v->bps;
    v->cluster_count = Le32(bs + 92);
    v->root_cluster  = Le32(bs + 96);
    return EFI_SUCCESS;
}

static BOOLEAN ValidCl(EXFAT *v, UINT32 c) { return c >= 2 && c < v->cluster_count + 2; }

/* Build the chain. nofat: contiguous run of 'want' clusters.
 * Otherwise follow the FAT (want==0 means "until end of chain"). */
static EFI_STATUS GetChain(EXFAT *v, UINT32 first, BOOLEAN nofat, UINTN want, CHAIN *ch)
{
    UINTN cap = want ? want : 64;
    ch->ncl = 0;
    ch->cl = AllocatePool(cap * sizeof(UINT32));
    if (!ch->cl) return EFI_OUT_OF_RESOURCES;
    UINT32 c = first;
    while (ValidCl(v, c)) {
        if (ch->ncl == cap) {
            if (want || cap >= 65536) break;
            UINT32 *n = AllocatePool(cap * 2 * sizeof(UINT32));
            CopyMem(n, ch->cl, cap * sizeof(UINT32)); FreePool(ch->cl); ch->cl = n; cap *= 2;
        }
        ch->cl[ch->ncl++] = c;
        if (want && ch->ncl == want) break;
        if (nofat) { c++; continue; }
        UINT8 e[4];
        if (EFI_ERROR(Rd(v, v->fat_off + (UINT64)c * 4, 4, e))) return EFI_DEVICE_ERROR;
        c = Le32(e);
    }
    if (ch->ncl == 0 || (want && ch->ncl != want)) return EFI_VOLUME_CORRUPTED;
    return EFI_SUCCESS;
}

static EFI_STATUS ReadChain(EXFAT *v, CHAIN *ch, UINT8 **buf)
{
    UINT64 total = (UINT64)ch->ncl * v->cs;
    if (total > 16 * 1024 * 1024) return EFI_BAD_BUFFER_SIZE;
    *buf = AllocatePool((UINTN)total + 1);
    if (!*buf) return EFI_OUT_OF_RESOURCES;
    for (UINTN i = 0; i < ch->ncl; i++)
        if (EFI_ERROR(Rd(v, ClOff(v, ch->cl[i]), v->cs, *buf + i * v->cs))) return EFI_DEVICE_ERROR;
    return EFI_SUCCESS;
}

/* Byte offset on the partition of byte 'pos' inside a chain */
static UINT64 ChainPos(EXFAT *v, CHAIN *ch, UINTN pos) { return ClOff(v, ch->cl[pos / v->cs]) + pos % v->cs; }

typedef struct {
    UINTN  set_off;        /* offset of the 0x85 File entry inside dir buffer */
    UINT8  sec_count;
    UINT16 attr;
    UINT8  flags;          /* stream GeneralSecondaryFlags (bit1 = NoFatChain) */
    UINT32 first;
    UINT64 valid_len, data_len;
} DIRENT;

/* Find 'name' (ASCII, case-insensitive) in a directory buffer */
static BOOLEAN FindEntry(const UINT8 *d, UINTN dlen, const CHAR16 *name, DIRENT *out)
{
    UINTN nl = StrLen(name);
    for (UINTN off = 0; off + 32 <= dlen; off += 32) {
        UINT8 t = d[off];
        if (t == 0x00) break;                  /* end of directory */
        if (t != 0x85) continue;
        UINT8 sc = d[off + 1];
        if (sc < 2 || off + 32 * (UINTN)(sc + 1) > dlen) continue;
        const UINT8 *se = d + off + 32;
        if (se[0] != 0xC0) continue;
        UINT8 namelen = se[3];
        if (namelen != nl) continue;
        BOOLEAN match = TRUE;
        for (UINTN k = 0; k < nl && match; k++) {
            const UINT8 *ne = d + off + 64 + 32 * (k / 15);
            if (ne[0] != 0xC1) { match = FALSE; break; }
            CHAR16 c = Le16(ne + 2 + 2 * (k % 15));
            if (WToLower(c) != WToLower(name[k])) match = FALSE;
        }
        if (!match) continue;
        out->set_off = off; out->sec_count = sc;
        out->attr = Le16(d + off + 4);
        out->flags = se[1];
        out->valid_len = Le64(se + 8);
        out->first = Le32(se + 20);
        out->data_len = Le64(se + 24);
        return TRUE;
    }
    return FALSE;
}

static UINT16 SetChecksum(const UINT8 *e, UINTN count)
{
    UINT16 c = 0;
    for (UINTN i = 0; i < count * 32; i++) {
        if (i == 2 || i == 3) continue;
        c = (UINT16)(((c & 1) ? 0x8000 : 0) + (c >> 1) + e[i]);
    }
    return c;
}

typedef struct {
    EXFAT  v;
    CHAIN  dirch;  UINT8 *dir;   /* the parent directory (\ventoy)  */
    DIRENT ent;                  /* the file's entry                */
    CHAIN  filech;               /* the file's allocated clusters   */
} LOCATED;

static EFI_STATUS Locate(EFI_HANDLE part, const CHAR16 *dirname, const CHAR16 *name,
                         LOCATED *L, CHAR16 *err, UINTN errsz)
{
    EFI_STATUS st = Mount(part, &L->v);
    if (EFI_ERROR(st)) { SPrint(err, errsz, L"Not an exFAT partition (%r)", st); return st; }
    EXFAT *v = &L->v;
    CHAIN root; UINT8 *rbuf;
    st = GetChain(v, v->root_cluster, FALSE, 0, &root);
    if (!EFI_ERROR(st)) st = ReadChain(v, &root, &rbuf);
    if (EFI_ERROR(st)) {
        SPrint(err, errsz, L"exFAT: cannot read root dir (%r)", st); return st;
    }
    DIRENT de;
    if (!FindEntry(rbuf, root.ncl * v->cs, dirname, &de) || !(de.attr & 0x10)) {
        SPrint(err, errsz, L"exFAT: \\%s folder not found", dirname); return EFI_NOT_FOUND;
    }
    UINTN dcl = (UINTN)((de.data_len + v->cs - 1) / v->cs);
    BOOLEAN nofat = (de.flags & 2) != 0;
    st = GetChain(v, de.first, nofat, nofat ? dcl : 0, &L->dirch);
    if (!EFI_ERROR(st)) st = ReadChain(v, &L->dirch, &L->dir);
    if (EFI_ERROR(st)) {
        SPrint(err, errsz, L"exFAT: cannot read \\%s (%r)", dirname, st); return st;
    }
    FreePool(rbuf); FreePool(root.cl);
    if (!FindEntry(L->dir, L->dirch.ncl * v->cs, name, &L->ent) || (L->ent.attr & 0x10)) {
        SPrint(err, errsz, L"exFAT: \\%s\\%s not found", dirname, name); return EFI_NOT_FOUND;
    }
    if (L->ent.valid_len != L->ent.data_len || L->ent.data_len == 0 || L->ent.data_len > 1024 * 1024) {
        SPrint(err, errsz, L"exFAT: unusual size for %s - refusing", name); return EFI_UNSUPPORTED;
    }
    UINTN fcl = (UINTN)((L->ent.data_len + v->cs - 1) / v->cs);
    nofat = (L->ent.flags & 2) != 0;
    if (EFI_ERROR((st = GetChain(v, L->ent.first, nofat, nofat ? fcl : 0, &L->filech))) || L->filech.ncl < fcl) {
        SPrint(err, errsz, L"exFAT: bad cluster chain for %s", name); return EFI_VOLUME_CORRUPTED;
    }
    return EFI_SUCCESS;
}

BOOLEAN ExfatIsExfat(EFI_HANDLE part) { EXFAT v; return !EFI_ERROR(Mount(part, &v)); }

EFI_STATUS ExfatReadFile(EFI_HANDLE part, const CHAR16 *dir, const CHAR16 *name,
                         CHAR8 **data, UINTN *len, UINTN *capacity, CHAR16 *err, UINTN errsz)
{
    LOCATED L; ZeroMem(&L, sizeof(L));
    EFI_STATUS st = Locate(part, dir, name, &L, err, errsz);
    if (EFI_ERROR(st)) return st;
    UINT8 *buf;
    if (EFI_ERROR((st = ReadChain(&L.v, &L.filech, &buf)))) { SPrint(err, errsz, L"exFAT read failed (%r)", st); return st; }
    *len = (UINTN)L.ent.data_len;
    *capacity = L.filech.ncl * L.v.cs;
    buf[*len] = 0;   /* buffer is cluster-sized, so there is room */
    *data = (CHAR8 *)buf;
    return EFI_SUCCESS;
}

EFI_STATUS ExfatRewriteFile(EFI_HANDLE part, const CHAR16 *dir, const CHAR16 *name,
                            const CHAR8 *data, UINTN len, CHAR16 *err, UINTN errsz)
{
    LOCATED L; ZeroMem(&L, sizeof(L));
    EFI_STATUS st = Locate(part, dir, name, &L, err, errsz);
    if (EFI_ERROR(st)) return st;
    EXFAT *v = &L.v;
    UINTN cap = L.filech.ncl * v->cs;
    if (len > cap) {
        SPrint(err, errsz, L"New ventoy.json (%d bytes) exceeds allocated space (%d)", len, cap);
        return EFI_VOLUME_FULL;
    }
    /* 1. data: write cluster by cluster, zero-filling the rest of the last used cluster */
    UINTN ncl = (len + v->cs - 1) / v->cs; if (ncl == 0) ncl = 1;
    UINT8 *tmp = AllocateZeroPool(v->cs);
    for (UINTN i = 0; i < ncl; i++) {
        UINTN chunk = len - i * v->cs; if (chunk > v->cs) chunk = v->cs;
        ZeroMem(tmp, v->cs);
        CopyMem(tmp, (VOID *)(data + i * v->cs), chunk);
        UINTN wlen = ((chunk + v->bps - 1) / v->bps) * v->bps;   /* whole sectors */
        if (wlen == 0) wlen = v->bps;
        if (EFI_ERROR((st = Wr(v, ClOff(v, L.filech.cl[i]), wlen, tmp)))) {
            SPrint(err, errsz, L"exFAT write failed (%r)", st); return st;
        }
    }
    /* 2. metadata only if the size really changed */
    if (len != L.ent.data_len) {
        UINT8 *set = L.dir + L.ent.set_off;
        Put64(set + 32 + 8, len);     /* ValidDataLength */
        Put64(set + 32 + 24, len);    /* DataLength      */
        UINT16 ck = SetChecksum(set, L.ent.sec_count + 1u);
        set[2] = (UINT8)ck; set[3] = (UINT8)(ck >> 8);
        /* write back the File entry and the Stream entry (each may sit in a different cluster) */
        for (UINTN k = 0; k < 2; k++) {
            UINTN pos = L.ent.set_off + 32 * k;
            if (EFI_ERROR((st = Wr(v, ChainPos(v, &L.dirch, pos), 32, L.dir + pos)))) {
                SPrint(err, errsz, L"exFAT dir update failed (%r)", st); return st;
            }
        }
        Log(L"exFAT: size %ld -> %d, set checksum %04x", L.ent.data_len, len, ck);
    }
    v->bio->FlushBlocks(v->bio);
    /* 3. verify */
    for (UINTN i = 0; i < ncl; i++) {
        UINTN chunk = len - i * v->cs; if (chunk > v->cs) chunk = v->cs;
        if (EFI_ERROR(Rd(v, ClOff(v, L.filech.cl[i]), v->cs, tmp)) || AMemCmp(tmp, data + i * v->cs, chunk) != 0) {
            SPrint(err, errsz, L"exFAT verify failed after write!");
            return EFI_DEVICE_ERROR;
        }
    }
    FreePool(tmp);
    return EFI_SUCCESS;
}
