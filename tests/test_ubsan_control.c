/* Built only with sanitizers: signed overflow that UBSan must make fatal. */
#include <limits.h>
#include <stdio.h>

int main(void) {
    volatile int value = INT_MAX;
    value = value + 1;
    puts("undefined behaviour was not fatal");
    return 0;
}
