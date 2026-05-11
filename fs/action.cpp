// ============================================================
// ACTION Language v2 — Compiler + VM
// Memory budget: ~63KB heap total (was 340KB)
// Keywords: spr sprn dev mov xif xelse xelif xwhile xfor xin
//           xbreak xnext xfn xsys xstate xtrue xfalse
// All statements require trailing semicolon.
// ============================================================
#include "../include/action.h"
#include "../include/vfs.h"
#include "../include/vga.h"
#include "../include/keyboard.h"
#include "../include/kstring.h"
#include "../include/memory.h"
#include "../include/timer.h"
#include "../include/shell.h"

static uint8_t AC_OUT, AC_ERR, AC_WARN, AC_OK, AC_HEAD, AC_DIM, AC_CODE;
static void init_colors() {
    AC_OUT  = vga_attr(VGA_BLUE,       VGA_LIGHT_GREY);
    AC_ERR  = vga_attr(VGA_RED,        VGA_LIGHT_GREY);
    AC_WARN = vga_attr(VGA_BROWN,      VGA_LIGHT_GREY);
    AC_OK   = vga_attr(VGA_GREEN,      VGA_LIGHT_GREY);
    AC_HEAD = vga_attr(VGA_WHITE,      VGA_BLUE);
    AC_DIM  = vga_attr(VGA_DARK_GREY,  VGA_LIGHT_GREY);
    AC_CODE = vga_attr(VGA_GREEN,      VGA_LIGHT_GREY);
}

// ─────────────────────────────────────────────────────────────
// String table
// ─────────────────────────────────────────────────────────────
int act_strtab::intern(const char* s) {
    if (!s) s = "";
    for (int i = 0; i < count; i++)
        if (!strcmp(buf + offsets[i], s)) return i;
    int len = strlen(s);
    if (used + len + 1 >= ACT_STRTAB_SIZE || count >= ACT_STRTAB_COUNT) return 0;
    offsets[count] = used;
    memcpy(buf + used, s, len + 1);
    used += (uint16_t)(len + 1);
    return count++;
}
const char* act_strtab::get(int idx) const {
    if (idx < 0 || idx >= count) return "";
    return buf + offsets[idx];
}
int act_strtab::concat(int a, int b) {
    char tmp[ACT_MAX_STR];
    snprintf(tmp, sizeof(tmp), "%s%s", get(a), get(b));
    return intern(tmp);
}
int act_strtab::from_int(int32_t v) {
    char tmp[24]; snprintf(tmp, sizeof(tmp), "%d", (int)v); return intern(tmp);
}

// ─────────────────────────────────────────────────────────────
// LEXER
// ─────────────────────────────────────────────────────────────
static struct { const char* w; act_tok_t t; } KW[] = {
    {"int",    T_KW_INT},   {"str",    T_KW_STR},    {"bool",   T_KW_BOOL},
    {"spr",    T_KW_SPR},   {"sprn",   T_KW_SPRN},   {"dev",    T_KW_DEV},
    {"xif",    T_KW_XIF},   {"xelse",  T_KW_XELSE},  {"xelif",  T_KW_XELIF},
    {"xwhile", T_KW_XWHILE},{"xfor",   T_KW_XFOR},   {"xin",    T_KW_XIN},
    {"xbreak", T_KW_XBREAK},{"xnext",  T_KW_XNEXT},
    {"xfn",    T_KW_XFN},   {"mov",    T_KW_MOV},
    {"xsys",   T_KW_XSYS},  {"xstate", T_KW_XSTATE},
    {"xtrue",  T_KW_XTRUE}, {"xfalse", T_KW_XFALSE},
    {nullptr,  T_EOF}
};

