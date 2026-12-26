#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/VfsTypes.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Virtual File System (`VFS`) path normalisation, symlink expansion, and `DAC` lookup layer.
namespace victorios::fs {

/// @brief Non-polymorphic base implementing `VFS` path resolution and permission checks.
/// @satisfies VICTORIOS-SRV-VFS-001-13
class VfsPathBase : public VfsStateBase {
public:
    /// @brief Normalise rawPath by collapsing slashes and resolving "." and ".." segments.
    /// @param rawPath Input absolute or relative POSIX path string.
    /// @param outBuf Destination character buffer receiving the canonical null-terminated path.
    /// @param outCap Byte capacity of outBuf (must be >= 2).
    /// @param outLen Output length of the normalised path excluding null byte.
    /// @return True when rawPath normalised cleanly within outCap.
    static bool normalizePath(
        victorios::types::StringView rawPath, char* outBuf, size_t outCap, size_t& outLen) noexcept
    {
        if (rawPath.empty() || (outBuf == nullptr) || (outCap < 2U))
            return false;

        size_t pos    = 0U;
        outBuf[0]     = '/';
        size_t cursor = 1U;
        victorios::types::StringView seg {};
        while (nextPathSegment(rawPath, pos, seg)) {
            if (viewsEqual(seg, "."))
                continue;
            if (viewsEqual(seg, "..")) {
                popPathSegment(outBuf, cursor);
                continue;
            }
            if (!appendPathSegment(outBuf, outCap, cursor, seg))
                return false;
        }

        outBuf[cursor] = '\0';
        outLen         = cursor;
        return true;
    }

    /// @brief Resolve rawPath relative to cwd into a canonical null-terminated path.
    /// @param cwd Current working directory starting with '/'.
    /// @param rawPath Input absolute or relative POSIX path.
    /// @param outBuf Destination character buffer.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output length of the normalised path excluding null byte.
    /// @return True when resolution succeeded within outCap.
    static bool resolvePath(victorios::types::StringView cwd, victorios::types::StringView rawPath, char* outBuf,
        size_t outCap, size_t& outLen) noexcept
    {
        if (rawPath.empty())
            return false;
        if (rawPath[0] == '/')
            return normalizePath(rawPath, outBuf, outCap, outLen);

        char joined[kMaxVfsPathLen] {};
        size_t pos = 0U;
        if (cwd.empty() || (cwd[0] != '/')) {
            joined[pos++] = '/';
        } else {
            if (cwd.size() >= sizeof(joined))
                return false;
            for (size_t i = 0U; i < cwd.size(); ++i)
                joined[pos++] = cwd[i];
        }
        if ((pos > 0U) && (joined[pos - 1U] != '/')) {
            if (pos + 1U >= sizeof(joined))
                return false;
            joined[pos++] = '/';
        }
        if (pos + rawPath.size() >= sizeof(joined))
            return false;
        for (size_t i = 0U; i < rawPath.size(); ++i)
            joined[pos++] = rawPath[i];

        return normalizePath(victorios::types::StringView(joined, pos), outBuf, outCap, outLen);
    }

    /// @brief Configure the active `chroot` root directory confining symlink expansion.
    /// @param rootDir Absolute jail root path; empty or invalid input resets to `"/"`.
    void setChrootDir(victorios::types::StringView rootDir) noexcept
    {
        char norm[kMaxVfsPathLen] {};
        size_t normLen = 0U;
        if (rootDir.empty() || !normalizePath(rootDir, norm, sizeof(norm), normLen)) {
            m_chrootDir[0] = '/';
            m_chrootDir[1] = '\0';
            m_chrootLen    = 1U;
            return;
        }
        for (size_t i = 0U; i <= normLen; ++i)
            m_chrootDir[i] = norm[i];
        m_chrootLen = normLen;
    }

