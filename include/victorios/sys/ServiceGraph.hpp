#pragma once

#include "victorios/sys/ServiceManifest.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Acyclic capability-routed service dependency graph and supervision tree validator.
namespace victorios::sys {

/// @brief Maximum declared userspace services in one generation.
inline constexpr size_t kMaxServices = 32U;
/// @brief Maximum directed capability edges in one service graph.
inline constexpr size_t kMaxDependencyEdges = 64U;
/// @brief Maximum supervision tree nesting depth below `"root"`.
inline constexpr size_t kMaxSupervisionDepth = 4U;
/// @brief Sentinel supervisor index denoting the built-in root supervisor.
inline constexpr uint8_t kRootSupervisorIdx = 0xFFU;

/// @brief Validation error codes returned by `ServiceGraph`.
/// @satisfies VICTORIOS-SVC-001-03
enum class ServiceGraphError : uint8_t {
    /// @brief Graph resolved cleanly with acyclic capability and supervision edges.
    Ok = 0U,
    /// @brief Graph contained zero registered services.
    EmptyGraph = 1U,
    /// @brief Service table reached `kMaxServices` capacity.
    CapacityExceeded = 2U,
    /// @brief Two services declared the same logical service name.
    DuplicateService = 3U,
    /// @brief Two services exported conflicting capabilities or ports.
    DuplicateCapability = 4U,
    /// @brief Required non-VFS capability had no matching provider.
    UnresolvedCapability = 5U,
    /// @brief Dependency or supervision cycle detected.
    CycleDetected = 6U,
    /// @brief Capability edge count exceeded `kMaxDependencyEdges`.
    EdgeOverflow = 7U,
    /// @brief Supervision tree exceeded `kMaxSupervisionDepth`.
    DepthExceeded = 8U,
    /// @brief Child confinement bundle widened beyond parent supervisor authority.
    ConfinementEscalation = 9U,
    /// @brief Declared parent supervisor name matched no registered service.
    UnknownSupervisor = 10U
};

/// @brief Directed capability binding connecting one consumer import to one provider export.
/// @satisfies VICTORIOS-SVC-001-03
struct ServiceEdge {
    /// @brief Service index of the consuming service.
    uint8_t consumerIdx { 0U };
    /// @brief Service index of the providing service.
    uint8_t providerIdx { 0U };
    /// @brief Import slot index inside `consumer.requiredCaps`.
    uint8_t requireIdx { 0U };
    /// @brief Export slot index inside `provider.provides`.
    uint8_t provideIdx { 0U };
};

/// @brief Static capability-routed dependency graph and topological ordering resolver.
/// @satisfies VICTORIOS-SVC-001-03
class ServiceGraph {
public:
    /// @brief Construct an empty unresolved service graph.
    constexpr ServiceGraph() noexcept = default;

    /// @brief Reset all services, edges, and resolved topological schedules.
    /// @satisfies VICTORIOS-SVC-001-03
    void reset() noexcept
    {
        m_count    = 0U;
        m_edgeCnt  = 0U;
        m_resolved = false;
        m_lastErr  = ServiceGraphError::EmptyGraph;
        for (size_t i = 0U; i < kMaxServices; ++i) {
            m_parentIdx[i]     = kRootSupervisorIdx;
            m_startOrder[i]    = 0U;
            m_shutdownOrder[i] = 0U;
            m_depMask[i]       = 0U;
        }
    }