static int lex(act_compiler* C, const char* src, uint32_t len) {
    C->ntokens = 0; C->had_error = false;
    int line = 1; uint32_t i = 0;

    auto push = [&](act_tok_t t, const char* txt, int32_t iv=0) {
        if (C->ntokens >= ACT_MAX_TOKENS-1) return;
        auto& tk = C->tokens[C->ntokens++];
        tk.type=t; tk.line=(uint16_t)line; tk.ival=iv;
        strncpy(tk.text, txt, ACT_TOK_TEXT-1);
        tk.text[ACT_TOK_TEXT-1]=0;
    };

    while (i < len) {
        char c = src[i];
        if (c=='\n'){line++;i++;continue;}
        if (c==' '||c=='\t'||c=='\r'){i++;continue;}
        // Line comment
        if (c=='/'&&i+1<len&&src[i+1]=='/'){while(i<len&&src[i]!='\n')i++;continue;}
        // Block comment
        if (c=='/'&&i+1<len&&src[i+1]=='*'){
            i+=2; while(i+1<len&&!(src[i]=='*'&&src[i+1]=='/')){if(src[i]=='\n')line++;i++;}
            i+=2;continue;
        }
        // String
        if (c=='"') {
            i++; char buf[ACT_MAX_STR]; int bi=0;
            while(i<len&&src[i]!='"'&&bi<ACT_MAX_STR-1){
                if(src[i]=='\\'&&i+1<len){i++;
                    switch(src[i]){case 'n':buf[bi++]='\n';break;case 't':buf[bi++]='\t';break;
                    case '"':buf[bi++]='"';break;default:buf[bi++]='\\';buf[bi++]=src[i];break;}
                } else buf[bi++]=src[i];
                i++;
            }
            i++; buf[bi]=0; push(T_STR_LIT,buf); continue;
        }
        // Integer
        if (c>='0'&&c<='9') {
            int32_t v=0;
            while(i<len&&src[i]>='0'&&src[i]<='9') v=v*10+(src[i++]-'0');
            char nb[16]; snprintf(nb,sizeof(nb),"%d",(int)v); push(T_INT_LIT,nb,v); continue;
        }
        // Identifier / keyword
        if ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_') {
            char id[ACT_TOK_TEXT]; int ii=0;
            while(i<len&&((src[i]>='a'&&src[i]<='z')||(src[i]>='A'&&src[i]<='Z')||(src[i]>='0'&&src[i]<='9')||src[i]=='_')&&ii<ACT_TOK_TEXT-1)
                id[ii++]=src[i++];
            id[ii]=0;
            act_tok_t kw=T_IDENT;
            for(int k=0;KW[k].w;k++) if(!strcmp(KW[k].w,id)){kw=KW[k].t;break;}
            int32_t iv=(kw==T_KW_XTRUE)?1:(kw==T_KW_XFALSE)?0:0;
            push(kw,id,iv); continue;
        }
        // @ raw sys command (rest of line)
        if (c=='@') {
            i++; char raw[ACT_MAX_STR]; int ri=0;
            while(i<len&&src[i]!='\n'&&ri<ACT_MAX_STR-1) raw[ri++]=src[i++];
            raw[ri]=0; str_trim(raw); push(T_AT,raw); continue;
        }
        // Operators
        i++;
        switch(c){
            case '+': if(i<len&&src[i]=='='){i++;push(T_PLUSEQ, "+=");}else push(T_PLUS,"+"); break;
            case '-': if(i<len&&src[i]=='='){i++;push(T_MINUSEQ,"-=");}else push(T_MINUS,"-");break;
            case '*': if(i<len&&src[i]=='='){i++;push(T_STAREQ, "*=");}else push(T_STAR,"*"); break;
            case '/': if(i<len&&src[i]=='='){i++;push(T_SLASHEQ,"/=");}else push(T_SLASH,"/");break;
            case '%': push(T_PERCENT,"%"); break;
            case '=': if(i<len&&src[i]=='='){i++;push(T_EQ,"==");}else push(T_ASSIGN,"="); break;
            case '!': if(i<len&&src[i]=='='){i++;push(T_NEQ,"!=");}else push(T_NOT,"!"); break;
            case '<': if(i<len&&src[i]=='='){i++;push(T_LE,"<=");}else push(T_LT,"<"); break;
            case '>': if(i<len&&src[i]=='='){i++;push(T_GE,">=");}else push(T_GT,">"); break;
            case '&': if(i<len&&src[i]=='&'){i++;push(T_AND,"&&");} break;
            case '|': if(i<len&&src[i]=='|'){i++;push(T_OR,"||");}  break;
            case '.': if(i<len&&src[i]=='.'){i++;push(T_DOTDOT,"..");}else push(T_DOT,"."); break;
            case '{': push(T_LBRACE,"{"); break;  case '}': push(T_RBRACE,"}"); break;
            case '(': push(T_LPAREN,"("); break;  case ')': push(T_RPAREN,")"); break;
            case ';': push(T_SEMICOLON,";"); break;
            case ',': push(T_COMMA,","); break;
        }
    }
    push(T_EOF,"");
    return C->ntokens;
}

// ─────────────────────────────────────────────────────────────
// PARSER + CODE EMITTER
// ─────────────────────────────────────────────────────────────
struct P {
    act_compiler* C;
    int p; // token position

    act_var  loc[ACT_MAX_LOCALS];
    int      nloc;
    int      cur_fn;  // -1 = global

    int bp[32], nbp;   // break patches
    int cp[32], ncp;   // continue patches

    auto& tok()  { return C->tokens[p];   }
    auto& peekn(){ return C->tokens[p+1]; }
    bool  is(act_tok_t t){ return tok().type==t; }
    bool  eat(act_tok_t t){ if(is(t)){p++;return true;}return false; }
    void  need(act_tok_t t, const char* msg){
        if(!is(t)){ err(msg); return; } p++;
    }
    // Mandatory semicolon
    void semi(){
        if(!eat(T_SEMICOLON)&&!C->had_error)
            err("expected ';' at end of statement");
    }

    void err(const char* msg){
        if(C->had_error) return;
        C->had_error=true; C->error_line=tok().line;
        snprintf(C->errmsg,sizeof(C->errmsg),
            "  ACTION error (line %d): %s (at '%s')",
            (int)tok().line,msg,tok().text);
    }

    int emit(act_op_t op, int32_t oper=0){
        if(C->ncode>=ACT_MAX_BYTECODE){err("script too long");return -1;}
        C->code[C->ncode]={op,oper}; return C->ncode++;
    }
    void patch(int at, int32_t v){ if(at>=0&&at<C->ncode)C->code[at].operand=v; }
    int  here(){ return C->ncode; }
    int  si(const char* s){ return C->strtab.intern(s); }