    /// @brief Check whether a normalised path lies inside the active `chroot` jail.
    /// @param path Normalised absolute path.
    /// @return True when no jail is active or `path` is within `m_chrootDir`.
    bool isPathWithinChroot(victorios::types::StringView path) const noexcept
    {
        if (m_chrootLen <= 1U)
            return true;
        if (path.size() < m_chrootLen)
            return false;
        for (size_t i = 0U; i < m_chrootLen; ++i) {
            if (path[i] != m_chrootDir[i])
                return false;
        }
        return (path.size() == m_chrootLen) || (path[m_chrootLen] == '/');
    }

protected:
    /// @brief Extract the next slash-delimited segment from `rawPath` starting at `pos`.
    /// @param rawPath Input POSIX path string.
    /// @param pos Cursor advanced past the extracted segment.
    /// @param outSeg Output non-empty segment slice.
    /// @return True when a segment was extracted, or false at end of path.
    static bool nextPathSegment(
        victorios::types::StringView rawPath, size_t& pos, victorios::types::StringView& outSeg) noexcept
    {
        while ((pos < rawPath.size()) && (rawPath[pos] == '/'))
            ++pos;
        if (pos >= rawPath.size())
            return false;
        const size_t segStart = pos;
        while ((pos < rawPath.size()) && (rawPath[pos] != '/'))
            ++pos;
        outSeg = victorios::types::StringView(rawPath.data() + segStart, pos - segStart);
        return true;
    }

    /// @brief Copy a child filename into `outName` with null termination.
    /// @param src Pointer to the start of the child basename.
    /// @param baseLen Byte length of the child basename.
    /// @param outName Destination character buffer.
    /// @param outCap Byte capacity of `outName`.
    /// @return Copied byte count excluding null terminator.
    static size_t copyChildName(const char* src, size_t baseLen, char* outName, size_t outCap) noexcept
    {
        const size_t copyLen = baseLen < (outCap - 1U) ? baseLen : (outCap - 1U);
        for (size_t c = 0U; c < copyLen; ++c)
            outName[c] = src[c];
        outName[copyLen] = '\0';
        return copyLen;
    }

    /// @brief Remove the trailing path segment from a normalised path buffer.
    /// @param buf Path buffer being normalised.
    /// @param cursor Current write cursor inside `buf`.
    static void popPathSegment(const char* buf, size_t& cursor) noexcept
    {
        if (cursor <= 1U)
            return;
        --cursor;
        while ((cursor > 1U) && (buf[cursor - 1U] != '/'))
            --cursor;
        if (cursor > 1U)
            --cursor;
    }

    /// @brief Append one path segment to a normalised path buffer with bounds checking.
    /// @param outBuf Destination path buffer.
    /// @param outCap Byte capacity of `outBuf`.
    /// @param cursor Current write cursor inside `outBuf`.
    /// @param seg Non-empty segment slice without slashes.
    /// @return True when `seg` fits within `outCap`.
    static bool appendPathSegment(
        char* outBuf, size_t outCap, size_t& cursor, victorios::types::StringView seg) noexcept
    {
        const size_t needed = (cursor == 1U ? 0U : 1U) + seg.size();
        if (cursor + needed >= outCap)
            return false;
        if (cursor > 1U)
            outBuf[cursor++] = '/';
        for (size_t i = 0U; i < seg.size(); ++i)
            outBuf[cursor++] = seg[i];
        return true;
    }

    /// @brief Extract the immediate parent directory path of a normalised absolute path.
    /// @param normPath Normalised canonical absolute path with length >= 2.
    /// @param outBuf Destination buffer receiving the parent path.
    /// @param outCap Byte capacity of outBuf.
    /// @param outLen Output parent path length excluding null terminator.
    /// @return True when a parent component was extracted into outBuf.
    static bool parentPathOf(
        victorios::types::StringView normPath, char* outBuf, size_t outCap, size_t& outLen) noexcept
    {
        if ((normPath.size() <= 1U) || (outBuf == nullptr) || (outCap < 2U))
            return false;
        size_t lastSlash = normPath.size() - 1U;
        while ((lastSlash > 0U) && (normPath[lastSlash] != '/'))
            --lastSlash;
        const size_t parentLen = (lastSlash == 0U) ? 1U : lastSlash;
        if (parentLen + 1U > outCap)
            return false;
        for (size_t i = 0U; i < parentLen; ++i)
            outBuf[i] = normPath[i];
        outBuf[parentLen] = '\0';
        outLen            = parentLen;
        return true;
    }

