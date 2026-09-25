// ============================================================
// Lagrange OS v1.2 — Shell
// Layout:  Row 0      = Title bar   (always redrawn, never scrolled)
//          Rows 1-19  = Shell area  (scrollable, vga_scroll protected)
//          Rows 20-24 = Task manager (drawn by idle_task)
// Theme:   Blue text on Light-Grey / White accents
// ============================================================
#include "../include/shell.h"
#include "../include/vga.h"
#include "../include/keyboard.h"
#include "../include/memory.h"
#include "../include/timer.h"
#include "../include/scheduler.h"
#include "../include/vfs.h"
#include "../include/kstring.h"
#include "../include/panic.h"
#include "../include/ata.h"
#include "../include/lagfs.h"
#include "../include/exec.h"
#include "../include/editor.h"
#include "../include/wm.h"
#include "../include/lx.h"
#include "../include/action.h"
#include "../include/idt.h"

// ── Theme ────────────────────────────────────────────────────
#define C_BASE    vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)
#define C_TITLE   vga_attr(VGA_WHITE,      VGA_BLUE)
#define C_HEAD    vga_attr(VGA_BLUE,       VGA_WHITE)
#define C_OK      vga_attr(VGA_GREEN,      VGA_LIGHT_GREY)
#define C_ERR     vga_attr(VGA_RED,        VGA_LIGHT_GREY)
#define C_WARN    vga_attr(VGA_BROWN,      VGA_LIGHT_GREY)
#define C_DIM     vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY)
#define C_HI      vga_attr(VGA_WHITE,      VGA_BLUE)
#define C_USR     vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)
#define C_DIR     vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY)
#define C_OUT     vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)

// ── Forward declarations ─────────────────────────────────────
static void cmd_exec(int argc, char** argv);
static void cmd_about(int argc, char** argv);
static void cmd_banner(int argc, char** argv);
static void shell_print_prompt();

// ── Command registry ─────────────────────────────────────────
#define MAX_CMDS 64
static struct shell_cmd cmds[MAX_CMDS];
static int ncmds = 0;

static const char* shell_user = "root";
static const char* shell_host = "lagrange";

// ── History ──────────────────────────────────────────────────
#define HIST 32
static char hist[HIST][SHELL_CMD_MAX];
static int  nhist = 0;

#define MAX_ALIASES 16
#define MAX_ENV 16
struct shell_alias { char name[24]; char value[SHELL_CMD_MAX]; };
static shell_alias aliases[MAX_ALIASES];
static int naliases = 0;

struct shell_env { char name[16]; char value[64]; };
static shell_env envs[MAX_ENV];
static int nenvs = 0;

static void shell_set_env(const char* name, const char* value){
    if(!name || !*name) return;
    for(int i = 0; i < nenvs; i++){
        if(!strcmp(envs[i].name, name)){
            strncpy(envs[i].value, value ? value : "", 63);
            envs[i].value[63] = 0;
            return;
        }
    }
    if(nenvs < MAX_ENV){
        strncpy(envs[nenvs].name, name, 15);
        envs[nenvs].name[15] = 0;
        strncpy(envs[nenvs].value, value ? value : "", 63);
        envs[nenvs].value[63] = 0;
        nenvs++;
    }
}

static bool shell_expand_alias(char* buf, int maxlen){
    if(!buf || !*buf) return false;
    char tmp[SHELL_CMD_MAX]; strncpy(tmp, buf, sizeof(tmp));
    char* argvv[SHELL_ARGS_MAX];
    int argc = str_split(tmp, ' ', argvv, SHELL_ARGS_MAX);
    if(argc <= 0) return false;
    for(int i = 0; i < naliases; i++){
        if(!strcmp(argvv[0], aliases[i].name)){
            strncpy(buf, aliases[i].value, maxlen);
            return true;
        }
    }
    return false;
}

static void shell_set_alias(const char* name, const char* value){
    if(!name || !*name || !value) return;
    for(int i = 0; i < naliases; i++){
        if(!strcmp(aliases[i].name, name)){
            strncpy(aliases[i].value, value, SHELL_CMD_MAX - 1);
            aliases[i].value[SHELL_CMD_MAX - 1] = 0;
            return;
        }
    }
    if(naliases < MAX_ALIASES){
        strncpy(aliases[naliases].name, name, 23);
        aliases[naliases].name[23] = 0;
        strncpy(aliases[naliases].value, value, SHELL_CMD_MAX - 1);
        aliases[naliases].value[SHELL_CMD_MAX - 1] = 0;
        naliases++;
    }
}

static bool shell_remove_alias(const char* name){
    for(int i = 0; i < naliases; i++){
        if(!strcmp(aliases[i].name, name)){
            for(int j = i; j < naliases - 1; j++) aliases[j] = aliases[j + 1];
            naliases--;
            return true;
        }
    }
    return false;
}

// ── Output helpers ───────────────────────────────────────────
static void nl()  { vga_putchar('\n'); }
static void p(const char* s, uint8_t a=C_OUT) { vga_puts_color(s,a); }
static void ok(const char* m) { p("  OK   : ",C_OK);  p(m,C_OUT); nl(); }
static void err(const char* m){ p("  ERR  : ",C_ERR); p(m,C_ERR); nl(); }
static void warn(const char* m){p("  WARN : ",C_WARN);p(m,C_WARN);nl(); }

static void kv(const char* k, const char* v) {
    char b[80]; snprintf(b,sizeof(b),"  %-16s: ",k);
    p(b,C_DIM); p(v,C_OUT); nl();
}

static void section(const char* t) {
    nl();
    int r = vga_get_row();
    if (r < VGA_SHELL_TOP) r = VGA_SHELL_TOP;

    int tlen = strlen(t);
    int pad = (VGA_WIDTH - tlen) / 2;
    if (pad < 0) pad = 0;

    vga_draw_hline(0, r, VGA_WIDTH, C_DIM);
    char line[VGA_WIDTH + 1];
    memset(line, ' ', VGA_WIDTH);
    line[VGA_WIDTH] = 0;
    for (int i = 0; i < tlen && i + pad < VGA_WIDTH; i++) line[pad + i] = t[i];
    vga_puts_at(line, C_HEAD, 0, r + 1);
    vga_draw_hline(0, r + 2, VGA_WIDTH, C_DIM);
    vga_set_cursor(0, r + 3);
    nl();
}

static void fmtkb(uint32_t kb, char* b){
    if(kb>=1024*1024) snprintf(b,20,"%uGB",kb/1024/1024);
    else if(kb>=1024) snprintf(b,20,"%uMB",kb/1024);
    else              snprintf(b,20,"%uKB",kb);
}
static void fmtup(uint32_t s, char* b){
    snprintf(b,16,"%02u:%02u:%02u",(unsigned)(s/3600),(unsigned)((s%3600)/60),(unsigned)(s%60));
}

// ── Path resolver ─────────────────────────────────────────────
static void resolve(const char* in, char* out, int max){
    if(!in||!*in){ strncpy(out,vfs_get_cwd(),max); return; }
    if(in[0]=='/') strncpy(out,in,max);
    else {
        const char* cwd=vfs_get_cwd();
        if(!strcmp(cwd,"/")) snprintf(out,max,"/%s",in);
        else snprintf(out,max,"%s/%s",cwd,in);
    }
}

// ═══════════════════════════════════════════════════════════════
// SYSTEM COMMANDS
// ═══════════════════════════════════════════════════════════════
static void cmd_help(int argc, char** argv){
    if(argc >= 2){
        if(!strcmp(argv[1],"ls") || !strcmp(argv[1],"ll")){
            nl();
            p("  ls / ll: list directory contents\n", C_HEAD);
            p("  Options: -a, --all   show hidden files\n", C_OUT);
            p("  Options: -l, --long  show file sizes\n", C_OUT);
            p("  Example: ls -la /home\n", C_DIM);
            nl();
            return;
        }
        for(int i=0;i<ncmds;i++) if(!strcmp(cmds[i].name,argv[1])){
            nl();
            char b[VGA_WIDTH+1];
            vga_fill_rect(0,vga_get_row(),VGA_WIDTH,1,C_HEAD);
            snprintf(b,sizeof(b),"  %-12s  %s",cmds[i].name,cmds[i].desc);
            vga_puts_at(b,C_HEAD,0,vga_get_row()); nl(); nl();
            snprintf(b,sizeof(b),"  Usage: %s",cmds[i].usage);
            p(b,C_OUT); nl(); nl();
            return;
        }
        err("Unknown command — type 'help' for a list"); return;
    }

    section("COMMANDS");

    struct Grp { const char* name; const char* cmds; } g[] = {
        {"SYSTEM",  "help clear about sysinfo uname whoami hostname history alias unalias dashboard uptime date reboot shutdown"},
        {"FILES",   "ls ll cd pwd mkdir cat head tail grep find touch write rm rmdir cp mv stat tree"},
        {"DISK",    "disk mkfs mount umount sync dls dcat dwrite drm save load df"},
        {"MEMORY",  "mem memmap free heap memtest hexdump"},
        {"PROCESS", "ps kill top"},
        {"TOOLS",   "edit exec run action echo calc rand color banner neofetch usage"},
    };
    for(int i=0;i<6;i++){
        char b[VGA_WIDTH+1];
        snprintf(b,sizeof(b),"  %-10s  %s",g[i].name,g[i].cmds);
        p(b,C_HEAD); nl();
    }
    nl();
    p("  Shortcuts: PgUp/PgDn scroll  •  TAB complete  •  UP/DOWN history  •  help <cmd> for details\n",C_DIM);
}

