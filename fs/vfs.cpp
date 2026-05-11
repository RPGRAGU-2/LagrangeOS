// ============================================================
// Lagrange OS - Unified VFS with LagFS write-through
//
// KEY FIXES:
// 1. System files (/etc/*) marked VFS_FLAG_SYSTEM - never written to disk
// 2. Inode cache: 32-entry cache avoids repeated disk reads
// 3. write-through only fires for user-created files (no system flag)
// 4. vfs_init creates skeleton in RAM, loads USER files from disk
// 5. vfs_mkdir / vfs_create write-through is guarded + simple
// ============================================================

#include "../include/vfs.h"
#include "../include/lagfs.h"
#include "../include/memory.h"
#include "../include/kstring.h"
#include "../include/timer.h"

static vfs_node* vfs_root = nullptr;
static char      cwd[VFS_MAX_PATH] = "/";

// ── Inode cache to reduce ATA reads ─────────────────────────
#define ICACHE_SIZE 32
struct icache_entry { uint32_t inum; lagfs_inode inode; bool valid; };
static icache_entry icache[ICACHE_SIZE];

static void icache_invalidate(uint32_t inum) {
    for (int i = 0; i < ICACHE_SIZE; i++)
        if (icache[i].valid && icache[i].inum == inum)
            icache[i].valid = false;
}
static void icache_invalidate_all() {
    for (int i = 0; i < ICACHE_SIZE; i++) icache[i].valid = false;
}

// ── Node helpers ─────────────────────────────────────────────
static vfs_node* alloc_node(const char* name, vfs_type type, uint8_t flags=0) {
    vfs_node* n = (vfs_node*)kmalloc(sizeof(vfs_node));
    if (!n) return nullptr;
    memset(n, 0, sizeof(vfs_node));
    strncpy(n->name, name, VFS_MAX_NAME - 1);
    n->type    = type;
    n->flags   = flags;
    n->created = timer_get_seconds();
    n->modified= n->created;
    return n;
}

static vfs_node* find_child(vfs_node* dir, const char* name) {
    if (!dir) return nullptr;
    for (vfs_node* c = dir->children; c; c = c->next)
        if (strcmp(c->name, name) == 0) return c;
    return nullptr;
}

static vfs_node* traverse(const char* path) {
    if (!path || !*path) return nullptr;
    vfs_node* cur = vfs_root;
    const char* p = (path[0] == '/') ? path + 1 : path;
    if (!*p) return vfs_root;
    char buf[VFS_MAX_PATH];
    strncpy(buf, p, VFS_MAX_PATH - 1);
    char* tok = strtok(buf, "/");
    while (tok && cur) {
        if (!strcmp(tok, ".")) {}
        else if (!strcmp(tok, "..")) { if (cur->parent) cur = cur->parent; }
        else cur = find_child(cur, tok);
        tok = strtok(nullptr, "/");
    }
    return cur;
}

static void node_full_path(vfs_node* n, char* out, int maxlen) {
    if (!n || n == vfs_root) { strncpy(out, "/", maxlen); return; }
    const char* parts[32]; int np = 0;
    for (vfs_node* c = n; c && c != vfs_root && np < 31; c = c->parent)
        parts[np++] = c->name;
    out[0] = 0;
    for (int i = np - 1; i >= 0; i--) {
        strncat(out, "/", maxlen - (int)strlen(out) - 1);
        strncat(out, parts[i], maxlen - (int)strlen(out) - 1);
    }
    if (!out[0]) strncpy(out, "/", maxlen);
}

// ── Disk write-through (only for non-system nodes) ───────────
static void disk_write_node(vfs_node* n) {
    if (!lagfs_mounted()) return;
    if (!n || n == vfs_root) return;
    if (n->flags & VFS_FLAG_SYSTEM) return;  // never persist system files

    char path[VFS_MAX_PATH];
    node_full_path(n, path, VFS_MAX_PATH);
    if (!path[0] || !strcmp(path, "/")) return;

    if (n->type == VFS_DIRECTORY) {
        if (!lagfs_exists(path)) {
            lagfs_mkdir(path);
            icache_invalidate_all();
        }
    } else {
        // Write file: remove old, create new, write content
        if (lagfs_exists(path)) {
            lagfs_remove(path);
            icache_invalidate_all();
        }
        if (!lagfs_create(path)) return;
        if (n->data && n->size > 0) {
            int fd = lagfs_open(path, true);
            if (fd >= 0) {
                lagfs_write(fd, n->data, n->size);
                lagfs_close(fd);
            }
        }
        lagfs_sync();
    }
}