    /// @brief Return the parent directory slice of prefix `cur[0..pos)`.
    /// @param cur Active path buffer.
    /// @param pos End index of the component prefix inside `cur`.
    /// @return Parent directory `StringView` (`"/"` for top-level entries).
    static victorios::types::StringView parentDirSlice(const char* cur, size_t pos) noexcept
    {
        size_t slash = pos - 1U;
        while ((slash > 0U) && (cur[slash] != '/'))
            --slash;
        return victorios::types::StringView(cur, slash == 0U ? 1U : slash);
    }

    /// @brief Check whether `childPath` begins with `dirView` followed by a slash.
    /// @param childPath Null-terminated candidate path.
    /// @param plen Precomputed length of `childPath`.
    /// @param dirView Canonical parent directory path.
    /// @param outBaseStart Output starting index of the basename inside `childPath`.
    /// @return True when `childPath` resides beneath `dirView`.
    static bool matchParentPrefix(
        const char* childPath, size_t plen, victorios::types::StringView dirView, size_t& outBaseStart) noexcept
    {
        if ((dirView.size() == 1U) && (dirView[0] == '/')) {
            outBaseStart = 1U;
            return (plen >= 2U) && (childPath[0] == '/');
        }
        if ((plen <= dirView.size() + 1U) || (childPath[dirView.size()] != '/'))
            return false;
        for (size_t k = 0U; k < dirView.size(); ++k) {
            if (childPath[k] != dirView[k])
                return false;
        }
        outBaseStart = dirView.size() + 1U;
        return true;
    }

    /// @brief Check whether `childPath` is a direct child of `dirView` and return its basename slice.
    /// @param childPath Null-terminated canonical path of a candidate node.
    /// @param dirView Canonical path of the parent directory.
    /// @param outBaseStart Output starting index of the basename inside `childPath`.
    /// @param outBaseLen Output byte length of the basename.
    /// @return True when `childPath` is an immediate child of `dirView`.
    static bool matchDirectChild(
        const char* childPath, victorios::types::StringView dirView, size_t& outBaseStart, size_t& outBaseLen) noexcept
    {
        const size_t plen = cStringLen(childPath);
        if (!matchParentPrefix(childPath, plen, dirView, outBaseStart))
            return false;
        for (size_t k = outBaseStart; k < plen; ++k) {
            if (childPath[k] == '/')
                return false;
        }
        outBaseLen = plen - outBaseStart;
        return true;
    }