    int floc(const char* n){for(int i=nloc-1;i>=0;i--)if(loc[i].used&&!strcmp(loc[i].name,n))return i;return -1;}
    int fglob(const char* n){for(int i=0;i<C->nglobals;i++)if(C->globals[i].used&&!strcmp(C->globals[i].name,n))return i;return -1;}
    int addloc(const char* n,act_vtype t){
        if(nloc>=ACT_MAX_LOCALS){err("too many locals");return 0;}
        strncpy(loc[nloc].name,n,ACT_NAME_LEN-1);loc[nloc].type=t;loc[nloc].used=true;return nloc++;
    }
    int addglob(const char* n,act_vtype t){
        if(C->nglobals>=ACT_MAX_VARS){err("too many globals");return 0;}
        strncpy(C->globals[C->nglobals].name,n,ACT_NAME_LEN-1);
        C->globals[C->nglobals].type=t;C->globals[C->nglobals].used=true;return C->nglobals++;
    }

    // ── Expressions (precedence climbing) ────────────────────
    void primary(){
        if(C->had_error)return;
        auto& t=tok();
        if(t.type==T_INT_LIT){emit(OP_PUSH_INT,t.ival);p++;return;}
        if(t.type==T_STR_LIT){emit(OP_PUSH_STR,si(t.text));p++;return;}
        if(t.type==T_KW_XTRUE){emit(OP_PUSH_BOOL,1);p++;return;}
        if(t.type==T_KW_XFALSE){emit(OP_PUSH_BOOL,0);p++;return;}
        if(t.type==T_KW_DEV){emit(OP_DEV);p++;return;}  // dev = input
        if(t.type==T_MINUS){p++;primary();emit(OP_NEG);return;}
        if(t.type==T_NOT)  {p++;primary();emit(OP_NOT);return;}
        if(t.type==T_LPAREN){p++;expr();need(T_RPAREN,"expected ')'");return;}
        if(t.type==T_IDENT){
            char nm[ACT_NAME_LEN];strncpy(nm,t.text,ACT_NAME_LEN-1);p++;
            if(eat(T_LPAREN)){  // function call
                int na=0;
                while(!is(T_RPAREN)&&!is(T_EOF)){expr();na++;if(is(T_COMMA))p++;}
                need(T_RPAREN,"expected ')'");
                int fi=-1;for(int i=0;i<C->nfuncs;i++)if(C->funcs[i].used&&!strcmp(C->funcs[i].name,nm)){fi=i;break;}
                if(fi<0){err("unknown function");return;}
                emit(OP_CALL,fi);return;
            }
            int li=floc(nm); if(li>=0){emit(OP_LOAD_L,li);return;}
            int gi=fglob(nm);if(gi>=0){emit(OP_LOAD_G,gi);return;}
            err("undefined variable");return;
        }
        err("unexpected token in expression");
    }
    void mul_div(){
        primary();
        while(!C->had_error){
            if(eat(T_STAR)){primary();emit(OP_MUL);}
            else if(eat(T_SLASH)){primary();emit(OP_DIV);}
            else if(eat(T_PERCENT)){primary();emit(OP_MOD);}
            else break;
        }
    }
    void add_sub(){
        mul_div();
        while(!C->had_error){
            if(eat(T_PLUS)){mul_div();emit(OP_ADD);}
            else if(eat(T_MINUS)){mul_div();emit(OP_SUB);}
            else break;
        }
    }
    void cmp(){
        add_sub();
        while(!C->had_error){
            if(eat(T_LT)){add_sub();emit(OP_LT);}
            else if(eat(T_GT)){add_sub();emit(OP_GT);}
            else if(eat(T_LE)){add_sub();emit(OP_LE);}
            else if(eat(T_GE)){add_sub();emit(OP_GE);}
            else if(eat(T_EQ)){add_sub();emit(OP_EQ);}
            else if(eat(T_NEQ)){add_sub();emit(OP_NEQ);}
            else break;
        }
    }
    void logic(){cmp();while(!C->had_error){if(eat(T_AND)){cmp();emit(OP_AND);}else if(eat(T_OR)){cmp();emit(OP_OR);}else break;}}
    void expr(){logic();}

    // ── Statements ────────────────────────────────────────────
    void var_decl(act_vtype vt){
        // type already consumed by caller
        if(!is(T_IDENT)){err("expected variable name");return;}
        char nm[ACT_NAME_LEN];strncpy(nm,tok().text,ACT_NAME_LEN-1);p++;
        int idx;
        if(cur_fn>=0) idx=addloc(nm,vt);
        else          idx=addglob(nm,vt);
        if(eat(T_ASSIGN)) expr();
        else emit(OP_PUSH_INT,0);
        if(cur_fn>=0) emit(OP_STORE_L,idx);
        else          emit(OP_STORE_G,idx);
        semi();
    }

