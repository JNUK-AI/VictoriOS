#include "victorios/sys/ServiceManifestParser.hpp"

#include <gtest/gtest.h>
#include <stdint.h>
#include <string.h>

namespace {

using victorios::sys::compileServiceConfinement;
using victorios::sys::ConfinementBundle;
using victorios::sys::kServiceDigestBytes;
using victorios::sys::ManifestPledgeFlag;
using victorios::sys::PostureId;
using victorios::sys::PosturePolicy;
using victorios::sys::SecurityPostureParser;
using victorios::sys::ServiceCapKind;
using victorios::sys::ServiceCriticality;
using victorios::sys::ServiceManifest;
using victorios::sys::ServiceManifestError;
using victorios::sys::ServiceManifestParser;
using victorios::sys::ServiceReadinessMode;
using victorios::sys::ServiceStdioMode;
using victorios::sys::ServiceTier;
using victorios::sys::SupervisionStrategy;
using victorios::sys::verifyServiceBinaryDigest;

victorios::types::Span<const uint8_t> asBytes(const char* text) noexcept
{
    return victorios::types::Span<const uint8_t>(
        static_cast<const uint8_t*>(static_cast<const void*>(text)), strlen(text));
}

TEST(ServiceManifestTest, ParsesFullHeraldManifestAndCompilesConfinement)
{
    const char* json = R"({
        "name": "herald",
        "version": 2,
        "binary": "/usr/bin/herald",
        "binary_sha256": "0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef",
        "pledge": ["compute", "stdio", "loopback", "fs_read"],
        "unveil": [
            {"path": "/usr/share/bosun/models", "rights": "r"},
            {"path": "/tmp/herald", "rights": "rwcx"}
        ],
        "sockets": [
            {"protocol": "tcp", "direction": "inbound", "port": 8080, "loopback_only": true},
            {"protocol": "udp", "direction": "outbound", "port": 5353, "loopback_only": false}
        ],
        "service": {
            "supervisor": "root",
            "tier": "standby",
            "criticality": "critical",
            "strategy": "rest_for_one",
            "readiness_mode": "notify_fd",
            "readiness_timeout_ms": 4000,
            "stdio": "ring",
            "max_restarts": 4,
            "base_backoff_ms": 250,
            "provides": [
                {"kind": "tcp_socket", "name": "herald.http", "port": 8080, "loopback_only": true},
                {"kind": "ipc_endpoint", "name": "herald.ctrl"}
            ],
            "requires": [
                {"kind": "vfs_path", "path": "/usr/share/bosun/models"},
                {"kind": "unix_socket", "path": "/run/log.sock"}
            ]
        }
    })";

    ServiceManifest manifest {};
    ASSERT_EQ(ServiceManifestParser::parse(asBytes(json), manifest), ServiceManifestError::Ok);
    EXPECT_STREQ(manifest.base.name, "herald");
    EXPECT_EQ(manifest.base.version, 1U);
    EXPECT_EQ(manifest.manifestVersion, 2U);
    EXPECT_STREQ(manifest.binaryPath, "/usr/bin/herald");
    EXPECT_TRUE(manifest.hasDigest);
    EXPECT_EQ(manifest.binaryDigest[0], 0x01U);
    EXPECT_EQ(manifest.binaryDigest[15], 0xEFU);
    EXPECT_STREQ(manifest.supervisorName, "root");
    EXPECT_EQ(manifest.tier, ServiceTier::Standby);
    EXPECT_EQ(manifest.criticality, ServiceCriticality::Critical);
    EXPECT_EQ(manifest.strategy, SupervisionStrategy::RestForOne);
    EXPECT_EQ(manifest.readinessMode, ServiceReadinessMode::NotifyFd);
    EXPECT_EQ(manifest.readinessTimeoutMs, 4000U);
    EXPECT_EQ(manifest.stdioMode, ServiceStdioMode::RingBuffer);
    EXPECT_EQ(manifest.maxRestarts, 4U);
    EXPECT_EQ(manifest.baseBackoffMs, 250U);
    EXPECT_EQ(manifest.base.unveilCount, 2U);
    EXPECT_EQ(manifest.base.unveils[0].rightsMask, 1U);
    EXPECT_EQ(manifest.base.unveils[1].rightsMask, 0x0FU);
    EXPECT_EQ(manifest.base.socketCount, 2U);
    EXPECT_EQ(manifest.base.sockets[0].port, 8080U);
    EXPECT_TRUE(manifest.base.sockets[0].loopbackOnly);
    EXPECT_FALSE(manifest.base.sockets[1].loopbackOnly);
    EXPECT_EQ(manifest.provideCount, 2U);
    EXPECT_EQ(manifest.provides[0].kind, ServiceCapKind::TcpSocket);
    EXPECT_EQ(manifest.provides[1].kind, ServiceCapKind::IpcEndpoint);
    EXPECT_EQ(manifest.requireCount, 2U);
    EXPECT_EQ(manifest.requiredCaps[0].kind, ServiceCapKind::VfsPath);
    EXPECT_EQ(manifest.requiredCaps[1].kind, ServiceCapKind::UnixSocket);

    const PosturePolicy strict = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ConfinementBundle bundle {};
    ASSERT_TRUE(compileServiceConfinement(manifest, strict, bundle));
    EXPECT_TRUE(bundle.lockOnStart);
    EXPECT_EQ(bundle.unveilRuleCount, 2U);
    EXPECT_EQ(bundle.socketRuleCount, 2U);

    uint8_t digest[kServiceDigestBytes] {};
    memcpy(digest, manifest.binaryDigest, kServiceDigestBytes);
    bool warn = false;
    EXPECT_EQ(verifyServiceBinaryDigest(manifest, strict, digest, warn), ServiceManifestError::Ok);
    EXPECT_FALSE(warn);

    digest[31] ^= 0x01U;
    EXPECT_EQ(verifyServiceBinaryDigest(manifest, strict, digest, warn), ServiceManifestError::DigestMismatch);
}

