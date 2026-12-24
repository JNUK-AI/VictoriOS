#include "common.h"
#include <sys/sem.h>
int main(void)
{
    int sid = semget(IPC_PRIVATE, 1, IPC_CREAT | 0666);
    CHECK(sid >= 0);
    CHECK(semctl(sid, 0, SETVAL, 1) == 0);
    CHECK(semctl(sid, 0, GETVAL) == 1);
    struct sembuf op = { 0, -1, 0 };
    CHECK(semop(sid, &op, 1U) == 0 && semctl(sid, 0, GETVAL) == 0);
    CHECK(semctl(sid, 0, IPC_RMID) == 0);
    return 0;
}