    void stmt(){
        if(C->had_error)return;
        auto& t=tok();
        // Type declarations
        if(t.type==T_KW_INT ){p++;var_decl(VT_INT); return;}
        if(t.type==T_KW_STR ){p++;var_decl(VT_STR); return;}
        if(t.type==T_KW_BOOL){p++;var_decl(VT_BOOL);return;}
        // spr(expr);
        if(t.type==T_KW_SPR){
            p++;need(T_LPAREN,"spr(expr)");expr();need(T_RPAREN,"spr(expr)");
            emit(OP_SPR);semi();return;
        }
        // sprn(expr);
        if(t.type==T_KW_SPRN){
            p++;need(T_LPAREN,"sprn(expr)");expr();need(T_RPAREN,"sprn(expr)");
            emit(OP_SPRN);semi();return;
        }
        // mov expr;  or  mov;
        if(t.type==T_KW_MOV){
            p++;
            if(!is(T_SEMICOLON)&&!is(T_RBRACE)&&!is(T_EOF)){expr();emit(OP_MOV);}
            else emit(OP_RET);
            semi();return;
        }
        // xbreak;  xnext;
        if(t.type==T_KW_XBREAK){p++;int pp=emit(OP_JMP,0);if(nbp<32)bp[nbp++]=pp;semi();return;}
        if(t.type==T_KW_XNEXT) {p++;int pp=emit(OP_JMP,0);if(ncp<32)cp[ncp++]=pp;semi();return;}
        // xif
        if(t.type==T_KW_XIF){p++;do_if();return;}
        // xwhile
        if(t.type==T_KW_XWHILE){
            p++;int top=here();
            expr();
            need(T_LBRACE,"xwhile requires {...}");
            int jz=emit(OP_JZ,0);
            int sb=nbp,sc=ncp;
            block_body();
            for(int i=sc;i<ncp;i++)patch(cp[i],here());ncp=sc;
            emit(OP_JMP,top);patch(jz,here());
            for(int i=sb;i<nbp;i++)patch(bp[i],here());nbp=sb;
            return;
        }
        // xfor VAR xin START .. END
        if(t.type==T_KW_XFOR){
            p++;
            if(!is(T_IDENT)){err("xfor: expected variable");return;}
            char vn[ACT_NAME_LEN];strncpy(vn,tok().text,ACT_NAME_LEN-1);p++;
            need(T_KW_XIN,"xfor: expected 'xin'");
            if(!is(T_INT_LIT)){err("xfor: expected integer start");return;}
            int32_t start=tok().ival;p++;
            need(T_DOTDOT,"xfor: expected '..'");
            if(!is(T_INT_LIT)){err("xfor: expected integer end");return;}
            int32_t end=tok().ival;p++;
            need(T_LBRACE,"xfor: expected '{'");
            int vi;
            if(cur_fn>=0) vi=addloc(vn,VT_INT);
            else          vi=addglob(vn,VT_INT);
            emit(OP_PUSH_INT,start);
            if(cur_fn>=0)emit(OP_STORE_L,vi);else emit(OP_STORE_G,vi);
            int top=here();
            if(cur_fn>=0)emit(OP_LOAD_L,vi);else emit(OP_LOAD_G,vi);
            emit(OP_PUSH_INT,end);emit(OP_LT);
            int jz=emit(OP_JZ,0);
            int sb=nbp,sc=ncp;
            block_body();
            for(int i=sc;i<ncp;i++)patch(cp[i],here());ncp=sc;
            // increment
            if(cur_fn>=0)emit(OP_LOAD_L,vi);else emit(OP_LOAD_G,vi);
            emit(OP_PUSH_INT,1);emit(OP_ADD);
            if(cur_fn>=0)emit(OP_STORE_L,vi);else emit(OP_STORE_G,vi);
            emit(OP_JMP,top);patch(jz,here());
            for(int i=sb;i<nbp;i++)patch(bp[i],here());nbp=sb;
            return;
        }
        // xsys {}
        if(t.type==T_KW_XSYS){p++;sys_block();return;}
        // xstate {} inside xsys — nested logic
        if(t.type==T_KW_XSTATE){p++;need(T_LBRACE,"{");block_body();return;}
        // @ raw shell command (only inside sys)
        if(t.type==T_AT){emit(OP_PUSH_STR,si(t.text));emit(OP_XCMD);p++;return;}
        // sys built-ins: write read mkdir rm exists sleep exit
        if(t.type==T_IDENT){
            const char* nm=t.text;
            if(!strcmp(nm,"write")){
                p++;need(T_LPAREN,"write(path,content)");expr();need(T_COMMA,",");expr();need(T_RPAREN,")");
                emit(OP_XWRITE);semi();return;
            }
            if(!strcmp(nm,"read")){
                p++;need(T_LPAREN,"read(path)");expr();need(T_RPAREN,")");
                emit(OP_XREAD);semi();return;
            }
            if(!strcmp(nm,"mkdir")){
                p++;need(T_LPAREN,"mkdir(path)");expr();need(T_RPAREN,")");
                emit(OP_XMKDIR);semi();return;
            }
            if(!strcmp(nm,"rm")){
                p++;need(T_LPAREN,"rm(path)");expr();need(T_RPAREN,")");
                emit(OP_XRM);semi();return;
            }
            if(!strcmp(nm,"exists")){
                p++;need(T_LPAREN,"exists(path)");expr();need(T_RPAREN,")");
                emit(OP_XEXISTS);semi();return;
            }
            if(!strcmp(nm,"sleep")){
                p++;need(T_LPAREN,"sleep(ms)");expr();need(T_RPAREN,")");
                emit(OP_XSLEEP);semi();return;
            }
            if(!strcmp(nm,"exit")){
                p++;need(T_LPAREN,"exit(code)");expr();need(T_RPAREN,")");
                emit(OP_XEXIT);semi();return;
            }
            // Assignment or call
            if(peekn().type==T_ASSIGN||peekn().type==T_PLUSEQ||peekn().type==T_MINUSEQ||
               peekn().type==T_STAREQ||peekn().type==T_SLASHEQ){
                char name[ACT_NAME_LEN];strncpy(name,t.text,ACT_NAME_LEN-1);p++;
                act_tok_t op=tok().type;p++;
                if(op!=T_ASSIGN){
                    int li=floc(name),gi=fglob(name);
                    if(li>=0)emit(OP_LOAD_L,li);else if(gi>=0)emit(OP_LOAD_G,gi);else{err("undefined");return;}
                }
                expr();
                if(op==T_PLUSEQ)emit(OP_ADD);
                else if(op==T_MINUSEQ)emit(OP_SUB);
                else if(op==T_STAREQ)emit(OP_MUL);
                else if(op==T_SLASHEQ)emit(OP_DIV);
                int li=floc(name),gi=fglob(name);
                if(li>=0)emit(OP_STORE_L,li);else if(gi>=0)emit(OP_STORE_G,gi);else{err("undefined variable");return;}
                semi();return;
            }
            // Function call as statement
            if(peekn().type==T_LPAREN){expr();emit(OP_POP);semi();return;}
        }
        // Bare expression (discard result)
        expr();emit(OP_POP);semi();
    }

