#ifndef VICTORIOS_SYS_MOUNT_H
#define VICTORIOS_SYS_MOUNT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Mount flag requesting read-only access for an external provider.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_RDONLY 0x01U

/// @brief Mount flag setting close-on-exec on the returned provider descriptor.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_CLOEXEC 0x02U

/// @brief Unmount flag requesting forced detachment of busy mounts.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_FORCE 0x01U

/// @brief Unmount flag requesting lazy namespace detachment.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_DETACH 0x02U

/// @brief Node kind code identifying a regular file.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_NODE_FILE 1U

/// @brief Node kind code identifying a directory.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_NODE_DIR 2U

/// @brief Node kind code identifying a symbolic link.
/// @satisfies VICTORIOS-CORE-004-02
#define MNT_NODE_SYMLINK 4U

/// @brief Byte size of the `MAP_SHARED` mount-provider transfer window (`64 kB`).
/// @satisfies VICTORIOS-CORE-004-02
#define MOUNT_TRANSFER_WINDOW_BYTES 65536UL

/// @brief Provider operation opcodes delivered through `MountProviderReq::op`.
/// @satisfies VICTORIOS-CORE-004-02
enum MountProviderOp {
    /// @brief Unused sentinel operation code.
    MNT_OP_NONE = 0,
    /// @brief Query metadata for a mount-relative path.
    MNT_OP_STAT = 1,
    /// @brief Open or create a mount-relative file or directory.
    MNT_OP_OPEN = 2,
    /// @brief Close an open provider handle.
    MNT_OP_CLOSE = 3,
    /// @brief Read bytes into the `64 kB` shared transfer window.
    MNT_OP_READ = 4,
    /// @brief Write bytes from the `64 kB` shared transfer window.
    MNT_OP_WRITE = 5,
    /// @brief Read one directory entry at index `offset`.
    MNT_OP_READDIR = 6,
    /// @brief Create a directory under the mount prefix.
    MNT_OP_MKDIR = 7,
    /// @brief Remove a regular file or symbolic link.
    MNT_OP_UNLINK = 8,
    /// @brief Remove an empty directory.
    MNT_OP_RMDIR = 9,
    /// @brief Resize an open regular file handle.
    MNT_OP_TRUNCATE = 10,
    /// @brief Read a symbolic link target string.
    MNT_OP_READLINK = 11
};

/// @brief Fixed `320 B` request read from a mount-provider descriptor.
/// @satisfies VICTORIOS-CORE-004-02
struct MountProviderReq {
    /// @brief Monotonic request identifier echoed in `MountProviderRep::req_id`.
    uint64_t req_id;
    /// @brief Operation opcode from `enum MountProviderOp`.
    uint32_t op;
    /// @brief Access or operation flags.
    uint32_t flags;
    /// @brief Unix permission mode bits for creation requests.
    uint32_t mode;
    /// @brief Effective user identifier of the client.
    uint32_t uid;
    /// @brief Effective group identifier of the client.
    uint32_t gid;
    /// @brief Byte length of the null-terminated `rel_path` string.
    uint32_t path_len;
    /// @brief Provider-assigned open handle identifier.
    uint64_t handle;
    /// @brief Byte offset or directory entry index.
    uint64_t offset;
    /// @brief Requested transfer byte length or truncate target size.
    uint64_t length;
    /// @brief Null-terminated path relative to the mount prefix.
    char rel_path[256];
    /// @brief Reserved alignment padding kept zero.
    uint8_t reserved[8];
};

/// @brief Fixed `304 B` reply written to a mount-provider descriptor.
/// @satisfies VICTORIOS-CORE-004-02
struct MountProviderRep {
    /// @brief Matching request identifier from `MountProviderReq::req_id`.
    uint64_t req_id;
    /// @brief Non-negative result value or negative errno status.
    int64_t status;
    /// @brief Provider-assigned open handle identifier returned by `MNT_OP_OPEN`.
    uint64_t handle;
    /// @brief File size in bytes for metadata replies.
    uint64_t size_bytes;
    /// @brief Inode identifier for metadata and directory replies.
    uint64_t inode;
    /// @brief Entry kind (`MNT_NODE_FILE`, `MNT_NODE_DIR`, or `MNT_NODE_SYMLINK`).
    uint32_t kind;
    /// @brief Unix permission mode bits (`07777`).
    uint32_t mode;
    /// @brief Null-terminated directory entry name or symbolic-link target.
    char name[256];
};

/// @brief Register a root-owned external `VFS` mount provider at `target`.
/// @param target Normalised absolute mount path (excluding `/`, `/dev`, and `/proc`).
/// @param flags Bitwise combination of `MNT_RDONLY` and `MNT_CLOEXEC`.
/// @param out_window Optional output receiving the mapped `64 kB` shared transfer window.
/// @param out_window_bytes Optional output receiving the transfer window size in bytes.
/// @return Pollable provider file descriptor on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-CORE-004-02
int mount_provider(const char* target, uint32_t flags, void** out_window, size_t* out_window_bytes);

/// @brief Unmount an active external `VFS` mount provider at `target`.
/// @param target Normalised absolute mount path.
/// @param flags Optional unmount flags (`MNT_FORCE`, `MNT_DETACH`).
/// @return Zero on success, or `-1` with `errno` set.
/// @satisfies VICTORIOS-CORE-004-02
int umount2(const char* target, int flags);

#ifdef __cplusplus
}
#endif

#endif
