#include <windows.h>

__declspec(dllexport) int prime_count(int a, int b) {
    int count = 0;
    if (a < 2) a = 2;
    for (int n = a; n <= b; n++) {
        int prime = 1;
        for (int d = 2; d < n; d++) {
            if (n % d == 0) {
                prime = 0;
                break;
            }
        }
        if (prime) count++;
    }
    return count;
}

__declspec(dllexport) float area(float a, float b) {
    return a * b;
}
