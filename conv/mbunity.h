#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct { uint8_t *p; size_t n, cap; } Buf;
void b_put(Buf *b, const void *d, size_t n);
void b_u8(Buf *b, int v);
void b_u16(Buf *b, unsigned v);
void b_u32(Buf *b, uint32_t v);
void b_u64(Buf *b, uint64_t v);
void b_be32(Buf *b, uint32_t v);
void b_be64(Buf *b, uint64_t v);
void b_align(Buf *b, size_t a);
void b_str(Buf *b, const void *s, size_t n);   /* Unity string: i32 len, bytes, align 4 */
void b_free(Buf *b);

typedef struct { int64_t pid; int type_id; uint8_t *data; size_t len; } UObj;
typedef struct {
    uint8_t *head; size_t head_len;    /* metadata bytes before the object count */
    uint8_t *tail; size_t tail_len;    /* metadata bytes after the object table */
    uint8_t hdr_endian[4];
    int ntypes; int32_t *type_class;
    UObj *obj; int nobj;
    uint8_t *res; size_t reslen;
    char cab[96];
    char unity_engine[32];
    uint8_t *raw; /* owns backing memory of obj data / resource */
} Unity;

/* Loads a UnityFS bundle (LZMA/LZ4/none) holding one serialized file and one .resource. */
int unity_load(const uint8_t *bundle, size_t n, Unity *u, char *err, size_t errsz);
int unity_find_class(const Unity *u, int class_id);          /* index in obj[] of the only object, or -1 */
UObj *unity_by_pid(Unity *u, int64_t pid);
UObj *unity_add_clone(Unity *u, const UObj *src, int64_t pid); /* appends a copy (data not shared) */
/* Writes an uncompressed UnityFS bundle with a new CAB name and resource. */
uint8_t *unity_save(Unity *u, const char *cab, const uint8_t *res, size_t reslen, size_t *outlen);
void unity_free(Unity *u);