    void do_if(){
        expr();
        need(T_LBRACE,"xif requires {...}");
        int jz=emit(OP_JZ,0);
        block_body();
        if(is(T_KW_XELSE)){
            p++;int jend=emit(OP_JMP,0);patch(jz,here());
            need(T_LBRACE,"xelse requires {...}");
            block_body();patch(jend,here());
        } else if(is(T_KW_XELIF)){
            p++;int jend=emit(OP_JMP,0);patch(jz,here());do_if();patch(jend,here());
        } else {
            patch(jz,here());
        }
    }

    // { stmts } — consume braces  
    void block_body(){
        while(!is(T_RBRACE)&&!is(T_EOF)&&!C->had_error)stmt();
        need(T_RBRACE,"expected '}'");
    }

    // xsys { sys-stmts }
    void sys_block(){
        need(T_LBRACE,"xsys requires {");
        while(!is(T_RBRACE)&&!is(T_EOF)&&!C->had_error){
            auto& t=tok();
            if(t.type==T_AT){emit(OP_PUSH_STR,si(t.text));emit(OP_XCMD);p++;continue;}
            if(t.type==T_KW_SPRN){p++;need(T_LPAREN,"(");expr();need(T_RPAREN,")");emit(OP_SPRN);semi();continue;}
            if(t.type==T_KW_SPR) {p++;need(T_LPAREN,"(");expr();need(T_RPAREN,")");emit(OP_SPR); semi();continue;}
            if(t.type==T_KW_XSTATE){p++;need(T_LBRACE,"{");block_body();continue;}
            stmt();
        }
        need(T_RBRACE,"expected '}'");
    }

    void toplevel(){
        while(!is(T_EOF)&&!C->had_error){
            auto& t=tok();
            // xfn name(type param, ...) { body }
            if(t.type==T_KW_XFN){
                p++;
                if(!is(T_IDENT)){err("expected function name");return;}
                char fname[ACT_NAME_LEN];strncpy(fname,tok().text,ACT_NAME_LEN-1);p++;
                int fi=C->nfuncs;
                if(fi>=ACT_MAX_FUNCS){err("too many functions");return;}
                memset(&C->funcs[fi],0,sizeof(act_func));
                strncpy(C->funcs[fi].name,fname,ACT_NAME_LEN-1);
                C->funcs[fi].used=true;C->nfuncs++;
                int jover=emit(OP_JMP,0);
                C->funcs[fi].code_start=(int16_t)here();
                cur_fn=fi;nloc=0;
                need(T_LPAREN,"xfn: expected '('");
                while(!is(T_RPAREN)&&!is(T_EOF)){
                    act_vtype pt=VT_INT;
                    if(eat(T_KW_STR))pt=VT_STR;
                    else if(eat(T_KW_BOOL))pt=VT_BOOL;
                    else eat(T_KW_INT);
                    if(!is(T_IDENT)){err("expected param name");break;}
                    addloc(tok().text,pt);C->funcs[fi].nparams++;p++;
                    if(is(T_COMMA))p++;
                }
                need(T_RPAREN,")");
                need(T_LBRACE,"{");
                block_body();
                emit(OP_RET);
                patch(jover,here());
                cur_fn=-1;nloc=0;
                continue;
            }
            if(t.type==T_KW_XSTATE){p++;need(T_LBRACE,"{");block_body();continue;}
            if(t.type==T_KW_XSYS)  {p++;sys_block();continue;}
            err("expected 'xfn', 'xstate{}', or 'xsys{}' at top level");
            p++;
        }
    }
};

// ─────────────────────────────────────────────────────────────
// VM
// ─────────────────────────────────────────────────────────────
static const char* vm_str(act_vm* V, act_val v) {
    if (v.type==VT_STR) {
        if (v.ival < V->cstrtab->count) return V->cstrtab->get(v.ival);
        int ri = v.ival - V->cstrtab->count;
        if (ri >= 0 && ri < V->rtcount) return V->rtbuf + V->rtoffsets[ri];
    }
    return "";
}

