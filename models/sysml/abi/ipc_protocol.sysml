package VictoriosIpcProtocol {
    doc /* Machine-checked mirror of include/victorios/ipc/ServiceProtocol.hpp wire sizes and opcodes. */
    private import ScalarValues::*;

    part def IpcEndpointLayout {
        doc /* Exact IpcMessage layout verified against include/victorios/ipc/Endpoint.hpp. */
        attribute kIpcMessageBytes : Integer = 72;
    }

    part def IpcWireSizes {
        doc /* Exact wire sizes verified against include/victorios/ipc/ServiceProtocol.hpp. */
        attribute kSharedIpcBufferBytes : Integer = 8192;
        attribute kIpcPathMax : Integer = 256;
        attribute kIpcDataMax : Integer = 7936;
        attribute kVfsCallerCredsBytes : Integer = 88;
        attribute kIpcPayloadMax : Integer = 7848;
        attribute kStatExtMetaBytes : Integer = 48;
        attribute kFlockWireBytes : Integer = 32;
        attribute kFcntlLockWireBytes : Integer = 72;
        attribute kUtimensPayloadBytes : Integer = 24;
    }

    part def DriverOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::DriverOp. */
        attribute ConsoleWrite : Integer = 257; // 0x101
        attribute RamdiskSize : Integer = 258; // 0x102
        attribute RamdiskRead : Integer = 259; // 0x103
        attribute ConsoleRead : Integer = 260; // 0x104
        attribute RtcRead : Integer = 261; // 0x105
        attribute RtcWrite : Integer = 262; // 0x106
        attribute ConsolePoll : Integer = 263; // 0x107
        attribute ConsoleSetMode : Integer = 264; // 0x108
        attribute ConsoleGetWinsize : Integer = 265; // 0x109
        attribute FbGetInfo : Integer = 266; // 0x10a
        attribute FbSetMode : Integer = 267; // 0x10b
        attribute FbGetMapCap : Integer = 268; // 0x10c
        attribute FbRelease : Integer = 269; // 0x10d
        attribute InputRead : Integer = 270; // 0x10e
        attribute InputPoll : Integer = 271; // 0x10f
        attribute RasGetReport : Integer = 272; // 0x110
        attribute AudioIo : Integer = 273; // 0x111
        attribute GpuCtl : Integer = 274; // 0x112
        attribute Shutdown : Integer = 511; // 0x1ff
    }

    part def VfsOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::VfsOp. */
        attribute Open : Integer = 513; // 0x201
        attribute Read : Integer = 514; // 0x202
        attribute Write : Integer = 515; // 0x203
        attribute Close : Integer = 516; // 0x204
        attribute Stat : Integer = 517; // 0x205
        attribute Mkdir : Integer = 518; // 0x206
        attribute Unlink : Integer = 519; // 0x207
        attribute PipeCreate : Integer = 520; // 0x208
        attribute PipeRead : Integer = 521; // 0x209
        attribute PipeWrite : Integer = 522; // 0x20a
        attribute PipeClose : Integer = 523; // 0x20b
        attribute Fstat : Integer = 524; // 0x20c
        attribute ReadDir : Integer = 525; // 0x20d
        attribute ConsoleRead : Integer = 526; // 0x20e
        attribute PipeRef : Integer = 527; // 0x20f
        attribute AddRef : Integer = 528; // 0x210
        attribute Lstat : Integer = 529; // 0x211
        attribute Symlink : Integer = 530; // 0x212
        attribute Readlink : Integer = 531; // 0x213
        attribute Rename : Integer = 532; // 0x214
        attribute Rmdir : Integer = 533; // 0x215
        attribute Chmod : Integer = 534; // 0x216
        attribute Fchmod : Integer = 535; // 0x217
        attribute Truncate : Integer = 536; // 0x218
        attribute Link : Integer = 537; // 0x219
        attribute Mkfifo : Integer = 538; // 0x21a
        attribute GetPath : Integer = 539; // 0x21b
        attribute PipePoll : Integer = 540; // 0x21c
        attribute Sync : Integer = 541; // 0x21d
        attribute StatFs : Integer = 542; // 0x21e
        attribute RtcRead : Integer = 543; // 0x21f
        attribute RtcWrite : Integer = 544; // 0x220
        attribute Chown : Integer = 545; // 0x221
        attribute Fchown : Integer = 546; // 0x222
        attribute Utimens : Integer = 547; // 0x223
        attribute Futimens : Integer = 548; // 0x224
        attribute SetChroot : Integer = 549; // 0x225
        attribute ConsolePoll : Integer = 550; // 0x226
        attribute ConsoleSetMode : Integer = 551; // 0x227
        attribute ConsoleGetWinsize : Integer = 552; // 0x228
        attribute FbGetInfo : Integer = 553; // 0x229
        attribute FbSetMode : Integer = 554; // 0x22a
        attribute FbGetMapCap : Integer = 555; // 0x22b
        attribute FbRelease : Integer = 556; // 0x22c
        attribute InputRead : Integer = 557; // 0x22d
        attribute InputPoll : Integer = 558; // 0x22e
        attribute MountRegister : Integer = 559; // 0x22f
        attribute MountUnregister : Integer = 560; // 0x230
        attribute RasGetReport : Integer = 561; // 0x231
        attribute AudioIo : Integer = 562; // 0x232
        attribute GpuCtl : Integer = 563; // 0x233
        attribute Unveil : Integer = 564; // 0x234
        attribute IronDukeCtl : Integer = 565; // 0x235
        attribute Shutdown : Integer = 767; // 0x2ff
    }

    part def PosixOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::PosixOp. */
        attribute Open : Integer = 769; // 0x301
        attribute Read : Integer = 770; // 0x302
        attribute Write : Integer = 771; // 0x303
        attribute Close : Integer = 772; // 0x304
        attribute Stat : Integer = 773; // 0x305
        attribute Pipe : Integer = 774; // 0x306
        attribute Dup2 : Integer = 775; // 0x307
        attribute Fork : Integer = 776; // 0x308
        attribute WaitPid : Integer = 777; // 0x309
        attribute Kill : Integer = 778; // 0x30a
        attribute ExitProc : Integer = 779; // 0x30b
        attribute GetPid : Integer = 780; // 0x30c
        attribute Fstat : Integer = 781; // 0x30d
        attribute Lseek : Integer = 782; // 0x30e
        attribute GetDents : Integer = 783; // 0x30f
        attribute Mkdir : Integer = 784; // 0x310
        attribute Unlink : Integer = 785; // 0x311
        attribute GetCwd : Integer = 786; // 0x312
        attribute Chdir : Integer = 787; // 0x313
        attribute Dup : Integer = 788; // 0x314
        attribute Fcntl : Integer = 789; // 0x315
        attribute ExecNotify : Integer = 790; // 0x316
        attribute GetPpid : Integer = 791; // 0x317
        attribute Lstat : Integer = 792; // 0x318
        attribute Symlink : Integer = 793; // 0x319
        attribute Readlink : Integer = 794; // 0x31a
        attribute Rename : Integer = 795; // 0x31b
        attribute Rmdir : Integer = 796; // 0x31c
        attribute Chmod : Integer = 797; // 0x31d
        attribute Fchmod : Integer = 798; // 0x31e
        attribute Truncate : Integer = 799; // 0x31f
        attribute Link : Integer = 800; // 0x320
        attribute Umask : Integer = 801; // 0x321
        attribute GetRlimit : Integer = 802; // 0x322
        attribute SetRlimit : Integer = 803; // 0x323
        attribute GetPriority : Integer = 804; // 0x324
        attribute SetPriority : Integer = 805; // 0x325
        attribute GetScheduler : Integer = 806; // 0x326
        attribute SetScheduler : Integer = 807; // 0x327
        attribute GetParam : Integer = 808; // 0x328
        attribute SetParam : Integer = 809; // 0x329
        attribute RegisterTid : Integer = 810; // 0x32a
        attribute Isatty : Integer = 811; // 0x32b
        attribute Mkfifo : Integer = 812; // 0x32c
        attribute Fchdir : Integer = 813; // 0x32d
        attribute PollFd : Integer = 814; // 0x32e
        attribute ReportReaped : Integer = 815; // 0x32f
        attribute MsgGet : Integer = 816; // 0x330
        attribute MsgCtl : Integer = 817; // 0x331
        attribute MsgSnd : Integer = 818; // 0x332
        attribute MsgRcv : Integer = 819; // 0x333
        attribute SemGet : Integer = 820; // 0x334
        attribute SemOp : Integer = 821; // 0x335
        attribute SemCtl : Integer = 822; // 0x336
        attribute ShmGet : Integer = 823; // 0x337
        attribute ShmCtl : Integer = 824; // 0x338
        attribute Socket : Integer = 832; // 0x340
        attribute Bind : Integer = 833; // 0x341
        attribute Listen : Integer = 834; // 0x342
        attribute Accept : Integer = 835; // 0x343
        attribute Connect : Integer = 836; // 0x344
        attribute SockSend : Integer = 837; // 0x345
        attribute SockRecv : Integer = 838; // 0x346
        attribute SockShutdown : Integer = 839; // 0x347
        attribute SockName : Integer = 840; // 0x348
        attribute PeerName : Integer = 841; // 0x349
        attribute GetSockOpt : Integer = 842; // 0x34a
        attribute SetSockOpt : Integer = 843; // 0x34b
        attribute SocketPair : Integer = 844; // 0x34c
        attribute Sync : Integer = 845; // 0x34d
        attribute StatFs : Integer = 846; // 0x34e
        attribute RtcTime : Integer = 847; // 0x34f
        attribute PtyCtl : Integer = 848; // 0x350
        attribute GetFdPath : Integer = 849; // 0x351
        attribute Chown : Integer = 850; // 0x352
        attribute Fchown : Integer = 851; // 0x353
        attribute Utimens : Integer = 852; // 0x354
        attribute Futimens : Integer = 853; // 0x355
        attribute GetCreds : Integer = 854; // 0x356
        attribute SetCreds : Integer = 855; // 0x357
        attribute GetGroups : Integer = 856; // 0x358
        attribute SetGroups : Integer = 857; // 0x359
        attribute Chroot : Integer = 858; // 0x35a
        attribute GetHostname : Integer = 859; // 0x35b
        attribute SetHostname : Integer = 860; // 0x35c
        attribute SetPgid : Integer = 861; // 0x35d
        attribute GetPgid : Integer = 862; // 0x35e
        attribute SetSid : Integer = 863; // 0x35f
        attribute GetSid : Integer = 864; // 0x360
        attribute Tcgetsid : Integer = 865; // 0x361
        attribute GetRusage : Integer = 866; // 0x362
        attribute ShmOpen : Integer = 867; // 0x363
        attribute ShmUnlink : Integer = 868; // 0x364
        attribute ShmInfo : Integer = 869; // 0x365
        attribute ShmResize : Integer = 870; // 0x366
        attribute FcntlLock : Integer = 871; // 0x367
        attribute Fsync : Integer = 872; // 0x368
        attribute MqOpen : Integer = 873; // 0x369
        attribute MqClose : Integer = 874; // 0x36a
        attribute MqUnlink : Integer = 875; // 0x36b
        attribute MqSend : Integer = 876; // 0x36c
        attribute MqRecv : Integer = 877; // 0x36d
        attribute MqGetAttr : Integer = 878; // 0x36e
        attribute MqSetAttr : Integer = 879; // 0x36f
        attribute SemOpen : Integer = 880; // 0x370
        attribute SemClose : Integer = 881; // 0x371
        attribute SemUnlink : Integer = 882; // 0x372
        attribute PosixSemCtl : Integer = 883; // 0x373
        attribute MqNotify : Integer = 884; // 0x374
        attribute MqWaiter : Integer = 885; // 0x375
        attribute SigQueueVal : Integer = 886; // 0x376
        attribute FileMmap : Integer = 887; // 0x377
        attribute SemInfo : Integer = 888; // 0x378
        attribute SetNoCldWait : Integer = 889; // 0x379
        attribute SetWallClock : Integer = 890; // 0x37a
        attribute Pread : Integer = 891; // 0x37b
        attribute Pwrite : Integer = 892; // 0x37c
        attribute PollBatch : Integer = 893; // 0x37d
        attribute PollEpochMap : Integer = 894; // 0x37e
        attribute SockSendMsg : Integer = 895; // 0x37f
        attribute SockRecvMsg : Integer = 896; // 0x380
        attribute FbIoctl : Integer = 897; // 0x381
        attribute FbGetMapCap : Integer = 898; // 0x382
        attribute MountProvider : Integer = 899; // 0x383
        attribute Umount : Integer = 900; // 0x384
        attribute SvcSpawnConfined : Integer = 901; // 0x385
        attribute SvcSignalReap : Integer = 902; // 0x386
        attribute SvcPreBindSocket : Integer = 903; // 0x387
        attribute SvcCtl : Integer = 904; // 0x388
        attribute Shutdown : Integer = 1023; // 0x3ff
    }

    part def NetOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::NetOp. */
        attribute Socket : Integer = 1025; // 0x401
        attribute Bind : Integer = 1026; // 0x402
        attribute Listen : Integer = 1027; // 0x403
        attribute Accept : Integer = 1028; // 0x404
        attribute Connect : Integer = 1029; // 0x405
        attribute SendTo : Integer = 1030; // 0x406
        attribute RecvFrom : Integer = 1031; // 0x407
        attribute Shutdown : Integer = 1032; // 0x408
        attribute Close : Integer = 1033; // 0x409
        attribute AddRef : Integer = 1034; // 0x40a
        attribute PollFd : Integer = 1035; // 0x40b
        attribute SockName : Integer = 1036; // 0x40c
        attribute PeerName : Integer = 1037; // 0x40d
        attribute GetSockOpt : Integer = 1038; // 0x40e
        attribute SetSockOpt : Integer = 1039; // 0x40f
        attribute SocketPair : Integer = 1040; // 0x410
        attribute NicStatus : Integer = 1041; // 0x411
        attribute ServerShutdown : Integer = 1279; // 0x4ff
    }

    part def BlkOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::BlkOp. */
        attribute Info : Integer = 1281; // 0x501
        attribute ReadSectors : Integer = 1282; // 0x502
        attribute WriteSectors : Integer = 1283; // 0x503
        attribute Flush : Integer = 1284; // 0x504
        attribute Shutdown : Integer = 1535; // 0x5ff
    }

    part def SvcOps {
        doc /* Exact 1-to-1 mirror of victorios::ipc::SvcOp. */
        attribute CommitGeneration : Integer = 1537; // 0x601
        attribute RollbackGeneration : Integer = 1538; // 0x602
        attribute StartService : Integer = 1539; // 0x603
        attribute StopService : Integer = 1540; // 0x604
        attribute RestartService : Integer = 1541; // 0x605
        attribute QueryStatus : Integer = 1542; // 0x606
        attribute ReadLog : Integer = 1543; // 0x607
        attribute ReportExit : Integer = 1544; // 0x608
        attribute MarkReady : Integer = 1545; // 0x609
        attribute Shutdown : Integer = 1791; // 0x6ff
    }
}
