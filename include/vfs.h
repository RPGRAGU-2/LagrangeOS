#pragma once
#include "types.h"

#define VFS_MAX_NAME    64
#define VFS_MAX_PATH    256
#define VFS_MAX_FILES   64
#define VFS_MAX_OPEN    16

enum vfs_type {
    VFS_FILE      = 0,
    VFS_DIRECTORY = 1,
    VFS_DEVICE    = 2,
};

#define VFS_FLAG_PERSIST  0x00  // default: write-through to disk
#define VFS_FLAG_SYSTEM   0x01  // system file: RAM only, no disk write

struct vfs_node {
    char        name[VFS_MAX_NAME];
    vfs_type    type;
    uint32_t    size;
    uint32_t    created;
    uint32_t    modified;
    uint8_t     flags;        // VFS_FLAG_*
    uint8_t     _pad[3];
    uint8_t*    data;         // in-memory content
    vfs_node*   parent;
    vfs_node*   children;
    vfs_node*   next;         // sibling
};

#ifdef __cplusplus
extern "C" {
#endif

void      vfs_init();
vfs_node* vfs_mkdir(const char* path);
vfs_node* vfs_create(const char* path, const char* content);
vfs_node* vfs_find(const char* path);
int       vfs_read(vfs_node* node, uint8_t* buf, uint32_t size, uint32_t offset);
int       vfs_write(vfs_node* node, const uint8_t* buf, uint32_t size, uint32_t offset);
void      vfs_delete(vfs_node* node);
vfs_node* vfs_list(const char* path);
void      vfs_set_cwd(const char* path);
const char* vfs_get_cwd();

#ifdef __cplusplus
}
#endif

// Reload disk contents into RAM tree (call after mounting a new disk)
#ifdef __cplusplus
extern "C" {
#endif
void vfs_reload_from_disk();
#ifdef __cplusplus
}
#endif
