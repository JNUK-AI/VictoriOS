#include "common.h"
#include <ctype.h>
int main(void)
{
    CHECK(isalpha('A') && isalpha('z') && !isalpha('5'));
    CHECK(isdigit('7') && isxdigit('f') && isalnum('9'));
    CHECK(isspace(' ') && isspace('\n') && isblank('\t'));
    CHECK(ispunct('!') && iscntrl('\0') && isprint('~') && isgraph('~'));
    CHECK(tolower('Q') == 'q' && toupper('q') == 'Q');
    return 0;
}
