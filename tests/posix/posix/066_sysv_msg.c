#include "common.h"
#include <sys/msg.h>
int main(void)
{
    int qid = msgget(IPC_PRIVATE, IPC_CREAT | 0666);
    CHECK(qid >= 0);
    struct {
        long mtype;
        char mtext[16];
    } tx = { 1L, "msg-ok" }, rx = { 0L, "" };
    CHECK(msgsnd(qid, &tx, 7U, 0) == 0);
    CHECK(msgrcv(qid, &rx, sizeof(rx.mtext), 1L, 0) == 7 && strcmp(rx.mtext, "msg-ok") == 0);
    CHECK(msgctl(qid, IPC_RMID, NULL) == 0);
    return 0;
}
