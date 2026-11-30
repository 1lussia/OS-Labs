#include <windows.h>

__declspec(dllexport) int prime_count(int a, int b) {
    char *composite;
    int count = 0;
    if (b < 2 || a > b) return 0;
    if (a < 2) a = 2;
    composite = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)b + 1);
    if (composite == NULL) return -1;
    for (long long i = 2; i * i <= b; i++) {
        if (!composite[i]) {
            for (long long j = i * i; j <= b; j += i) composite[j] = 1;
        }
    }
    for (int n = a; n <= b; n++) {
        if (!composite[n]) count++;
    }
    HeapFree(GetProcessHeap(), 0, composite);
    return count;
}

__declspec(dllexport) float area(float a, float b) {
    return a * b / 2;
}