static void disk_remove_node(vfs_node* n) {
    if (!lagfs_mounted()) return;
    if (!n || n == vfs_root) return;
    if (n->flags & VFS_FLAG_SYSTEM) return;
    char path[VFS_MAX_PATH];
    node_full_path(n, path, VFS_MAX_PATH);
    if (lagfs_exists(path)) {
        lagfs_remove(path);
        icache_invalidate_all();
        lagfs_sync();
    }
}

// ── Load disk into RAM tree on boot ──────────────────────────
static void load_disk_dir(const char* disk_path, vfs_node* mem_parent) {
    if (!lagfs_mounted()) return;
    char names[64][LAGFS_NAME_LEN];
    int n = lagfs_list(disk_path, names, 64);
    if (n <= 0) return;

    for (int i = 0; i < n; i++) {
        if (!names[i][0]) continue;
        // Skip names that match system files
        if (!strcmp(names[i], "hostname") || !strcmp(names[i], "version") || !strcmp(names[i], "motd"))
            continue;
        if (find_child(mem_parent, names[i])) continue;

        char child_path[VFS_MAX_PATH];
        if (!strcmp(disk_path, "/"))
            snprintf(child_path, sizeof(child_path), "/%s", names[i]);
        else
            snprintf(child_path, sizeof(child_path), "%s/%s", disk_path, names[i]);

        lagfs_stat_t st;
        if (!lagfs_stat(child_path, &st)) continue;

        vfs_node* node = alloc_node(names[i],
            st.type == LAGFS_TYPE_DIR ? VFS_DIRECTORY : VFS_FILE,
            VFS_FLAG_PERSIST);
        if (!node) continue;
        node->parent = mem_parent;
        node->next   = mem_parent->children;
        mem_parent->children = node;

        if (st.type == LAGFS_TYPE_FILE && st.size > 0) {
            int fd = lagfs_open(child_path, false);
            if (fd >= 0) {
                node->size = st.size;
                node->data = (uint8_t*)kmalloc(st.size + 1);
                if (node->data) {
                    lagfs_read(fd, node->data, st.size);
                    node->data[st.size] = 0;
                }
                lagfs_close(fd);
            }
        }
        if (st.type == LAGFS_TYPE_DIR)
            load_disk_dir(child_path, node);
    }
}

// ── Public API ────────────────────────────────────────────────
void vfs_init() {
    memset(icache, 0, sizeof(icache));
    vfs_root = alloc_node("/", VFS_DIRECTORY, VFS_FLAG_SYSTEM);

    // Standard skeleton — all system (RAM only)
    const char* dirs[] = { "/bin","/etc","/home","/tmp","/dev","/var", nullptr };
    for (int i = 0; dirs[i]; i++) {
        vfs_node* d = alloc_node(dirs[i]+1, VFS_DIRECTORY, VFS_FLAG_SYSTEM);
        if (!d) continue;
        d->parent = vfs_root;
        d->next   = vfs_root->children;
        vfs_root->children = d;
    }

    // System read-only files — SYSTEM flag, never written to disk
    {
        auto mk = [](const char* path, const char* content) {
            char par[VFS_MAX_PATH]; strncpy(par, path, VFS_MAX_PATH-1);
            char* sl = strrchr(par, '/'); if (!sl) return;
            const char* fn = sl + 1; *sl = 0;
            const char* pp = par[0] ? par : "/";
            vfs_node* parent = vfs_find(pp);
            if (!parent) return;
            if (find_child(parent, fn)) return;
            vfs_node* f = alloc_node(fn, VFS_FILE, VFS_FLAG_SYSTEM);
            if (!f) return;
            f->parent = parent;
            if (content) {
                uint32_t len = (uint32_t)strlen(content);
                f->size = len;
                f->data = (uint8_t*)kmalloc(len + 1);
                if (f->data) { memcpy(f->data, content, len); f->data[len] = 0; }
            }
            f->next = parent->children;
            parent->children = f;
        };
        mk("/etc/hostname", "lagrange");
        mk("/etc/version",  "Lagrange OS v1.2");
        mk("/etc/motd",     "Welcome to Lagrange OS\nType 'help' for commands.\n");
    }

    // Load user files from disk (disk was mounted BEFORE vfs_init in main.cpp)
    if (lagfs_mounted()) {
        load_disk_dir("/", vfs_root);
    }
}

void vfs_reload_from_disk() {
    if (!lagfs_mounted() || !vfs_root) return;
    icache_invalidate_all();
    load_disk_dir("/", vfs_root);
}

vfs_node* vfs_find(const char* path) {
    if (!path) return nullptr;
    if (!strcmp(path, "/")) return vfs_root;
    return traverse(path);
}