TEST(ServiceManifestTest, EnforcesPostureDigestPolicyAndEmptyOptionalArrays)
{
    const char* json = R"({
        "name": "shell",
        "version": 2,
        "binary": "/bin/sh",
        "pledge": [],
        "unveil": [],
        "sockets": [],
        "service": {
            "tier": "oneshot",
            "criticality": "optional",
            "strategy": "one_for_all",
            "readiness_mode": "immediate",
            "stdio": "console",
            "provides": [],
            "requires": []
        }
    })";

    ServiceManifest manifest {};
    ASSERT_EQ(ServiceManifestParser::parse(asBytes(json), manifest), ServiceManifestError::Ok);
    EXPECT_FALSE(manifest.hasDigest);
    EXPECT_EQ(manifest.tier, ServiceTier::Oneshot);
    EXPECT_EQ(manifest.criticality, ServiceCriticality::Optional);
    EXPECT_EQ(manifest.strategy, SupervisionStrategy::OneForAll);
    EXPECT_EQ(manifest.readinessMode, ServiceReadinessMode::Immediate);
    EXPECT_EQ(manifest.stdioMode, ServiceStdioMode::Console);

    const uint8_t zeroDigest[kServiceDigestBytes] {};
    const PosturePolicy hardened = SecurityPostureParser::resolvePolicy(PostureId::CriticalInfrastructure);
    bool warn                    = false;
    EXPECT_EQ(verifyServiceBinaryDigest(manifest, hardened, zeroDigest, warn), ServiceManifestError::DigestRequired);
    EXPECT_FALSE(warn);

    PosturePolicy dev     = SecurityPostureParser::resolvePolicy(PostureId::Custom);
    dev.requireSignedExec = false;
    EXPECT_EQ(verifyServiceBinaryDigest(manifest, dev, zeroDigest, warn), ServiceManifestError::Ok);
    EXPECT_TRUE(warn);

    manifest.manifestVersion = 1U;
    ConfinementBundle bundle {};
    EXPECT_FALSE(compileServiceConfinement(manifest, dev, bundle));
}

