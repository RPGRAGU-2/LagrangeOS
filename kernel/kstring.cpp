// ============================================================
// Lagrange OS - Kernel String Library
// No libc dependency
// ============================================================

#include "../include/kstring.h"
#include "../include/types.h"

extern "C" {

size_t strlen(const char* str) {
    size_t n = 0;
    while (str[n]) n++;
    return n;
}

char* strcpy(char* dst, const char* src) {
    char* d = dst;
    while ((*d++ = *src++));
    return dst;
}

char* strncpy(char* dst, const char* src, size_t n) {
    size_t i;
    for (i = 0; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0;
    return dst;
}

char* strcat(char* dst, const char* src) {
    char* d = dst + strlen(dst);
    while ((*d++ = *src++));
    return dst;
}

char* strncat(char* dst, const char* src, size_t n) {
    char* d = dst + strlen(dst);
    size_t i;
    for (i = 0; i < n && src[i]; i++) d[i] = src[i];
    d[i] = 0;
    return dst;
}

int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char* a, const char* b, size_t n) {
    while (n && *a && *a == *b) { a++; b++; n--; }
    if (!n) return 0;
    return (unsigned char)*a - (unsigned char)*b;
}

char* strchr(const char* str, int c) {
    while (*str) { if (*str == c) return (char*)str; str++; }
    return (c == 0) ? (char*)str : NULL;
}

char* strrchr(const char* str, int c) {
    char* last = NULL;
    while (*str) { if (*str == c) last = (char*)str; str++; }
    return last;
}

char* strstr(const char* hay, const char* needle) {
    if (!*needle) return (char*)hay;
    for (; *hay; hay++) {
        const char* h = hay, *n = needle;
        while (*h && *n && *h == *n) { h++; n++; }
        if (!*n) return (char*)hay;
    }
    return NULL;
}

static char* strtok_ptr = NULL;
char* strtok(char* str, const char* delim) {
    if (str) strtok_ptr = str;
    if (!strtok_ptr) return NULL;
    // Skip leading delimiters
    while (*strtok_ptr && strchr(delim, *strtok_ptr)) strtok_ptr++;
    if (!*strtok_ptr) { strtok_ptr = NULL; return NULL; }
    char* start = strtok_ptr;
    while (*strtok_ptr && !strchr(delim, *strtok_ptr)) strtok_ptr++;
    if (*strtok_ptr) { *strtok_ptr = 0; strtok_ptr++; }
    else strtok_ptr = NULL;
    return start;
}

int atoi(const char* str) {
    while (*str == ' ' || *str == '\t') str++;
    int sign = 1;
    if (*str == '-') { sign = -1; str++; }
    else if (*str == '+') str++;
    int val = 0;
    while (*str >= '0' && *str <= '9') val = val*10 + (*str++ - '0');
    return sign * val;
}

long atol(const char* str) {
    while (*str == ' ') str++;
    int sign = 1;
    if (*str == '-') { sign = -1; str++; }
    long val = 0;
    while (*str >= '0' && *str <= '9') val = val*10 + (*str++ - '0');
    return sign * val;
}

char* itoa(int val, char* buf, int base) {
    char tmp[32]; int i = 0;
    bool neg = false;
    if (val < 0 && base == 10) { neg = true; val = -val; }
    if (val == 0) { tmp[i++] = '0'; }
    else while (val) { int d = val%base; tmp[i++] = (d<10)?'0'+d:'a'+d-10; val/=base; }
    if (neg) tmp[i++] = '-';
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}

char* utoa(uint32_t val, char* buf, int base) {
    char tmp[32]; int i = 0;
    if (val == 0) { tmp[i++] = '0'; }
    else while (val) { int d = val%base; tmp[i++] = (d<10)?'0'+d:'a'+d-10; val/=base; }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}

char* ltoa(long val, char* buf, int base) {
    return itoa((int)val, buf, base);
}

void* memset(void* dst, int c, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    while (n--) *d++ = (uint8_t)c;
    return dst;
}

void* memcpy(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    while (n--) *d++ = *s++;
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    if (d < s) while (n--) *d++ = *s++;
    else { d += n; s += n; while (n--) *--d = *--s; }
    return dst;
}

int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* pa = (const uint8_t*)a, *pb = (const uint8_t*)b;
    while (n--) { if (*pa != *pb) return *pa - *pb; pa++; pb++; }
    return 0;
}