    /// @brief Register one parsed service manifest and compiled confinement bundle.
    /// @param manifest Validated service manifest.
    /// @param confinement Compiled spawn-time confinement bundle for `manifest`.
    /// @return `ServiceGraphError::Ok` on success, or duplicate/capacity error.
    /// @satisfies VICTORIOS-SVC-001-03
    ServiceGraphError addService(const ServiceManifest& manifest, const ConfinementBundle& confinement) noexcept
    {
        m_resolved = false;
        if ((m_count >= kMaxServices) || (manifest.provideCount > kMaxServiceProvides)
            || (manifest.requireCount > kMaxServiceRequires) || (manifest.base.unveilCount > kMaxManifestUnveils)
            || (manifest.base.socketCount > kMaxManifestSockets)) {
            m_lastErr = ServiceGraphError::CapacityExceeded;
            return m_lastErr;
        }
        if ((manifest.base.name[0] == '\0') || cstrEqArr(manifest.base.name, "root")
            || (findServiceArr(manifest.base.name) < m_count)) {
            m_lastErr = ServiceGraphError::DuplicateService;
            return m_lastErr;
        }
        const size_t slot = m_count;
        copyManifest(slot, manifest);
        copyConfinement(slot, confinement);
        m_parentIdx[slot] = kRootSupervisorIdx;
        m_depMask[slot]   = 0U;
        m_count           = slot + 1U;
        m_lastErr         = ServiceGraphError::Ok;
        return m_lastErr;
    }

    /// @brief Validate capabilities, supervision attenuation, and acyclic topological schedules.
    /// @return `ServiceGraphError::Ok` when valid and resolved, or specific failure code.
    /// @satisfies VICTORIOS-SVC-001-03
    ServiceGraphError validateAndResolve() noexcept
    {
        m_resolved = false;
        m_edgeCnt  = 0U;
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            m_parentIdx[i] = kRootSupervisorIdx;
            m_depMask[i]   = 0U;
        }
        if (m_count == 0U) {
            m_lastErr = ServiceGraphError::EmptyGraph;
            return m_lastErr;
        }
        ServiceGraphError err = checkCapabilityUniqueness();
        if (err == ServiceGraphError::Ok) {
            err = resolveCapabilityEdges();
        }
        if (err == ServiceGraphError::Ok) {
            err = resolveSupervisionTree();
        }
        if (err == ServiceGraphError::Ok) {
            err = computeTopologicalOrder();
        }
        m_lastErr  = err;
        m_resolved = (err == ServiceGraphError::Ok);
        return err;
    }

