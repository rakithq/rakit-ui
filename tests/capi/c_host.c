/* A minimal host written in C. */
#include "rakit_ui.h"

#include <stdio.h>

int main(void) {
    if (rkui_get_version() != RKUI_VERSION) {
        fprintf(stderr, "library version does not match header version\n");
        return 1;
    }
    return 0;
}