// sprintf / vsnprintf
static void num_to_str(char* buf, int* pos, size_t maxsz, uint32_t n, int base, bool sign, int width, char pad, bool upper) {
    char tmp[32]; int i = 0;
    bool neg = false;
    if (sign && (int32_t)n < 0) { neg = true; n = (uint32_t)(-(int32_t)n); }
    if (n == 0) tmp[i++] = '0';
    else while (n) { int d = n%base; tmp[i++] = upper ? (d<10?'0'+d:'A'+d-10) : (d<10?'0'+d:'a'+d-10); n/=base; }
    if (neg) tmp[i++] = '-';
    int total = i;
    for (int p = total; p < width && *pos < (int)maxsz-1; p++) buf[(*pos)++] = pad;
    while (i > 0 && *pos < (int)maxsz-1) buf[(*pos)++] = tmp[--i];
}

int vsnprintf(char* buf, size_t size, const char* fmt, __builtin_va_list args) {
    int pos = 0;
    if (!size) return 0;
    for (const char* p = fmt; *p && pos < (int)size-1; p++) {
        if (*p != '%') { buf[pos++] = *p; continue; }
        p++;
        int width = 0; char pad = ' '; bool upper = false;
        if (*p == '0') { pad = '0'; p++; }
        while (*p >= '0' && *p <= '9') { width = width*10 + (*p-'0'); p++; }
        switch (*p) {
            case 'd': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,int),10,true,width,pad,false); break;
            case 'i': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,int),10,true,width,pad,false); break;
            case 'u': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),10,false,width,pad,false); break;
            case 'x': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),16,false,width,pad,false); break;
            case 'X': upper=true; num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),16,false,width,pad,true); break;
            case 'o': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),8,false,width,pad,false); break;
            case 'b': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),2,false,width,pad,false); break;
            case 'p': num_to_str(buf,&pos,size,(uint32_t)__builtin_va_arg(args,uint32_t),16,false,8,'0',false); break;
            case 'c': if(pos<(int)size-1) buf[pos++]=(char)__builtin_va_arg(args,int); break;
            case 's': {
                const char* s = __builtin_va_arg(args,const char*);
                if (!s) s = "(null)";
                while (*s && pos < (int)size-1) buf[pos++] = *s++;
                break;
            }
            case '%': if(pos<(int)size-1) buf[pos++]='%'; break;
            default: if(pos<(int)size-1){buf[pos++]='%';} if(pos<(int)size-1) buf[pos++]=*p; break;
        }
        (void)upper;
    }
    buf[pos] = 0;
    return pos;
}

int vsprintf(char* buf, const char* fmt, __builtin_va_list args) {
    return vsnprintf(buf, 65536, fmt, args);
}

int snprintf(char* buf, size_t size, const char* fmt, ...) {
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int n = vsnprintf(buf, size, fmt, args);
    __builtin_va_end(args);
    return n;
}

int sprintf(char* buf, const char* fmt, ...) {
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int n = vsprintf(buf, fmt, args);
    __builtin_va_end(args);
    return n;
}

void str_toupper(char* str) {
    while (*str) { if (*str >= 'a' && *str <= 'z') *str -= 32; str++; }
}

void str_tolower(char* str) {
    while (*str) { if (*str >= 'A' && *str <= 'Z') *str += 32; str++; }
}

bool str_startswith(const char* str, const char* prefix) {
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

bool str_endswith(const char* str, const char* suffix) {
    size_t sl = strlen(str), pl = strlen(suffix);
    if (pl > sl) return false;
    return strcmp(str + sl - pl, suffix) == 0;
}

void str_trim(char* str) {
    // Trim leading
    char* s = str;
    while (*s == ' ' || *s == '\t') s++;
    if (s != str) memmove(str, s, strlen(s)+1);
    // Trim trailing
    int len = strlen(str);
    while (len > 0 && (str[len-1]==' '||str[len-1]=='\t'||str[len-1]=='\n'||str[len-1]=='\r'))
        str[--len] = 0;
}

int str_split(char* str, char delim, char** parts, int max) {
    int count = 0;
    char* p = str;
    while (*p && count < max) {
        while (*p == delim) p++;
        if (!*p) break;
        parts[count++] = p;
        while (*p && *p != delim) p++;
        if (*p) { *p = 0; p++; }
    }
    return count;
}

} // extern "C"
