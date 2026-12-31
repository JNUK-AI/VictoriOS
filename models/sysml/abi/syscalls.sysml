package VictoriosSyscallAbi {
    doc /* Machine-checked mirror of include/victorios/abi/Syscall.hpp constants and numbers. */
    private import ScalarValues::*;

    part def SyscallAbiConstants {
        doc /* Exact kernel/userspace ABI constants verified against include/victorios/abi/Syscall.hpp. */
        attribute kTimerHz : Integer = 100;
        attribute kDefaultRlimitAs : Integer = 70368744177664;
        attribute kMaxDebugWriteBytes : Integer = 4096;
        attribute kMaxExecImageBytes : Integer = 268435456;
        attribute kFallbackExecImageBytes : Integer = 4194304;
        attribute kMaxVmMapBytes : Integer = 70368744177664;
        attribute kSyscallFrameBytes : Integer = 128;
        attribute kPerCpuKernelRspOffset : Integer = 0;
        attribute kPerCpuUserRspScratchOffset : Integer = 8;
        attribute kPerCpuCpuIdOffset : Integer = 16;
    }

    part def VdsoAbiConstants {
        doc /* Exact read-only vDSO clock page ABI constants verified against include/victorios/abi/Vdso.hpp. */
        attribute kVdsoVersion : Integer = 1;
        attribute kVdsoMaxReadRetries : Integer = 64;
        attribute kVdsoClockDataBytes : Integer = 128;
        attribute kVdsoSeqOffset : Integer = 12;
        attribute kVdsoTimerTicksOffset : Integer = 16;
        attribute kVdsoTimerHzOffset : Integer = 24;
        attribute kVdsoWallSecBaseOffset : Integer = 32;
        attribute kVdsoWallNsecBaseOffset : Integer = 40;
        attribute kVdsoWallTickBaseOffset : Integer = 48;
    }

    part def SyscallNumbers {
        doc /* Exact 1-to-1 mirror of victorios::abi::SyscallNumber. */
        attribute WriteDebug : Integer = 1;
        attribute Yield : Integer = 2;
        attribute GetTid : Integer = 3;
        attribute Exit : Integer = 4;
        attribute IpcSend : Integer = 5;
        attribute IpcReceive : Integer = 6;
        attribute IpcCall : Integer = 7;
        attribute IpcReply : Integer = 8;
        attribute CapMint : Integer = 9;
        attribute MapFrame : Integer = 10;
        attribute UnmapFrame : Integer = 11;
        attribute ProcSpawn : Integer = 12;
        attribute VmMap : Integer = 13;
        attribute VmUnmap : Integer = 14;
        attribute SetFsBase : Integer = 15;
        attribute ForkProcess : Integer = 16;
        attribute ExecImage : Integer = 17;
        attribute WaitTid : Integer = 18;
        attribute GetTicks : Integer = 19;
        attribute ReadConsole : Integer = 20;
        attribute KillTid : Integer = 21;
        attribute QueryFrameSize : Integer = 22;
        attribute FutexWait : Integer = 23;
        attribute FutexWake : Integer = 24;
        attribute SigAction : Integer = 25;
        attribute SigProcMask : Integer = 26;
        attribute SigReturn : Integer = 27;
        attribute SigAltStack : Integer = 28;
        attribute SigSuspend : Integer = 29;
        attribute SigPending : Integer = 30;
        attribute SigTimedWait : Integer = 31;
        attribute SigQueue : Integer = 32;
        attribute SetItimer : Integer = 33;
        attribute GetItimer : Integer = 34;
        attribute ThreadExit : Integer = 35;
        attribute QueryFramePhys : Integer = 36;
        attribute PortIo : Integer = 37;
        attribute WallClock : Integer = 38;
        attribute IrqWait : Integer = 39;
        attribute IrqAck : Integer = 40;
        attribute VmProtect : Integer = 41;
        attribute VmMapShared : Integer = 42;
        attribute QueryVirtPhys : Integer = 43;
        attribute SchedSetPolicy : Integer = 44;
        attribute SchedGetPolicy : Integer = 45;
        attribute VmSetFileVma : Integer = 50;
        attribute MemInfo : Integer = 51;
        attribute SetRlimitAs : Integer = 52;
        attribute SetRlimitMemlock : Integer = 53;
        attribute SetMlockFuture : Integer = 54;
        attribute GetEntropy : Integer = 55;
        attribute VmCreateSharedCap : Integer = 56;
        attribute CapRevoke : Integer = 57;
        attribute IpcReplyRecv : Integer = 58;
        attribute IpcCallFast : Integer = 59;
        attribute IpcReplyRecvFast : Integer = 60;
        attribute EdacInfo : Integer = 61;
        attribute RedundancyInfo : Integer = 62;
        attribute RedundancyHeartbeat : Integer = 63;
        attribute Pledge : Integer = 64;
    }

    part def PlannedPhase4Syscalls {
        doc /* Tracking note for POSIX.1-2024 Phase 4 syscalls migrated into SyscallNumbers. */
        attribute kCompletedPhase4Syscalls : Integer = 1;
    }

    part def SyscallErrorNumbers {
        doc /* Negative errno ABI values matching libc/include/errno.h (including kErrMsgSize = -90 for -EMSGSIZE). */
        attribute kErrPerm : Integer = -1;
        attribute kErrNoEnt : Integer = -2;
        attribute kErrSrch : Integer = -3;
        attribute kErrIntr : Integer = -4;
        attribute kErrIo : Integer = -5;
        attribute kErrMsgSize : Integer = -90;
        attribute kErrNoExec : Integer = -8;
        attribute kErrBadCap : Integer = -9;
        attribute kErrChild : Integer = -10;
        attribute kErrAgain : Integer = -11;
        attribute kErrNoMem : Integer = -12;
        attribute kErrPermission : Integer = -13;
        attribute kErrFault : Integer = -14;
        attribute kErrBusy : Integer = -16;
        attribute kErrExist : Integer = -17;
        attribute kErrXDev : Integer = -18;
        attribute kErrNoDev : Integer = -19;
        attribute kErrNotDir : Integer = -20;
        attribute kErrIsDir : Integer = -21;
        attribute kErrInvalidArg : Integer = -22;
        attribute kErrMFile : Integer = -24;
        attribute kErrNotTty : Integer = -25;
        attribute kErrNoSpc : Integer = -28;
        attribute kErrSPipe : Integer = -29;
        attribute kErrPipe : Integer = -32;
        attribute kErrRange : Integer = -34;
        attribute kErrDeadlk : Integer = -35;
        attribute kErrNameTooLong : Integer = -36;
        attribute kErrNoSys : Integer = -38;
        attribute kErrNotEmpty : Integer = -39;
        attribute kErrLoop : Integer = -40;
        attribute kErrNoMsg : Integer = -42;
        attribute kErrIdRm : Integer = -43;
        attribute kErrNotSock : Integer = -88;
        attribute kErrDestAddrReq : Integer = -89;
        attribute kErrNoProtoOpt : Integer = -92;
        attribute kErrProtoNoSupport : Integer = -93;
        attribute kErrOpNotSupp : Integer = -95;
        attribute kErrAfNoSupport : Integer = -97;
        attribute kErrAddrInUse : Integer = -98;
        attribute kErrAddrNotAvail : Integer = -99;
        attribute kErrNetUnreach : Integer = -101;
        attribute kErrConnReset : Integer = -104;
        attribute kErrIsConn : Integer = -106;
        attribute kErrNotConn : Integer = -107;
        attribute kErrTimedOut : Integer = -110;
        attribute kErrConnRefused : Integer = -111;
        attribute kErrAlready : Integer = -114;
        attribute kErrInProgress : Integer = -115;
    }
}
