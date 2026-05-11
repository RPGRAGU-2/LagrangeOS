// ============================================================
// Lagrange OS - LX Interpreter
// .lx = Lagrange Executable script (shell + scripting language)
// ============================================================
#include "../include/lx.h"
#include "../include/vfs.h"
#include "../include/vga.h"
#include "../include/keyboard.h"
#include "../include/kstring.h"
#include "../include/memory.h"
#include "../include/timer.h"
#include "../include/shell.h"

// ── Theme ─────────────────────────────────────────────────────
#define LC_OUT   vga_attr(VGA_BLUE,       VGA_LIGHT_GREY)
#define LC_ERR   vga_attr(VGA_RED,        VGA_LIGHT_GREY)
#define LC_WARN  vga_attr(VGA_BROWN,      VGA_LIGHT_GREY)
#define LC_HEAD  vga_attr(VGA_WHITE,      VGA_BLUE)
#define LC_DIM   vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY)
#define LC_OK    vga_attr(VGA_GREEN,      VGA_LIGHT_GREY)

static lx_state* LX = nullptr;

// ── Output helpers ────────────────────────────────────────────
static void lx_out(const char* s, uint8_t attr=LC_OUT) { vga_puts_color(s, attr); }
static void lx_nl()  { vga_putchar('\n'); }
static void lx_err(const char* msg) {
    char b[128]; snprintf(b,sizeof(b),"  LX ERROR (line %d): %s\n",LX->ip+1,msg);
    lx_out(b, LC_ERR);
    LX->do_exit = true; LX->exit_code = 1;
}

// ── Variable helpers ──────────────────────────────────────────
static lx_var* find_var(const char* name) {
    for (int i = 0; i < LX_MAX_VARS; i++)
        if (LX->vars[i].used && !strcmp(LX->vars[i].name, name))
            return &LX->vars[i];
    return nullptr;
}

static void set_var(const char* name, const char* val) {
    // Update existing
    for (int i = 0; i < LX_MAX_VARS; i++) {
        if (LX->vars[i].used && !strcmp(LX->vars[i].name, name)) {
            strncpy(LX->vars[i].val, val, LX_VAR_VAL-1);
            return;
        }
    }
    // New slot
    for (int i = 0; i < LX_MAX_VARS; i++) {
        if (!LX->vars[i].used) {
            LX->vars[i].used = true;
            strncpy(LX->vars[i].name, name, LX_VAR_NAME-1);
            strncpy(LX->vars[i].val,  val,  LX_VAR_VAL-1);
            return;
        }
    }
    lx_err("Too many variables");
}

static const char* get_var(const char* name) {
    // Positional args $0..$9
    if (name[0] >= '0' && name[0] <= '9' && !name[1])
        return LX->args[name[0]-'0'];
    if (!strcmp(name,"#")) { static char nb[8]; snprintf(nb,sizeof(nb),"%d",LX->argc); return nb; }
    if (!strcmp(name,"?")) { static char eb[8]; snprintf(eb,sizeof(eb),"%d",LX->last_exit); return eb; }
    lx_var* v = find_var(name);
    return v ? v->val : "";
}

