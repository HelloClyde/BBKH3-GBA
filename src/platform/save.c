#include "platform/device.h"
#include "frontend.h"
#include "save.h"
#include "diagnostics.h"
#include <stdio.h>
#include <string.h>

#define SAVE_MAGIC 0x31534748u
typedef struct { uint32_t magic, version, rom_id, generation, size, crc, header_crc; } save_header;
static int valid_header(const save_header *h, uint32_t id, size_t n)
{
    return h->magic == SAVE_MAGIC && h->version == 1 && h->rom_id == id && h->size == n &&
           h->header_crc == crc32_bytes(h, offsetof(save_header, header_crc));
}
static void slot_path(const save_store *s, int slot, char *p)
{ snprintf(p, H1_ROM_PATH_MAX + 8, "%s.s%d", s->path, slot); }
/* Live battery and RTC memory must remain unchanged on a corrupt read.
 * State packets are already isolated from the running core by state.c. */
static uint8_t scratch[132*1024] __attribute__((aligned(16)));
static int read_slot(save_store *s, int slot, void *data, size_t n, save_header *h,
                     const uint8_t *expected)
{
    char path[H1_ROM_PATH_MAX + 8];
    H3File *f;
    int ok = 0, size, rc;
    size_t got;
    slot_path(s, slot, path);
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_OPEN_BEGIN slot=%d path=%s", slot, path);
    f = h3_open(path, "rb");
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_OPEN_END slot=%d handle=%p", slot, f);
    if (!f) return 0;
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_SIZE_BEGIN slot=%d", slot);
    size = h3_seek(f, 0, H3_SEEK_END);
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_SIZE_END slot=%d bytes=%d", slot, size);
    if (size != (int)(sizeof(*h) + n)) goto close_slot;
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_REWIND_BEGIN slot=%d", slot);
    rc = h3_seek(f, 0, H3_SEEK_SET);
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_REWIND_END slot=%d offset=%d", slot, rc);
    if (rc != 0) goto close_slot;
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_HEADER_BEGIN slot=%d", slot);
    got = h3_read(h, 1, sizeof(*h), f);
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_HEADER_END slot=%d received=%u", slot, got);
    if (got != sizeof(*h) || !valid_header(h, s->rom_id, n)) goto close_slot;
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_DATA_BEGIN slot=%d bytes=%u", slot, (unsigned)n);
    if (expected) {
        /* Compare directly against the source in bounded chunks. The caller
         * also checks the stored CRC against the CRC of the original bytes. */
        for (size_t pos=0;pos<n;) {
            size_t block=n-pos>65536u?65536u:n-pos;
            if (h3_file_read_exact(f,scratch,block) || memcmp(scratch,expected+pos,block))
                goto close_slot;
            pos+=block;
        }
        ok=1;
    } else {
        ok=!h3_file_read_exact(f,data,n) && crc32_bytes(data,n)==h->crc;
    }
close_slot:
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_CLOSE_BEGIN slot=%d", slot);
    h3_close(f);
    if (h1_diag_is_verbose()) h1_diag("SAVE_SLOT_CLOSE_END slot=%d valid=%d", slot, ok);
    return ok ? 1 : -1;
}
static int load_slots(save_store *s, void *data, size_t n, int packet)
{
    save_header a,b;
    int ra,rb;
    /* A snapshot is larger than scratch. Read each candidate into the
     * inactive packet and re-read slot 0 if slot 1 did not win. */
    void *target=packet?data:scratch;
    ra = read_slot(s,0,target,n,&a,NULL);
    if (ra==1 && !packet) memcpy(data,scratch,n);
    rb = read_slot(s,1,target,n,&b,NULL);
    if (rb==1 && (ra!=1 || (int32_t)(b.generation-a.generation)>0)) {
        if (!packet) memcpy(data,scratch,n);
        s->slot=1; s->generation=b.generation; s->crc=b.crc;
    } else if (ra==1) {
        if (packet && rb!=0 && read_slot(s,0,data,n,&a,NULL)!=1) return -1;
        s->slot=0; s->generation=a.generation; s->crc=a.crc;
    }
    s->loaded = s->slot >= 0;
    if (s->loaded) return 1;
    /* Do not silently overwrite two damaged/incompatible existing slots. */
    if (ra < 0 || rb < 0) return -1;
    if (h1_diag_is_verbose()) h1_diag("SAVE_INITIAL_CRC_BEGIN bytes=%u", (unsigned)n);
    s->crc = crc32_bytes(data, n);
    if (h1_diag_is_verbose()) h1_diag("SAVE_INITIAL_CRC_END crc=%08X", s->crc);
    return 0;
}
int save_load_controls(save_store *s, uint32_t *visible)
{
    /* Application-wide, independent of the selected ROM and its drive. */
    memset(s,0,sizeof *s);
    s->slot=-1;
    s->rom_id=0x31444150u; /* PAD1 */
    memcpy(s->path,GBA_ROOT "controls.cfg",sizeof(GBA_ROOT "controls.cfg"));
    return load_slots(s,visible,sizeof *visible,0);
}
static int load(save_store *s, const char *rom, void *data, size_t n, const char *suffix)
{
    uint8_t header[512];
    size_t identity_size, path_size;
    H3File *f;
    int size, rc;
    size_t got;
    memset(s, 0, sizeof(*s)); s->slot = -1;
    /* GB cartridge title/type/checksums begin at 0x134. Keep GBA's original
     * 192-byte identity to preserve existing .s0/.s1 files. */
    path_size = strlen(rom);
    identity_size = path_size && (rom[path_size - 1] == 'a' || rom[path_size - 1] == 'A') ? 192 : 512;
    if (strlen(rom) >= H1_ROM_PATH_MAX) return -1;
    snprintf(s->path, sizeof s->path, "%s%s", rom, suffix);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_OPEN_BEGIN");
    f = h3_open(rom, "rb");
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_OPEN_END handle=%p", f);
    if (!f) return -1;
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_SIZE_BEGIN");
    size = h3_seek(f, 0, H3_SEEK_END);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_SIZE_END bytes=%d", size);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_REWIND_BEGIN");
    rc = h3_seek(f, 0, H3_SEEK_SET);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_REWIND_END offset=%d", rc);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_HEADER_BEGIN");
    got = size >= (int)identity_size && rc == 0 ? h3_read(header, 1, identity_size, f) : 0;
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_HEADER_END received=%u", got);
    if (got != identity_size) {
        h3_close(f); return -1;
    }
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_CLOSE_BEGIN");
    h3_close(f);
    if (h1_diag_is_verbose()) h1_diag("SAVE_ROM_CLOSE_END");
    s->rom_id = crc32_bytes(header, identity_size) ^ (uint32_t)size;
    int packet=n>sizeof scratch;
    if (packet && strncmp(suffix,".st",3)) return -1;
    return load_slots(s,data,n,packet);
}
int save_load(save_store *s, const char *rom, void *data, size_t n)
{ return load(s, rom, data, n, ""); }
int save_load_rtc(save_store *s, const char *rom, void *data, size_t n)
{ return load(s, rom, data, n, ".rtc"); }
int save_load_aux(save_store *s, const char *rom, void *data, size_t n, const char *suffix)
{
    if (!suffix || suffix[0]!='.' || strlen(suffix)>4 || !n || n>2*1024*1024) return -1;
    return load(s,rom,data,n,suffix);
}
int save_checkpoint(save_store *s, const void *data, size_t n)
{
    save_header h, check;
    char path[H1_ROM_PATH_MAX + 8];
    H3File *f;
    uint32_t crc = crc32_bytes(data, n);
    int next = s->slot == 0 ? 1 : 0, wrote, closed, verified;
    if (crc == s->crc) return 0;
    h.magic = SAVE_MAGIC; h.version = 1; h.rom_id = s->rom_id;
    h.generation = s->generation + 1; h.size = n; h.crc = crc;
    h.header_crc = crc32_bytes(&h, offsetof(save_header, header_crc));
    slot_path(s, next, path);
    f = h3_open(path, "wb");
    if (!f) return -1;
    wrote = h3_write(&h, 1, sizeof(h), f) == sizeof(h) && !h3_file_write_exact(f,data,n);
    closed = h3_close(f) == 0;
    verified = wrote && closed && read_slot(s,next,NULL,n,&check,data) == 1 &&
               check.generation == h.generation && check.crc == crc;
    if (!verified) return -1;
    s->slot = next; s->generation = h.generation; s->crc = crc; s->loaded = 1;
    return 1;
}
