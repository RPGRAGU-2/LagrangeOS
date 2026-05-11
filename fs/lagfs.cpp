// ============================================================
// Lagrange OS  -  LagFS Filesystem Driver
// Flat inode-based FS over ATA PIO
// ============================================================

#include "../include/lagfs.h"
#include "../include/ata.h"
#include "../include/kstring.h"
#include "../include/timer.h"
#include "../include/panic.h"

static bool     fs_mounted  = false;
static int      fs_drive    = 0;
static lagfs_super fs_super;
static lagfs_fd    fds[LAGFS_MAX_FDS];

// ── Sector layout helpers ────────────────────────────────────

static uint32_t inode_sector(uint32_t inum) {
    // 8 inodes per 512-byte sector (each inode = 64 bytes)
    return LAGFS_INODE_START + (inum / 8);
}
static uint32_t inode_offset_in_sector(uint32_t inum) {
    return (inum % 8) * sizeof(lagfs_inode);
}

static bool read_inode(uint32_t inum, lagfs_inode* out) {
    if (inum >= LAGFS_MAX_INODES) return false;
    uint8_t buf[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(fs_drive, inode_sector(inum), 1, buf)) return false;
    memcpy(out, buf + inode_offset_in_sector(inum), sizeof(lagfs_inode));
    return true;
}

static bool write_inode(uint32_t inum, const lagfs_inode* in) {
    if (inum >= LAGFS_MAX_INODES) return false;
    uint8_t buf[ATA_SECTOR_SIZE];
    uint32_t sec = inode_sector(inum);
    if (!ata_read_sectors(fs_drive, sec, 1, buf)) return false;
    memcpy(buf + inode_offset_in_sector(inum), in, sizeof(lagfs_inode));
    return ata_write_sectors(fs_drive, sec, 1, buf);
}

// ── Block bitmap ─────────────────────────────────────────────

static bool bitmap_get(uint32_t block) {
    uint32_t byte_off  = block / 8;
    uint32_t sector    = LAGFS_BITMAP_START + byte_off / ATA_SECTOR_SIZE;
    uint32_t sec_off   = byte_off % ATA_SECTOR_SIZE;
    uint8_t  buf[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(fs_drive, sector, 1, buf)) return true; // assume used on error
    return !!(buf[sec_off] & (1 << (block % 8)));
}

static bool bitmap_set(uint32_t block, bool used) {
    uint32_t byte_off = block / 8;
    uint32_t sector   = LAGFS_BITMAP_START + byte_off / ATA_SECTOR_SIZE;
    uint32_t sec_off  = byte_off % ATA_SECTOR_SIZE;
    uint8_t  buf[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(fs_drive, sector, 1, buf)) return false;
    if (used) buf[sec_off] |=  (1 << (block % 8));
    else      buf[sec_off] &= ~(1 << (block % 8));
    return ata_write_sectors(fs_drive, sector, 1, buf);
}

static uint32_t alloc_block() {
    // Scan bitmap for free block
    for (uint32_t i = 0; i < 131072; i++) {
        if (!bitmap_get(i)) {
            bitmap_set(i, true);
            if (fs_super.free_blocks) fs_super.free_blocks--;
            return LAGFS_DATA_START + i;
        }
    }
    return 0;
}

static void free_block(uint32_t sector) {
    if (sector < LAGFS_DATA_START) return;
    uint32_t block = sector - LAGFS_DATA_START;
    bitmap_set(block, false);
    fs_super.free_blocks++;
}

// ── Inode allocation ─────────────────────────────────────────

static uint32_t alloc_inode() {
    lagfs_inode n;
    for (uint32_t i = 1; i < LAGFS_MAX_INODES; i++) {  // 0 = root
        if (!read_inode(i, &n)) continue;
        if (n.magic != LAGFS_INODE_MAGIC || n.type == LAGFS_TYPE_FREE) {
            if (fs_super.free_inodes) fs_super.free_inodes--;
            return i;
        }
    }
    return 0;  // no free inode
}

// ── Path resolution ──────────────────────────────────────────