// ── Variable expansion: replace $VAR in string ───────────────
static void expand(const char* in, char* out, int maxlen) {
    int oi = 0;
    for (const char* p = in; *p && oi < maxlen-1; p++) {
        if (*p == '$') {
            p++;
            char vname[LX_VAR_NAME]; int vi = 0;
            // $VAR or ${VAR}
            bool braced = (*p == '{');
            if (braced) p++;
            while (*p && ((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_') && vi < LX_VAR_NAME-1)
                vname[vi++] = *p++;
            vname[vi] = 0;
            if (braced && *p == '}') p++;
            else p--; // back up one since for loop will p++
            const char* val = get_var(vname);
            while (*val && oi < maxlen-1) out[oi++] = *val++;
        } else {
            out[oi++] = *p;
        }
    }
    out[oi] = 0;
}

// ── Tokenise a line into argv[] ───────────────────────────────
static int tokenise(const char* line, char argv[][LX_VAR_VAL], int maxargs) {
    char exp[LX_LINE_LEN];
    expand(line, exp, sizeof(exp));
    int argc = 0;
    const char* p = exp;
    while (*p && argc < maxargs) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        int ai = 0;
        bool quoted = (*p == '"');
        if (quoted) p++;
        while (*p && ai < LX_VAR_VAL-1) {
            if (quoted && *p == '"') { p++; break; }
            if (!quoted && (*p == ' ' || *p == '\t')) break;
            argv[argc][ai++] = *p++;
        }
        argv[argc][ai] = 0;
        argc++;
    }
    return argc;
}

// ── Condition evaluation ──────────────────────────────────────
// Supports: eq ne lt gt le ge (string and numeric)
// Also: -f /path  -d /path  -z str  -n str  true  false
static bool eval_cond(char argv[][LX_VAR_VAL], int argc) {
    if (argc == 0) return false;
    if (!strcmp(argv[0],"true"))  return true;
    if (!strcmp(argv[0],"false")) return false;
    if (argc >= 1 && !strcmp(argv[0],"-f")) { // file exists
        vfs_node* n=vfs_find(argv[1]); return n && n->type==VFS_FILE;
    }
    if (argc >= 1 && !strcmp(argv[0],"-d")) { // dir exists
        vfs_node* n=vfs_find(argv[1]); return n && n->type==VFS_DIRECTORY;
    }
    if (argc >= 2 && !strcmp(argv[0],"-z")) return strlen(argv[1])==0;
    if (argc >= 2 && !strcmp(argv[0],"-n")) return strlen(argv[1])>0;
    if (argc >= 3) {
        const char* a = argv[0]; const char* op = argv[1]; const char* b = argv[2];
        int na=atoi(a), nb=atoi(b);
        if (!strcmp(op,"eq")||!strcmp(op,"==")) return !strcmp(a,b);
        if (!strcmp(op,"ne")||!strcmp(op,"!=")) return  strcmp(a,b)!=0;
        if (!strcmp(op,"lt")||!strcmp(op,"<"))  return na<nb;
        if (!strcmp(op,"gt")||!strcmp(op,">"))  return na>nb;
        if (!strcmp(op,"le")||!strcmp(op,"<=")) return na<=nb;
        if (!strcmp(op,"ge")||!strcmp(op,">=")) return na>=nb;
    }
    return atoi(argv[0]) != 0;
}

// ── Find matching end/done/fi for a block start ───────────────
static int find_block_end(int start_line, const char* start_kw) {
    int depth = 1;
    for (int i = start_line + 1; i < LX->nlines; i++) {
        char a0[64]; char buf[LX_LINE_LEN]; strncpy(buf,LX->lines[i],LX_LINE_LEN-1);
        str_trim(buf); if (!buf[0]||buf[0]=='#') continue;
        char tmp[16][LX_VAR_VAL];
        int n = tokenise(buf,tmp,16);
        if (!n) continue;
        strncpy(a0,tmp[0],63);
        if (!strcmp(a0,"if")||!strcmp(a0,"while")||!strcmp(a0,"for")||!strcmp(a0,"fn")) depth++;
        if (!strcmp(a0,"end")||!strcmp(a0,"fi")||!strcmp(a0,"done")) { if(--depth==0) return i; }
    }
    return -1;
}

// ── Execute one line ──────────────────────────────────────────
static void exec_line(const char* raw_line) {
    if (LX->do_exit) return;

    char line[LX_LINE_LEN]; strncpy(line,raw_line,LX_LINE_LEN-1);
    str_trim(line);
    if (!line[0] || line[0]=='#') return; // blank or comment

    char argv[16][LX_VAR_VAL];
    int argc = tokenise(line, argv, 16);
    if (!argc) return;

    const char* cmd = argv[0];

    // ── Control flow ───────────────────────────────────────
    if (!strcmp(cmd,"if")) {
        // if COND; then  (or just: if COND)
        // Find condition args (strip trailing "then" and ";" if present)
        char cond_args[16][LX_VAR_VAL];
        int cargc = 0;
        for (int i=1;i<argc;i++) {
            if (!strcmp(argv[i],"then")||!strcmp(argv[i],";")) break;
            strncpy(cond_args[cargc++][0]<LX_VAR_VAL?cond_args[cargc]:cond_args[cargc],argv[i],LX_VAR_VAL-1);
            // Fix: just copy directly
        }
        // Simple: eval_cond using argv[1..n-1]
        char ca[8][LX_VAR_VAL];
        int cn=0;
        for(int i=1;i<argc&&!(!strcmp(argv[i],"then")||!strcmp(argv[i],";"));i++)
            strncpy(ca[cn++],argv[i],LX_VAR_VAL-1);
        bool cond = eval_cond(ca, cn);
        if (!cond) {
            // Skip to else/end
            int depth=1;
            while (LX->ip+1 < LX->nlines) {
                LX->ip++;
                char tmp[LX_LINE_LEN]; strncpy(tmp,LX->lines[LX->ip],LX_LINE_LEN-1); str_trim(tmp);
                char ta[8][LX_VAR_VAL]; int tn=tokenise(tmp,ta,8);
                if(!tn) continue;
                if(!strcmp(ta[0],"if")||!strcmp(ta[0],"while")||!strcmp(ta[0],"for")) depth++;
                if(depth==1&&(!strcmp(ta[0],"else")||!strcmp(ta[0],"elif"))) break;
                if(!strcmp(ta[0],"end")||!strcmp(ta[0],"fi")) { if(--depth==0) break; }
            }
        }
        return;
    }

    if (!strcmp(cmd,"else")||!strcmp(cmd,"elif")) {
        // We hit else while executing true branch - skip to end
        int depth=1;
        while (LX->ip+1 < LX->nlines) {
            LX->ip++;
            char tmp[LX_LINE_LEN]; strncpy(tmp,LX->lines[LX->ip],LX_LINE_LEN-1); str_trim(tmp);
            char ta[8][LX_VAR_VAL]; int tn=tokenise(tmp,ta,8);
            if(!tn) continue;
            if(!strcmp(ta[0],"if")||!strcmp(ta[0],"while")||!strcmp(ta[0],"for")) depth++;
            if(!strcmp(ta[0],"end")||!strcmp(ta[0],"fi")) { if(--depth==0) break; }
        }
        return;
    }

    if (!strcmp(cmd,"end")||!strcmp(cmd,"fi")||!strcmp(cmd,"then")) return; // handled by if/while

    if (!strcmp(cmd,"while")) {
        char ca[8][LX_VAR_VAL]; int cn=0;
        for(int i=1;i<argc&&!(!strcmp(argv[i],"do")||!strcmp(argv[i],";"));i++)
            strncpy(ca[cn++],argv[i],LX_VAR_VAL-1);
        int loop_start = LX->ip;
        int loop_limit = 10000;
        while (eval_cond(ca,cn) && !LX->do_exit && --loop_limit > 0) {
            int saved_ip = LX->ip;
            LX->ip = loop_start + 1;
            while (LX->ip < LX->nlines && !LX->do_exit) {
                char tmp[LX_LINE_LEN]; strncpy(tmp,LX->lines[LX->ip],LX_LINE_LEN-1); str_trim(tmp);
                char ta[4][LX_VAR_VAL]; int tn=tokenise(tmp,ta,4);
                if(tn&&(!strcmp(ta[0],"end")||!strcmp(ta[0],"done"))) break;
                exec_line(LX->lines[LX->ip]); LX->ip++;
            }
            // Re-expand condition
            char exp_line[LX_LINE_LEN]; snprintf(exp_line,sizeof(exp_line),"while %s",line+6);
            argc = tokenise(exp_line, argv, 16);
            cn=0; for(int i=1;i<argc&&!(!strcmp(argv[i],"do")||!strcmp(argv[i],";"));i++)
                strncpy(ca[cn++],argv[i],LX_VAR_VAL-1);
        }
        if (loop_limit<=0) lx_err("while: iteration limit (10000) reached");
        // Skip to matching end
        int end = find_block_end(loop_start,"while");
        if (end>=0) LX->ip = end;
        return;
    }

    if (!strcmp(cmd,"for")) {
        // for VAR in item1 item2 ...; do
        if (argc < 4) { lx_err("for: syntax: for VAR in items... do"); return; }
        const char* var_name = argv[1];
        // collect items (skip argv[2]="in", stop at "do" or ";")
        char items[16][LX_VAR_VAL]; int nitems=0;
        for(int i=3;i<argc&&!(!strcmp(argv[i],"do")||!strcmp(argv[i],";"))&&nitems<16;i++)
            strncpy(items[nitems++],argv[i],LX_VAR_VAL-1);
        int loop_start = LX->ip;
        for (int fi=0; fi<nitems && !LX->do_exit; fi++) {
            set_var(var_name, items[fi]);
            LX->ip = loop_start + 1;
            while (LX->ip < LX->nlines && !LX->do_exit) {
                char tmp[LX_LINE_LEN]; strncpy(tmp,LX->lines[LX->ip],LX_LINE_LEN-1); str_trim(tmp);
                char ta[4][LX_VAR_VAL]; int tn=tokenise(tmp,ta,4);
                if(tn&&(!strcmp(ta[0],"end")||!strcmp(ta[0],"done"))) break;
                exec_line(LX->lines[LX->ip]); LX->ip++;
            }
        }
        int end = find_block_end(loop_start,"for");
        if (end>=0) LX->ip = end;
        return;
    }

    if (!strcmp(cmd,"fn")) {
        // fn name — register function, skip body
        if (argc < 2) { lx_err("fn: missing name"); return; }
        for (int i=0;i<LX_MAX_FUNCS;i++) {
            if (!LX->funcs[i].used) {
                LX->funcs[i].used = true;
                strncpy(LX->funcs[i].name, argv[1], LX_FUNC_NAME-1);
                LX->funcs[i].start_line = LX->ip;
                break;
            }
        }
        int end = find_block_end(LX->ip, "fn");
        if (end>=0) LX->ip = end;
        return;
    }

    if (!strcmp(cmd,"call")) {
        if (argc < 2) { lx_err("call: missing function name"); return; }
        for (int i=0;i<LX_MAX_FUNCS;i++) {
            if (LX->funcs[i].used && !strcmp(LX->funcs[i].name, argv[1])) {
                if (LX->call_depth >= LX_STACK_DEPTH) { lx_err("call stack overflow"); return; }
                LX->call_stack[LX->call_depth++] = LX->ip;
                int saved_ip = LX->ip;
                LX->ip = LX->funcs[i].start_line + 1;
                while (LX->ip < LX->nlines && !LX->do_exit) {
                    char tmp[LX_LINE_LEN]; strncpy(tmp,LX->lines[LX->ip],LX_LINE_LEN-1); str_trim(tmp);
                    char ta[4][LX_VAR_VAL]; int tn=tokenise(tmp,ta,4);
                    if(tn&&!strcmp(ta[0],"end")) break;
                    exec_line(LX->lines[LX->ip]); LX->ip++;
                }
                LX->ip = LX->call_stack[--LX->call_depth];
                return;
            }
        }
        char b[64]; snprintf(b,sizeof(b),"call: unknown function '%s'",argv[1]);
        lx_err(b); return;
    }

    // ── Built-in commands ──────────────────────────────────
    if (!strcmp(cmd,"echo")) {
        for (int i=1;i<argc;i++) { if(i>1)vga_putchar(' '); lx_out(argv[i]); }
        lx_nl(); return;
    }

    if (!strcmp(cmd,"print")) { // alias for echo with no newline
        for (int i=1;i<argc;i++) { if(i>1)vga_putchar(' '); lx_out(argv[i]); }
        return;
    }

    if (!strcmp(cmd,"set")) {
        if (argc < 3) { lx_err("set: set VAR value"); return; }
        set_var(argv[1], argv[2]); return;
    }

    if (!strcmp(cmd,"let")) {
        // let VAR = expr (simple arithmetic)
        if (argc < 4) { lx_err("let: let VAR = expr"); return; }
        int a=atoi(argv[3]), b=argc>5?atoi(argv[5]):0;
        int result = a;
        if (argc >= 6) {
            const char* op=argv[4];
            if(!strcmp(op,"+"))result=a+b;
            else if(!strcmp(op,"-"))result=a-b;
            else if(!strcmp(op,"*"))result=a*b;
            else if(!strcmp(op,"/")&&b)result=a/b;
            else if(!strcmp(op,"%")&&b)result=a%b;
        }
        char vb[32]; snprintf(vb,sizeof(vb),"%d",result);
        set_var(argv[1],vb); return;
    }

    if (!strcmp(cmd,"unset")) {
        if (argc<2) return;
        for(int i=0;i<LX_MAX_VARS;i++)
            if(LX->vars[i].used&&!strcmp(LX->vars[i].name,argv[1]))
                { LX->vars[i].used=false; return; }
        return;
    }

    if (!strcmp(cmd,"read")) {
        if (argc<2){lx_err("read: read VARNAME");return;}
        char buf[LX_VAR_VAL]; keyboard_readline(buf,LX_VAR_VAL,true);
        set_var(argv[1],buf); return;
    }

    if (!strcmp(cmd,"sleep")) {
        if (argc<2) return;
        uint32_t ms=(uint32_t)atoi(argv[1]);
        timer_sleep(ms); return;
    }

    if (!strcmp(cmd,"exit")) {
        LX->do_exit=true; LX->exit_code=(argc>=2)?atoi(argv[1]):0; return;
    }

    if (!strcmp(cmd,"return")) {
        // return from function (treated as exit from current call frame)
        LX->ip = LX->nlines; return;
    }

    if (!strcmp(cmd,"include")) {
        if (argc<2){lx_err("include: include /path/file.lx");return;}
        // Load and execute included file
        char inc_path[256]; strncpy(inc_path,argv[1],255);
        int saved_rc = lx_run(inc_path, 0, nullptr);
        LX->last_exit = saved_rc;
        return;
    }

    if (!strcmp(cmd,"write_file")||!strcmp(cmd,"writef")) {
        // write_file /path content
        if (argc<3){lx_err("write_file <path> <content>");return;}
        // Join remaining args as content
        char content[512]="";
        for(int i=2;i<argc;i++){if(i>2)strcat(content," ");strncat(content,argv[i],sizeof(content)-strlen(content)-1);}
        if(!vfs_create(argv[2],content)){lx_err("write_file: failed");return;}
        return;
    }

    if (!strcmp(cmd,"read_file")||!strcmp(cmd,"readf")) {
        if (argc<3){lx_err("read_file VARNAME /path");return;}
        vfs_node* f=vfs_find(argv[2]);
        if(!f||f->type!=VFS_FILE){lx_err("read_file: not found");return;}
        char content[LX_VAR_VAL]="";
        if(f->data&&f->size){
            uint32_t sz=f->size<LX_VAR_VAL-1?f->size:LX_VAR_VAL-1;
            memcpy(content,f->data,sz); content[sz]=0;
        }
        set_var(argv[1],content); return;
    }

    if (!strcmp(cmd,"mkdir")) {
        if(argc<2){lx_err("mkdir <path>");return;}
        if(!vfs_mkdir(argv[1])){lx_err("mkdir: failed");return;}
        return;
    }

    if (!strcmp(cmd,"rm")) {
        if(argc<2){lx_err("rm <path>");return;}
        vfs_node* f=vfs_find(argv[1]);
        if(!f){lx_err("rm: not found");return;}
        vfs_delete(f); return;
    }

    if (!strcmp(cmd,"color")) {
        if(argc>=3) vga_set_color((uint8_t)atoi(argv[1])&0xF,(uint8_t)atoi(argv[2])&0xF);
        return;
    }

    if (!strcmp(cmd,"clear")) { vga_clear(); vga_set_color(VGA_BLUE,VGA_LIGHT_GREY); return; }

    if (!strcmp(cmd,"env")) {
        // Print all variables
        for(int i=0;i<LX_MAX_VARS;i++)
            if(LX->vars[i].used){
                char b[128]; snprintf(b,sizeof(b),"  %s=%s\n",LX->vars[i].name,LX->vars[i].val);
                lx_out(b);
            }
        return;
    }

    // ── @ prefix: run shell command ───────────────────────
    if (cmd[0]=='@') {
        shell_execute(line+1);
        return;
    }

    // ── Try as shell command ───────────────────────────────
    shell_execute(line);
}

// ── Main runner ───────────────────────────────────────────────
int lx_run(const char* path, int argc, const char** argv) {
    // Load file from VFS
    vfs_node* f = vfs_find(path);
    if (!f || f->type != VFS_FILE) {
        vga_puts_color("  lx: file not found\n", LC_ERR);
        return 1;
    }
    if (!f->data || !f->size) {
        vga_puts_color("  lx: empty file\n", LC_WARN);
        return 0;
    }

    // Print header
    char hdr[80]; snprintf(hdr,sizeof(hdr),"  lx: running %s\n",path);
    vga_puts_color(hdr, LC_DIM);

    // Allocate state on heap to avoid stack overflow
    lx_state* state = (lx_state*)kmalloc(sizeof(lx_state));
    if (!state) { vga_puts_color("  lx: out of memory\n", LC_ERR); return 1; }
    memset(state, 0, sizeof(lx_state));
    LX = state;

    strncpy(LX->path, path, 255);
    LX->running = true;

    // Store args
    strncpy(LX->args[0], path, LX_VAR_VAL-1);
    LX->argc = argc;
    for (int i = 0; i < argc && i < 9; i++)
        strncpy(LX->args[i+1], argv[i], LX_VAR_VAL-1);

    // Split source into lines
    const char* src = (const char*)f->data;
    uint32_t src_len = f->size;
    uint32_t li = 0;
    LX->nlines = 0;
    for (uint32_t i = 0; i <= src_len && LX->nlines < LX_MAX_LINES-1; i++) {
        if (i == src_len || src[i] == '\n') {
            uint32_t len = i - li;
            if (len >= LX_LINE_LEN) len = LX_LINE_LEN-1;
            memcpy(LX->lines[LX->nlines], src + li, len);
            LX->lines[LX->nlines][len] = 0;
            LX->nlines++;
            li = i + 1;
        }
    }

    // Execute lines
    LX->ip = 0;
    while (LX->ip < LX->nlines && !LX->do_exit) {
        exec_line(LX->lines[LX->ip]);
        LX->ip++;
    }

    int ret = LX->exit_code;
    kfree(state);
    LX = nullptr;
    return ret;
}

int lx_exec_string(const char* code, int argc, const char** argv) {
    // Write to a temp VFS file and run it
    vfs_create("/tmp/._lx_tmp", code);
    int r = lx_run("/tmp/._lx_tmp", argc, argv);
    vfs_node* tmp = vfs_find("/tmp/._lx_tmp");
    if (tmp) vfs_delete(tmp);
    return r;
}

// ── Documentation ─────────────────────────────────────────────
void lx_print_docs() {
    uint8_t H = vga_attr(VGA_WHITE,  VGA_BLUE);
    uint8_t O = vga_attr(VGA_BLUE,   VGA_LIGHT_GREY);
    uint8_t D = vga_attr(VGA_DARK_GREY, VGA_LIGHT_GREY);
    uint8_t K = vga_attr(VGA_GREEN,  VGA_LIGHT_GREY);

    auto head = [&](const char* t){ vga_fill_rect(0,vga_get_row(),VGA_WIDTH,1,H); vga_puts_at(t,H,2,vga_get_row()); vga_putchar('\n'); };
    auto line = [&](const char* k, const char* v){
        char b[80]; snprintf(b,sizeof(b),"  %-22s %s\n",k,v);
        vga_puts_color(k[0]=='#'?b:b, k[0]==' '?D:O);
        // simpler:
        vga_puts_color("  ",D);
        vga_puts_color(k,K);
        vga_puts_color("  ",D);
        vga_puts_color(v,O);
        vga_putchar('\n');
    };

    vga_putchar('\n');
    head("  LX — Lagrange Executable Script Language  ");
    vga_putchar('\n');
    vga_puts_color("  .lx files are scripts for Lagrange OS (like .sh on Linux, .bat on Windows)\n",O);
    vga_puts_color("  Run: exec myscript.lx   or   lx myscript.lx\n\n",D);

    head("  SYNTAX  ");
    vga_puts_color("  # comment             Lines starting with # are ignored\n",D);
    vga_puts_color("  $VAR  or  ${VAR}      Variable expansion\n",O);
    vga_puts_color("  $0..$9                Positional arguments ($0 = script path)\n",O);
    vga_puts_color("  $#                    Argument count\n",O);
    vga_puts_color("  $?                    Exit code of last command\n",O);
    vga_putchar('\n');

    head("  COMMANDS  ");
    const char* cmds[][2] = {
        {"echo TEXT",          "Print text with newline"},
        {"print TEXT",         "Print text without newline"},
        {"set VAR VALUE",      "Set a variable"},
        {"let VAR = N op M",   "Integer arithmetic (+ - * / %)"},
        {"unset VAR",          "Delete a variable"},
        {"read VAR",           "Read a line from keyboard into VAR"},
        {"sleep MS",           "Sleep for MS milliseconds"},
        {"exit [CODE]",        "Exit script with optional code"},
        {"return",             "Return from current function"},
        {"include /path.lx",   "Execute another .lx file"},
        {"mkdir /path",        "Create directory"},
        {"rm /path",           "Remove file or directory"},
        {"write_file /p text", "Write text to a VFS file"},
        {"read_file VAR /p",   "Read file contents into VAR"},
        {"clear",              "Clear the screen"},
        {"color FG BG",        "Set terminal colours (0-15)"},
        {"env",                "Print all variables"},
        {"@shellcmd args",     "Run any shell command (ls, cat, ps...)"},
        {nullptr,nullptr}
    };
    for (int i=0; cmds[i][0]; i++) {
        char b[80]; snprintf(b,sizeof(b),"  %-26s %s\n",cmds[i][0],cmds[i][1]);
        vga_puts_color(b, O);
    }
    vga_putchar('\n');

    head("  CONTROL FLOW  ");
    vga_puts_color("  if COND; then\n    ...\n  else\n    ...\n  end\n\n",O);
    vga_puts_color("  while COND; do\n    ...\n  end\n\n",O);
    vga_puts_color("  for VAR in a b c; do\n    ...\n  end\n\n",O);
    vga_puts_color("  fn myfunction\n    ...\n  end\n  call myfunction\n\n",O);

    head("  CONDITIONS  ");
    const char* conds[][2] = {
        {"A eq B  (or ==)",    "A equals B (string)"},
        {"A ne B  (or !=)",    "A not equal B"},
        {"A lt B  (or <)",     "A less than B (numeric)"},
        {"A gt B  (or >)",     "A greater than B"},
        {"A le B  (or <=)",    "A less or equal"},
        {"A ge B  (or >=)",    "A greater or equal"},
        {"-f /path",           "File exists"},
        {"-d /path",           "Directory exists"},
        {"-z STRING",          "String is empty"},
        {"-n STRING",          "String is not empty"},
        {"true / false",       "Always true / always false"},
        {nullptr,nullptr}
    };
    for (int i=0; conds[i][0]; i++) {
        char b[80]; snprintf(b,sizeof(b),"  %-26s %s\n",conds[i][0],conds[i][1]);
        vga_puts_color(b,O);
    }
    vga_putchar('\n');

    head("  EXAMPLE SCRIPTS  ");
    vga_puts_color("  # hello.lx\n",D);
    vga_puts_color("  set NAME Lagrange\n  echo Hello from $NAME!\n\n",O);
    vga_puts_color("  # count.lx\n",D);
    vga_puts_color("  set I 0\n  while $I lt 5; do\n    echo Count: $I\n    let I = $I + 1\n  end\n\n",O);
    vga_puts_color("  # check.lx\n",D);
    vga_puts_color("  if -f /home/notes.txt; then\n    echo File exists!\n  else\n    echo Not found.\n  end\n\n",O);
}
