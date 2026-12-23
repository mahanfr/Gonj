#include <stdio.h>

int main(int argc, char** argv) {
    printf("hello world\n");
    for (int i = 0; i < argc; i++) printf("argv[%d] = %s\n", i, argv[i]);

    char name[64];
    printf("your name? ");
    if (fgets(name, sizeof(name), stdin)) printf("hi %s", name);
    return 0;
}