static uint32_t resolve_path(const char* path, uint32_t* parent_out = nullptr) {
    if (!path || !*path) return 0;
    if (strcmp(path, "/") == 0) {
        if (parent_out) *parent_out = 0;
        return fs_super.root_inode;
    }
    const char* p = (path[0] == '/') ? path + 1 : path;
    uint32_t cur = fs_super.root_inode;
    uint32_t par = 0;

    char component[LAGFS_NAME_LEN];
    while (*p) {
        int ci = 0;
        while (*p && *p != '/') {
            if (ci < LAGFS_NAME_LEN - 1) component[ci++] = *p;
            p++;
        }
        component[ci] = 0;
        if (*p == '/') p++;
        if (!component[0] || strcmp(component, ".") == 0) continue;

        // Search current directory for component
        lagfs_inode dir_inode;
        if (!read_inode(cur, &dir_inode)) return 0;
        if (dir_inode.type != LAGFS_TYPE_DIR) return 0;

        bool found = false;
        for (uint32_t i = 1; i < LAGFS_MAX_INODES; i++) {
            lagfs_inode child;
            if (!read_inode(i, &child)) continue;
            if (child.magic == LAGFS_INODE_MAGIC &&
                child.type  != LAGFS_TYPE_FREE   &&
                child.parent == cur              &&
                strcmp(child.name, component) == 0) {
                par = cur;
                cur = i;
                found = true;
                break;
            }
        }
        if (!found) return 0;
    }
    if (parent_out) *parent_out = par;
    return cur;
}

// ── Public API ───────────────────────────────────────────────

static uint32_t super_checksum(lagfs_super* s) {
    uint32_t sum = 0;
    uint8_t* b = (uint8_t*)s;
    for (int i = 0; i < (int)sizeof(lagfs_super) - 4; i++) sum += b[i];
    return sum;
}

bool lagfs_format(int drive, const char* label) {
    uint8_t zero[ATA_SECTOR_SIZE];
    memset(zero, 0, ATA_SECTOR_SIZE);

    // Write superblock
    lagfs_super sb;
    memset(&sb, 0, sizeof(sb));
    sb.magic        = LAGFS_MAGIC;
    sb.version      = LAGFS_VERSION;
    sb.total_sectors= ata_drive_sectors(drive);
    sb.data_start   = LAGFS_DATA_START;
    sb.inode_count  = LAGFS_MAX_INODES;
    sb.free_inodes  = LAGFS_MAX_INODES - 1;
    sb.free_blocks  = sb.total_sectors - LAGFS_DATA_START;
    sb.root_inode   = 0;
    if (label) strncpy(sb.label, label, 15);
    sb.checksum     = super_checksum(&sb);

    uint8_t sb_buf[ATA_SECTOR_SIZE];
    memset(sb_buf, 0, ATA_SECTOR_SIZE);
    memcpy(sb_buf, &sb, sizeof(sb));
    if (!ata_write_sectors(drive, LAGFS_SB_SECTOR, 1, sb_buf)) return false;

    // Clear inode table
    for (int i = LAGFS_INODE_START; i < LAGFS_INODE_START + LAGFS_INODE_SECTORS; i++)
        ata_write_sectors(drive, i, 1, zero);

    // Clear bitmap
    for (int i = LAGFS_BITMAP_START; i < LAGFS_BITMAP_START + LAGFS_BITMAP_SECS; i++)
        ata_write_sectors(drive, i, 1, zero);

    // Create root directory inode (inode 0)
    lagfs_inode root;
    memset(&root, 0, sizeof(root));
    root.magic    = LAGFS_INODE_MAGIC;
    root.type     = LAGFS_TYPE_DIR;
    root.size     = 0;
    root.parent   = 0;
    root.created  = timer_get_seconds();
    root.modified = root.created;
    strncpy(root.name, "/", LAGFS_NAME_LEN);
    if (!write_inode(0, &root)) return false;

    return true;
}

bool lagfs_mount(int drive) {
    if (!ata_drive_present(drive)) return false;

    uint8_t buf[ATA_SECTOR_SIZE];
    if (!ata_read_sectors(drive, LAGFS_SB_SECTOR, 1, buf)) return false;
    memcpy(&fs_super, buf, sizeof(lagfs_super));

    if (fs_super.magic != LAGFS_MAGIC) return false;
    if (fs_super.version != LAGFS_VERSION) return false;

    uint32_t cs = super_checksum(&fs_super);
    if (cs != fs_super.checksum) return false;  // corrupted

    fs_drive  = drive;
    fs_mounted = true;
    memset(fds, 0, sizeof(fds));
    return true;
}

bool lagfs_mounted() { return fs_mounted; }

void lagfs_sync() {
    if (!fs_mounted) return;
    fs_super.checksum = super_checksum(&fs_super);
    uint8_t buf[ATA_SECTOR_SIZE];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, &fs_super, sizeof(fs_super));
    ata_write_sectors(fs_drive, LAGFS_SB_SECTOR, 1, buf);
}

bool lagfs_exists(const char* path) { return resolve_path(path) != 0 || strcmp(path,"/") == 0; }

