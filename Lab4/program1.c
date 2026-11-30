#include <windows.h>

#define MAX_NUMBER 100000000
#define MAX_SIDE 1000000.0f

__declspec(dllimport) int prime_count(int a, int b);
__declspec(dllimport) float area(float a, float b);

typedef struct {
    char *data;
    DWORD len;
    DWORD cap;
} Line;

HANDLE hOut;
HANDLE hErr;

DWORD StrLen(const char *s) {
    DWORD n = 0;
    while (s[n] != 0) n++;
    return n;
}

void Print(HANDLE h, const char *s) {
    DWORD written;
    WriteFile(h, s, StrLen(s), &written, NULL);
}

int FormatUInt(unsigned long long v, char *buf) {
    char tmp[24];
    int len = 0;
    int i = 0;
    do {
        tmp[len++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0);
    while (len > 0) buf[i++] = tmp[--len];
    buf[i] = 0;
    return i;
}

void PrintInt(HANDLE h, long long v) {
    char buf[24];
    if (v < 0) {
        Print(h, "-");
        v = -v;
    }
    FormatUInt((unsigned long long)v, buf);
    Print(h, buf);
}

void PrintFloat(HANDLE h, double v) {
    char buf[32];
    unsigned long long value;
    int i;
    if (v < 0) {
        Print(h, "-");
        v = -v;
    }
    value = (unsigned long long)(v * 1000 + 0.5);
    i = FormatUInt(value / 1000, buf);
    buf[i++] = '.';
    buf[i++] = (char)('0' + value / 100 % 10);
    buf[i++] = (char)('0' + value / 10 % 10);
    buf[i++] = (char)('0' + value % 10);
    buf[i] = 0;
    Print(h, buf);
}

void Fail(const char *what) {
    DWORD code = GetLastError();
    Print(hErr, "Error: ");
    Print(hErr, what);
    Print(hErr, " (code ");
    PrintInt(hErr, code);
    Print(hErr, ")\n");
    ExitProcess(1);
}

void LineAdd(Line *l, char c) {
    if (l->len == l->cap) {
        DWORD newCap = 128;
        char *p;
        if (l->cap > 0) newCap = l->cap * 2;
        if (l->data == NULL) p = HeapAlloc(GetProcessHeap(), 0, newCap);
        else p = HeapReAlloc(GetProcessHeap(), 0, l->data, newCap);
        if (p == NULL) Fail("HeapAlloc");
        l->data = p;
        l->cap = newCap;
    }
    l->data[l->len] = c;
    l->len++;
}

int ReadLine(HANDLE h, Line *l) {
    char c;
    DWORD got;
    int any = 0;
    l->len = 0;
    for (;;) {
        if (!ReadFile(h, &c, 1, &got, NULL)) {
            DWORD e = GetLastError();
            if (e != ERROR_BROKEN_PIPE && e != ERROR_HANDLE_EOF) Fail("ReadFile");
            break;
        }
        if (got == 0) break;
        any = 1;
        if (c == '\r') continue;
        if (c == '\n') break;
        LineAdd(l, c);
    }
    LineAdd(l, 0);
    return any;
}

int NextToken(const char *s, DWORD *pos, char *token, int cap) {
    int n = 0;
    while (s[*pos] == ' ' || s[*pos] == '\t') (*pos)++;
    while (s[*pos] != 0 && s[*pos] != ' ' && s[*pos] != '\t') {
        if (n < cap - 1) token[n] = s[*pos];
        n++;
        (*pos)++;
    }
    if (n > cap - 1) n = cap - 1;
    token[n] = 0;
    return n;
}

int ParseInt(const char *s, int *result) {
    long long v = 0;
    int i = 0;
    if (s[0] == 0) return 0;
    while (s[i] != 0) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (s[i] - '0');
        if (v > 2147483647LL) return 0;
        i++;
    }
    *result = (int)v;
    return 1;
}

int ParseFloat(const char *s, float *result) {
    double v = 0;
    double scale = 0.1;
    int i = 0;
    int digits = 0;
    int sign = 1;
    if (s[0] == '-') {
        sign = -1;
        i++;
    }
    while (s[i] >= '0' && s[i] <= '9') {
        v = v * 10 + (s[i] - '0');
        i++;
        digits++;
    }
    if (s[i] == '.' || s[i] == ',') {
        i++;
        while (s[i] >= '0' && s[i] <= '9') {
            v += (s[i] - '0') * scale;
            scale /= 10;
            i++;
            digits++;
        }
    }
    if (digits == 0 || s[i] != 0) return 0;
    *result = (float)(v * sign);
    return 1;
}

void CommandPrimeCount(const char *s, DWORD pos) {
    char t1[32], t2[32], extra[32];
    int a, b, result;
    NextToken(s, &pos, t1, 32);
    NextToken(s, &pos, t2, 32);
    if (NextToken(s, &pos, extra, 32) > 0 || !ParseInt(t1, &a) || !ParseInt(t2, &b)) {
        Print(hOut, "Usage: 1 <a> <b>  (natural numbers)\n");
        return;
    }
    if (a < 1 || b < 1 || a > b || b > MAX_NUMBER) {
        Print(hOut, "Error: need 1 <= a <= b <= 100000000\n");
        return;
    }
    result = prime_count(a, b);
    if (result < 0) {
        Print(hOut, "Error: not enough memory\n");
        return;
    }
    Print(hOut, "prime_count(");
    PrintInt(hOut, a);
    Print(hOut, ", ");
    PrintInt(hOut, b);
    Print(hOut, ") = ");
    PrintInt(hOut, result);
    Print(hOut, "\n");
}

void CommandArea(const char *s, DWORD pos) {
    char t1[32], t2[32], extra[32];
    float a, b;
    NextToken(s, &pos, t1, 32);
    NextToken(s, &pos, t2, 32);
    if (NextToken(s, &pos, extra, 32) > 0 || !ParseFloat(t1, &a) || !ParseFloat(t2, &b)) {
        Print(hOut, "Usage: 2 <a> <b>  (side lengths)\n");
        return;
    }
    if (a < 0 || b < 0 || a > MAX_SIDE || b > MAX_SIDE) {
        Print(hOut, "Error: sides must be from 0 to 1000000\n");
        return;
    }
    Print(hOut, "area(");
    PrintFloat(hOut, a);
    Print(hOut, ", ");
    PrintFloat(hOut, b);
    Print(hOut, ") = ");
    PrintFloat(hOut, area(a, b));
    Print(hOut, "\n");
}

int main(void) {
    HANDLE in;
    Line line = {0};
    char command[32];

    hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    hErr = GetStdHandle(STD_ERROR_HANDLE);
    in = GetStdHandle(STD_INPUT_HANDLE);

    Print(hErr, "Commands: 1 a b - prime_count(a, b), 2 a b - area(a, b)\n");
    Print(hOut, "Implementation 1 (impl1.dll, linked at compile time): naive prime count, rectangle area\n");

    while (ReadLine(in, &line)) {
        DWORD pos = 0;
        if (NextToken(line.data, &pos, command, 32) == 0) continue;
        if (command[0] == '0' && command[1] == 0) {
            Print(hOut, "Command 0 is not available: the library is linked at compile time\n");
        } else if (command[0] == '1' && command[1] == 0) {
            CommandPrimeCount(line.data, pos);
        } else if (command[0] == '2' && command[1] == 0) {
            CommandArea(line.data, pos);
        } else {
            Print(hOut, "Unknown command. Use 0, 1 a b or 2 a b\n");
        }
    }

    return 0;
}