    /// @brief Search m_nodes for an active entry matching exact normalised path.
    /// @param normPath Canonical normalised path.
    /// @return Node index on hit, or -1 when missing.
    int32_t findNodeIndex(victorios::types::StringView normPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if ((m_nodes[i].kind != NodeKind::Unused) && pathEquals(m_nodes[i].path, normPath))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Check whether directory `dirPath` contains any direct or nested child nodes.
    /// @param dirPath Normalised canonical directory path.
    /// @return True when at least one child path begins with `dirPath/`.
    bool directoryHasChildren(victorios::types::StringView dirPath) const noexcept
    {
        for (size_t i = 0U; i < kMaxVfsNodes; ++i) {
            if (m_nodes[i].kind == NodeKind::Unused)
                continue;
            const char* p = m_nodes[i].path;
            size_t plen   = 0U;
            while ((plen < kMaxVfsPathLen) && (p[plen] != '\0'))
                ++plen;
            if ((plen <= dirPath.size() + 1U) || (p[dirPath.size()] != '/'))
                continue;
            bool match = true;
            for (size_t k = 0U; k < dirPath.size(); ++k) {
                if (p[k] != dirPath[k]) {
                    match = false;
                    break;
                }
            }
            if (match)
                return true;
        }
        return false;
    }

    /// @brief Expand a symbolic link target inside an active `chroot` jail.
    /// @param parentDir Normalised parent directory containing the symlink.
    /// @param symTarget Raw symlink target string.
    /// @param base Destination buffer for the expanded base path.
    /// @param baseCap Byte capacity of `base`.
    /// @param baseLen Output length of `base`.
    /// @return Zero on success, or negative errno.
    int64_t expandChrootSymlink(victorios::types::StringView parentDir, victorios::types::StringView symTarget,
        char* base, size_t baseCap, size_t& baseLen) const noexcept
    {
        if (!isPathWithinChroot(parentDir))
            return victorios::abi::kErrNoEnt;
        char relNorm[kMaxVfsPathLen] {};
        size_t relNormLen = 0U;
        if (symTarget[0] == '/') {
            if (!normalizePath(symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrInvalidArg;
        } else {
            const char* relPtr  = (parentDir.size() == m_chrootLen) ? "/" : (parentDir.data() + m_chrootLen);
            const size_t relLen = (parentDir.size() == m_chrootLen) ? 1U : (parentDir.size() - m_chrootLen);
            if (!resolvePath(
                    victorios::types::StringView(relPtr, relLen), symTarget, relNorm, sizeof(relNorm), relNormLen))
                return victorios::abi::kErrNameTooLong;
        }
        if (m_chrootLen + relNormLen >= baseCap)
            return victorios::abi::kErrNameTooLong;
        for (size_t k = 0U; k < m_chrootLen; ++k)
            base[k] = m_chrootDir[k];
        const size_t copyOff = ((relNormLen == 1U) && (relNorm[0] == '/')) ? 1U : 0U;
        for (size_t k = copyOff; k < relNormLen; ++k)
            base[m_chrootLen + k - copyOff] = relNorm[k];
        baseLen       = m_chrootLen + (relNormLen - copyOff);
        base[baseLen] = '\0';
        return 0LL;
    }

    /// @brief Substitute one symbolic link prefix at `pos` inside `cur` and re-normalise.
    /// @param cur Active path buffer updated in place.
    /// @param curLen Active path length updated in place.
    /// @param pos End index of the symlink prefix inside `cur`.
    /// @param pNode Symlink VFS node providing `targetPath`.
    /// @return Zero on success, or negative errno.
    int64_t expandSymlinkAt(char* cur, size_t& curLen, size_t pos, const VfsNode& pNode) const noexcept
    {
        const size_t symLen = cStringLen(pNode.targetPath);
        if (symLen == 0U)
            return victorios::abi::kErrNoEnt;

        const victorios::types::StringView parentDir = parentDirSlice(cur, pos);
        const victorios::types::StringView symTarget(pNode.targetPath, symLen);

        char base[kMaxVfsPathLen] {};
        size_t baseLen = 0U;
        if (m_chrootLen > 1U) {
            const int64_t chrootErr = expandChrootSymlink(parentDir, symTarget, base, sizeof(base), baseLen);
            if (chrootErr != 0LL)
                return chrootErr;
        } else if (!resolvePath(parentDir, symTarget, base, sizeof(base), baseLen)) {
            return victorios::abi::kErrNameTooLong;
        }
        // else: intentionally unhandled

        const size_t suffixLen = curLen - pos;
        if (baseLen + suffixLen >= sizeof(base))
            return victorios::abi::kErrNameTooLong;
        for (size_t s = 0U; s < suffixLen; ++s)
            base[baseLen + s] = cur[pos + s];
        return normalizePath(victorios::types::StringView(base, baseLen + suffixLen), cur, kMaxVfsPathLen, curLen)
            ? 0LL
            : victorios::abi::kErrInvalidArg;
    }

    /// @brief Scan `cur` once for non-directory intermediates or a symlink to expand.
    /// @param cur Active path buffer updated when a symlink expands.
    /// @param curLen Active path length updated when a symlink expands.
    /// @param followFinal True to expand a trailing symbolic link.
    /// @param outExpanded Output flag set to true when one symlink was expanded.
    /// @return Zero on success, or negative errno on error.
    int64_t stepSymlinkResolution(char* cur, size_t& curLen, bool followFinal, bool& outExpanded) const noexcept
    {
        outExpanded = false;
        for (size_t pos = 1U; pos <= curLen; ++pos) {
            if ((pos < curLen) && (cur[pos] != '/'))
                continue;
            const bool isFinal = (pos == curLen);
            const int32_t pIdx = findNodeIndex(victorios::types::StringView(cur, pos));
            if (pIdx < 0)
                continue;
            const VfsNode& pNode = m_nodes[static_cast<size_t>(pIdx)];
            if (!isFinal && (pNode.kind != NodeKind::Directory) && (pNode.kind != NodeKind::Symlink))
                return victorios::abi::kErrNotDir;
            if ((pNode.kind == NodeKind::Symlink) && (!isFinal || followFinal)) {
                outExpanded = true;
                return expandSymlinkAt(cur, curLen, pos, pNode);
            }
        }
        return 0LL;
    }

    /// @brief Resolve rawPath across parent and optionally final symbolic link components.
    /// @param rawPath Input POSIX path string.
    /// @param followFinal True to follow a trailing symbolic link, or false for `lstat`/`unlink`.
    /// @param out Output buffer, length, and resolved node index descriptor.
    /// @return Zero when `out.idx >= 0`, `kErrNoEnt` when absent, or `kErrInvalidArg`/`kErrLoop`/`kErrNotDir`.
    int64_t resolvePathWithSymlinks(
        victorios::types::StringView rawPath, bool followFinal, ResolvedPathOut& out) const noexcept
    {
        out.idx = -1;
        out.len = 0U;
        if ((out.buf == nullptr) || (out.cap < 2U))
            return victorios::abi::kErrInvalidArg;
        if (!normalizePath(rawPath, out.buf, out.cap, out.len))
            return victorios::abi::kErrInvalidArg;

        char cur[kMaxVfsPathLen] {};
        size_t curLen = out.len;
        for (size_t i = 0U; i <= curLen; ++i)
            cur[i] = out.buf[i];

        for (size_t hop = 0U; hop < 8U; ++hop) {
            bool expanded         = false;
            const int64_t stepErr = stepSymlinkResolution(cur, curLen, followFinal, expanded);
            if (stepErr != 0LL) {
                if (stepErr == victorios::abi::kErrNoEnt) {
                    out.buf[0] = '\0';
                    out.len    = 0U;
                }
                return stepErr;
            }
            if (!expanded) {
                const victorios::types::StringView finalView(cur, curLen);
                if (!isPathWithinChroot(finalView)) {
                    out.buf[0] = '\0';
                    out.len    = 0U;
                    return victorios::abi::kErrNoEnt;
                }
                for (size_t i = 0U; i <= curLen; ++i)
                    out.buf[i] = cur[i];
                out.len = curLen;
                out.idx = findNodeIndex(finalView);
                return out.idx >= 0 ? 0LL : victorios::abi::kErrNoEnt;
            }
        }
        return victorios::abi::kErrLoop;
    }

    /// @brief Verify search (execute) permission on every existing parent directory of normPath.
    /// @param normPath Normalised canonical absolute path.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when search is permitted, or `kErrPermission` when denied.
    int64_t checkSearchPerm(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        if (creds.isRoot())
            return 0LL;
        for (size_t pos = 1U; pos < normPath.size(); ++pos) {
            if (normPath[pos] != '/')
                continue;
            const int32_t pIdx = findNodeIndex(victorios::types::StringView(normPath.data(), pos));
            if (pIdx < 0)
                return victorios::abi::kErrNoEnt;
            const VfsNode& pNode = m_nodes[static_cast<size_t>(pIdx)];
            if (pNode.kind != NodeKind::Directory)
                return victorios::abi::kErrNotDir;
            if (!victorios::sys::checkFileAccess(creds, pNode.mode, pNode.uid, pNode.gid, victorios::sys::kAccessExec))
                return victorios::abi::kErrPermission;
        }
        return 0LL;
    }

    /// @brief Verify write and search permission on the parent directory for node creation.
    /// @param normPath Normalised canonical absolute path of the new node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when creation is permitted, or negative errno.
    int64_t checkParentCreate(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        if (normPath.empty() || !isPathWithinChroot(normPath))
            return victorios::abi::kErrNoEnt;
        const int64_t searchErr = checkSearchPerm(normPath, creds);
        if (searchErr != 0LL)
            return searchErr;
        char parentBuf[kMaxVfsPathLen] {};
        size_t parentLen = 0U;
        if (!parentPathOf(normPath, parentBuf, sizeof(parentBuf), parentLen))
            return victorios::abi::kErrExist;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(parentBuf, parentLen));
        if (parentIdx < 0)
            return victorios::abi::kErrNoEnt;
        const VfsNode& parent = m_nodes[static_cast<size_t>(parentIdx)];
        if (parent.kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        if (!victorios::sys::checkFileAccess(
                creds, parent.mode, parent.uid, parent.gid, victorios::sys::kAccessWrite | victorios::sys::kAccessExec))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Verify write and search permission on the parent directory for node removal.
    /// @param normPath Normalised canonical absolute path of the removed node.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when removal is permitted, or negative errno.
    int64_t checkParentRemove(
        victorios::types::StringView normPath, const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        return checkParentCreate(normPath, creds);
    }

    /// @brief Apply the sticky-bit removal rule against the parent of normPath.
    /// @param normPath Normalised canonical absolute path of the removed node.
    /// @param child Node being removed.
    /// @param creds Caller credentials used for the `DAC` check.
    /// @return Zero when removal is permitted, or `kErrPermission` when denied.
    int64_t checkStickyRemove(victorios::types::StringView normPath, const VfsNode& child,
        const victorios::sys::ProcessCredentials& creds) const noexcept
    {
        char parentBuf[kMaxVfsPathLen] {};
        size_t parentLen = 0U;
        if (!parentPathOf(normPath, parentBuf, sizeof(parentBuf), parentLen))
            return 0LL;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(parentBuf, parentLen));
        if (parentIdx < 0)
            return 0LL;
        const VfsNode& parent = m_nodes[static_cast<size_t>(parentIdx)];
        if (!victorios::sys::canRemoveInDir(creds, parent.mode, parent.uid, child.uid))
            return victorios::abi::kErrPermission;
        return 0LL;
    }

    /// @brief Verify that the immediate parent directory of normPath exists as a Directory.
    /// @param normPath Normalised canonical absolute path with length >= 2.
    /// @return Zero if parent is a valid Directory, or negative errno.
    int64_t validateParentDirectory(victorios::types::StringView normPath) const noexcept
    {
        if (normPath.size() <= 1U)
            return victorios::abi::kErrExist;
        size_t lastSlash = normPath.size() - 1U;
        while ((lastSlash > 0U) && (normPath[lastSlash] != '/'))
            --lastSlash;
        const size_t parentLen  = (lastSlash == 0U) ? 1U : lastSlash;
        const int32_t parentIdx = findNodeIndex(victorios::types::StringView(normPath.data(), parentLen));
        if (parentIdx < 0)
            return victorios::abi::kErrNoEnt;
        if (m_nodes[static_cast<size_t>(parentIdx)].kind != NodeKind::Directory)
            return victorios::abi::kErrNotDir;
        return 0LL;
    }
};

} // namespace victorios::fs
