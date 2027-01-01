#include "victorios/sys/SecurityPosture.hpp"
#include "victorios/sys/RedundancyConfig.hpp"

#include <gtest/gtest.h>
#include <string_view>

namespace {

/// @brief Convert a string view literal into an immutable byte span.
/// @param text Input ASCII text.
/// @return Byte span referencing `text`.
victorios::types::Span<const uint8_t> toSpan(std::string_view text) noexcept
{
    return victorios::types::Span<const uint8_t>(
        static_cast<const uint8_t*>(static_cast<const void*>(text.data())), text.size());
}

} // namespace

TEST(SecurityPostureTest, ResolvesAllPresetFloorsAndFlags)
{
    const auto custom = victorios::sys::SecurityPostureParser::resolvePolicy(
        victorios::sys::PostureId::Custom, victorios::sys::SecurityProfileId::Baseline);
    EXPECT_EQ(custom.minRamMb, 512U);
    EXPECT_EQ(custom.firewallMode, victorios::sys::FirewallDefaultMode::Permissive);
    EXPECT_FALSE(custom.requireSignedExec);
    EXPECT_FALSE(custom.requireTpm2);

    const auto customHard = victorios::sys::SecurityPostureParser::resolvePolicy(
        victorios::sys::PostureId::Custom, victorios::sys::SecurityProfileId::Hardened);
    EXPECT_EQ(customHard.firewallMode, victorios::sys::FirewallDefaultMode::OutboundStateful);

    const auto customNet = victorios::sys::SecurityPostureParser::resolvePolicy(
        victorios::sys::PostureId::Custom, victorios::sys::SecurityProfileId::Internet);
    EXPECT_TRUE(customNet.requireSignedExec);
    EXPECT_FALSE(customNet.requireTpm2);

    const auto customHigh = victorios::sys::SecurityPostureParser::resolvePolicy(
        victorios::sys::PostureId::Custom, victorios::sys::SecurityProfileId::HighAssurance);
    EXPECT_TRUE(customHigh.requireSignedExec);
    EXPECT_TRUE(customHigh.requireTpm2);

    const auto ws = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::Workstation);
    EXPECT_EQ(ws.minRamMb, 512U);
    EXPECT_EQ(ws.maxIpcOverheadPct, 0U);
    EXPECT_FALSE(ws.enableEdac);

    const auto home = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::AgingHomelab);
    EXPECT_EQ(home.minRamMb, 1536U);
    EXPECT_EQ(home.maxIpcOverheadPct, 5U);
    EXPECT_TRUE(home.enableEdac);
    EXPECT_TRUE(home.enableRedundancy);

    const auto inet = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::InternetService);
    EXPECT_EQ(inet.minRamMb, 2048U);
    EXPECT_EQ(inet.maxIpcOverheadPct, 8U);
    EXPECT_TRUE(inet.requireSignedExec);
    EXPECT_FALSE(inet.requireTpm2);

    const auto crit
        = victorios::sys::SecurityPostureParser::resolvePolicy(victorios::sys::PostureId::CriticalInfrastructure);
    EXPECT_EQ(crit.minRamMb, 4096U);
    EXPECT_EQ(crit.maxIpcOverheadPct, 20U);
    EXPECT_TRUE(crit.requireSignedExec);
    EXPECT_TRUE(crit.requireTpm2);
    EXPECT_TRUE(crit.allowTmr);
    EXPECT_TRUE(crit.allowStrictTrap);
}

TEST(SecurityPostureTest, ParsesValidConfigsAndChecksRamFloor)
{
    const std::string_view cfgText = "# comment line\n"
                                     "  posture = critical_infrastructure  \r\n"
                                     "security_profile = high_assurance\n"
                                     "firewall_mode = manifest_default_deny\n"
                                     "require_signed_exec = true\n"
                                     "require_tpm2 = true\n"
                                     "host_ram_mb = 4096\n\n";
    victorios::sys::PosturePolicy out {};
    EXPECT_TRUE(victorios::sys::SecurityPostureParser::parse(toSpan(cfgText), out));
    EXPECT_EQ(out.posture, victorios::sys::PostureId::CriticalInfrastructure);
    EXPECT_TRUE(victorios::sys::SecurityPostureParser::checkHostRamFloor(out, 4096U));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::checkHostRamFloor(out, 2048U));

    const auto compileTime = victorios::sys::SecurityPostureParser::compileTimePolicy();
    EXPECT_GE(compileTime.minRamMb, 512U);

    EXPECT_TRUE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = workstation\nsecurity_profile = baseline\nfirewall_mode = outbound_stateful\n"), out));
    EXPECT_TRUE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = aging_homelab\nsecurity_profile = hardened\nrequire_tpm2 = false\n"), out));
    EXPECT_TRUE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = internet_service\nsecurity_profile = internet\n"), out));
    EXPECT_TRUE(
        victorios::sys::SecurityPostureParser::parse(toSpan("posture = custom\nfirewall_mode = permissive\n"), out));
}

TEST(SecurityPostureTest, RejectsInvalidKeysValuesAndRamBounds)
{
    victorios::sys::PosturePolicy out {};
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("no_equals_sign\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("=missing_key\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("posture =\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("unknown = true\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("posture = bogus\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("security_profile = bogus\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("firewall_mode = bogus\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("require_tpm2 = yes\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("host_ram_mb = 256\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("host_ram_mb = 999999999\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("host_ram_mb = 1024x\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(toSpan("host_ram_mb = \n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = critical_infrastructure\nhost_ram_mb = 2048\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = critical_infrastructure\nrequire_tpm2 = false\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = critical_infrastructure\nrequire_signed_exec = false\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = critical_infrastructure\nsecurity_profile = baseline\n"), out));
    EXPECT_FALSE(victorios::sys::SecurityPostureParser::parse(
        toSpan("posture = internet_service\nfirewall_mode = permissive\n"), out));
}

TEST(SecurityPostureTest, DerivesRedundancyDefaultsPerPosture)
{
    const victorios::sys::RedundancyBuildCaps full { true, true, true, true };
    const auto wsCfg = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::Workstation, full);
    EXPECT_FALSE(wsCfg.enabled);

    const auto homeCaps = victorios::sys::buildCapsForPosture(victorios::sys::PostureId::AgingHomelab);
    EXPECT_TRUE(homeCaps.enabled);
    EXPECT_TRUE(homeCaps.allowLockstep);
    EXPECT_FALSE(homeCaps.allowTmr);

    const auto inetCfg = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::InternetService, full);
    EXPECT_TRUE(inetCfg.enabled);

    const auto critCaps = victorios::sys::buildCapsForPosture(victorios::sys::PostureId::CriticalInfrastructure);
    EXPECT_TRUE(critCaps.allowTmr);
    EXPECT_TRUE(critCaps.allowSimplex);

    const auto customCaps = victorios::sys::buildCapsForPosture(victorios::sys::PostureId::Custom);
    const auto customCfg  = victorios::sys::defaultRedundancyForPosture(victorios::sys::PostureId::Custom, customCaps);
    EXPECT_EQ(customCfg.enabled, customCaps.enabled);
}