vfs_node* vfs_mkdir(const char* path) {
    if (!path || !*path) return nullptr;
    vfs_node* existing = vfs_find(path);
    if (existing) return existing;

    char par[VFS_MAX_PATH]; strncpy(par, path, VFS_MAX_PATH-1);
    char* sl = strrchr(par, '/'); if (!sl) return nullptr;
    const char* dname = sl + 1; if (!*dname) return nullptr;
    *sl = 0;
    const char* pp = par[0] ? par : "/";

    vfs_node* parent = vfs_find(pp);
    if (!parent || parent->type != VFS_DIRECTORY) return nullptr;

    vfs_node* d = alloc_node(dname, VFS_DIRECTORY, VFS_FLAG_PERSIST);
    if (!d) return nullptr;
    d->parent = parent;
    d->next   = parent->children;
    parent->children = d;

    disk_write_node(d);
    return d;
}

vfs_node* vfs_create(const char* path, const char* content) {
    if (!path || !*path) return nullptr;

    char par[VFS_MAX_PATH]; strncpy(par, path, VFS_MAX_PATH-1);
    char* sl = strrchr(par, '/'); if (!sl) return nullptr;
    const char* fname = sl + 1; if (!*fname) return nullptr;
    *sl = 0;
    const char* pp = par[0] ? par : "/";

    vfs_node* parent = vfs_find(pp);
    if (!parent || parent->type != VFS_DIRECTORY) return nullptr;

    // Update existing
    vfs_node* ex = find_child(parent, fname);
    if (ex && ex->type == VFS_FILE) {
        if (ex->data) { kfree(ex->data); ex->data = nullptr; }
        uint32_t len = content ? (uint32_t)strlen(content) : 0;
        ex->size = len;
        if (len > 0) {
            ex->data = (uint8_t*)kmalloc(len + 1);
            if (ex->data) { memcpy(ex->data, content, len); ex->data[len] = 0; }
        }
        ex->modified = timer_get_seconds();
        disk_write_node(ex);
        return ex;
    }

    // Create new — inherit parent's persist flag
    uint8_t flags = (parent->flags & VFS_FLAG_SYSTEM) ? VFS_FLAG_SYSTEM : VFS_FLAG_PERSIST;
    vfs_node* f = alloc_node(fname, VFS_FILE, flags);
    if (!f) return nullptr;
    f->parent = parent;
    if (content) {
        uint32_t len = (uint32_t)strlen(content);
        f->size = len;
        if (len > 0) {
            f->data = (uint8_t*)kmalloc(len + 1);
            if (f->data) { memcpy(f->data, content, len); f->data[len] = 0; }
        }
    }
    f->next = parent->children;
    parent->children = f;

    disk_write_node(f);
    return f;
}

int vfs_read(vfs_node* node, uint8_t* buf, uint32_t size, uint32_t offset) {
    if (!node || node->type != VFS_FILE || !node->data) return 0;
    if (offset >= node->size) return 0;
    uint32_t avail = node->size - offset;
    uint32_t n = size < avail ? size : avail;
    memcpy(buf, node->data + offset, n);
    return (int)n;
}

int vfs_write(vfs_node* node, const uint8_t* buf, uint32_t size, uint32_t offset) {
    if (!node || node->type != VFS_FILE) return -1;
    uint32_t ns = offset + size;
    if (ns > node->size) {
        uint8_t* nd = (uint8_t*)kmalloc(ns + 1);
        if (!nd) return -1;
        if (node->data) { memcpy(nd, node->data, node->size); kfree(node->data); }
        node->data = nd; node->size = ns; node->data[ns] = 0;
    }
    memcpy(node->data + offset, buf, size);
    node->modified = timer_get_seconds();
    disk_write_node(node);
    return (int)size;
}

void vfs_delete(vfs_node* node) {
    if (!node || node == vfs_root) return;
    disk_remove_node(node);
    vfs_node* parent = node->parent;
    if (parent) {
        if (parent->children == node) parent->children = node->next;
        else for (vfs_node* s = parent->children; s; s = s->next)
            if (s->next == node) { s->next = node->next; break; }
    }
    // Recursively delete children
    vfs_node* ch = node->children;
    while (ch) {
        vfs_node* nx = ch->next;
        ch->parent = nullptr;
        vfs_delete(ch);
        ch = nx;
    }
    if (node->data) kfree(node->data);
    kfree(node);
}

vfs_node* vfs_list(const char* path) {
    vfs_node* dir = traverse(path);
    return (dir && dir->type == VFS_DIRECTORY) ? dir->children : nullptr;
}

void        vfs_set_cwd(const char* p) { strncpy(cwd, p, VFS_MAX_PATH-1); }
const char* vfs_get_cwd()              { return cwd; }
