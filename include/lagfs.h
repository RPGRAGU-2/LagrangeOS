#pragma once
#include "types.h"

// ============================================================
// LagFS  —  Lagrange File System
// Simple flat disk FS designed for small disks (up to 128MB)
//
// Layout (all sizes in 512-byte sectors):
//   Sector 0      : LagFS Superblock
//   Sectors 1-32  : Inode table  (32 sectors × 8 inodes = 256 inodes)
//   Sectors 33-64 : Block bitmap (32 sectors × 4096 bits = 131072 blocks)
//   Sector 65+    : Data blocks (512 bytes each)
//
// Inode (64 bytes each):
//   Magic, type, size, name[32], direct[8], timestamps
// ============================================================

#define LAGFS_MAGIC        0x4C414746u  // "LAGF"
#define LAGFS_VERSION      1
#define LAGFS_SECTOR_SIZE  512
#define LAGFS_BLOCK_SIZE   512          // 1 sector = 1 block
#define LAGFS_MAX_INODES   256
#define LAGFS_NAME_LEN     32
#define LAGFS_DIRECT_BLOCKS 8           // direct block pointers per inode
#define LAGFS_MAX_FILE_SIZE (LAGFS_DIRECT_BLOCKS * LAGFS_BLOCK_SIZE)  // 4KB

// Layout sector offsets
#define LAGFS_SB_SECTOR     0
#define LAGFS_INODE_START   1
#define LAGFS_INODE_SECTORS 32
#define LAGFS_BITMAP_START  (LAGFS_INODE_START + LAGFS_INODE_SECTORS)
#define LAGFS_BITMAP_SECS   32
#define LAGFS_DATA_START    (LAGFS_BITMAP_START + LAGFS_BITMAP_SECS)

// Inode types
#define LAGFS_TYPE_FREE  0
#define LAGFS_TYPE_FILE  1
#define LAGFS_TYPE_DIR   2

struct lagfs_super {
    uint32_t magic;
    uint32_t version;
    uint32_t total_sectors;
    uint32_t data_start;
    uint32_t inode_count;
    uint32_t free_inodes;
    uint32_t free_blocks;
    uint32_t root_inode;
    char     label[16];
    uint8_t  _pad[480 - 52];   // pad to 480 bytes
    uint32_t checksum;
} PACKED;

struct lagfs_inode {
    uint32_t magic;         // 0xCAFEF00D if valid
    uint8_t  type;          // LAGFS_TYPE_*
    uint8_t  _pad1[3];
    uint32_t size;          // bytes for file, child count for dir
    uint32_t parent;        // parent inode number
    char     name[LAGFS_NAME_LEN];
    uint32_t blocks[LAGFS_DIRECT_BLOCKS];  // sector numbers
    uint32_t created;
    uint32_t modified;
    // pad to 64 bytes total
    uint8_t  _reserved[4];
} PACKED;

#define LAGFS_INODE_MAGIC  0xCAFEF00Du

// In-memory open file descriptor
struct lagfs_fd {
    bool     used;
    uint32_t inode_num;
    uint32_t offset;     // current read/write offset
    bool     writable;
};

#define LAGFS_MAX_FDS  16

#ifdef __cplusplus
extern "C" {
#endif

// Mount / format
bool lagfs_mount(int drive);         // mount existing FS
bool lagfs_format(int drive, const char* label);  // create new FS
bool lagfs_mounted();
void lagfs_sync();                   // flush dirty superblock

// File operations
int  lagfs_open(const char* path, bool write);
void lagfs_close(int fd);
int  lagfs_read(int fd, void* buf, uint32_t len);
int  lagfs_write(int fd, const void* buf, uint32_t len);
int  lagfs_seek(int fd, uint32_t offset);
uint32_t lagfs_size(int fd);
bool lagfs_eof(int fd);

// Filesystem operations
bool lagfs_create(const char* path);
bool lagfs_mkdir(const char* path);
bool lagfs_remove(const char* path);
bool lagfs_exists(const char* path);
int  lagfs_list(const char* path, char names[][LAGFS_NAME_LEN], int maxn);

// Stat
struct lagfs_stat_t {
    char     name[LAGFS_NAME_LEN];
    uint8_t  type;
    uint32_t size;
    uint32_t created;
    uint32_t modified;
    uint32_t inode;
};
bool lagfs_stat(const char* path, lagfs_stat_t* out);

// Disk info
uint32_t lagfs_free_blocks();
uint32_t lagfs_total_blocks();
const char* lagfs_label();

#ifdef __cplusplus
}
#endif
