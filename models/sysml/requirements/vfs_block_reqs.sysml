package VictoriosVfsBlockRequirements {
    doc /* VFS IPC block device adapter requirements for forwarding sector I/O to blk.elf. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SRV-VFS-002'> VfsIpcBlockDeviceAdapter {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Servers";
            clause = "VICTORIOS-SRV-VFS-002";
            normType = "shall";
        }
        doc /* The VFS server shall forward chunked 512-byte sector transfers to blk.elf with bounded failover retry. */
    }

    requirement def <'VICTORIOS-SRV-VFS-002-01'> VfsIpcBlockDeviceAdapterLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Servers";
            clause = "VICTORIOS-SRV-VFS-002-01";
            normType = "shall";
        }
        doc /* The VFS block adapter header shall declare sector constants and the IpcBlockDevice interface satisfying BlockDevice. */
    }

    requirement def <'VICTORIOS-SRV-VFS-002-02'> VfsIpcBlockDeviceAdapterLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Servers";
            clause = "VICTORIOS-SRV-VFS-002-02";
            normType = "shall";
        }
        doc /* The VFS block adapter implementation shall retry pipe errors up to three times across sector calls. */
    }
}
