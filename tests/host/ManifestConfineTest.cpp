#include "victorios/sys/ManifestConfine.hpp"

#include <gtest/gtest.h>

namespace {

TEST(ManifestConfineTest, CompilesAndEnforcesParentToChildAttenuation)
{
    victorios::sys::AppManifest manifest {};
    manifest.version    = 1U;
    manifest.pledgeMask = static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Stdio)
        | static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Compute)
        | static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Loopback);
    manifest.unveilCount = 1U;
    manifest.socketCount = 1U;

    const victorios::sys::PosturePolicy internet
        = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
    victorios::sys::ConfinementBundle parent {};
    ASSERT_TRUE(victorios::sys::compileManifestConfinement(manifest, internet, parent));
    EXPECT_TRUE(parent.lockOnStart);
    EXPECT_TRUE(parent.pledge.locked);

    victorios::sys::ConfinementBundle child = parent;
    child.pledge.allowedMask &= static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Stdio);
    EXPECT_TRUE(victorios::sys::verifyConfinementAttenuates(parent, child));

    child.pledge.allowedMask |= static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Exec);
    EXPECT_FALSE(victorios::sys::verifyConfinementAttenuates(parent, child));

    child = parent;
    child.pledge.capRightsCeiling |= 0x10U;
    parent.pledge.capRightsCeiling &= ~0x10U;
    EXPECT_FALSE(victorios::sys::verifyConfinementAttenuates(parent, child));

    manifest.version = 2U;
    EXPECT_FALSE(victorios::sys::compileManifestConfinement(manifest, internet, parent));
}

} // namespace