// Intern a string into the VM runtime strtab
static int vm_intern(act_vm* V, const char* s) {
    // Check compile-time strtab first
    for (int i = 0; i < V->cstrtab->count; i++)
        if (!strcmp(V->cstrtab->get(i), s)) return i;
    // Runtime table
    int base = V->cstrtab->count;
    for (int i = 0; i < V->rtcount; i++) {
        if (!strcmp(V->rtbuf + V->rtoffsets[i], s)) return base + i;
    }
    int len = strlen(s);
    if (V->rtused + len + 1 >= ACT_RT_STRTAB_SIZE || V->rtcount >= ACT_RT_STR_COUNT)
        return 0;
    V->rtoffsets[V->rtcount] = V->rtused;
    memcpy(V->rtbuf + V->rtused, s, len+1);
    V->rtused += (uint16_t)(len+1);
    return base + V->rtcount++;
}

static act_val vi(int32_t v)  { act_val r; r.type=VT_INT;  r.ival=v;   return r; }
static act_val vb(bool v)     { act_val r; r.type=VT_BOOL; r.ival=v?1:0; return r; }
static act_val vs(int idx)    { act_val r; r.type=VT_STR;  r.ival=idx;  return r; }

static void vm_push(act_vm* V, act_val v) { if(V->sp<ACT_MAX_STACK)V->stack[V->sp++]=v; }
static act_val vm_pop(act_vm* V) { if(V->sp>0)return V->stack[--V->sp];return vi(0); }
static int  vm_truthy(act_vm* V, act_val v) {
    if(v.type==VT_STR) return *vm_str(V,v)!=0;
    return v.ival!=0;
}

static void vm_print_val(act_vm* V, act_val v, bool nl) {
    if (v.type==VT_STR) vga_puts_color(vm_str(V,v), AC_OUT);
    else if (v.type==VT_BOOL) vga_puts_color(v.ival?"xtrue":"xfalse", AC_OUT);
    else { char b[16]; snprintf(b,sizeof(b),"%d",(int)v.ival); vga_puts_color(b,AC_OUT); }
    if (nl) vga_putchar('\n');
}