static void cmd_about(int argc, char** argv){
    (void)argc; (void)argv;
    section("  ABOUT LAGRANGE OS  ");
    kv("Name", "Lagrange OS");
    kv("Version", "v1.2");
    kv("Kernel", "x86 protected mode");
    kv("Display", "VGA text mode 80x25");
    kv("Shell", "Refined command console");
    kv("Boot", "Tenxor multiboot loader");
    nl();
    p("  A small, fast, text-first operating system built for the VGA terminal.\n", C_OUT);
}

static void cmd_clear(int,char**){
    vga_clear();
    vga_set_color(VGA_BLUE,VGA_LIGHT_GREY);
    cmd_banner(0,nullptr);
    p("\n  System ready\n", C_DIM);
    shell_print_prompt();
}
static void cmd_cls(int a,char** v){cmd_clear(a,v);}

static void cmd_whoami(int,char**){
    p(shell_user,C_OUT); nl();
}

static void cmd_hostname(int,char**){
    p(shell_host,C_OUT); nl();
}

static void cmd_history(int,char**){
    if(!nhist){ p("  (no history)\n",C_DIM); return; }
    for(int i=0;i<nhist;i++){
        char b[96];
        snprintf(b,sizeof(b),"  %2d  %s\n", i+1, hist[i]);
        p(b, C_OUT);
    }
}

static void cmd_welcome(int,char**){
    section("WELCOME TO LAGRANGE OS");
    p("  Quick start:\n", C_HEAD);
    p("    help                 Show available commands\n", C_OUT);
    p("    ls -la               List files with details\n", C_OUT);
    p("    cd /home             Change directory\n", C_OUT);
    p("    env                 Show environment\n", C_OUT);
    p("    alias ll 'ls -l'     Create shortcuts\n", C_OUT);
    p("    neofetch            Display system banner\n", C_OUT);
    nl();
    p("  This shell is intentionally minimal, fast, and keyboard-friendly.\n", C_DIM);
}

static void cmd_dashboard(int,char**){
    section("SYSTEM DASHBOARD");
    char b[96];
    kv("User", shell_user);
    kv("Host", shell_host);
    kv("PWD", vfs_get_cwd());
    snprintf(b, sizeof(b), "%u KB", (unsigned)(pmm_get_total_memory() - pmm_get_used_memory()));
    kv("Free RAM", b);
    snprintf(b, sizeof(b), "%u", (unsigned)sched_count());
    kv("Tasks", b);
    kv("Disk", lagfs_mounted() ? "LagFS mounted" : "No FS mounted");
    kv("Mode", "VGA text terminal");
    nl();
    p("  Summary: lightweight, keyboard-first, and ready for work.\n", C_OK);
}

static void cmd_logout(int,char**){
    p("\n  Shell session ending...\n", C_WARN);
    p("  Kernel remains active; use Ctrl+C to continue working.\n", C_DIM);
}

static void cmd_quit(int,char**){
    cmd_logout(0, nullptr);
}

static void cmd_env(int,char**){
    p("  USER=", C_OUT); p(shell_user, C_OUT); nl();
    p("  HOST=", C_OUT); p(shell_host, C_OUT); nl();
    p("  PWD=", C_OUT); p(vfs_get_cwd(), C_OUT); nl();
    for(int i = 0; i < nenvs; i++){
        char b[96]; snprintf(b, sizeof(b), "  %s=%s\n", envs[i].name, envs[i].value);
        p(b, C_DIM);
    }
}

static void cmd_export(int argc, char** argv){
    if(argc < 3){ err("Usage: export NAME=value"); return; }
    char key[16], val[64];
    strncpy(key, argv[1], 15); key[15] = 0;
    char* eq = strchr(key, '=');
    if(eq){ *eq = 0; }
    if(strchr(argv[1], '=')){
        char tmp[SHELL_CMD_MAX]; strncpy(tmp, argv[1], sizeof(tmp) - 1);
        tmp[sizeof(tmp)-1] = 0;
        char* e = strchr(tmp, '=');
        if(e){ *e = 0; strncpy(key, tmp, 15); key[15] = 0; strncpy(val, e + 1, 63); val[63] = 0; }
        else { key[0] = 0; }
    } else {
        strncpy(val, argv[2], 63); val[63] = 0;
    }
    if(!key[0]){ err("Invalid export syntax"); return; }
    shell_set_env(key, val);
    char b[96]; snprintf(b, sizeof(b), "  exported %s=%s\n", key, val);
    p(b, C_OK);
}

static void cmd_alias(int argc, char** argv){
    if(argc < 2){
        if(!naliases){ p("  (no aliases)\n", C_DIM); return; }
        for(int i = 0; i < naliases; i++){
            char b[96]; snprintf(b, sizeof(b), "  %s = %s\n", aliases[i].name, aliases[i].value);
            p(b, C_OUT);
        }
        return;
    }
    if(!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")){
        p("  Usage: alias [name value]\n", C_OUT);
        p("  Example: alias ll 'ls -l'\n", C_DIM);
        return;
    }
    if(argc < 3){
        // list named alias if it exists
        for(int i = 0; i < naliases; i++){
            if(!strcmp(aliases[i].name, argv[1])){
                char b[96]; snprintf(b, sizeof(b), "  %s = %s\n", aliases[i].name, aliases[i].value);
                p(b, C_OUT);
                return;
            }
        }
        err("Alias not found");
        return;
    }

    char value[SHELL_CMD_MAX] = {0};
    for(int i = 2; i < argc; i++){
        if(i > 2) strncat(value, " ", sizeof(value) - strlen(value) - 1);
        strncat(value, argv[i], sizeof(value) - strlen(value) - 1);
    }
    shell_set_alias(argv[1], value);
    char b[96]; snprintf(b, sizeof(b), "  alias %s = %s\n", argv[1], value);
    p(b, C_OK);
}

static void cmd_unalias(int argc, char** argv){
    if(argc < 2){ err("Usage: unalias <name>"); return; }
    if(shell_remove_alias(argv[1])){
        char b[96]; snprintf(b, sizeof(b), "  removed alias %s\n", argv[1]);
        p(b, C_OK);
    } else {
        err("Alias not found");
    }
}

static void cmd_neofetch(int,char**){
    section("  NEOFETCH  ");
    kv("User", shell_user);
    kv("Host", shell_host);
    kv("OS", "Lagrange OS v1.2");
    kv("Kernel", "x86 protected mode");
    kv("Display", "VGA text 80x25");
    kv("Shell", "LagShell");
    kv("Uptime", "n/a");
    nl();
    p("  \xDA\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xBF\n", C_HEAD);
    p("  \xB3 Lagrange OS  v1.2     \xB3\n", C_HEAD);
    p("  \xB3 Text terminal shell  \xB3\n", C_HEAD);
    p("  \xB3 Linux-like UI       \xB3\n", C_HEAD);
    p("  \xC0\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xD9\n", C_HEAD);
}

static void cmd_reboot(int,char**){
    p("\n  Syncing and rebooting...\n",C_WARN);
    if (lagfs_mounted()) lagfs_sync();
    for(volatile int i=0;i<3000000;i++) __asm__ volatile("pause");
    uint8_t g=0x02; while(g&0x02) g=inb(0x64);
    outb(0x64,0xFE);
    __asm__ volatile("cli;hlt");
}

static void cmd_shutdown(int,char**){
    if (lagfs_mounted()) { lagfs_sync(); }
    vga_clear_color(vga_attr(VGA_BLUE,VGA_WHITE));
    uint8_t a=vga_attr(VGA_BLUE,VGA_WHITE);
    vga_draw_box(20,8,40,8,a);
    vga_puts_at("  System Shutdown  ",a,30,8);
    vga_puts_at("  All data saved.",a,29,10);
    vga_puts_at("  Safe to power off.",a,28,12);
    vga_puts_at("  Lagrange OS v1.2",a,29,14);
    outw(0x604,0x2000); outw(0xB004,0x2000);
    __asm__ volatile("cli;hlt");
}

static void cmd_sysinfo(int,char**){
    section("  SYSTEM INFORMATION  ");
    char b[64];
    kv("OS",        "Lagrange OS v1.2");
    kv("Bootloader","Tenxor v1.0 (NASM Multiboot)");
    kv("Arch",      "x86 (IA-32) Protected Mode");
    kv("Display",   "VGA Text 80x25 @ 0xB8000");
    fmtup(timer_get_uptime(),b); kv("Uptime",b);
    uint32_t tot=pmm_get_total_memory(), use=pmm_get_used_memory();
    fmtkb(tot,b); kv("RAM Total",b);
    fmtkb(use,b); kv("RAM Used",b);
    fmtkb(tot-use,b); kv("RAM Free",b);
    snprintf(b,sizeof(b),"%u",sched_count()); kv("Tasks",b);
    kv("Disk FS",  lagfs_mounted()?"LagFS mounted":"No disk / not mounted");
    nl();
}

static void cmd_uname(int argc,char** argv){
    if(argc>1&&!strcmp(argv[1],"-a")) p("Lagrange 1.2 #1 i386\n",C_OUT);
    else p("Lagrange\n",C_OUT);
}
static void cmd_ver(int,char**){ p("  Lagrange OS v1.2  (Tenxor Bootloader)\n",C_OUT); }

