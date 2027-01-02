#include "victorios/sys/ServiceGenerationLoader.hpp"

#include <gtest/gtest.h>
#include <stdint.h>
#include <string.h>
#include <string>

namespace {

using victorios::sys::GenerationLoadError;
using victorios::sys::PostureId;
using victorios::sys::PosturePolicy;
using victorios::sys::SecurityPostureParser;
using victorios::sys::ServiceGenerationLoader;
using victorios::sys::ServiceGraph;
using victorios::sys::ServiceSupervisor;

victorios::types::Span<const uint8_t> bytesOf(const std::string& s) noexcept
{
    return victorios::types::Span<const uint8_t>(
        static_cast<const uint8_t*>(static_cast<const void*>(s.data())), s.size());
}

std::string toHex(const uint8_t digest[32])
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64U);
    for (size_t i = 0U; i < 32U; ++i) {
        out.push_back(kHex[(digest[i] >> 4U) & 0xFU]);
        out.push_back(kHex[digest[i] & 0xFU]);
    }
    return out;
}

TEST(ServiceGenerationLoaderTest, LoadsMultiServiceHeraldBosunConsoleBundleAndVerifiesDigest)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    const std::string body      = R"(---
{
  "name": "herald",
  "version": 2,
  "binary": "/usr/bin/herald",
  "pledge": ["compute", "stdio", "loopback", "fs_read"],
  "service": {
    "supervisor": "root",
    "tier": "standby",
    "criticality": "important",
    "readiness_mode": "notify_fd",
    "provides": [{"kind": "tcp_socket", "name": "herald.http", "port": 8080, "loopback_only": true}],
    "requires": [{"kind": "vfs_path", "path": "/usr/share/bosun/models"}]
  }
}
---
{
  "name": "bosun",
  "version": 2,
  "binary": "/usr/bin/bosun",
  "pledge": ["stdio", "loopback"],
  "service": {
    "supervisor": "herald",
    "tier": "supervised",
    "criticality": "optional",
    "readiness_mode": "immediate",
    "requires": [{"kind": "tcp_socket", "name": "herald.http", "port": 8080, "loopback_only": true}]
  }
}
---
{
  "name": "console_sh",
  "version": 2,
  "binary": "/bin/sh",
  "pledge": ["stdio", "fs_read", "fs_write", "exec"],
  "service": {
    "supervisor": "root",
    "tier": "supervised",
    "criticality": "critical",
    "readiness_mode": "immediate",
    "stdio": "console"
  }
}
)";

    const std::string bundleNoPin = "# VictoriOS generation 1\ngeneration 1\n" + body;
    ServiceGraph graph;
    uint32_t genId = 99U;
    uint8_t digest[32] {};
    ASSERT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(bundleNoPin), posture, graph, genId, digest),
        GenerationLoadError::Ok);
    EXPECT_EQ(genId, 1U);
    EXPECT_EQ(graph.serviceCount(), 3U);
    EXPECT_EQ(graph.edgeCount(), 1U);

    const size_t heraldIdx = graph.findService("herald");
    const size_t bosunIdx  = graph.findService("bosun");
    size_t heraldRank      = 99U;
    size_t bosunRank       = 99U;
    for (size_t pos = 0U; pos < graph.serviceCount(); ++pos) {
        if (graph.startOrderAt(pos) == static_cast<uint8_t>(heraldIdx)) {
            heraldRank = pos;
        }
        if (graph.startOrderAt(pos) == static_cast<uint8_t>(bosunIdx)) {
            bosunRank = pos;
        }
    }
    EXPECT_LT(heraldRank, bosunRank);

    // Pinned matching BLAKE3 digest succeeds and commits into ServiceSupervisor.
    const std::string pinned = "generation 2\nblake3 " + toHex(digest) + "\n" + body;
    uint8_t digest2[32] {};
    ASSERT_EQ(
        ServiceGenerationLoader::loadBundle(bytesOf(pinned), posture, graph, genId, digest2), GenerationLoadError::Ok);
    EXPECT_EQ(genId, 2U);
    EXPECT_EQ(memcmp(digest, digest2, 32U), 0);

    ServiceSupervisor sup;
    ASSERT_TRUE(sup.commitGeneration(graph, genId, digest2));
    EXPECT_EQ(sup.activeSnapshot().serviceCount, 3U);

    // Tampered pinned BLAKE3 digest fails closed with DigestMismatch.
    std::string badHex         = toHex(digest);
    badHex[0]                  = (badHex[0] == '0') ? '1' : '0';
    const std::string tampered = "generation 3\nblake3 " + badHex + "\n" + body;
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(tampered), posture, graph, genId, digest2),
        GenerationLoadError::DigestMismatch);
}

TEST(ServiceGenerationLoaderTest, SupportsSingleManifestFallbackAndRejectsInvalidBundles)
{
    const PosturePolicy posture = SecurityPostureParser::resolvePolicy(PostureId::InternetService);
    ServiceGraph graph;
    uint8_t digest[32] {};
    uint32_t genId = 5U;

    const std::string singleJson
        = R"({"name":"solo","version":2,"binary":"/bin/solo","pledge":["stdio"],"service":{}})";
    ASSERT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(singleJson), posture, graph, genId, digest),
        GenerationLoadError::Ok);
    EXPECT_EQ(genId, 5U);
    EXPECT_EQ(graph.serviceCount(), 1U);

    genId = 0U;
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(singleJson), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);

    genId = 1U;
    EXPECT_EQ(
        ServiceGenerationLoader::loadBundle(victorios::types::Span<const uint8_t>(), posture, graph, genId, digest),
        GenerationLoadError::EmptyBundle);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf("   \n\t "), posture, graph, genId, digest),
        GenerationLoadError::EmptyBundle);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf("generation 0\n---\n{}"), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(
                  bytesOf("generation 1\nblake3 xyz\n---\n{}"), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf("unknown header\n---\n{}"), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf("generation 1\n---\n"), posture, graph, genId, digest),
        GenerationLoadError::EmptyBundle);
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf("generation 1\n---\n{bad}"), posture, graph, genId, digest),
        GenerationLoadError::ManifestFailed);

    // Graph error (unresolved capability inside a bundle).
    const std::string unresolved
        = "generation 1\n---\n"
          R"({"name":"a","version":2,"binary":"/bin/a","pledge":["ipc"],"service":{"requires":[{"kind":"ipc_endpoint","name":"missing"}]}})";
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(unresolved), posture, graph, genId, digest),
        GenerationLoadError::GraphFailed);

    // Duplicate generation or blake3 headers rejected.
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(
                  bytesOf("generation 1\ngeneration 2\n---\n{}"), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);
    const std::string dupHash = "generation 1\nblake3 " + toHex(digest) + "\nblake3 " + toHex(digest) + "\n---\n{}";
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(dupHash), posture, graph, genId, digest),
        GenerationLoadError::InvalidHeader);

    // More than kMaxServices (32) sections must fail closed instead of silently truncating.
    std::string overflowBundle = "generation 1\n";
    for (size_t i = 0U; i < 33U; ++i) {
        overflowBundle += "---\n{\"name\":\"svc_" + std::to_string(i)
            + "\",\"version\":2,\"binary\":\"/bin/s\",\"pledge\":[\"stdio\"],\"service\":{}}\n";
    }
    EXPECT_EQ(ServiceGenerationLoader::loadBundle(bytesOf(overflowBundle), posture, graph, genId, digest),
        GenerationLoadError::GraphFailed);
}

} // namespace