    /// @brief Find the zero-based index of a registered service by null-terminated name.
    /// @param name Target service name.
    /// @return Service index in `[0, serviceCount())`, or `serviceCount()` when absent.
    /// @satisfies VICTORIOS-SVC-001-03
    size_t findService(const char* name) const noexcept
    {
        if (name == nullptr) {
            return m_count;
        }
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            bool match = false;
            for (size_t k = 0U; k < kMaxManifestNameLen; ++k) {
                const char lhs = m_manifests[i].base.name[k];
                const char rhs = name[k];
                if (lhs != rhs) {
                    break;
                }
                if (lhs == '\0') {
                    match = true;
                    break;
                }
            }
            if (match) {
                return i;
            }
        }
        return m_count;
    }

    /// @brief Return number of registered services.
    /// @return Active service count in `[0, kMaxServices]`.
    constexpr size_t serviceCount() const noexcept
    {
        return m_count;
    }

    /// @brief Return number of resolved directed capability edges.
    /// @return Edge count in `[0, kMaxDependencyEdges]`.
    constexpr size_t edgeCount() const noexcept
    {
        return m_edgeCnt;
    }

    /// @brief Return true when the latest `validateAndResolve()` call succeeded.
    /// @return Resolution status flag.
    constexpr bool isResolved() const noexcept
    {
        return m_resolved;
    }

    /// @brief Return the error code from the latest mutating operation.
    /// @return Latest `ServiceGraphError`.
    constexpr ServiceGraphError lastError() const noexcept
    {
        return m_lastErr;
    }

    /// @brief Return the service index at position `pos` in the topological start order.
    /// @param pos Zero-based start rank (`pos < serviceCount()`).
    /// @return Service index, or `0xFFU` when out of bounds.
    /// @satisfies VICTORIOS-SVC-001-03
    constexpr uint8_t startOrderAt(size_t pos) const noexcept
    {
        return (m_resolved && (pos < m_count)) ? m_startOrder[pos] : kRootSupervisorIdx;
    }

    /// @brief Return the service index at position `pos` in reverse-topological shutdown order.
    /// @param pos Zero-based shutdown rank (`pos < serviceCount()`).
    /// @return Service index, or `0xFFU` when out of bounds.
    /// @satisfies VICTORIOS-SVC-001-03
    constexpr uint8_t shutdownOrderAt(size_t pos) const noexcept
    {
        return (m_resolved && (pos < m_count)) ? m_shutdownOrder[pos] : kRootSupervisorIdx;
    }

    /// @brief Return parent supervisor index for service `idx` (`kRootSupervisorIdx` for root).
    /// @param idx Service index.
    /// @return Parent index, or `kRootSupervisorIdx`.
    constexpr uint8_t parentOf(size_t idx) const noexcept
    {
        return (idx < m_count) ? m_parentIdx[idx] : kRootSupervisorIdx;
    }

    /// @brief Return bitmask of provider and supervisor dependencies required by service `idx`.
    /// @param idx Service index.
    /// @return 32-bit dependency bitmask.
    constexpr uint32_t dependencyMaskOf(size_t idx) const noexcept
    {
        return (idx < m_count) ? m_depMask[idx] : 0U;
    }

    /// @brief Return read-only reference to registered service manifest `idx`.
    /// @param idx Valid service index (`idx < serviceCount()`).
    /// @return Const reference to `ServiceManifest`.
    constexpr const ServiceManifest& serviceAt(size_t idx) const noexcept
    {
        return m_manifests[idx];
    }

    /// @brief Return read-only reference to compiled confinement bundle `idx`.
    /// @param idx Valid service index (`idx < serviceCount()`).
    /// @return Const reference to `ConfinementBundle`.
    constexpr const ConfinementBundle& confinementAt(size_t idx) const noexcept
    {
        return m_confinements[idx];
    }

    /// @brief Return read-only reference to resolved capability edge `idx`.
    /// @param idx Valid edge index (`idx < edgeCount()`).
    /// @return Const reference to `ServiceEdge`.
    constexpr const ServiceEdge& edgeAt(size_t idx) const noexcept
    {
        return m_edges[idx];
    }

