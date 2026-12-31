#include "LoaderCore.hpp"
#include "victorios/elf/MerkleVerity.hpp"
#include "victorios/sys/SecurityPosture.hpp"

namespace victorios::libc::loader {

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

} // namespace victorios::libc::loader