static void cmd_uptime(int,char**){
    char b[32]; fmtup(timer_get_uptime(),b);
    p("  Uptime: ",C_DIM); p(b,C_OUT);
    snprintf(b,sizeof(b),"  (%u ticks)\n",timer_get_ticks()); p(b,C_DIM);
}

static void cmd_date(int,char**){
    outb(0x70,0x00);uint8_t s=inb(0x71);
    outb(0x70,0x02);uint8_t mn=inb(0x71);
    outb(0x70,0x04);uint8_t h=inb(0x71);
    outb(0x70,0x07);uint8_t d=inb(0x71);
    outb(0x70,0x08);uint8_t mo=inb(0x71);
    outb(0x70,0x09);uint8_t y=inb(0x71);
    auto bcd=[](uint8_t v){return (v>>4)*10+(v&0xF);};
    char b[32]; snprintf(b,sizeof(b),"  %02u/%02u/20%02u  %02u:%02u:%02u\n",
        (unsigned)bcd(d),(unsigned)bcd(mo),(unsigned)bcd(y),
        (unsigned)bcd(h),(unsigned)bcd(mn),(unsigned)bcd(s));
    p(b,C_OUT);
}

// ═══════════════════════════════════════════════════════════════
// FILESYSTEM COMMANDS
// ═══════════════════════════════════════════════════════════════
static void cmd_ls(int argc,char** argv){
    if(argc > 1 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h"))) {
        p("  Usage: ls [-la] [path]\n",C_OUT);
        p("  -a, --all   show hidden files\n",C_DIM);
        p("  -l, --long  show sizes and details\n",C_DIM);
        return;
    }

    bool show_all = false;
    bool long_fmt = false;
    const char* target = nullptr;

    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"-a") || !strcmp(argv[i],"--all")) show_all = true;
        else if(!strcmp(argv[i],"-l") || !strcmp(argv[i],"--long")) long_fmt = true;
        else if(!strcmp(argv[i],"-al") || !strcmp(argv[i],"-la") || !strcmp(argv[i],"-A")) { show_all = true; long_fmt = true; }
        else if(argv[i][0] != '-') target = argv[i];
    }

    char path[VFS_MAX_PATH];
    resolve(target ? target : nullptr, path, VFS_MAX_PATH);
    vfs_node* dir=vfs_find(path);
    if(!dir){err("Path not found");return;}
    if(dir->type!=VFS_DIRECTORY){err("Not a directory");return;}
    nl();
    char hdr[80]; snprintf(hdr,sizeof(hdr),"  %s",path);
    p(hdr,C_HEAD); nl();

    vfs_node* ch=dir->children; int nf=0,nd=0;
    while(ch){
        if(!show_all && ch->name[0]=='.'){ ch=ch->next; continue; }

        char b[96];
        if(ch->type==VFS_DIRECTORY){
            if(long_fmt){
                snprintf(b,sizeof(b),"  %-28s  <DIR>\n",ch->name);
            } else {
                snprintf(b,sizeof(b),"  %-28s\n",ch->name);
            }
            p(b,C_HI); nd++;
        } else {
            char sz[16];
            if(ch->size<1024) snprintf(sz,sizeof(sz),"%u B",(unsigned)ch->size);
            else snprintf(sz,sizeof(sz),"%u KB",(unsigned)(ch->size/1024+1));
            if(long_fmt){
                snprintf(b,sizeof(b),"  %-28s  %s\n",ch->name,sz);
            } else {
                snprintf(b,sizeof(b),"  %-28s\n",ch->name);
            }
            p(b,C_OUT); nf++;
        }
        ch=ch->next;
    }
    if(!nf&&!nd){p("  (empty)\n",C_DIM);return;}
    char f[40]; snprintf(f,sizeof(f),"\n  %d file(s), %d dir(s)\n",nf,nd); p(f,C_DIM);
}
static void cmd_dir(int a,char** v){cmd_ls(a,v);}

static void cmd_cd(int argc,char** argv){
    if(argc<2){p(vfs_get_cwd(),C_OUT);nl();return;}
    const char* t=argv[1];
    char np[VFS_MAX_PATH];
    if(!strcmp(t,"/"))  {vfs_set_cwd("/");return;}
    if(!strcmp(t,"~"))  {vfs_set_cwd("/home");return;}
    if(!strcmp(t,"..")) {
        strncpy(np,vfs_get_cwd(),VFS_MAX_PATH);
        char* sl=strrchr(np,'/');
        if(sl&&sl!=np)*sl=0; else{np[0]='/';np[1]=0;}
    } else if(t[0]=='/') strncpy(np,t,VFS_MAX_PATH);
    else resolve(t,np,VFS_MAX_PATH);
    vfs_node* n=vfs_find(np);
    if(!n){err("No such directory");return;}
    if(n->type!=VFS_DIRECTORY){err("Not a directory");return;}
    vfs_set_cwd(np);
}

static void cmd_pwd(int,char**){p(vfs_get_cwd(),C_OUT);nl();}

static void cmd_df(int,char**){
    section("  FILESYSTEM  ");
    if(!lagfs_mounted()){
        p("  No mounted LagFS filesystem\n", C_DIM);
        return;
    }
    char b[80];
    snprintf(b,sizeof(b),"  Label: %s\n", lagfs_label());
    p(b,C_OUT);
    snprintf(b,sizeof(b),"  Free blocks: %u\n", (unsigned)lagfs_free_blocks());
    p(b,C_OK);
    snprintf(b,sizeof(b),"  Mount: %s\n", vfs_get_cwd());
    p(b,C_DIM);
    nl();
}

