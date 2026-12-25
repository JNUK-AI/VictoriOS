#include "common.h"
int main(void)
{
    char s1[] = "a,b,,c";
    char* tok = strtok(s1, ",");
    CHECK(tok && strcmp(tok, "a") == 0);
    tok = strtok(NULL, ",");
    CHECK(tok && strcmp(tok, "b") == 0);
    tok = strtok(NULL, ",");
    CHECK(tok && strcmp(tok, "c") == 0);
    CHECK(strtok(NULL, ",") == NULL);

    char s2[]  = "x:y";
    char* save = NULL;
    CHECK(strcmp(strtok_r(s2, ":", &save), "x") == 0);
    CHECK(strcmp(strtok_r(NULL, ":", &save), "y") == 0);
    return 0;
}
