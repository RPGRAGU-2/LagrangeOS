#pragma once
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

// String functions
size_t  strlen(const char* str);
char*   strcpy(char* dst, const char* src);
char*   strncpy(char* dst, const char* src, size_t n);
char*   strcat(char* dst, const char* src);
char*   strncat(char* dst, const char* src, size_t n);
int     strcmp(const char* a, const char* b);
int     strncmp(const char* a, const char* b, size_t n);
char*   strchr(const char* str, int c);
char*   strrchr(const char* str, int c);
char*   strstr(const char* haystack, const char* needle);
char*   strtok(char* str, const char* delim);
int     atoi(const char* str);
long    atol(const char* str);
char*   itoa(int val, char* buf, int base);
char*   utoa(uint32_t val, char* buf, int base);
char*   ltoa(long val, char* buf, int base);

// Memory functions
void*   memset(void* dst, int c, size_t n);
void*   memcpy(void* dst, const void* src, size_t n);
void*   memmove(void* dst, const void* src, size_t n);
int     memcmp(const void* a, const void* b, size_t n);

// Formatting
int     snprintf(char* buf, size_t size, const char* fmt, ...);
int     sprintf(char* buf, const char* fmt, ...);
int     vsprintf(char* buf, const char* fmt, __builtin_va_list args);
int     vsnprintf(char* buf, size_t size, const char* fmt, __builtin_va_list args);

// String helpers
void    str_toupper(char* str);
void    str_tolower(char* str);
bool    str_startswith(const char* str, const char* prefix);
bool    str_endswith(const char* str, const char* suffix);
void    str_trim(char* str);
int     str_split(char* str, char delim, char** parts, int max_parts);

#ifdef __cplusplus
}
#endif