bool lagfs_create(const char* path) {
    if (!fs_mounted || !path || !*path) return false;
    if (lagfs_exists(path)) return true;  // already exists

    // Get parent path and filename
    char par_path[256]; strncpy(par_path, path, 255);
    char* slash = strrchr(par_path, '/');
    if (!slash) return false;
    const char* fname = slash + 1;
    if (!*fname) return false;
    *slash = 0;
    const char* pp = par_path[0] ? par_path : "/";

    uint32_t par_inum = resolve_path(pp);
    if (!par_inum && strcmp(pp, "/") != 0) return false;
    if (strcmp(pp, "/") == 0) par_inum = 0;

    uint32_t inum = alloc_inode();
    if (!inum) return false;

    lagfs_inode n;
    memset(&n, 0, sizeof(n));
    n.magic    = LAGFS_INODE_MAGIC;
    n.type     = LAGFS_TYPE_FILE;
    n.size     = 0;
    n.parent   = par_inum;
    n.created  = timer_get_seconds();
    n.modified = n.created;
    strncpy(n.name, fname, LAGFS_NAME_LEN - 1);

    if (!write_inode(inum, &n)) return false;
    fs_super.free_inodes--;
    lagfs_sync();
    return true;
}

bool lagfs_mkdir(const char* path) {
    if (!fs_mounted) return false;
    if (lagfs_exists(path)) return true;

    char par_path[256]; strncpy(par_path, path, 255);
    char* slash = strrchr(par_path, '/');
    if (!slash) return false;
    const char* dname = slash + 1;
    *slash = 0;
    const char* pp = par_path[0] ? par_path : "/";

    uint32_t par_inum = resolve_path(pp);
    if (!par_inum && strcmp(pp,"/") != 0) return false;
    if (strcmp(pp, "/") == 0) par_inum = 0;

    uint32_t inum = alloc_inode();
    if (!inum) return false;

    lagfs_inode n;
    memset(&n, 0, sizeof(n));
    n.magic    = LAGFS_INODE_MAGIC;
    n.type     = LAGFS_TYPE_DIR;
    n.parent   = par_inum;
    n.created  = timer_get_seconds();
    n.modified = n.created;
    strncpy(n.name, dname, LAGFS_NAME_LEN - 1);

    if (!write_inode(inum, &n)) return false;
    lagfs_sync();
    return true;
}

bool lagfs_remove(const char* path) {
    if (!fs_mounted) return false;
    uint32_t inum = resolve_path(path);
    if (!inum) return false;

    lagfs_inode n;
    if (!read_inode(inum, &n)) return false;

    // Free data blocks
    for (int i = 0; i < LAGFS_DIRECT_BLOCKS; i++)
        if (n.blocks[i]) free_block(n.blocks[i]);

    n.magic = 0; n.type = LAGFS_TYPE_FREE;
    write_inode(inum, &n);
    fs_super.free_inodes++;
    lagfs_sync();
    return true;
}

int lagfs_open(const char* path, bool write) {
    if (!fs_mounted) return -1;
    uint32_t inum = resolve_path(path);
    if (!inum && strcmp(path, "/") != 0) {
        if (write) { if (!lagfs_create(path)) return -1; inum = resolve_path(path); }
        else return -1;
    }
    // Find free FD
    for (int i = 0; i < LAGFS_MAX_FDS; i++) {
        if (!fds[i].used) {
            fds[i].used      = true;
            fds[i].inode_num = inum;
            fds[i].offset    = 0;
            fds[i].writable  = write;
            return i;
        }
    }
    return -1;
}

void lagfs_close(int fd) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS) return;
    fds[fd].used = false;
}

int lagfs_read(int fd, void* buf, uint32_t len) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS || !fds[fd].used) return -1;
    lagfs_inode n;
    if (!read_inode(fds[fd].inode_num, &n)) return -1;
    if (n.type != LAGFS_TYPE_FILE) return -1;

    uint32_t off = fds[fd].offset;
    if (off >= n.size) return 0;
    if (off + len > n.size) len = n.size - off;

    uint8_t* dst = (uint8_t*)buf;
    uint32_t remaining = len;
    uint32_t read_off  = off;

    while (remaining > 0) {
        uint32_t blk_idx  = read_off / LAGFS_BLOCK_SIZE;
        uint32_t blk_off  = read_off % LAGFS_BLOCK_SIZE;
        if (blk_idx >= LAGFS_DIRECT_BLOCKS) break;
        if (!n.blocks[blk_idx]) break;

        uint8_t sector_buf[ATA_SECTOR_SIZE];
        if (!ata_read_sectors(fs_drive, n.blocks[blk_idx], 1, sector_buf)) return -1;

        uint32_t copy = LAGFS_BLOCK_SIZE - blk_off;
        if (copy > remaining) copy = remaining;
        memcpy(dst, sector_buf + blk_off, copy);
        dst += copy; remaining -= copy; read_off += copy;
    }
    fds[fd].offset += (len - remaining);
    return (int)(len - remaining);
}

