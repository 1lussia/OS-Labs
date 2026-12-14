#ifndef KP_COMMON_H
#define KP_COMMON_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define CLIENTS 16
#define GAMES 8
#define USERS 256
#define NAME_SIZE 32
#define COMMAND_SIZE 160
#define TEXT_SIZE 4096
#define MAGIC 0x4B503035u
#define VERSION 1u

typedef struct {
    DWORD pid;
    FILETIME born;
    DWORD request, completed, pending;
    char command[COMMAND_SIZE];
    char answer[TEXT_SIZE];
} Mailbox;

typedef struct {
    DWORD magic, version, bytes, running, pid;
    FILETIME born;
    Mailbox slots[CLIENTS];
} Shared;

typedef struct {
    char data[TEXT_SIZE];
    DWORD used;
} Text;
DWORD Length(const char *s);
int Equal(const char *a, const char *b);
void Copy(char *to, const char *from, DWORD capacity);
int Identifier(const char *s);
int Narrow(const wchar_t *s, char *out, int capacity);
void Append(Text *t, const char *s);
void Number(Text *t, DWORD n);
void Print(const char *s);
void Error(const char *s);
void Fatal(const char *s);
int WriteAll(HANDLE h, const void *data, DWORD size);
int ReadLine(char *line, DWORD capacity);
int Tokens(char *line, char **words, int capacity);
int UInt(const char *s, DWORD *out);
void ObjectName(wchar_t *out, const char *space, const char *kind, int index);
int Lock(HANDLE mutex);
HANDLE ProcessHandle(DWORD pid, FILETIME born);
int Alive(HANDLE process);
void Birth(FILETIME *born);
#endif