static void vm_run(act_vm* V) {
    int ip=0;
    while (ip<V->ncode && !V->halted) {
        auto& ins=V->code[ip++];
        switch(ins.op){
        case OP_NOP: break;
        case OP_HALT: V->halted=true; break;
        case OP_PUSH_INT:  vm_push(V,vi(ins.operand)); break;
        case OP_PUSH_STR:  vm_push(V,vs(ins.operand)); break;
        case OP_PUSH_BOOL: vm_push(V,vb(ins.operand!=0)); break;
        case OP_POP: vm_pop(V); break;
        case OP_DUP: { auto v=V->stack[V->sp-1]; vm_push(V,v); break; }
        // Globals
        case OP_LOAD_G: {int i=ins.operand;vm_push(V,(i<V->nglobals)?V->globals[i]:vi(0));break;}
        case OP_STORE_G:{int i=ins.operand;if(i<V->nglobals)V->globals[i]=vm_pop(V);else vm_pop(V);break;}
        // Locals (frame)
        case OP_LOAD_L: {
            if(V->fp>0){auto&fr=V->frames[V->fp-1];int i=ins.operand;vm_push(V,(i<fr.nlocals)?fr.locals[i]:vi(0));}
            else vm_push(V,vi(0));break;}
        case OP_STORE_L:{
            if(V->fp>0){auto&fr=V->frames[V->fp-1];int i=ins.operand;
                if(i<ACT_MAX_LOCALS){if(i>=fr.nlocals)fr.nlocals=i+1;fr.locals[i]=vm_pop(V);}else vm_pop(V);}
            else vm_pop(V);break;}
        // Arithmetic
        case OP_ADD:{auto b=vm_pop(V),a=vm_pop(V);
            if(a.type==VT_STR||b.type==VT_STR){
                // String concat — convert both to str
                char tmp[ACT_MAX_STR];
                const char* sa=(a.type==VT_STR)?vm_str(V,a):(a.type==VT_BOOL)?(a.ival?"xtrue":"xfalse"):nullptr;
                const char* sb=(b.type==VT_STR)?vm_str(V,b):(b.type==VT_BOOL)?(b.ival?"xtrue":"xfalse"):nullptr;
                char ia[24]="",ib[24]="";
                if(!sa){snprintf(ia,sizeof(ia),"%d",(int)a.ival);sa=ia;}
                if(!sb){snprintf(ib,sizeof(ib),"%d",(int)b.ival);sb=ib;}
                snprintf(tmp,sizeof(tmp),"%s%s",sa,sb);
                vm_push(V,vs(vm_intern(V,tmp)));
            } else vm_push(V,vi(a.ival+b.ival)); break;}
        case OP_SUB:{auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vi(a.ival-b.ival));break;}
        case OP_MUL:{auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vi(a.ival*b.ival));break;}
        case OP_DIV:{auto b=vm_pop(V),a=vm_pop(V);
            if(!b.ival){snprintf(V->errmsg,sizeof(V->errmsg),"div by zero");V->halted=true;break;}
            vm_push(V,vi(a.ival/b.ival));break;}
        case OP_MOD:{auto b=vm_pop(V),a=vm_pop(V);
            if(!b.ival){V->halted=true;break;}
            vm_push(V,vi(a.ival%b.ival));break;}
        case OP_NEG:{auto a=vm_pop(V);vm_push(V,vi(-a.ival));break;}
        // Comparison
        case OP_EQ: {auto b=vm_pop(V),a=vm_pop(V);
            bool r=(a.type==VT_STR&&b.type==VT_STR)?!strcmp(vm_str(V,a),vm_str(V,b)):(a.ival==b.ival);
            vm_push(V,vb(r));break;}
        case OP_NEQ:{auto b=vm_pop(V),a=vm_pop(V);
            bool r=(a.type==VT_STR&&b.type==VT_STR)?strcmp(vm_str(V,a),vm_str(V,b))!=0:(a.ival!=b.ival);
            vm_push(V,vb(r));break;}
        case OP_LT: {auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(a.ival<b.ival)); break;}
        case OP_GT: {auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(a.ival>b.ival)); break;}
        case OP_LE: {auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(a.ival<=b.ival));break;}
        case OP_GE: {auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(a.ival>=b.ival));break;}
        case OP_AND:{auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(vm_truthy(V,a)&&vm_truthy(V,b)));break;}
        case OP_OR: {auto b=vm_pop(V),a=vm_pop(V);vm_push(V,vb(vm_truthy(V,a)||vm_truthy(V,b)));break;}
        case OP_NOT:{auto a=vm_pop(V);vm_push(V,vb(!vm_truthy(V,a)));break;}
        // Control
        case OP_JMP:  ip=ins.operand;break;
        case OP_JZ:   {auto a=vm_pop(V);if(!vm_truthy(V,a))ip=ins.operand;break;}
        case OP_JNZ:  {auto a=vm_pop(V);if( vm_truthy(V,a))ip=ins.operand;break;}
        // Functions
        case OP_CALL:{
            int fi=ins.operand;
            if(fi<0||fi>=V->nfuncs){V->halted=true;break;}
            if(V->fp>=ACT_MAX_FRAMES){snprintf(V->errmsg,sizeof(V->errmsg),"call stack overflow");V->halted=true;break;}
            auto&fr=V->frames[V->fp++];
            fr.ret_addr=(uint16_t)ip; fr.nlocals=0;
            ip=V->funcs[fi].code_start;
            break;}
        case OP_RET:{if(V->fp>0)ip=V->frames[--V->fp].ret_addr;else V->halted=true;break;}
        case OP_MOV:{auto v=vm_pop(V);if(V->fp>0){ip=V->frames[--V->fp].ret_addr;vm_push(V,v);}else V->halted=true;break;}
        // I/O
        case OP_SPR: {auto v=vm_pop(V);vm_print_val(V,v,false);break;}
        case OP_SPRN:{auto v=vm_pop(V);vm_print_val(V,v,true); break;}
        case OP_DEV: {char buf[ACT_MAX_STR];keyboard_readline(buf,ACT_MAX_STR,true);vm_push(V,vs(vm_intern(V,buf)));break;}
        // System
        case OP_XCMD:  {auto v=vm_pop(V);if(v.type==VT_STR)shell_execute(vm_str(V,v));break;}
        case OP_XWRITE:{auto c=vm_pop(V),pp=vm_pop(V);
            if(pp.type==VT_STR){const char* cv=(c.type==VT_STR)?vm_str(V,c):"";vfs_create(vm_str(V,pp),cv);}break;}
        case OP_XREAD: {auto pp=vm_pop(V);
            if(pp.type==VT_STR){vfs_node*f=vfs_find(vm_str(V,pp));
                if(f&&f->data){char buf[ACT_MAX_STR];uint32_t sz=f->size<ACT_MAX_STR-1?f->size:(uint32_t)(ACT_MAX_STR-1);
                    memcpy(buf,f->data,sz);buf[sz]=0;vm_push(V,vs(vm_intern(V,buf)));}
                else vm_push(V,vs(0));
            }else vm_push(V,vs(0));break;}
        case OP_XMKDIR:{auto p=vm_pop(V);if(p.type==VT_STR)vfs_mkdir(vm_str(V,p));break;}
        case OP_XRM:   {auto p=vm_pop(V);if(p.type==VT_STR){vfs_node*n=vfs_find(vm_str(V,p));if(n)vfs_delete(n);}break;}
        case OP_XEXISTS:{auto p=vm_pop(V);vm_push(V,vb(p.type==VT_STR&&vfs_find(vm_str(V,p))!=nullptr));break;}
        case OP_XSLEEP:{auto v=vm_pop(V);timer_sleep((uint32_t)v.ival);break;}
        case OP_XEXIT: {auto v=vm_pop(V);V->exit_code=(int8_t)v.ival;V->halted=true;break;}
        default: break;
        }
    }
}