int lagfs_write(int fd, const void* buf, uint32_t len) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS || !fds[fd].used || !fds[fd].writable) return -1;
    if (len == 0) return 0;

    lagfs_inode n;
    if (!read_inode(fds[fd].inode_num, &n)) return -1;
    if (n.type != LAGFS_TYPE_FILE) return -1;
    if (n.size + len > (uint32_t)LAGFS_MAX_FILE_SIZE) len = LAGFS_MAX_FILE_SIZE - n.size;
    if (len == 0) return 0;

    const uint8_t* src = (const uint8_t*)buf;
    uint32_t written = 0;
    uint32_t off     = fds[fd].offset;

    while (written < len) {
        uint32_t blk_idx = off / LAGFS_BLOCK_SIZE;
        uint32_t blk_off = off % LAGFS_BLOCK_SIZE;
        if (blk_idx >= LAGFS_DIRECT_BLOCKS) break;

        if (!n.blocks[blk_idx]) {
            n.blocks[blk_idx] = alloc_block();
            if (!n.blocks[blk_idx]) break;
        }

        uint8_t sector_buf[ATA_SECTOR_SIZE];
        if (blk_off != 0 || (len - written) < LAGFS_BLOCK_SIZE) {
            if (!ata_read_sectors(fs_drive, n.blocks[blk_idx], 1, sector_buf)) break;
        } else {
            memset(sector_buf, 0, ATA_SECTOR_SIZE);
        }
        uint32_t copy = LAGFS_BLOCK_SIZE - blk_off;
        if (copy > len - written) copy = len - written;
        memcpy(sector_buf + blk_off, src + written, copy);
        if (!ata_write_sectors(fs_drive, n.blocks[blk_idx], 1, sector_buf)) break;
        written += copy; off += copy;
    }
    if (off > n.size) n.size = off;
    n.modified = timer_get_seconds();
    write_inode(fds[fd].inode_num, &n);
    fds[fd].offset += written;
    lagfs_sync();
    return (int)written;
}

int  lagfs_seek(int fd, uint32_t offset) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS || !fds[fd].used) return -1;
    fds[fd].offset = offset;
    return 0;
}

uint32_t lagfs_size(int fd) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS || !fds[fd].used) return 0;
    lagfs_inode n; read_inode(fds[fd].inode_num, &n);
    return n.size;
}

bool lagfs_eof(int fd) {
    if (fd < 0 || fd >= LAGFS_MAX_FDS || !fds[fd].used) return true;
    lagfs_inode n; read_inode(fds[fd].inode_num, &n);
    return fds[fd].offset >= n.size;
}

int lagfs_list(const char* path, char names[][LAGFS_NAME_LEN], int maxn) {
    if (!fs_mounted) return -1;
    uint32_t dir_inum = resolve_path(path);
    if (!dir_inum && strcmp(path,"/") != 0) return -1;
    if (strcmp(path, "/") == 0) dir_inum = 0;

    int count = 0;
    for (uint32_t i = 0; i < LAGFS_MAX_INODES && count < maxn; i++) {
        lagfs_inode n;
        if (!read_inode(i, &n)) continue;
        if (n.magic == LAGFS_INODE_MAGIC && n.type != LAGFS_TYPE_FREE && n.parent == dir_inum && i != 0) {
            strncpy(names[count], n.name, LAGFS_NAME_LEN);
            count++;
        }
    }
    return count;
}

bool lagfs_stat(const char* path, lagfs_stat_t* out) {
    if (!fs_mounted || !out) return false;
    uint32_t inum = resolve_path(path);
    bool is_root  = (strcmp(path, "/") == 0);
    if (!inum && !is_root) return false;
    if (is_root) inum = 0;

    lagfs_inode n;
    if (!read_inode(inum, &n)) return false;
    strncpy(out->name, n.name, LAGFS_NAME_LEN);
    out->type     = n.type;
    out->size     = n.size;
    out->created  = n.created;
    out->modified = n.modified;
    out->inode    = inum;
    return true;
}

uint32_t lagfs_free_blocks()  { return fs_mounted ? fs_super.free_blocks : 0; }
uint32_t lagfs_total_blocks() { return fs_mounted ? (fs_super.total_sectors - LAGFS_DATA_START) : 0; }
const char* lagfs_label()     { return fs_mounted ? fs_super.label : ""; }
