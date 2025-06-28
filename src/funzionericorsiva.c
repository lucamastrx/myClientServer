#include <stdio.h>
#include <stdbool.h>

int ric (const char *nome, int n) {
    if (file_exists(nome, n)) {
        return ric (nome, n + 1);
    } else {
        return n;
    }
}