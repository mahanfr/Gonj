#include <stdio.h>

int main(void) {
    for (unsigned i = 0;; i++) {
        if (i % 50000000 == 0) printf("still running\n");
    }
}
