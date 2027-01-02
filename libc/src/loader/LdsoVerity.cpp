#include "LoaderCore.hpp"
#include "victorios/elf/MerkleVerity.hpp"
#include "victorios/sys/SecurityPosture.hpp"

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

namespace victorios::libc::loader {

namespace {

/// @brief Return true when `path` begins with `prefix`.
/// @param path Candidate absolute path string.
/// @param prefix Literal directory prefix ending with `/`.
/// @return True when matched.
/// @satisfies VICTORIOS-ELF-003-03
bool startsWithDir(const char* path, const char* prefix) noexcept
{
    for (size_t i = 0U; prefix[i] != '\0'; ++i) {
        if (path[i] != prefix[i]) {
            return false;
        }
    }
    return true;
}

/// @brief Return true when `path` resides under a known writable mount prefix.
/// @param path Candidate shared-object path.
/// @return True for `/tmp/`, `/var/`, `/mnt/`, `/home/`, or `/dev/shm/`.
/// @satisfies VICTORIOS-ELF-003-03
bool isWritableLibraryPath(const char* path) noexcept
{
    return (path != nullptr)
        && (startsWithDir(path, "/tmp/") || startsWithDir(path, "/var/") || startsWithDir(path, "/mnt/")
            || startsWithDir(path, "/home/") || startsWithDir(path, "/dev/shm/"));
}

/// @brief Read `sizeof(hdr) + sizeof(proof)` from `<path>.verity` when present.
/// @param path Shared-object path without `.verity` suffix.
/// @param hdr Output parsed verity header.
/// @param proof Output parsed Merkle proof.
/// @return `1` when read cleanly, `0` when absent, or `-1` when truncated/corrupt.
/// @satisfies VICTORIOS-ELF-003-03
int readVeritySidecar(const char* path, victorios::elf::VerityHeader& hdr, victorios::elf::MerkleProof& proof) noexcept
{
    char sidecar[272] {};
    size_t len = 0U;
    while ((len < 255U) && (path[len] != '\0')) {
        sidecar[len] = path[len];
        ++len;
    }
    static constexpr char kExt[] = ".verity";
    if ((len + sizeof(kExt)) > sizeof(sidecar)) {
        return -1;
    }
    for (size_t i = 0U; i < sizeof(kExt); ++i) {
        sidecar[len + i] = kExt[i];
    }
    const int fd = open(sidecar, O_RDONLY);
    if (fd < 0) {
        return 0;
    }
    const ssize_t hGot = read(fd, &hdr, sizeof(hdr));
    const ssize_t pGot = read(fd, &proof, sizeof(proof));
    (void)close(fd);
    return ((hGot == static_cast<ssize_t>(sizeof(hdr))) && (pGot == static_cast<ssize_t>(sizeof(proof)))) ? 1 : -1;
}

} // namespace

/// @brief Verify one shared-library page digest against a `VerityHeader` Merkle proof.
/// @param hdr Validated verity header holding the trusted Merkle root digest.
/// @param pageBytes Raw bytes of the loaded shared-library page.
/// @param proof Bounded inclusion proof for the page.
/// @return True when the page digest matches the signed Merkle root under policy.
/// @satisfies VICTORIOS-ELF-003-03
bool verifySharedObjectMerkle(const victorios::elf::VerityHeader& hdr, victorios::types::Span<const uint8_t> pageBytes,
    const victorios::elf::MerkleProof& proof) noexcept
{
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    if (!policy.requireSignedExec && !hdr.isValidBounds()) {
        return true;
    }
    return victorios::elf::verifyMerklePage(hdr, pageBytes, proof);
}

/// @brief Reject `dlopen` attempts originating from writable or `noexec` mounts under hardened postures.
/// @param isWritableMount True when the target shared object resides on a writable mount.
/// @param isNoExecMount True when the target mount carries a `noexec` flag.
/// @return True when loading is permitted, or false when policy rejects the load.
/// @satisfies VICTORIOS-ELF-003-03
bool rejectWritableDlopen(bool isWritableMount, bool isNoExecMount) noexcept
{
    const victorios::sys::PosturePolicy policy = victorios::sys::SecurityPostureParser::compileTimePolicy();
    return victorios::elf::checkNoExecMountPolicy(policy.requireSignedExec, isWritableMount, isNoExecMount, false);
}

/// @brief Enforce mount writability and optional `.verity` Merkle checks on a `dlopen` image.
/// @param resolvedPath Requested or resolved shared-object path.
/// @param imageBytes Loaded ELF byte buffer.
/// @param imageSize Byte length of `imageBytes`.
/// @return True when permitted under active posture policy.
/// @satisfies VICTORIOS-ELF-003-03
bool verifyDlopenImagePolicy(const char* resolvedPath, const uint8_t* imageBytes, size_t imageSize) noexcept
{
    if ((resolvedPath == nullptr) || (imageBytes == nullptr)
        || !rejectWritableDlopen(isWritableLibraryPath(resolvedPath), false)) {
        return false;
    }
    victorios::elf::VerityHeader hdr {};
    victorios::elf::MerkleProof proof {};
    const int sidecarRc = readVeritySidecar(resolvedPath, hdr, proof);
    if (sidecarRc < 0) {
        return false;
    }
    if (sidecarRc == 0) {
        return !victorios::sys::SecurityPostureParser::compileTimePolicy().requireSignedExec;
    }
    if (imageSize < victorios::elf::kVerityPageBytes) {
        return false;
    }
    return verifySharedObjectMerkle(
        hdr, victorios::types::Span<const uint8_t>(imageBytes, victorios::elf::kVerityPageBytes), proof);
}

/// @brief Find an already-loaded object matching `resolvedPath`, optionally promoting it to global scope.
/// @satisfies VICTORIOS-ELF-003-03
int32_t findLoadedByResolvedPath(const char* resolvedPath, bool addToGlobalScope) noexcept
{
    if ((resolvedPath == nullptr) || (resolvedPath[0] == '\0')) {
        return -1;
    }
    for (size_t i = 0U; i < loadedObjectCount(); ++i) {
        if (strcmp(loadedObjects()[i].resolvedPath, resolvedPath) == 0) {
            const uint32_t idx = loadedObjects()[i].tableIndex;
            if (addToGlobalScope && !globalScope().contains(idx)) {
                (void)globalScope().add(idx);
            }
            return static_cast<int32_t>(idx);
        }
    }
    return -1;
}

} // namespace victorios::libc::loader