// ─────────────────────────────────────────────────────────────
// Entry point
// ─────────────────────────────────────────────────────────────
int action_run(const char* path, int /*argc*/, const char** /*argv*/) {
    init_colors();
    vfs_node* f=vfs_find(path);
    if(!f||f->type!=VFS_FILE){
        char b[80];snprintf(b,sizeof(b),"  action: not found: %s\n",path);
        vga_puts_color(b,AC_ERR);return 1;
    }
    if(!f->data||!f->size){vga_puts_color("  action: empty file\n",AC_WARN);return 0;}

    act_compiler* C=(act_compiler*)kmalloc(sizeof(act_compiler));
    act_vm*       V=(act_vm*)      kmalloc(sizeof(act_vm));
    if(!C||!V){vga_puts_color("  action: out of memory\n",AC_ERR);if(C)kfree(C);if(V)kfree(V);return 1;}
    memset(C,0,sizeof(*C)); memset(V,0,sizeof(*V));

    // Lex
    lex(C,(const char*)f->data,f->size);

    // Parse + emit
    {P p;memset(&p,0,sizeof(p));p.C=C;p.p=0;p.cur_fn=-1;p.toplevel();}
    C->code[C->ncode++]={OP_HALT,0};

    if(C->had_error){vga_puts_color(C->errmsg,AC_ERR);vga_putchar('\n');kfree(C);kfree(V);return 1;}

    // Wire VM
    V->code=C->code; V->ncode=C->ncode;
    V->cstrtab=&C->strtab;
    V->funcs=C->funcs; V->nfuncs=C->nfuncs;
    V->gdefs=C->globals; V->nglobals=C->nglobals;
    memset(V->globals,0,sizeof(act_val)*C->nglobals);

    // Run
    vm_run(V);

    int ret=V->exit_code;
    if(V->errmsg[0]){char b[80];snprintf(b,sizeof(b),"  action: %s\n",V->errmsg);vga_puts_color(b,AC_ERR);ret=1;}
    kfree(C);kfree(V);
    return ret;
}

// ─────────────────────────────────────────────────────────────
// Documentation
// ─────────────────────────────────────────────────────────────
void action_print_docs() {
    init_colors();
    auto H=[](const char* t){vga_fill_rect(0,vga_get_row(),VGA_WIDTH,1,vga_attr(VGA_WHITE,VGA_BLUE));
        vga_puts_at(t,vga_attr(VGA_WHITE,VGA_BLUE),2,vga_get_row());vga_putchar('\n');};
    auto kv=[](const char* k,const char* v,uint8_t c){
        char b[80];snprintf(b,sizeof(b),"  %-22s  %s\n",k,v);vga_puts_color(b,c);};
    uint8_t O=vga_attr(VGA_BLUE,VGA_LIGHT_GREY);
    uint8_t D=vga_attr(VGA_DARK_GREY,VGA_LIGHT_GREY);
    uint8_t K=vga_attr(VGA_GREEN,VGA_LIGHT_GREY);
    vga_putchar('\n');
    H("  ACTION v2 — Lagrange Executable Language (.lx)  ");
    vga_putchar('\n');
    vga_puts_color("  Run: action file.lx    Help: action --help    Docs: usage action\n\n",D);
    H("  BLOCKS  ");
    vga_puts_color("  xsys { }     System block — OS, files, shell\n",O);
    vga_puts_color("  xstate { }   Logic block  — vars, math, control flow\n\n",O);
    H("  TYPES  ");
    kv("int","32-bit integer",O); kv("str","String (max 127 chars)",O); kv("bool","Boolean",O);
    vga_putchar('\n');
    H("  UNIQUE KEYWORDS  ");
    const char* kws[][2]={
        {"spr(expr)",   "print without newline"},
        {"sprn(expr)",  "print with newline"},
        {"dev",         "read keyboard input → str"},
        {"mov expr",    "return value from function"},
        {"xif",         "if"},      {"xelse","else"},   {"xelif","else-if"},
        {"xwhile",      "while"},   {"xfor VAR xin S..E","for loop"},
        {"xbreak",      "break"},   {"xnext","continue"},
        {"xfn",         "define function"},
        {"xsys { }",    "system block"},
        {"xstate { }",  "logic block"},
        {"xtrue/xfalse","boolean literals"},
        {nullptr,nullptr}
    };
    for(int i=0;kws[i][0];i++) kv(kws[i][0],kws[i][1],K);
    vga_putchar('\n');
    H("  OPERATORS  ");
    vga_puts_color("  + - * / %     arithmetic\n  == != < > <= >=  comparison\n  && || !      logic\n  = += -= *= /=  assignment\n\n",O);
    H("  SEMICOLONS REQUIRED  ");
    vga_puts_color("  Every statement must end with ;   (blocks {} do not)\n\n",O);
    H("  EXAMPLE  ");
    vga_puts_color(
        "  // greet.lx\n"
        "  xsys {\n"
        "    @clear\n"
        "    mkdir(\"/home/greet\");\n"
        "  }\n\n"
        "  xfn greet(str name) {\n"
        "    mov \"Hello, \" + name + \"!\";\n"
        "  }\n\n"
        "  xstate {\n"
        "    spr(\"Name: \");\n"
        "    str name = dev;\n"
        "    sprn(greet(name));\n"
        "    int i = 0;\n"
        "    xwhile i < 3 {\n"
        "      sprn(i);\n"
        "      i += 1;\n"
        "    }\n"
        "  }\n\n"
        "  xsys {\n"
        "    write(\"/home/greet/log.txt\", \"done\");\n"
        "  }\n\n",K);
    H("  MEMORY  ");
    vga_puts_color("  Compiler: ~59KB heap   VM: ~4KB heap   Total: ~63KB\n",D);
    vga_puts_color("  Stack depth: 128   Max globals: 64   Max locals: 32\n",D);
    vga_puts_color("  Max bytecode: 2048 instructions   Max functions: 16\n\n",D);
}
