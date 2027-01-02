#include "irondukectl/IronDukeCtlClient.hpp"

#include <cstdio>
#include <cstring>
#include <gtest/gtest.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace irondukectl {

struct CtlRuntimeEnv {
    const char* noColorEnv { nullptr };
    const CtlSandboxHooks* sandboxHooks { nullptr };
    const LiveDeviceHooks* liveHooks { nullptr };
    FILE* outStream { nullptr };
};
bool applyCtlSandbox(const CtlSandboxPolicy& policy, const CtlSandboxHooks* hooks) noexcept;
int runIronDukeCtl(int argc, const char* const* argv, const CtlRuntimeEnv& env) noexcept;

} // namespace irondukectl

namespace {

struct SandboxTrace {
    std::vector<std::string> events;
    std::vector<std::string> unveilPaths;
    std::vector<std::string> unveilRights;
    std::string pledgePromises;
    bool failUnveil { false };
    bool failPledge { false };
};

bool recordUnveil(void* ctx, const char* path, const char* rights) noexcept
{
    auto* const trace = static_cast<SandboxTrace*>(ctx);
    if (trace->failUnveil) {
        return false;
    }
    if (path == nullptr) {
        trace->events.push_back("unveil_lock");
        return true;
    }
    trace->events.push_back("unveil");
    trace->unveilPaths.push_back(path);
    trace->unveilRights.push_back(rights != nullptr ? rights : "");
    return true;
}

bool recordPledge(void* ctx, const char* promises) noexcept
{
    auto* const trace = static_cast<SandboxTrace*>(ctx);
    if (trace->failPledge) {
        return false;
    }
    trace->events.push_back("pledge");
    trace->pledgePromises = (promises != nullptr) ? promises : "";
    return true;
}

struct LiveTrace {
    SandboxTrace* sandbox { nullptr };
    uint64_t lastOpcode { 0ULL };
    int64_t returnCode { 0LL };
    int calls { 0 };
};

int64_t recordLiveIoctl(void* ctx, uint64_t opcode, const char*, uint8_t*, size_t) noexcept
{
    auto* const live = static_cast<LiveTrace*>(ctx);
    if (live->sandbox != nullptr) {
        live->sandbox->events.push_back("live_ioctl");
    }
    live->lastOpcode = opcode;
    ++live->calls;
    return live->returnCode;
}

std::string readStreamFile(FILE* fp)
{
    std::fseek(fp, 0L, SEEK_SET);
    std::string out;
    char buf[256];
    while (std::size_t n = std::fread(buf, 1U, sizeof(buf), fp)) {
        out.append(buf, n);
    }
    return out;
}

TEST(IronDukeCtlTest, ExitCodeClassificationCoversAllCodes)
{
    EXPECT_EQ(irondukectl::classifyExitCode(0LL), ironduke::cli::IronDukeExitCode::Ok);
    EXPECT_EQ(irondukectl::classifyExitCode(-74LL), ironduke::cli::IronDukeExitCode::IntegrityError);
    EXPECT_EQ(irondukectl::classifyExitCode(-84LL), ironduke::cli::IronDukeExitCode::IntegrityError);
    EXPECT_EQ(irondukectl::classifyExitCode(-22LL), ironduke::cli::IronDukeExitCode::UsageError);
    EXPECT_EQ(irondukectl::classifyExitCode(-2LL), ironduke::cli::IronDukeExitCode::UsageError);
    EXPECT_EQ(irondukectl::classifyExitCode(-1LL), ironduke::cli::IronDukeExitCode::ConflictError);
    EXPECT_EQ(irondukectl::classifyExitCode(-13LL), ironduke::cli::IronDukeExitCode::ConflictError);
    EXPECT_EQ(irondukectl::classifyExitCode(-5LL), ironduke::cli::IronDukeExitCode::StorageFault);
}

TEST(IronDukeCtlTest, LiveModeConfinesToDevIronDukeBeforeIoctl)
{
    SandboxTrace sb;
    irondukectl::CtlSandboxHooks sbHooks { &sb, &recordUnveil, &recordPledge };
    LiveTrace live { &sb, 0ULL, 0LL, 0 };
    irondukectl::LiveDeviceHooks liveHooks { &live, &recordLiveIoctl };
    const char* argv[] = { "irondukectl", "--json", "scrub", "/dev/ironduke" };
    FILE* out          = std::tmpfile();
    ASSERT_NE(out, nullptr);

    const irondukectl::CtlRuntimeEnv env { "1", &sbHooks, &liveHooks, out };
    const int rc           = irondukectl::runIronDukeCtl(4, argv, env);
    const std::string text = readStreamFile(out);
    std::fclose(out);

    EXPECT_EQ(rc, 0);
    EXPECT_EQ(live.calls, 1);
    EXPECT_EQ(live.lastOpcode, static_cast<uint64_t>(ironduke::ipc::IronDukeOp::ScrubBatch));
    ASSERT_EQ(sb.unveilPaths.size(), 1U);
    EXPECT_EQ(sb.unveilPaths[0], "/dev/ironduke");
    EXPECT_EQ(sb.unveilRights[0], "rw");
    ASSERT_EQ(sb.events.size(), 4U);
    EXPECT_EQ(sb.events[0], "unveil");
    EXPECT_EQ(sb.events[1], "unveil_lock");
    EXPECT_EQ(sb.events[2], "pledge");
    EXPECT_EQ(sb.events[3], "live_ioctl");
    EXPECT_FALSE(ironduke::cli::containsEscapeSequence(text.data(), text.size()));
    EXPECT_NE(text.find("\"code\":0"), std::string::npos);
}

TEST(IronDukeCtlTest, SandboxFailureReturnsPermissionDeniedWithoutOpening)
{
    SandboxTrace sb;
    sb.failPledge = true;
    irondukectl::CtlSandboxHooks sbHooks { &sb, &recordUnveil, &recordPledge };
    LiveTrace live { &sb, 0ULL, 0LL, 0 };
    irondukectl::LiveDeviceHooks liveHooks { &live, &recordLiveIoctl };
    const char* argv[] = { "irondukectl", "--no-colour", "snapshot" };
    FILE* out          = std::tmpfile();
    ASSERT_NE(out, nullptr);

    const irondukectl::CtlRuntimeEnv env { nullptr, &sbHooks, &liveHooks, out };
    const int rc           = irondukectl::runIronDukeCtl(3, argv, env);
    const std::string text = readStreamFile(out);
    std::fclose(out);

    EXPECT_EQ(rc, static_cast<int>(ironduke::cli::IronDukeExitCode::ConflictError));
    EXPECT_EQ(live.calls, 0);
    EXPECT_FALSE(ironduke::cli::containsEscapeSequence(text.data(), text.size()));
}

TEST(IronDukeCtlTest, OfflineMkfsAndConformanceHonourNoColourAndJson)
{
    char path[]  = "/tmp/irondukectl-test-XXXXXX";
    const int fd = ::mkstemp(path);
    ASSERT_GE(fd, 0);
    ::close(fd);

    SandboxTrace sb;
    irondukectl::CtlSandboxHooks sbHooks { &sb, &recordUnveil, &recordPledge };
    const char* mkfsArgv[] = { "irondukectl", "--no-colour", "--json", "mkfs", path };
    FILE* out              = std::tmpfile();
    ASSERT_NE(out, nullptr);
    const irondukectl::CtlRuntimeEnv mkfsEnv { "1", &sbHooks, nullptr, out };
    const int mkfsRc           = irondukectl::runIronDukeCtl(5, mkfsArgv, mkfsEnv);
    const std::string mkfsText = readStreamFile(out);
    std::fclose(out);

    EXPECT_EQ(mkfsRc, 0);
    ASSERT_EQ(sb.unveilPaths.size(), 1U);
    EXPECT_EQ(sb.unveilPaths[0], path);
    EXPECT_EQ(sb.unveilRights[0], "rwc");
    EXPECT_FALSE(ironduke::cli::containsEscapeSequence(mkfsText.data(), mkfsText.size()));

    const char* confArgv[] = { "irondukectl", "--json", "conformance" };
    FILE* confOut          = std::tmpfile();
    ASSERT_NE(confOut, nullptr);
    const irondukectl::CtlRuntimeEnv confEnv { "1", nullptr, nullptr, confOut };
    const int confRc           = irondukectl::runIronDukeCtl(3, confArgv, confEnv);
    const std::string confText = readStreamFile(confOut);
    std::fclose(confOut);
    ::unlink(path);

    EXPECT_EQ(confRc, 0);
    EXPECT_NE(confText.find("\"code\":0"), std::string::npos);
    EXPECT_FALSE(ironduke::cli::containsEscapeSequence(confText.data(), confText.size()));
}

} // namespace