static void cmd_mkdir(int argc,char** argv){
    if(argc<2){err("Usage: mkdir <name>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    if(vfs_find(path)){warn("Already exists");return;}
    vfs_node* n=vfs_mkdir(path);
    if(!n)err("Failed"); else ok(argv[1]);
}

static void cmd_cat(int argc,char** argv){
    if(argc<2){err("Usage: cat <file>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    vfs_node* f=vfs_find(path);
    if(!f){err("File not found");return;}
    if(f->type!=VFS_FILE){err("Not a file");return;}
    nl();
    if(f->data&&f->size){
        for(uint32_t i=0;i<f->size;i++) vga_putchar((char)f->data[i]);
        if(f->data[f->size-1]!='\n')nl();
    } else p("  (empty)\n",C_DIM);
    nl();
}

static void cmd_head(int argc,char** argv){
    if(argc < 2){ err("Usage: head [-n N] <file>"); return; }
    int count = 10;
    const char* file = argv[1];
    if(argc >= 3 && !strcmp(argv[1], "-n")){
        count = atoi(argv[2]);
        file = argc > 3 ? argv[3] : nullptr;
    }
    if(!file){ err("Usage: head [-n N] <file>"); return; }
    if(count <= 0) count = 10;
    char path[VFS_MAX_PATH]; resolve(file, path, VFS_MAX_PATH);
    vfs_node* f = vfs_find(path);
    if(!f || f->type != VFS_FILE){ err("File not found"); return; }
    if(!f->data || !f->size){ p("  (empty)\n", C_DIM); return; }
    int lines = 0;
    for(uint32_t i = 0; i < f->size && lines < count; i++){
        vga_putchar((char)f->data[i]);
        if(f->data[i] == '\n') lines++;
    }
    if(f->size > 0 && f->data[f->size-1] != '\n') nl();
}

static void cmd_tail(int argc,char** argv){
    if(argc < 2){ err("Usage: tail [-n N] <file>"); return; }
    int count = 10;
    const char* file = argv[1];
    if(argc >= 3 && !strcmp(argv[1], "-n")){
        count = atoi(argv[2]);
        file = argc > 3 ? argv[3] : nullptr;
    }
    if(!file){ err("Usage: tail [-n N] <file>"); return; }
    if(count <= 0) count = 10;
    char path[VFS_MAX_PATH]; resolve(file, path, VFS_MAX_PATH);
    vfs_node* f = vfs_find(path);
    if(!f || f->type != VFS_FILE){ err("File not found"); return; }
    if(!f->data || !f->size){ p("  (empty)\n", C_DIM); return; }
    int line_count = 0;
    for(uint32_t i = 0; i < f->size; i++) if(f->data[i] == '\n') line_count++;
    uint32_t start = 0;
    if(line_count > count){
        uint32_t target = count;
        for(uint32_t i = 0; i < f->size && target > 0; i++){
            if(f->data[i] == '\n') target--;
            if(target == 0) start = i + 1;
        }
    }
    for(uint32_t i = start; i < f->size; i++) vga_putchar((char)f->data[i]);
    if(f->size > 0 && f->data[f->size-1] != '\n') nl();
}

static void cmd_grep(int argc,char** argv){
    if(argc < 3){ err("Usage: grep <pattern> <file>"); return; }
    char path[VFS_MAX_PATH]; resolve(argv[2], path, VFS_MAX_PATH);
    vfs_node* f = vfs_find(path);
    if(!f || f->type != VFS_FILE){ err("File not found"); return; }
    if(!f->data || !f->size){ p("  (no matches)\n", C_DIM); return; }
    int matches = 0;
    char* cur = (char*)f->data;
    char* line = cur;
    while(line && *line){
        char* end = line;
        while(*end && *end != '\n') end++;
        if(*end == '\n') { *end = 0; }
        if(strstr(line, argv[1])){
            p("  ", C_OUT); p(line, C_OUT); nl(); matches++;
        }
        if(*end == '\n') { *end = '\n'; end++; }
        line = end;
        if(!*line) break;
    }
    if(!matches) p("  (no matches)\n", C_DIM);
}

static void cmd_find(int argc,char** argv){
    if(argc < 2){ err("Usage: find <path> [pattern]"); return; }
    char path[VFS_MAX_PATH]; resolve(argv[1], path, VFS_MAX_PATH);
    vfs_node* dir = vfs_find(path);
    if(!dir || dir->type != VFS_DIRECTORY){ err("Directory not found"); return; }
    const char* pat = argc > 2 ? argv[2] : "";
    vfs_node* ch = dir->children;
    bool found = false;
    while(ch){
        if(!pat[0] || strstr(ch->name, pat)){
            char b[96];
            snprintf(b, sizeof(b), "  %s%s\n", ch->type == VFS_DIRECTORY ? "/" : "", ch->name);
            p(b, ch->type == VFS_DIRECTORY ? C_HI : C_OUT);
            found = true;
        }
        ch = ch->next;
    }
    if(!found) p("  (nothing found)\n", C_DIM);
}

static void cmd_write(int argc,char** argv){
    if(argc<3){err("Usage: write <file> <text...>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    char content[512]="";
    for(int i=2;i<argc;i++){if(i>2)strcat(content," ");strncat(content,argv[i],sizeof(content)-strlen(content)-1);}
    if(!vfs_create(path,content))err("Write failed"); else ok(path);
}

static void cmd_touch(int argc,char** argv){
    if(argc<2){err("Usage: touch <file>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    if(!vfs_create(path,""))err("Failed"); else ok(path);
}

static void cmd_rm(int argc,char** argv){
    if(argc<2){err("Usage: rm [-r] <path>  (-r removes directory recursively)");return;}
    bool recursive = false;
    const char* target = argv[1];
    if(!strcmp(argv[1],"-r")||!strcmp(argv[1],"-rf")){
        recursive=true;
        if(argc<3){err("rm -r: missing path");return;}
        target=argv[2];
    }
    char path[VFS_MAX_PATH]; resolve(target,path,VFS_MAX_PATH);
    vfs_node* f=vfs_find(path);
    if(!f){err("Not found");return;}
    if(f->type==VFS_DIRECTORY&&f->children&&!recursive){
        err("Directory not empty. Use: rm -r <path>");return;
    }
    vfs_delete(f); ok("Removed");
}

static void cmd_rmdir(int argc,char** argv){
    if(argc<2){err("Usage: rmdir <dir>  (directory must be empty)");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    vfs_node* f=vfs_find(path);
    if(!f){err("Not found");return;}
    if(f->type!=VFS_DIRECTORY){err("Not a directory");return;}
    if(f->children){err("Directory not empty. Use: rm -r <dir>");return;}
    vfs_delete(f); ok("Directory removed");
}

static void cmd_cp(int argc,char** argv){
    if(argc<3){err("Usage: cp <src> <dst>");return;}
    char sp[VFS_MAX_PATH],dp[VFS_MAX_PATH];
    resolve(argv[1],sp,VFS_MAX_PATH); resolve(argv[2],dp,VFS_MAX_PATH);
    vfs_node* s=vfs_find(sp);
    if(!s||s->type!=VFS_FILE){err("Source not found");return;}
    char buf[4096]="";
    if(s->data){uint32_t sz=s->size<4095?s->size:4095;memcpy(buf,s->data,sz);buf[sz]=0;}
    if(!vfs_create(dp,buf))err("Copy failed"); else ok("Copied");
}

static void cmd_mv(int argc,char** argv){
    if(argc<3){err("Usage: mv <src> <dst>");return;}
    cmd_cp(argc,argv);
    char sp[VFS_MAX_PATH]; resolve(argv[1],sp,VFS_MAX_PATH);
    vfs_node* s=vfs_find(sp); if(s)vfs_delete(s);
    ok("Moved");
}

static void cmd_stat(int argc,char** argv){
    if(argc<2){err("Usage: stat <path>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    vfs_node* f=vfs_find(path);
    if(!f){err("Not found");return;}
    nl();
    kv("Name", f->name);
    kv("Type", f->type==VFS_FILE?"File":"Directory");
    char b[32]; snprintf(b,sizeof(b),"%u bytes",(unsigned)f->size); kv("Size",b);
    nl();
}

static void cmd_tree(int argc,char** argv){
    char path[VFS_MAX_PATH]; resolve(argc>1?argv[1]:nullptr,path,VFS_MAX_PATH);
    vfs_node* root=vfs_find(path);
    if(!root||root->type!=VFS_DIRECTORY){err("Not a directory");return;}
    p(path,C_HEAD); nl();
    vfs_node* ch=root->children;
    while(ch){
        char b[80];
        if(ch->type==VFS_DIRECTORY){
            snprintf(b,sizeof(b),"  \xC3\xC4\xC4 [+] %s/\n",ch->name); p(b,C_HI);
            vfs_node* sub=ch->children;
            while(sub){snprintf(b,sizeof(b),"  \xB3     \xC3\xC4 %s\n",sub->name);p(b,C_OUT);sub=sub->next;}
        } else { snprintf(b,sizeof(b),"  \xC3\xC4\xC4 %s\n",ch->name); p(b,C_OUT); }
        ch=ch->next;
    }
}

// ═══════════════════════════════════════════════════════════════
// MEMORY COMMANDS
// ═══════════════════════════════════════════════════════════════
static void draw_bar(int pct,int w,uint8_t fa,uint8_t ea){
    int f=pct*w/100;
    for(int i=0;i<w;i++) p(i<f?"\xDB":"\xB0",i<f?fa:ea);
}

static void cmd_mem(int,char**){
    section("  MEMORY  ");
    uint32_t tot=pmm_get_total_memory(),use=pmm_get_used_memory(),fr=tot-use;
    char b[32];
    fmtkb(tot,b); kv("Physical Total",b);
    fmtkb(use,b); kv("Physical Used",b);
    fmtkb(fr,b);  kv("Physical Free",b);
    snprintf(b,sizeof(b),"%u KB",heap_used()/1024); kv("Heap Used",b);
    snprintf(b,sizeof(b),"%u KB",heap_free_space()/1024); kv("Heap Free",b);
    nl();
    int pct=tot?(int)(use*100/tot):0;
    p("  RAM  [",C_DIM);
    uint8_t fa=pct>80?vga_attr(VGA_RED,VGA_LIGHT_GREY):
               pct>50?vga_attr(VGA_BROWN,VGA_LIGHT_GREY):
                      vga_attr(VGA_GREEN,VGA_LIGHT_GREY);
    draw_bar(pct,40,fa,C_DIM);
    snprintf(b,sizeof(b),"[ %3d%%\n",pct); p(b,C_DIM);
    nl();
}

static void cmd_memmap(int,char**){
    section("  MEMORY MAP  ");
    struct{uint32_t s,e;const char* l;uint8_t c;}r[]={
        {0x00000000,0x000FFFFF,"0-1MB    BIOS/IVT/VGA",        C_DIM},
        {0x000B8000,0x000BFFFF,"0xB8000  VGA Text Buffer",     C_HI},
        {0x00100000,0x003FFFFF,"1-4MB    Kernel Code+Data",    C_HEAD},
        {0x00400000,0x00BFFFFF,"4-12MB   Kernel Heap",         C_OK},
        {0x01000000,0x1FFFFFFF,"16MB+    Extended RAM",        C_OUT},
    };
    for(int i=0;i<5;i++){
        char b[80]; snprintf(b,sizeof(b),"  0x%08X-0x%08X  %s\n",(unsigned)r[i].s,(unsigned)r[i].e,r[i].l);
        p(b,r[i].c);
    }
    nl();
}

static void cmd_free(int,char**){
    char b[32]; fmtkb(pmm_get_total_memory()-pmm_get_used_memory(),b);
    kv("Free RAM",b);
}

static void cmd_heap(int,char**){
    char b[32];
    snprintf(b,sizeof(b),"0x%08X",(unsigned)HEAP_START); kv("Base",b);
    snprintf(b,sizeof(b),"%u bytes",(unsigned)heap_used());kv("Used",b);
    snprintf(b,sizeof(b),"%u bytes",(unsigned)heap_free_space());kv("Free",b);
}

static void cmd_hexdump(int argc,char** argv){
    if(argc<2){err("Usage: hexdump <0xADDR> [len]");return;}
    uint32_t addr=0;
    const char* a=argv[1];
    if(a[0]=='0'&&(a[1]=='x'||a[1]=='X')){
        for(const char* q=a+2;*q;q++){
            addr<<=4;
            if(*q>='0'&&*q<='9')addr|=*q-'0';
            else if(*q>='a'&&*q<='f')addr|=*q-'a'+10;
            else if(*q>='A'&&*q<='F')addr|=*q-'A'+10;
            else{err("Invalid hex");return;}
        }
    } else addr=(uint32_t)atoi(a);
    int len=argc>2?atoi(argv[2]):128;
    if(len<=0||len>512){err("Length 1-512");return;}
    nl();
    uint8_t* ptr=(uint8_t*)addr;
    for(int i=0;i<len;i+=16){
        char hex[64],asc[17]; int hp=0;
        snprintf(hex,12,"%08X  ",(unsigned)(addr+i)); p(hex,C_DIM);
        for(int j=0;j<16;j++){
            if(i+j<len){uint8_t b=ptr[i+j];snprintf(hex+hp,4,"%02X ",(unsigned)b);hp+=3;asc[j]=(b>=32&&b<127)?(char)b:'.';}
            else{hex[hp++]=' ';hex[hp++]=' ';hex[hp++]=' ';asc[j]=' ';}
            if(j==7)hex[hp++]=' ';
        }
        hex[hp]=0;asc[16]=0;
        p(hex,C_OUT); p("|",C_DIM); p(asc,C_DIM); p("|\n",C_DIM);
    }
    nl();
}

static void cmd_memtest(int,char**){
    p("  Testing heap...\n",C_WARN);
    uint8_t* b[8]; bool ok_=true;
    for(int i=0;i<8;i++){
        b[i]=(uint8_t*)kmalloc(256);
        if(!b[i]){err("Alloc failed");ok_=false;break;}
        memset(b[i],(uint8_t)(i*37+13),256);
    }
    if(ok_) for(int i=0;i<8;i++) if(b[i])
        for(int j=0;j<256;j++) if(b[i][j]!=(uint8_t)(i*37+13)){ok_=false;break;}
    for(int i=0;i<8;i++) if(b[i])kfree(b[i]);
    if(ok_) ok("Heap integrity OK (8×256B)"); else err("FAILED");
}

// ═══════════════════════════════════════════════════════════════
// PROCESS COMMANDS
// ═══════════════════════════════════════════════════════════════
static void cmd_ps(int,char**){
    section("  PROCESSES  ");
    vga_fill_rect(0,vga_get_row(),VGA_WIDTH,1,C_HEAD);
    p("  PID  NAME              STATE      CPU%  MEM\n",C_HEAD);
    nl();
    task* list[MAX_TASKS]; int n=sched_list(list,MAX_TASKS);
    for(int i=0;i<n;i++){
        task* t=list[i];
        const char* st=t->state==TASK_RUNNING?"RUN    ":
                        t->state==TASK_READY  ?"READY  ":
                        t->state==TASK_SLEEPING?"SLEEP  ":"BLOCK  ";
        char mem[12],b[80]; fmtkb(t->mem_kb,mem);
        snprintf(b,sizeof(b),"  %-4u %-16s  %-8s  %-4u  %s\n",
            (unsigned)t->id,t->name,st,(unsigned)t->cpu_percent,mem);
        uint8_t c=t->state==TASK_RUNNING?C_OK:t->state==TASK_SLEEPING?C_WARN:C_OUT;
        p(b,c);
    }
    char f[32]; snprintf(f,sizeof(f),"\n  Total: %d task(s)\n",n); p(f,C_DIM);
}
static void cmd_tasks(int a,char** v){cmd_ps(a,v);}

static void cmd_kill(int argc,char** argv){
    if(argc<2){err("Usage: kill <pid>");return;}
    int pid=atoi(argv[1]);
    if(pid<=0){err("Invalid PID");return;}
    task* t=sched_get_task((uint32_t)pid);
    if(!t){err("Task not found");return;}
    if(t->is_kernel){err("Cannot kill kernel task");return;}
    sched_kill_task((uint32_t)pid); ok("Terminated");
}

static void cmd_top(int,char**){
    p("  Live view — any key to exit\n",C_WARN);
    int base=vga_get_row();
    while(!keyboard_has_key()){
        vga_set_cursor(0,base);
        cmd_ps(0,nullptr);
        int cur=vga_get_row();
        for(int r=cur;r<base+14&&r<=VGA_SHELL_BOTTOM;r++)
            vga_fill_rect(0,r,VGA_WIDTH,1,C_BASE);
        for(volatile int i=0;i<3000000;i++) __asm__ volatile("pause");
    }
    keyboard_getchar(); nl();
}

// ═══════════════════════════════════════════════════════════════
// DISK COMMANDS
// ═══════════════════════════════════════════════════════════════
static void cmd_disk(int,char**){
    section("  DISK STATUS  ");
    bool any=false;
    for(int d=0;d<2;d++){
        if(ata_drive_present(d)){
            char b[80],sz[20];
            fmtkb(ata_drive_sectors(d)/2,sz);
            snprintf(b,sizeof(b),"  Drive %d (ATA %s): %s (%u sectors)\n",
                d,d==0?"Master":"Slave",sz,(unsigned)ata_drive_sectors(d));
            p(b,C_OK); any=true;
        } else { char b[48]; snprintf(b,sizeof(b),"  Drive %d: not present\n",d); p(b,C_DIM); }
    }
    if(!any){warn("No ATA drives detected");p("  Attach a VDI disk in VirtualBox for persistence.\n",C_DIM);return;}
    nl();
    if(lagfs_mounted()){
        char b[64]; snprintf(b,sizeof(b),"  LagFS mounted  label=%-12s  free=%u blocks\n",
            lagfs_label(),(unsigned)lagfs_free_blocks()); p(b,C_OK);
    } else {
        warn("LagFS not mounted");
        p("  Use 'mkfs 0' to format or 'mount 0' to mount.\n",C_DIM);
    }
    nl();
}

static void cmd_mkfs(int argc,char** argv){
    int d=argc>1?atoi(argv[1]):0;
    const char* lbl=argc>2?argv[2]:"LAGRANGE";
    if(!ata_drive_present(d)){err("Drive not present");return;}
    p("  Type YES to format (erases all data): ",C_WARN);
    char c[8]; keyboard_readline(c,8,true);
    if(strcmp(c,"YES")){p("  Aborted.\n",C_DIM);return;}
    p("  Formatting...\n",C_WARN);
    if(!lagfs_format(d,lbl)){err("Format failed");return;}
    ok("Formatted with LagFS");
    lagfs_mount(d);
}

static void cmd_mount(int argc,char** argv){
    int d=argc>1?atoi(argv[1]):0;
    if(!ata_drive_present(d)){err("Drive not present");return;}
    if(lagfs_mount(d)){
        ok("Mounted");
        vfs_reload_from_disk();   // load disk files into VFS tree
        ok("Disk files loaded into VFS");
    } else {
        err("Mount failed — use mkfs first");
    }
}
static void cmd_umount(int,char**){
    if(!lagfs_mounted()){warn("Not mounted");return;}
    lagfs_sync(); ok("Synced and unmounted");
}
static void cmd_sync(int,char**){
    if(!lagfs_mounted()){warn("No FS mounted");return;}
    lagfs_sync(); ok("Synced");
}

static void cmd_dls(int argc,char** argv){
    if(!lagfs_mounted()){err("No disk FS mounted");return;}
    const char* path=argc>1?argv[1]:"/";
    char names[64][LAGFS_NAME_LEN]; int n=lagfs_list(path,names,64);
    if(n<0){err("Path not found");return;}
    nl(); char hdr[80]; snprintf(hdr,sizeof(hdr),"  Disk: %s",path); p(hdr,C_HEAD); nl();
    for(int i=0;i<n;i++){
        lagfs_stat_t st; char fp[256],b[80];
        snprintf(fp,sizeof(fp),"%s/%s",!strcmp(path,"/")?"":(char*)path,names[i]);
        if(lagfs_stat(fp,&st)){
            if(st.type==LAGFS_TYPE_DIR){snprintf(b,sizeof(b),"  %-28s <DIR>\n",names[i]);p(b,C_HI);}
            else{snprintf(b,sizeof(b),"  %-28s %u B\n",names[i],(unsigned)st.size);p(b,C_OUT);}
        }
    }
    if(!n){ p("  (empty)\n",C_DIM); }
    nl();
}

static void cmd_dcat(int argc,char** argv){
    if(argc<2){err("Usage: dcat <path>");return;}
    if(!lagfs_mounted()){err("No disk FS");return;}
    int fd=lagfs_open(argv[1],false);
    if(fd<0){err("Not found");return;}
    nl(); char buf[128]; int r;
    while((r=lagfs_read(fd,buf,sizeof(buf)-1))>0){buf[r]=0;p(buf,C_OUT);}
    lagfs_close(fd); nl();
}

static void cmd_dwrite(int argc,char** argv){
    if(argc<3){err("Usage: dwrite <path> <text>");return;}
    if(!lagfs_mounted()){err("No disk FS");return;}
    char content[512]="";
    for(int i=2;i<argc;i++){if(i>2)strcat(content," ");strncat(content,argv[i],sizeof(content)-strlen(content)-1);}
    int fd=lagfs_open(argv[1],true);
    if(fd<0){err("Cannot open");return;}
    lagfs_write(fd,content,strlen(content)); lagfs_close(fd); lagfs_sync(); ok(argv[1]);
}

static void cmd_drm(int argc,char** argv){
    if(argc<2){err("Usage: drm <path>");return;}
    if(!lagfs_mounted()){err("No disk FS");return;}
    if(!lagfs_remove(argv[1]))err("Remove failed"); else ok("Removed");
}

static void cmd_save(int argc,char** argv){
    if(argc<2){err("Usage: save <vfs-path> [disk-path]");return;}
    if(!lagfs_mounted()){err("No disk FS — use mkfs first");return;}
    char vpath[VFS_MAX_PATH]; resolve(argv[1],vpath,VFS_MAX_PATH);
    const char* dp=argc>2?argv[2]:argv[1];
    vfs_node* f=vfs_find(vpath);
    if(!f||f->type!=VFS_FILE){err("VFS file not found");return;}
    int fd=lagfs_open(dp,true);
    if(fd<0){err("Cannot create on disk");return;}
    lagfs_write(fd,f->data?f->data:(uint8_t*)"",f->size);
    lagfs_close(fd); lagfs_sync(); ok(dp);
}

static void cmd_load(int argc,char** argv){
    if(argc<2){err("Usage: load <disk-path> [vfs-path]");return;}
    if(!lagfs_mounted()){err("No disk FS");return;}
    int fd=lagfs_open(argv[1],false);
    if(fd<0){err("Disk file not found");return;}
    uint32_t sz=lagfs_size(fd);
    if(!sz||sz>8192){lagfs_close(fd);err("File empty or too large");return;}
    char* buf=(char*)kmalloc(sz+1);
    if(!buf){lagfs_close(fd);err("OOM");return;}
    lagfs_read(fd,buf,sz); lagfs_close(fd); buf[sz]=0;
    const char* vp=argc>2?argv[2]:argv[1];
    vfs_create(vp,buf); kfree(buf); ok(vp);
}

// ═══════════════════════════════════════════════════════════════
// TOOL COMMANDS
// ═══════════════════════════════════════════════════════════════
static void cmd_edit(int argc,char** argv){
    char path[VFS_MAX_PATH];
    if(argc<2){
        p("  Filename: ",C_DIM); char fn[VFS_MAX_PATH];
        keyboard_readline(fn,sizeof(fn),true);
        str_trim(fn);
        if(!fn[0]){err("No filename");return;}
        resolve(fn,path,VFS_MAX_PATH);
    } else resolve(argv[1],path,VFS_MAX_PATH);

    // Open a new WM window for the editor (or reuse if already max windows)
    // Extract filename for subtitle
    const char* fname = strrchr(path,'/');
    fname = fname ? fname+1 : path;

    // Save current shell window state
    wm_save_current();

    // Try to open a new editor window
    int ew = wm_open(WIN_EDITOR, fname);
    if(ew >= 0){
        wm_focus(ew);
    }
    // Clear content area for editor
    vga_fill_rect(0,1,VGA_WIDTH,22,vga_attr(VGA_BLUE,VGA_LIGHT_GREY));

    vga_enable_cursor(13,14);
    editor_open(path);
    vga_enable_cursor(14,15);

    // Close editor window and return to shell window
    if(ew >= 0) wm_close(ew);

    vga_set_color(VGA_BLUE,VGA_LIGHT_GREY);
    // wm_close already restored the shell window; just redraw chrome
    wm_draw_chrome();
}

static void cmd_new(int argc,char** argv){
    if(argc<2){err("Usage: new <file>");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    vfs_create(path,"");
    char* av[2]={(char*)"edit",path}; cmd_edit(2,av);
}

static void cmd_exec(int argc,char** argv){
    if(argc<2){err("Usage: exec <file> [args]");return;}
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    nl();
    // Check for .lx script -> run with ACTION interpreter
    int plen=strlen(path);
    if(plen>=3&&path[plen-3]=='.'&&path[plen-2]=='l'&&path[plen-1]=='x'){
        int r=action_run(path,argc-2,(const char**)(argv+2));
        char b[48]; snprintf(b,sizeof(b),"  Exit code: %d\n",r);
        p(b,r==0?C_OK:C_WARN);
        return;
    }
    int r=exec_file(path,argc-1,(const char**)(argv+1));
    char b[40]; snprintf(b,sizeof(b),"  Exit code: %d\n",r);
    p(b,r==0?C_OK:C_WARN);
}
static void cmd_run(int a,char** v){cmd_exec(a,v);}

static void cmd_proc(int,char**){
    process* pr=exec_current_process();
    if(!pr||!pr->running){p("  No active process.\n",C_DIM);return;}
    nl(); kv("Name",pr->name);
    char b[32]; snprintf(b,sizeof(b),"0x%08X",(unsigned)pr->load_addr); kv("Load addr",b);
    snprintf(b,sizeof(b),"%u bytes",(unsigned)pr->load_size); kv("Code size",b); nl();
}

static void cmd_echo(int argc,char** argv){
    for(int i=1;i<argc;i++){
        if(i>1) vga_putchar(' ');
        char out[128];
        strncpy(out, argv[i], sizeof(out)-1);
        out[sizeof(out)-1] = 0;
        if(!strcmp(argv[i], "$USER")) strcpy(out, shell_user);
        else if(!strcmp(argv[i], "$HOST")) strcpy(out, shell_host);
        else if(!strcmp(argv[i], "$PWD")) strcpy(out, vfs_get_cwd());
        else if(!strcmp(argv[i], "$HOME")) strcpy(out, "/home");
        p(out, C_OUT);
    }
    nl();
}

static void cmd_calc(int argc,char** argv){
    if(argc<4){err("Usage: calc <n> <+/-/*/> <n>");return;}
    long a=atol(argv[1]),b=atol(argv[3]); const char* op=argv[2];
    long r=0; bool ok_=true;
    if(!strcmp(op,"+"))r=a+b;
    else if(!strcmp(op,"-"))r=a-b;
    else if(!strcmp(op,"*"))r=a*b;
    else if(!strcmp(op,"/")){if(!b){err("Div by zero");return;}r=a/b;}
    else if(!strcmp(op,"%")){if(!b){err("Mod by zero");return;}r=a%b;}
    else if(!strcmp(op,"**")){r=1;for(long i=0;i<b;i++)r*=a;}
    else if(!strcmp(op,"&"))r=a&b;
    else if(!strcmp(op,"|"))r=a|b;
    else if(!strcmp(op,"^"))r=a^b;
    else{err("Unknown op: + - * / % ** & | ^");ok_=false;}
    if(ok_){char buf[64];snprintf(buf,sizeof(buf),"  %ld %s %ld = %ld  (0x%lX)\n",a,op,b,r,r);p(buf,C_OK);}
}

static void cmd_rand(int argc,char** argv){
    static uint32_t seed=0xDEADBEEF;
    int max=argc>1?atoi(argv[1]):9999;
    if(max<=0){err("Range must be positive");return;}
    seed=seed*1664525u+1013904223u;
    char b[24]; snprintf(b,sizeof(b),"%u\n",(unsigned)(seed%(uint32_t)max)); p(b,C_OUT);
}

static void cmd_color(int argc,char** argv){
    if(argc<3){
        nl(); p("  Colours (0-15):\n",C_HEAD);
        for(int i=0;i<16;i++){char b[6];snprintf(b,sizeof(b)," %2d ",i);vga_puts_color(b,vga_attr(VGA_WHITE,i));}
        nl(); p("\n  Usage: color <fg 0-15> <bg 0-15>\n",C_DIM); return;
    }
    int fg=atoi(argv[1])&0xF, bg=atoi(argv[2])&0xF;
    vga_set_color((uint8_t)fg,(uint8_t)bg); ok("Color set");
}

static void cmd_banner(int,char**){
    nl();
    p("      _            _             ___    ___   ___\n", C_HEAD);
    p("     | |          | |           / _ \\  / _ \\ / _ \\\n", C_HEAD);
    p("     | | ___ _   _| | ___  _ __ | | | || | | || | | |\n", C_HEAD);
    p("     | |/ _ \\ | | | |/ _ \\| '_ \\| | | || | | || | | |\n", C_HEAD);
    p("     | |  __/ |_| | | (_) | | | | |_| || |_| || |_| |\n", C_HEAD);
    p("     |_|\\___|\\__,_|_|\\___/|_| |_|\\___/  \\___/  \\___/\n", C_HEAD);
    nl();
    p("                    Lagrange OS v1.2\n", C_OUT);
    p("                    VGA text terminal • i386\n", C_DIM);
    p("                    root@lagrange • type 'help' for commands\n", C_DIM);
    nl();
}

// ═══════════════════════════════════════════════════════════════
// TITLE BAR  (row 0 — never scrolled)
// ═══════════════════════════════════════════════════════════════
static void shell_print_prompt(){
    nl();
    p(shell_user, C_USR);
    p("@", C_DIM);
    p(shell_host, C_HI);
    p(":", C_DIM);
    p(vfs_get_cwd(), C_OUT);
    p("# ", C_USR);
}

// ═══════════════════════════════════════════════════════════════
// READLINE with history + tab completion + escape handling
// ═══════════════════════════════════════════════════════════════
static int do_readline(char* buf, int maxlen){
    int pos=0; int hidx=nhist; char saved[SHELL_CMD_MAX]; saved[0]=0;
    buf[0]=0;

    while(true){
        char c=keyboard_getchar();

        if(c=='\n'||c=='\r'){ if(vga_in_scrollback())vga_scrollback_reset(); buf[pos]=0; vga_putchar('\n'); return pos; }
        if(c=='\b'){ if(pos>0){pos--;buf[pos]=0;vga_putchar('\b');} continue; }
        if(c==3){ p("^C\n",C_WARN); buf[0]=0; return 0; }  // Ctrl+C
        if(c==21){ while(pos>0){vga_putchar('\b');pos--;}buf[0]=0; continue; } // Ctrl+U
        if(c==12){ // Ctrl+L
            vga_clear(); vga_set_color(VGA_BLUE,VGA_LIGHT_GREY);
            wm_draw_chrome(); shell_print_prompt();
            buf[pos]=0; p(buf,C_OUT); continue;
        }

        // Alt+Tab → switch window
        if(keyboard_is_alt() && (c=='\t' || (c>='1'&&c<='4'))){
            wm_save_current();
            wm_handle_key(c);
            // After switching, redraw chrome and prompt
            wm_draw_chrome();
            continue;
        }

        // Escape sequences
        if(c=='\x1B'){
            char s1=0;
            for(int w=0;w<5000&&!keyboard_has_key();w++) __asm__ volatile("pause");
            if(!keyboard_has_key()) continue;
            s1=keyboard_getchar();
            if(s1!='[') continue;
            char s2=0;
            for(int w=0;w<5000&&!keyboard_has_key();w++) __asm__ volatile("pause");
            if(!keyboard_has_key()) continue;
            s2=keyboard_getchar();

            if(s2=='A'){ // UP
                if(hidx>0){
                    if(hidx==nhist) strncpy(saved,buf,SHELL_CMD_MAX);
                    hidx--;
                    while(pos>0){vga_putchar('\b');pos--;}
                    strncpy(buf,hist[hidx],maxlen); pos=strlen(buf); p(buf,C_OUT);
                }
            } else if(s2=='B'){ // DOWN
                if(hidx<nhist){
                    hidx++;
                    while(pos>0){vga_putchar('\b');pos--;}
                    const char* src=(hidx==nhist)?saved:hist[hidx];
                    strncpy(buf,src,maxlen); pos=strlen(buf); p(buf,C_OUT);
                }
            } else if(s2=='C'){ // RIGHT
                if(pos<(int)strlen(buf)){vga_putchar(buf[pos]);pos++;}
            } else if(s2=='D'){ // LEFT
                if(pos>0){vga_putchar('\b');pos--;}
            } else if(s2>='0'&&s2<='9'){
                // F-key or multi-char sequence
                char s3=0;
                for(int w=0;w<5000&&!keyboard_has_key();w++) __asm__ volatile("pause");
                if(keyboard_has_key()) s3=keyboard_getchar();
                int code=s2-'0';
                if(s3>='0'&&s3<='9'){
                    code=code*10+(s3-'0');
                    for(int w=0;w<5000&&!keyboard_has_key();w++) __asm__ volatile("pause");
                    if(keyboard_has_key()) keyboard_getchar();
                }
                // PageUp / PageDown (codes 5 and 6)
                if(code==5){ vga_scrollback_up(1); continue; }
                if(code==6){ vga_scrollback_down(1); continue; }

                // F-key dispatch
                static const char* fkeys[]={
                    "help","clear","sysinfo","mem","ps","ls","uptime","free","banner","disk"
                };
                // codes: F1=11 F2=12 F3=13 F4=14 F5=15 F6=17 F7=18 F8=19 F9=20 F10=21
                int fidx=-1;
                if(code>=11&&code<=15)      fidx=code-11;
                else if(code>=17&&code<=21) fidx=code-12;
                if(fidx>=0&&fidx<10){
                    while(pos>0){vga_putchar('\b');pos--;}
                    buf[0]=0; vga_putchar('\n');
                    char line[32]; strncpy(line,fkeys[fidx],32);
                    char* fav[2]={(char*)fkeys[fidx],nullptr};
                    // find and run
                    for(int i=0;i<ncmds;i++) if(!strcmp(cmds[i].name,fkeys[fidx])){
                        cmds[i].handler(1,fav); break;
                    }
                    pos=0; buf[0]=0;
                }
            }
            continue;
        }

        // Tab completion
        if(c=='\t'){
            buf[pos]=0; if(!pos) continue;
            const char* matches[8]; int nm=0;
            for(int i=0;i<ncmds&&nm<8;i++)
                if(!strncmp(cmds[i].name,buf,pos)) matches[nm++]=cmds[i].name;
            if(nm==1){
                const char* rest=matches[0]+pos;
                while(*rest&&pos<maxlen-1){vga_putchar(*rest);buf[pos++]=*rest++;}
                buf[pos]=0;
            } else if(nm>1){
                nl();
                for(int i=0;i<nm;i++){p(matches[i],C_DIM);p("  ",C_BASE);}
                nl(); shell_print_prompt(); buf[pos]=0; p(buf,C_OUT);
            }
            continue;
        }

        // Any printable key exits scrollback mode
        if(vga_in_scrollback()) vga_scrollback_reset();
        // Printable
        if(c>=32&&c<127&&pos<maxlen-1){
            buf[pos++]=c; buf[pos]=0; vga_putchar(c);
        }
    }
}

// ═══════════════════════════════════════════════════════════════
// REGISTRATION
// ═══════════════════════════════════════════════════════════════
void shell_register_cmd(const char* n,const char* d,const char* u,cmd_handler_t f){
    if(ncmds<MAX_CMDS) cmds[ncmds++]={n,d,u,f};
}


// ── usage: command ────────────────────────────────────────────
static void cmd_usage(int argc, char** argv){
    // usage lx -> full LX language documentation
    if(argc >= 2 && !strcmp(argv[1],"lx")){     action_print_docs();     return; }
    if(argc >= 2 && !strcmp(argv[1],"action")){ action_print_docs(); return; }
    // usage <cmd> -> detail for that command (same as help <cmd>)
    if(argc >= 2){
        for(int i=0;i<ncmds;i++){
            if(!strcmp(cmds[i].name,argv[1])){
                nl();
                vga_fill_rect(0,vga_get_row(),VGA_WIDTH,1,C_HEAD);
                char b[VGA_WIDTH+1];
                snprintf(b,sizeof(b),"  %s  —  %s",cmds[i].name,cmds[i].desc);
                vga_puts_at(b,C_HEAD,0,vga_get_row()); nl(); nl();
                snprintf(b,sizeof(b),"  Usage: %s\n",cmds[i].usage); p(b,C_OUT);
                nl(); return;
            }
        }
        char b[64]; snprintf(b,sizeof(b),"Unknown command: %s",argv[1]); err(b); return;
    }
    // No args — same as help
    char* hv[1] = {(char*)"help"};
    cmd_help(1, hv);
}


static void cmd_lx(int argc, char** argv){
    if(argc < 2){
        action_print_docs();
        return;
    }
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    // Check .lx extension
    int plen = strlen(path);
    bool has_lx = plen >= 3 && path[plen-3]=='.' && path[plen-2]=='l' && path[plen-1]=='x';
    if(!has_lx && !vfs_find(path)){
        // Try appending .lx
        char with_ext[VFS_MAX_PATH]; snprintf(with_ext,sizeof(with_ext),"%s.lx",path);
        if(vfs_find(with_ext)) strncpy(path,with_ext,VFS_MAX_PATH);
    }
    nl();
    int ret = action_run(path, argc-2, (const char**)(argv+2));
    char b[48]; snprintf(b,sizeof(b),"  lx: exited with code %d\n",ret);
    p(b, ret==0?C_OK:C_WARN);
}


static void cmd_action(int argc, char** argv){
    if(argc < 2){
        action_print_docs();
        return;
    }
    if(!strcmp(argv[1],"--help")||!strcmp(argv[1],"-h")){
        action_print_docs();
        return;
    }
    char path[VFS_MAX_PATH]; resolve(argv[1],path,VFS_MAX_PATH);
    // Auto-append .lx if missing
    int plen=strlen(path);
    bool has_lx=(plen>=3&&path[plen-3]=='.'&&path[plen-2]=='l'&&path[plen-1]=='x');
    if(!has_lx){
        char with_ext[VFS_MAX_PATH]; snprintf(with_ext,sizeof(with_ext),"%s.lx",path);
        if(vfs_find(with_ext)) strncpy(path,with_ext,VFS_MAX_PATH);
    }
    nl();
    int ret=action_run(path,argc-2,(const char**)(argv+2));
    char b[48]; snprintf(b,sizeof(b),"  action: exit %d\n",ret);
    p(b,ret==0?C_OK:C_WARN);
}


static void cmd_win(int argc, char** argv){
    (void)argc;
    (void)argv;
    nl();
    p("  VGA text mode only — window manager disabled.\n", C_DIM);
    return;
}

static void register_all(){
    // System
    shell_register_cmd("help",     "List commands",           "help [cmd]",        cmd_help);
    shell_register_cmd("clear",    "Clear screen",            "clear",             cmd_clear);
    shell_register_cmd("cls",      "Clear screen",            "cls",               cmd_cls);
    shell_register_cmd("about",    "Display system info",     "about",             cmd_about);
    shell_register_cmd("whoami",   "Display current user",    "whoami",            cmd_whoami);
    shell_register_cmd("hostname", "Display machine name",    "hostname",          cmd_hostname);
    shell_register_cmd("history",  "Show command history",    "history",           cmd_history);
    shell_register_cmd("welcome",  "Display welcome screen",  "welcome",           cmd_welcome);
    shell_register_cmd("dashboard","System summary",          "dashboard",         cmd_dashboard);
    shell_register_cmd("logout",   "End shell session",       "logout",            cmd_logout);
    shell_register_cmd("quit",     "Quit current shell",      "quit",              cmd_quit);
    shell_register_cmd("env",      "Show environment",        "env",               cmd_env);
    shell_register_cmd("export",   "Set environment vars",    "export NAME=value", cmd_export);
    shell_register_cmd("alias",    "Create command aliases",  "alias [name value]", cmd_alias);
    shell_register_cmd("unalias",  "Remove command alias",    "unalias <name>",    cmd_unalias);
    shell_register_cmd("head",     "Print first lines",       "head [-n N] <file>", cmd_head);
    shell_register_cmd("tail",     "Print last lines",        "tail [-n N] <file>", cmd_tail);
    shell_register_cmd("grep",     "Search text in file",     "grep <pattern> <file>", cmd_grep);
    shell_register_cmd("find",     "Find entries in dir",     "find <path> [pattern]", cmd_find);
    shell_register_cmd("neofetch", "Display system banner",   "neofetch",          cmd_neofetch);
    shell_register_cmd("sysinfo",  "System information",      "sysinfo",           cmd_sysinfo);
    shell_register_cmd("uname",    "OS name",                 "uname [-a]",        cmd_uname);
    shell_register_cmd("ver",      "Version string",          "ver",               cmd_ver);
    shell_register_cmd("uptime",   "System uptime",           "uptime",            cmd_uptime);
    shell_register_cmd("date",     "Date and time",           "date",              cmd_date);
    shell_register_cmd("reboot",   "Restart system",          "reboot",            cmd_reboot);
    shell_register_cmd("shutdown", "Power off",               "shutdown",          cmd_shutdown);
    // Files
    shell_register_cmd("ls",     "List directory",           "ls [path]",         cmd_ls);
    shell_register_cmd("ll",     "Long list directory",      "ll [path]",         cmd_ls);
    shell_register_cmd("dir",    "List directory",           "dir [path]",        cmd_dir);
    shell_register_cmd("cd",     "Change directory",         "cd <path>",         cmd_cd);
    shell_register_cmd("pwd",    "Working directory",        "pwd",               cmd_pwd);
    shell_register_cmd("mkdir",  "Create directory",         "mkdir <n>",         cmd_mkdir);
    shell_register_cmd("cat",    "Print file",               "cat <file>",        cmd_cat);
    shell_register_cmd("write",  "Write to file",            "write <f> <text>",  cmd_write);
    shell_register_cmd("touch",  "Create empty file",        "touch <file>",      cmd_touch);
    shell_register_cmd("rm",     "Remove file or directory", "rm [-r] <path>",    cmd_rm);
    shell_register_cmd("rmdir", "Remove empty directory",   "rmdir <dir>",       cmd_rmdir);
    shell_register_cmd("lx",    "Run .lx script / show docs","lx [file.lx]",     cmd_lx);
    shell_register_cmd("action","Run ACTION .lx script",    "action <file.lx>",  cmd_action);
    shell_register_cmd("win",   "Window management",        "win [new|N|close]", cmd_win);
    shell_register_cmd("cp",     "Copy file",                "cp <src> <dst>",    cmd_cp);
    shell_register_cmd("mv",     "Move file",                "mv <src> <dst>",    cmd_mv);
    shell_register_cmd("stat",   "File info",                "stat <path>",       cmd_stat);
    shell_register_cmd("tree",   "Directory tree",           "tree [path]",       cmd_tree);
    // Disk
    shell_register_cmd("disk",   "Disk/ATA status",          "disk",              cmd_disk);
    shell_register_cmd("df",     "Filesystem usage",         "df",                cmd_df);
    shell_register_cmd("mkfs",   "Format drive LagFS",       "mkfs [drv] [lbl]",  cmd_mkfs);
    shell_register_cmd("mount",  "Mount LagFS",              "mount [drive]",     cmd_mount);
    shell_register_cmd("umount", "Unmount",                  "umount",            cmd_umount);
    shell_register_cmd("sync",   "Flush to disk",            "sync",              cmd_sync);
    shell_register_cmd("dls",    "Disk directory list",      "dls [path]",        cmd_dls);
    shell_register_cmd("dcat",   "Print disk file",          "dcat <path>",       cmd_dcat);
    shell_register_cmd("dwrite", "Write disk file",          "dwrite <p> <txt>",  cmd_dwrite);
    shell_register_cmd("drm",    "Remove disk file",         "drm <path>",        cmd_drm);
    shell_register_cmd("save",   "VFS → disk",               "save <vfs> [disk]", cmd_save);
    shell_register_cmd("load",   "Disk → VFS",               "load <disk> [vfs]", cmd_load);
    // Memory
    shell_register_cmd("mem",    "Memory usage",             "mem",               cmd_mem);
    shell_register_cmd("memmap", "Memory map",               "memmap",            cmd_memmap);
    shell_register_cmd("free",   "Free RAM",                 "free",              cmd_free);
    shell_register_cmd("heap",   "Heap stats",               "heap",              cmd_heap);
    shell_register_cmd("memtest","Heap integrity test",      "memtest",           cmd_memtest);
    shell_register_cmd("hexdump","Hex dump memory",          "hexdump <addr> [n]",cmd_hexdump);
    // Process
    shell_register_cmd("ps",     "List tasks",               "ps",                cmd_ps);
    shell_register_cmd("tasks",  "List tasks",               "tasks",             cmd_tasks);
    shell_register_cmd("kill",   "Kill task",                "kill <pid>",        cmd_kill);
    shell_register_cmd("top",    "Live task view",           "top",               cmd_top);
    // Tools
    shell_register_cmd("edit",   "Open text editor",         "edit [file]",       cmd_edit);
    shell_register_cmd("new",    "New file in editor",       "new <file>",        cmd_new);
    shell_register_cmd("exec",   "Execute LBin file",        "exec <file>",       cmd_exec);
    shell_register_cmd("run",    "Run file",                 "run <file>",        cmd_run);
    shell_register_cmd("proc",   "Current process info",     "proc",              cmd_proc);
    shell_register_cmd("echo",   "Print text",               "echo <text>",       cmd_echo);
    shell_register_cmd("calc",   "Calculator",               "calc <n> <op> <n>", cmd_calc);
    shell_register_cmd("rand",   "Random number",            "rand [max]",        cmd_rand);
    shell_register_cmd("color",  "Set colours",              "color [fg] [bg]",   cmd_color);
    shell_register_cmd("banner", "ASCII banner",             "banner",            cmd_banner);
    shell_register_cmd("usage",  "Show command usage",        "usage [cmd]",       cmd_usage);
}

// ═══════════════════════════════════════════════════════════════
// EXECUTE
// ═══════════════════════════════════════════════════════════════
void shell_execute(const char* line){
    if(!line||!*line) return;
    char buf[SHELL_CMD_MAX]; strncpy(buf,line,SHELL_CMD_MAX);
    str_trim(buf); if(!*buf) return;

    // Save history (no consecutive duplicates)
    if(!nhist||strcmp(hist[nhist-1],buf)){
        if(nhist>=HIST){
            for(int i=0;i<HIST-1;i++) strncpy(hist[i],hist[i+1],SHELL_CMD_MAX);
            nhist=HIST-1;
        }
        strncpy(hist[nhist++],buf,SHELL_CMD_MAX);
    }

    if(shell_expand_alias(buf, sizeof(buf))) {
        str_trim(buf);
        if(!*buf) return;
    }

    // Tokenise
    char tokbuf[SHELL_CMD_MAX]; strncpy(tokbuf,buf,SHELL_CMD_MAX);
    char* argv[SHELL_ARGS_MAX]; int argc=str_split(tokbuf,' ',argv,SHELL_ARGS_MAX);
    if(!argc) return;

    for(int i=0;i<ncmds;i++) if(!strcmp(cmds[i].name,argv[0])){
        cmds[i].handler(argc,argv); return;
    }

    // Not found — suggest similar
    p("\n  '",C_ERR); p(argv[0],C_ERR); p("' not found.\n",C_ERR);
    bool any=false; char sug[128]="  Similar: ";
    for(int i=0;i<ncmds;i++) if(cmds[i].name[0]==argv[0][0]){
        strncat(sug,cmds[i].name,sizeof(sug)-strlen(sug)-3);
        strcat(sug,"  "); any=true;
    }
    if(any){p(sug,C_DIM);nl();}
    p("  Type 'help' for all commands.\n",C_DIM);
}


// ═══════════════════════════════════════════════════════════════
// INIT & MAIN LOOP
// ═══════════════════════════════════════════════════════════════
void shell_init(){
    ncmds=0; nhist=0; naliases=0; nenvs=0;
    shell_set_env("USER", shell_user);
    shell_set_env("HOST", shell_host);
    shell_set_env("PWD", "/");
    shell_set_env("HOME", "/home");
    shell_set_alias("ll", "ls -l");
    shell_set_alias("la", "ls -la");
    shell_set_alias("l", "ls");
    shell_set_alias("..", "cd ..");
    register_all();
}

void shell_run(){
    char line[SHELL_CMD_MAX];

    vga_clear();
    vga_set_color(VGA_BLUE,VGA_LIGHT_GREY);

    cmd_banner(0,nullptr);
    p("  System ready\n", C_OK);
    char wb[96];
    snprintf(wb,sizeof(wb),"  Disk: %s  •  RAM: %uKB free  •  Type 'help' for commands\n",
        lagfs_mounted()?"LagFS mounted":"No disk - attach VDI for persistence",
        (unsigned)(pmm_get_total_memory()-pmm_get_used_memory()));
    p(wb,C_DIM);
    p("  Shortcuts: TAB=complete  •  UP/DOWN=history  •  PgUp/PgDn=scroll  •  Ctrl+C=cancel\n",C_DIM);
    nl();
    p("  Tip: try 'welcome', 'dashboard', 'neofetch', or 'ls -la'\n", C_DIM);
    cmd_welcome(0,nullptr);

    vfs_node* motd=vfs_find("/etc/motd");
    if(motd&&motd->data&&motd->size){
        nl(); for(uint32_t i=0;i<motd->size;i++) vga_putchar((char)motd->data[i]); nl();
    }

    while(true){
        shell_print_prompt();
        do_readline(line,SHELL_CMD_MAX);
        shell_execute(line);
    }
}
