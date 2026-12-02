#include <stdio.h>
#include "api.h"
#include "part.c"
/* #include "commented.h" is inside a comment */
int main(void)
{
        return add(1, 2) == 3 ? 0 : 1;
}
