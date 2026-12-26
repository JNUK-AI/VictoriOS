#include "common.h"
#include <sys/shm.h>
int main(void) {
    int shmid = shmget(IPC_PRIVATE, 4096U, IPC_CREAT | 0666);
    CHECK(shmid >= 0);
    char* p = (char*)shmat(shmid, NULL, 0);
    CHECK(p != (void*)-1);
    strcpy(p, "shm-ok");
    CHECK(strcmp(p, "shm-ok") == 0);
    CHECK(shmdt(p) == 0);
    CHECK(shmctl(shmid, IPC_RMID, NULL) == 0);
    return 0;
}