private:
    /// @brief Copy one `ServiceManifest` into `m_manifests[slot]` without reference aliasing or `memcpy`.
    /// @param slot Destination service index (`slot < kMaxServices`). @param src Source manifest.
    void copyManifest(size_t slot, const ServiceManifest& src) noexcept
    {
        for (size_t i = 0U; i < kMaxManifestNameLen; ++i) {
            m_manifests[slot].base.name[i] = src.base.name[i];
            if (src.base.name[i] == '\0') {
                break;
            }
        }
        m_manifests[slot].base.version     = src.base.version;
        m_manifests[slot].base.pledgeMask  = src.base.pledgeMask;
        m_manifests[slot].base.unveilCount = src.base.unveilCount;
        for (size_t i = 0U; (i < kMaxManifestUnveils) && (i < src.base.unveilCount); ++i) {
            for (size_t k = 0U; k < kMaxManifestPathLen; ++k) {
                m_manifests[slot].base.unveils[i].path[k] = src.base.unveils[i].path[k];
                if (src.base.unveils[i].path[k] == '\0') {
                    break;
                }
            }
            m_manifests[slot].base.unveils[i].rightsMask = src.base.unveils[i].rightsMask;
        }
        m_manifests[slot].base.socketCount = src.base.socketCount;
        for (size_t i = 0U; (i < kMaxManifestSockets) && (i < src.base.socketCount); ++i) {
            m_manifests[slot].base.sockets[i].protocol     = src.base.sockets[i].protocol;
            m_manifests[slot].base.sockets[i].direction    = src.base.sockets[i].direction;
            m_manifests[slot].base.sockets[i].port         = src.base.sockets[i].port;
            m_manifests[slot].base.sockets[i].loopbackOnly = src.base.sockets[i].loopbackOnly;
        }
        copyServiceFields(slot, src);
    }

    /// @brief Copy one exported capability into `m_manifests[slot].provides[capIdx]`.
    /// @param slot Destination service index. @param capIdx Export slot index. @param src Source capability.
    void copyProvide(size_t slot, size_t capIdx, const ServiceCapability& src) noexcept
    {
        m_manifests[slot].provides[capIdx].kind = src.kind;
        for (size_t i = 0U; i < kMaxServiceCapNameLen; ++i) {
            m_manifests[slot].provides[capIdx].name[i] = src.name[i];
            if (src.name[i] == '\0') {
                break;
            }
        }
        for (size_t i = 0U; i < kMaxManifestPathLen; ++i) {
            m_manifests[slot].provides[capIdx].path[i] = src.path[i];
            if (src.path[i] == '\0') {
                break;
            }
        }
        m_manifests[slot].provides[capIdx].port         = src.port;
        m_manifests[slot].provides[capIdx].loopbackOnly = src.loopbackOnly;
    }

    /// @brief Copy one imported capability into `m_manifests[slot].requiredCaps[capIdx]`.
    /// @param slot Destination service index. @param capIdx Import slot index. @param src Source capability.
    void copyRequire(size_t slot, size_t capIdx, const ServiceCapability& src) noexcept
    {
        m_manifests[slot].requiredCaps[capIdx].kind = src.kind;
        for (size_t i = 0U; i < kMaxServiceCapNameLen; ++i) {
            m_manifests[slot].requiredCaps[capIdx].name[i] = src.name[i];
            if (src.name[i] == '\0') {
                break;
            }
        }
        for (size_t i = 0U; i < kMaxManifestPathLen; ++i) {
            m_manifests[slot].requiredCaps[capIdx].path[i] = src.path[i];
            if (src.path[i] == '\0') {
                break;
            }
        }
        m_manifests[slot].requiredCaps[capIdx].port         = src.port;
        m_manifests[slot].requiredCaps[capIdx].loopbackOnly = src.loopbackOnly;
    }

    /// @brief Copy one `ConfinementBundle` into `m_confinements[slot]` without synthetic `memcpy`.
    /// @param slot Destination service index. @param src Source bundle.
    void copyConfinement(size_t slot, const ConfinementBundle& src) noexcept
    {
        m_confinements[slot].pledge.allowedMask      = src.pledge.allowedMask;
        m_confinements[slot].pledge.capRightsCeiling = src.pledge.capRightsCeiling;
        m_confinements[slot].pledge.locked           = src.pledge.locked;
        m_confinements[slot].unveilRuleCount         = src.unveilRuleCount;
        m_confinements[slot].socketRuleCount         = src.socketRuleCount;
        m_confinements[slot].lockOnStart             = src.lockOnStart;
    }

    /// @brief Copy version-two service metadata and capability arrays into `m_manifests[slot]`.
    /// @param slot Destination service index. @param src Source manifest.
    void copyServiceFields(size_t slot, const ServiceManifest& src) noexcept
    {
        m_manifests[slot].manifestVersion = src.manifestVersion;
        for (size_t i = 0U; i < kMaxServiceBinaryPathLen; ++i) {
            m_manifests[slot].binaryPath[i] = src.binaryPath[i];
            if (src.binaryPath[i] == '\0') {
                break;
            }
        }
        m_manifests[slot].hasDigest = src.hasDigest;
        if (src.hasDigest) {
            for (size_t i = 0U; i < kServiceDigestBytes; ++i) {
                m_manifests[slot].binaryDigest[i] = src.binaryDigest[i];
            }
        }
        for (size_t i = 0U; i < kMaxManifestNameLen; ++i) {
            m_manifests[slot].supervisorName[i] = src.supervisorName[i];
            if (src.supervisorName[i] == '\0') {
                break;
            }
        }
        m_manifests[slot].tier               = src.tier;
        m_manifests[slot].criticality        = src.criticality;
        m_manifests[slot].strategy           = src.strategy;
        m_manifests[slot].readinessMode      = src.readinessMode;
        m_manifests[slot].readinessTimeoutMs = src.readinessTimeoutMs;
        m_manifests[slot].stdioMode          = src.stdioMode;
        m_manifests[slot].maxRestarts        = src.maxRestarts;
        m_manifests[slot].baseBackoffMs      = src.baseBackoffMs;
        m_manifests[slot].provideCount       = src.provideCount;
        for (size_t i = 0U; (i < kMaxServiceProvides) && (i < src.provideCount); ++i) {
            copyProvide(slot, i, src.provides[i]);
        }
        m_manifests[slot].requireCount = src.requireCount;
        for (size_t i = 0U; (i < kMaxServiceRequires) && (i < src.requireCount); ++i) {
            copyRequire(slot, i, src.requiredCaps[i]);
        }
    }

    /// @brief Find the zero-based index of a registered service from a fixed-capacity name array.
    /// @param name Fixed-capacity service name buffer.
    /// @return Service index in `[0, m_count)`, or `m_count` when absent.
    size_t findServiceArr(const char (&name)[kMaxManifestNameLen]) const noexcept
    {
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            if (cstrEqArr(m_manifests[i].base.name, name)) {
                return i;
            }
        }
        return m_count;
    }

    /// @brief Compare two fixed-capacity null-terminated ASCII arrays without pointer decay.
    /// @tparam N Capacity of `a`. @tparam M Capacity of `b`.
    /// @param a First string buffer. @param b Second string buffer. @return True when equal.
    template <size_t N, size_t M> static constexpr bool cstrEqArr(const char (&a)[N], const char (&b)[M]) noexcept
    {
        constexpr size_t kLimit = (N < M) ? N : M;
        for (size_t i = 0U; i < kLimit; ++i) {
            if (a[i] != b[i]) {
                return false;
            }
            if (a[i] == '\0') {
                return true;
            }
        }
        return false;
    }

    /// @brief Check whether two exported capabilities conflict in transport, port, name, or path.
    /// @param a First capability. @param b Second capability. @return True when conflicting.
    static constexpr bool capabilitiesConflict(const ServiceCapability& a, const ServiceCapability& b) noexcept
    {
        if (a.kind != b.kind) {
            return false;
        }
        if ((a.kind == ServiceCapKind::TcpSocket) || (a.kind == ServiceCapKind::UdpSocket)) {
            return (a.port == b.port) || cstrEqArr(a.name, b.name);
        }
        if ((a.kind == ServiceCapKind::UnixSocket) || (a.kind == ServiceCapKind::VfsPath)) {
            return cstrEqArr(a.path, b.path);
        }
        return cstrEqArr(a.name, b.name);
    }

    /// @brief Check whether an exported capability `prov` satisfies a required import `req`.
    /// @param req Required capability. @param prov Provided capability. @return True on exact match.
    static constexpr bool capabilitySatisfies(const ServiceCapability& req, const ServiceCapability& prov) noexcept
    {
        if (req.kind != prov.kind) {
            return false;
        }
        if ((req.kind == ServiceCapKind::TcpSocket) || (req.kind == ServiceCapKind::UdpSocket)) {
            return (req.port == prov.port) && cstrEqArr(req.name, prov.name);
        }
        if ((req.kind == ServiceCapKind::UnixSocket) || (req.kind == ServiceCapKind::VfsPath)) {
            return cstrEqArr(req.path, prov.path);
        }
        return cstrEqArr(req.name, prov.name);
    }

    /// @brief Verify no two exported capabilities collide across all services.
    /// @return `ServiceGraphError::Ok` or `DuplicateCapability`.
    ServiceGraphError checkCapabilityUniqueness() const noexcept
    {
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            for (size_t p = 0U; (p < kMaxServiceProvides) && (p < m_manifests[i].provideCount); ++p) {
                if (hasConflictingExport(i, p)) {
                    return ServiceGraphError::DuplicateCapability;
                }
            }
        }
        return ServiceGraphError::Ok;
    }

    /// @brief Return true when export `(svcIdx, capIdx)` collides with any later export.
    /// @param svcIdx Owner service index. @param capIdx Owner export index. @return True on conflict.
    bool hasConflictingExport(size_t svcIdx, size_t capIdx) const noexcept
    {
        const ServiceCapability& cur = m_manifests[svcIdx].provides[capIdx];
        for (size_t j = svcIdx; (j < kMaxServices) && (j < m_count); ++j) {
            const size_t start = (j == svcIdx) ? (capIdx + 1U) : 0U;
            for (size_t q = start; (q < kMaxServiceProvides) && (q < m_manifests[j].provideCount); ++q) {
                if (capabilitiesConflict(cur, m_manifests[j].provides[q])) {
                    return true;
                }
            }
        }
        return false;
    }

    /// @brief Resolve every required capability import into bounded directed edges.
    /// @return `ServiceGraphError::Ok` or resolution/overflow/cycle error.
    ServiceGraphError resolveCapabilityEdges() noexcept
    {
        for (size_t c = 0U; (c < kMaxServices) && (c < m_count); ++c) {
            for (size_t r = 0U; (r < kMaxServiceRequires) && (r < m_manifests[c].requireCount); ++r) {
                const ServiceGraphError err = bindOneRequirement(c, r);
                if (err != ServiceGraphError::Ok) {
                    return err;
                }
            }
        }
        return ServiceGraphError::Ok;
    }

    /// @brief Bind one required capability `(consumerIdx, reqIdx)` to its unique provider.
    /// @param consumerIdx Consumer service index. @param reqIdx Requirement index. @return Error code.
    ServiceGraphError bindOneRequirement(size_t consumerIdx, size_t reqIdx) noexcept
    {
        const ServiceCapability& req = m_manifests[consumerIdx].requiredCaps[reqIdx];
        for (size_t p = 0U; (p < kMaxServices) && (p < m_count); ++p) {
            for (size_t k = 0U; (k < kMaxServiceProvides) && (k < m_manifests[p].provideCount); ++k) {
                if (!capabilitySatisfies(req, m_manifests[p].provides[k])) {
                    continue;
                }
                if (p == consumerIdx) {
                    return ServiceGraphError::CycleDetected;
                }
                if (m_edgeCnt >= kMaxDependencyEdges) {
                    return ServiceGraphError::EdgeOverflow;
                }
                m_edges[m_edgeCnt].consumerIdx = static_cast<uint8_t>(consumerIdx);
                m_edges[m_edgeCnt].providerIdx = static_cast<uint8_t>(p);
                m_edges[m_edgeCnt].requireIdx  = static_cast<uint8_t>(reqIdx);
                m_edges[m_edgeCnt].provideIdx  = static_cast<uint8_t>(k);
                ++m_edgeCnt;
                m_depMask[consumerIdx] |= (1U << static_cast<unsigned int>(p));
                return ServiceGraphError::Ok;
            }
        }
        return (req.kind == ServiceCapKind::VfsPath) ? ServiceGraphError::Ok : ServiceGraphError::UnresolvedCapability;
    }

    /// @brief Resolve parent supervisor indices, enforce max depth, and verify confinement attenuation.
    /// @return `ServiceGraphError::Ok` or tree/confinement error.
    ServiceGraphError resolveSupervisionTree() noexcept
    {
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            if (cstrEqArr(m_manifests[i].supervisorName, "root")) {
                m_parentIdx[i] = kRootSupervisorIdx;
                continue;
            }
            const size_t parent = findServiceArr(m_manifests[i].supervisorName);
            if (parent >= m_count) {
                return ServiceGraphError::UnknownSupervisor;
            }
            if (parent == i) {
                return ServiceGraphError::CycleDetected;
            }
            if (!verifyConfinementAttenuates(m_confinements[parent], m_confinements[i])) {
                return ServiceGraphError::ConfinementEscalation;
            }
            m_parentIdx[i] = static_cast<uint8_t>(parent);
            m_depMask[i] |= (1U << static_cast<unsigned int>(parent));
        }
        return checkSupervisionDepth();
    }

    /// @brief Verify every supervision chain ends at root within `kMaxSupervisionDepth`.
    /// @return `ServiceGraphError::Ok`, `CycleDetected`, or `DepthExceeded`.
    ServiceGraphError checkSupervisionDepth() const noexcept
    {
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            uint32_t visited = (1U << static_cast<unsigned int>(i));
            uint8_t cur      = m_parentIdx[i];
            size_t depth     = 1U;
            while ((cur != kRootSupervisorIdx) && (cur < kMaxServices)) {
                const uint32_t curBit = (1U << static_cast<unsigned int>(cur));
                if ((visited & curBit) != 0U) {
                    return ServiceGraphError::CycleDetected;
                }
                visited |= curBit;
                ++depth;
                if (depth > kMaxSupervisionDepth) {
                    return ServiceGraphError::DepthExceeded;
                }
                cur = m_parentIdx[cur];
            }
        }
        return ServiceGraphError::Ok;
    }

    /// @brief Run bounded Kahn topological sort to detect cycles and compute start/shutdown schedules.
    /// @return `ServiceGraphError::Ok` when acyclic, or `CycleDetected`.
    ServiceGraphError computeTopologicalOrder() noexcept
    {
        uint32_t pendingMask = 0U;
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            pendingMask |= (1U << static_cast<unsigned int>(i));
        }
        uint32_t placedMask = 0U;
        size_t placedCount  = 0U;
        for (size_t round = 0U; (round < kMaxServices) && (round < m_count); ++round) {
            const size_t next = pickNextReadyService(pendingMask, placedMask);
            if (next >= m_count) {
                return ServiceGraphError::CycleDetected;
            }
            const uint32_t bit = (1U << static_cast<unsigned int>(next));
            pendingMask &= ~bit;
            placedMask |= bit;
            m_startOrder[placedCount++] = static_cast<uint8_t>(next);
        }
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            m_shutdownOrder[i] = m_startOrder[m_count - 1U - i];
        }
        return ServiceGraphError::Ok;
    }

    /// @brief Select the lowest-index unplaced service whose dependencies are all satisfied.
    /// @param pendingMask Bitmask of unplaced services. @param placedMask Bitmask of placed services.
    /// @return Selected service index, or `m_count` when none is ready.
    size_t pickNextReadyService(uint32_t pendingMask, uint32_t placedMask) const noexcept
    {
        for (size_t i = 0U; (i < kMaxServices) && (i < m_count); ++i) {
            const uint32_t bit = (1U << static_cast<unsigned int>(i));
            if (((pendingMask & bit) != 0U) && ((m_depMask[i] & ~placedMask) == 0U)) {
                return i;
            }
        }
        return m_count;
    }

    /// @brief Registered service manifests.
    ServiceManifest m_manifests[kMaxServices] {};
    /// @brief Compiled confinement bundles paired 1-to-1 with `m_manifests`.
    ConfinementBundle m_confinements[kMaxServices] {};
    /// @brief Parent supervisor index for each service (`kRootSupervisorIdx` for root).
    uint8_t m_parentIdx[kMaxServices] {};
    /// @brief Dependency bitmask combining capability providers and supervisor parent.
    uint32_t m_depMask[kMaxServices] {};
    /// @brief Resolved directed capability edges.
    ServiceEdge m_edges[kMaxDependencyEdges] {};
    /// @brief Resolved topological start order (providers before consumers).
    uint8_t m_startOrder[kMaxServices] {};
    /// @brief Resolved reverse-topological shutdown order (consumers before providers).
    uint8_t m_shutdownOrder[kMaxServices] {};
    /// @brief Count of registered services.
    size_t m_count { 0U };
    /// @brief Count of resolved capability edges.
    size_t m_edgeCnt { 0U };
    /// @brief True only after `validateAndResolve()` succeeded cleanly.
    bool m_resolved { false };
    /// @brief Error code from the most recent operation.
    ServiceGraphError m_lastErr { ServiceGraphError::EmptyGraph };
};

} // namespace victorios::sys
