#include "common.h"

DWORD Length(const char *s) {
    DWORD n = 0;
    while (s[n]) {
        ++n;
    }
    return n;
}

int Equal(const char *a, const char *b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

void Copy(char *to, const char *from, DWORD capacity) {
    DWORD i = 0;
    if (!capacity) {
        return;
    }
    while (i + 1 < capacity && from[i]) {
        to[i] = from[i];
        ++i;
    }
    to[i] = 0;
}

int Identifier(const char *s) {
    DWORD n = Length(s);
    if (!n || n >= NAME_SIZE) {
        return 0;
    }
    for (DWORD i = 0; i < n; ++i) {
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') ||
              (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '-')) {
            return 0;
        }
    }
    return 1;
}

int Narrow(const wchar_t *s, char *out, int capacity) {
    int i = 0;
    while (s[i]) {
        if (i + 1 >= capacity || s[i] < 32 || s[i] > 126) {
            return 0;
        }
        out[i] = (char)s[i];
        ++i;
    }
    out[i] = 0;
    return 1;
}

void Append(Text *t, const char *s) {
    while (*s && t->used + 1 < TEXT_SIZE) {
        t->data[t->used++] = *s++;
    }
    t->data[t->used] = 0;
}

void Number(Text *t, DWORD n) {
    char b[16];
    int i = 0;
    do {
        b[i++] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    while (i) {
        char c[2] = {b[--i], 0};
        Append(t, c);
    }
}

int WriteAll(HANDLE h, const void *data, DWORD size) {
    const char *p = data;
    while (size) {
        DWORD wrote = 0;
        if (!WriteFile(h, p, size, &wrote, NULL) || !wrote) {
            return 0;
        }
        p += wrote;
        size -= wrote;
    }
    return 1;
}

void Print(const char *s) {
    if (!WriteAll(GetStdHandle(STD_OUTPUT_HANDLE), s, Length(s))) {
        ExitProcess(2);
    }
}

void Error(const char *s) {
    WriteAll(GetStdHandle(STD_ERROR_HANDLE), s, Length(s));
}

void Fatal(const char *s) {
    DWORD code = GetLastError();
    Text t = {0};
    Append(&t, "ERROR: ");
    Append(&t, s);
    Append(&t, " (WinAPI ");
    Number(&t, code);
    Append(&t, ")\n");
    Error(t.data);
    ExitProcess(1);
}

int ReadLine(char *line, DWORD capacity) {
    DWORD n = 0, got;
    char c;
    int tooLong = 0, any = 0;
    for (;;) {
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &got, NULL)) {
            Fatal("ReadFile(stdin)");
        }
        if (!got || c == '\n') {
            break;
        }
        any = 1;
        if (c == '\r') {
            continue;
        }
        if (n + 1 < capacity) {
            line[n++] = c;
        } else {
            tooLong = 1;
        }
    }
    line[n] = 0;
    return tooLong ? -1 : (got || any ? 1 : 0);
}

int Tokens(char *line, char **words, int capacity) {
    int n = 0;
    while (*line) {
        while (*line == ' ' || *line == '\t') {
            ++line;
        }
        if (!*line) {
            break;
        }
        if (n == capacity) {
            return -1;
        }
        words[n++] = line;
        while (*line && *line != ' ' && *line != '\t') {
            ++line;
        }
        if (*line) {
            *line++ = 0;
        }
    }
    return n;
}

int UInt(const char *s, DWORD *out) {
    DWORD n = 0;
    if (!*s) {
        return 0;
    }
    while (*s) {
        if (*s < '0' || *s > '9' || n > (MAXDWORD - (DWORD)(*s - '0')) / 10) {
            return 0;
        }
        n = n * 10 + (DWORD)(*s++ - '0');
    }
    *out = n;
    return 1;
}

void ObjectName(wchar_t *out, const char *space, const char *kind, int index) {
    Text t = {0};
    DWORD i;
    Append(&t, "Local\\OSCapstone5_");
    Append(&t, space);
    Append(&t, "_");
    Append(&t, kind);
    if (index >= 0) {
        Append(&t, "_");
        Number(&t, (DWORD)index);
    }
    for (i = 0; t.data[i]; ++i) {
        out[i] = (wchar_t)t.data[i];
    }
    out[i] = 0;
}

int Lock(HANDLE mutex) {
    DWORD r = WaitForSingleObject(mutex, 5000);
    if (r == WAIT_ABANDONED) {
        ReleaseMutex(mutex);
        Error("ERROR: abandoned mutex; restart server and clients\n");
        return 0;
    }
    return r == WAIT_OBJECT_0;
}

HANDLE ProcessHandle(DWORD pid, FILETIME born) {
    FILETIME c, e, k, u;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        return NULL;
    }
    if (!GetProcessTimes(h, &c, &e, &k, &u) || CompareFileTime(&c, &born) != 0) {
        CloseHandle(h);
        return NULL;
    }
    return h;
}

int Alive(HANDLE process) {
    return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
}

void Birth(FILETIME *born) {
    FILETIME e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), born, &e, &k, &u)) {
        Fatal("GetProcessTimes");
    }
}