TEST(ServiceManifestTest, RejectsMalformedAndOutOfBoundsManifests)
{
    ServiceManifest manifest {};
    EXPECT_EQ(ServiceManifestParser::parse(victorios::types::Span<const uint8_t>(), manifest),
        ServiceManifestError::EmptyInput);
    EXPECT_EQ(ServiceManifestParser::parse(asBytes("not-json"), manifest), ServiceManifestError::SyntaxError);
    EXPECT_EQ(ServiceManifestParser::parse(
                  asBytes(R"({"name":"a","version":2,"binary":"/bin/a","pledge":[],"service":{}} extra)"), manifest),
        ServiceManifestError::SyntaxError);
    EXPECT_EQ(ServiceManifestParser::parse(
                  asBytes(R"({"name":"a","version":1,"binary":"/bin/a","pledge":[],"service":{}})"), manifest),
        ServiceManifestError::InvalidValue);
    EXPECT_EQ(ServiceManifestParser::parse(
                  asBytes(R"({"name":"a","version":2,"binary":"rel/a","pledge":[],"service":{}})"), manifest),
        ServiceManifestError::InvalidValue);
    EXPECT_EQ(
        ServiceManifestParser::parse(asBytes(R"({"name":"a","version":2,"binary":"/bin/a","pledge":[]})"), manifest),
        ServiceManifestError::MissingRequired);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(R"({"name":"a","version":2,"binary":"/bin/a","pledge":[],"service":{},"bogus":1})"), manifest),
        ServiceManifestError::UnsupportedKeyword);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(R"({"name":"a","version":2,"binary":"/bin/a","binary_sha256":"zz","pledge":[],"service":{}})"),
            manifest),
        ServiceManifestError::InvalidValue);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"max_restarts":99}})"),
            manifest),
        ServiceManifestError::BoundsExceeded);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"readiness_timeout_ms":10}})"),
            manifest),
        ServiceManifestError::BoundsExceeded);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"base_backoff_ms":10}})"),
            manifest),
        ServiceManifestError::BoundsExceeded);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"service":{"provides":[{"kind":"tcp_socket","name":"x"}]}})"),
            manifest),
        ServiceManifestError::MissingRequired);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"unveil":[{"path":"/etc","rights":"z"}],"service":{}})"),
            manifest),
        ServiceManifestError::InvalidValue);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":["stdio"],"sockets":[{"protocol":"tcp","direction":"inbound","port":0,"loopback_only":true}],"service":{}})"),
            manifest),
        ServiceManifestError::BoundsExceeded);

    // Duplicate keys rejected at top level, service, unveil, sockets, and capabilities.
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(R"({"name":"a","name":"b","version":2,"binary":"/bin/a","pledge":[],"service":{}})"), manifest),
        ServiceManifestError::SyntaxError);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":[],"service":{"tier":"oneshot","tier":"standby"}})"),
            manifest),
        ServiceManifestError::SyntaxError);
    EXPECT_EQ(
        ServiceManifestParser::parse(
            asBytes(
                R"({"name":"a","version":2,"binary":"/bin/a","pledge":[],"unveil":[{"path":"/a","path":"/b","rights":"r"}],"service":{}})"),
            manifest),
        ServiceManifestError::SyntaxError);

    // Null actualDigest with pinned manifest fails closed with DigestMismatch.
    const char* pinnedJson = R"({"name":"p","version":2,"binary":"/bin/p",
        "binary_sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        "pledge":["stdio"],"service":{}})";
    ASSERT_EQ(ServiceManifestParser::parse(asBytes(pinnedJson), manifest), ServiceManifestError::Ok);
    const PosturePolicy strict = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    bool warn                  = false;
    EXPECT_EQ(verifyServiceBinaryDigest(manifest, strict, nullptr, warn), ServiceManifestError::DigestMismatch);
}

} // namespace
