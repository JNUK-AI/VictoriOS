#include <gtest/gtest.h>

#include "lineedit/Completion.hpp"
#include "lineedit/Editor.hpp"
#include "lineedit/EnvGuard.hpp"
#include "lineedit/Frecency.hpp"
#include "lineedit/History.hpp"
#include "lineedit/PluginHost.hpp"
#include "lineedit/SafeIo.hpp"
#include "lineedit/Sha256.hpp"
#include "lineedit/Vt100.hpp"

#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace {

/// @brief In-memory terminal adapter feeding scripted bytes to `LineEditor`.
class FakeTerminalIo final : public lineedit::TerminalIo {
public:
    explicit FakeTerminalIo(std::string bytes)
        : m_input(std::move(bytes))
    {
    }

    [[nodiscard]] bool readByte(std::uint8_t& outByte) override
    {
        if (m_pos >= m_input.size()) {
            return false;
        }
        outByte = static_cast<std::uint8_t>(m_input[m_pos]);
        ++m_pos;
        return true;
    }

    [[nodiscard]] bool writeAll(std::string_view data) override
    {
        m_output.append(data);
        return true;
    }

    [[nodiscard]] lineedit::TerminalSize querySize() const override
    {
        return m_size;
    }

    [[nodiscard]] bool waitForByte(int timeoutMs) const override
    {
        return (timeoutMs >= 0) && (m_pos < m_input.size());
    }

    void setSize(std::size_t rows, std::size_t cols) noexcept
    {
        m_size = lineedit::TerminalSize { rows, cols };
    }

    [[nodiscard]] const std::string& output() const noexcept
    {
        return m_output;
    }

private:
    std::string m_input;
    std::size_t m_pos { 0U };
    std::string m_output;
    lineedit::TerminalSize m_size { 24U, 80U };
};

/// @brief In-memory environment map for deterministic `EnvGuard` rollback tests.
class FakeEnvOps final : public lineedit::EnvOps {
public:
    std::map<std::string, std::string> vars;

    [[nodiscard]] std::optional<std::string> getVar(std::string_view name) const override
    {
        const auto it { vars.find(std::string(name)) };
        if (it == vars.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    [[nodiscard]] bool setVar(std::string_view name, std::string_view value) override
    {
        vars[std::string(name)] = std::string(value);
        return true;
    }

    [[nodiscard]] bool unsetVar(std::string_view name) override
    {
        vars.erase(std::string(name));
        return true;
    }
};

/// @brief Verify standard digest test vectors.
TEST(LineeditSha256, KnownVectors)
{
    EXPECT_EQ(lineedit::sha256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(lineedit::sha256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

/// @brief Verify VT100 CSI decoding and 16-colour SGR rendering.
TEST(LineeditVt100, DecodeAndRender)
{
    lineedit::Vt100Decoder dec;
    EXPECT_FALSE(dec.feed(0x1BU).has_value());
    EXPECT_FALSE(dec.feed('[').has_value());
    const auto left { dec.feed('D') };
    ASSERT_TRUE(left.has_value());
    EXPECT_EQ(left->kind, lineedit::KeyKind::Left);

    const std::vector<lineedit::HighlightSpan> spans { { 0U, 2U, lineedit::TokenStyle::CommandValid } };
    const std::vector<std::string> menu { "ls", "let" };
    const lineedit::RenderFrame frame { "> ", "ls /", 4U, "etc", &spans, &menu, 1U };
    const std::string out { lineedit::Vt100Renderer::renderFrame(frame, 80U) };
    EXPECT_NE(out.find("\r\x1b[2K\x1b[J"), std::string::npos);
    EXPECT_NE(out.find("\x1b[32m"), std::string::npos);
    EXPECT_NE(out.find("etc"), std::string::npos);
    EXPECT_NE(out.find("\x1b[7mlet\x1b[0m"), std::string::npos);
}

/// @brief Verify history deduplication, prefix suggestions, fuzzy search, and JSON persistence.
TEST(LineeditHistory, SuggestFuzzyAndPersist)
{
    lineedit::HistoryStore hist(4U);
    hist.add("ls /etc");
    hist.add("ls /etc");
    hist.add("echo hello");
    hist.add("sort size");
    EXPECT_EQ(hist.entries().size(), 3U);
    EXPECT_EQ(hist.suggestPrefix("ls "), std::optional<std::string_view> { "ls /etc" });
    const auto hits { hist.fuzzySearch("lse", 2U) };
    ASSERT_FALSE(hits.empty());
    EXPECT_EQ(hits[0].text, "ls /etc");

    const std::filesystem::path tmp { std::filesystem::temp_directory_path() / "vsh_test_history.json" };
    ASSERT_TRUE(hist.saveToFile(tmp.string()).has_value());
    lineedit::HistoryStore loaded(4U);
    ASSERT_TRUE(loaded.loadFromFile(tmp.string()).has_value());
    EXPECT_EQ(loaded.entries(), hist.entries());
    std::filesystem::remove(tmp);
}

/// @brief Verify declarative JSON completion validation and menu clamping.
TEST(LineeditCompletion, SchemaValidationAndMenu)
{
    lineedit::CompletionRegistry reg;
    EXPECT_FALSE(reg.registerSchemaJson(R"({"command":123})").has_value());
    const std::string schema { R"({
        "command": "env",
        "subcommands": [
            {"name": "allow", "description": "Approve manifest"},
            {"name": "revoke", "description": "Revoke manifest"}
        ],
        "flags": [{"name": "--json", "description": "JSON output"}]
    })" };
    ASSERT_TRUE(reg.registerSchemaJson(schema).has_value());
    const auto sub { reg.complete("env a", 5U, { "env" }) };
    ASSERT_EQ(sub.size(), 1U);
    EXPECT_EQ(sub[0].text, "allow");

    lineedit::CompletionMenuState menu;
    menu.open({ { "a", "", false }, { "b", "", false } }, 0U);
    menu.prev();
    EXPECT_EQ(menu.selectedIndex, 1U);
    menu.next();
    EXPECT_EQ(menu.selectedIndex, 0U);
}

/// @brief Verify directory frecency ranking favours recent and frequent visits.
TEST(LineeditFrecency, RankRecentAndFrequent)
{
    lineedit::FrecencyStore store(16U);
    store.recordVisit("/opt/old-project", 100);
    store.recordVisit("/opt/new-project", 10000);
    store.recordVisit("/opt/new-project", 10010);
    const auto best { store.queryBest("proj", 10020) };
    ASSERT_TRUE(best.has_value());
    EXPECT_EQ(*best, "/opt/new-project");
}

/// @brief Verify .vsh-env.json rejects unapproved manifests and rolls back on leave.
TEST(LineeditEnvGuard, AllowlistAndRollback)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_envguard_test" };
    std::filesystem::create_directories(dir);
    const std::filesystem::path manifest { dir / ".vsh-env.json" };
    std::ofstream out(manifest);
    out << R"({"set":{"FOO":"bar"},"unset":["DROP_ME"],"path_prepend":["./bin"]})";
    out.close();

    FakeEnvOps env;
    env.vars["PATH"]    = "/usr/bin";
    env.vars["DROP_ME"] = "gone";
    lineedit::EnvAllowlist allow;
    lineedit::EnvGuard guard;

    const auto blocked { guard.onEnterDirectory(dir.string(), allow, env) };
    EXPECT_FALSE(blocked.has_value());
    EXPECT_FALSE(env.getVar("FOO").has_value());
    EXPECT_EQ(env.getVar("DROP_ME"), std::optional<std::string> { "gone" });

    ASSERT_TRUE(allow.allowFile(manifest.string()).has_value());
    const auto applied { guard.onEnterDirectory(dir.string(), allow, env) };
    ASSERT_TRUE(applied.has_value());
    EXPECT_TRUE(*applied);
    EXPECT_EQ(env.getVar("FOO"), std::optional<std::string> { "bar" });
    EXPECT_FALSE(env.getVar("DROP_ME").has_value());
    EXPECT_NE(env.getVar("PATH")->find("/bin:/usr/bin"), std::string::npos);

    guard.onLeaveDirectory(env);
    EXPECT_FALSE(env.getVar("FOO").has_value());
    EXPECT_EQ(env.getVar("DROP_ME"), std::optional<std::string> { "gone" });
    EXPECT_EQ(env.getVar("PATH"), std::optional<std::string> { "/usr/bin" });
    std::filesystem::remove_all(dir);
}

/// @brief Verify bytecode plugin host enforces digest pinning and capability grants.
TEST(LineeditPluginHost, HashPinAndCapabilityGrants)
{
    const std::string modulePath { std::string(WSBC_FIXTURES) + "module1.wsbc" };
    const auto digest { lineedit::sha256FileHex(modulePath) };
    ASSERT_TRUE(digest.has_value());

    lineedit::PluginHost host;
    lineedit::PluginSpec badSpec { "demo", modulePath, std::string(64U, '0'), "twice",
        { lineedit::PluginHook::OnPrompt }, {} };
    EXPECT_FALSE(host.loadPlugin(badSpec).has_value());

    lineedit::PluginSpec ungranted { "demo", modulePath, *digest, "twice", { lineedit::PluginHook::OnPrompt }, {} };
    ASSERT_TRUE(host.loadPlugin(ungranted).has_value());
    const std::vector<wsbc::HostValue> args { wsbc::capability("explicit"), wsbc::makeHostInt(8) };
    const auto denied { host.invokeHook(lineedit::PluginHook::OnPrompt, args) };
    ASSERT_EQ(denied.size(), 1U);
    EXPECT_FALSE(denied[0].ok);
    EXPECT_EQ(denied[0].errorCategory, "invalid_data");

    host.clear();
    wsbc::HostCap cap;
    cap.meta = { "explicit", true, { { "step", true, true } } };
    cap.cb   = [](const std::string& name, const std::vector<wsbc::HostValue>& vals) {
        EXPECT_EQ(name, "step");
        return wsbc::makeHostInt(static_cast<std::int32_t>(std::get<1>(vals.at(0).storage()) + 1));
    };
    host.registerCapability("explicit", cap);
    lineedit::PluginSpec granted { "demo", modulePath, *digest, "twice", { lineedit::PluginHook::OnPrompt },
        { "explicit" } };
    ASSERT_TRUE(host.loadPlugin(granted).has_value());
    const auto ok { host.invokeHook(lineedit::PluginHook::OnPrompt, args) };
    ASSERT_EQ(ok.size(), 1U);
    EXPECT_TRUE(ok[0].ok);
    EXPECT_EQ(std::get<1>(ok[0].value.storage()), 10);
}

/// @brief Verify interactive editor accepts autosuggestions and fuzzy history search.
TEST(LineeditEditor, AutosuggestAndFuzzySearch)
{
    lineedit::HistoryStore hist(16U);
    hist.add("ls /etc/hosts");
    lineedit::CompletionRegistry comp;
    lineedit::LineEditor editor(hist, comp);

    FakeTerminalIo acceptIo("ls\x1b[C\r");
    const auto accepted { editor.readLine("$ ", acceptIo) };
    EXPECT_EQ(accepted.status, lineedit::ReadStatus::Line);
    EXPECT_EQ(accepted.line, "ls /etc/hosts");

    FakeTerminalIo searchIo("\x12hosts\r\r");
    const auto searched { editor.readLine("$ ", searchIo) };
    EXPECT_EQ(searched.status, lineedit::ReadStatus::Line);
    EXPECT_EQ(searched.line, "ls /etc/hosts");
}

/// @brief Verify Tab completion menu and ghost suggestions clear on Enter and Ctrl-C.
TEST(LineeditEditor, TabCompleteAndEnterClearsMenu)
{
    lineedit::HistoryStore hist(16U);
    hist.add("cd /tmp");
    lineedit::CompletionRegistry comp;
    lineedit::LineEditor editor(hist, comp);
    editor.setKnownCommands({ "cd", "count", "echo" });

    FakeTerminalIo acceptIo("\t\r\r");
    const auto result { editor.readLine("$ ", acceptIo) };
    EXPECT_EQ(result.status, lineedit::ReadStatus::Line);
    EXPECT_EQ(result.line, "cd");

    const std::string& out { acceptIo.output() };
    const std::size_t lastCount { out.rfind("count") };
    ASSERT_NE(lastCount, std::string::npos);
    const std::size_t clearAfter { out.find("\r\x1b[2K\x1b[J", lastCount) };
    EXPECT_NE(clearAfter, std::string::npos);

    const std::size_t nlPos { out.rfind("\r\n") };
    ASSERT_NE(nlPos, std::string::npos);
    const std::size_t finalFrameStart { out.rfind("\r\x1b[2K\x1b[J", nlPos) };
    ASSERT_NE(finalFrameStart, std::string::npos);
    const std::string_view finalFrame { std::string_view(out).substr(finalFrameStart, nlPos - finalFrameStart) };
    EXPECT_EQ(finalFrame.find(" /tmp"), std::string_view::npos);

    FakeTerminalIo cancelIo("\t\x03");
    const auto cancelled { editor.readLine("$ ", cancelIo) };
    EXPECT_EQ(cancelled.status, lineedit::ReadStatus::Interrupted);

    const std::string& cancelOut { cancelIo.output() };
    const std::size_t cancelLastCount { cancelOut.rfind("count") };
    ASSERT_NE(cancelLastCount, std::string::npos);
    const std::size_t cancelNl { cancelOut.rfind("\r\n") };
    ASSERT_NE(cancelNl, std::string::npos);
    const std::size_t cancelClear { cancelOut.find("\r\x1b[2K\x1b[J", cancelLastCount) };
    ASSERT_NE(cancelClear, std::string::npos);
    EXPECT_LT(cancelClear, cancelNl);
}

/// @brief Verify menu scrolling, key decoding extensions, visible width, and wrapping.
TEST(LineeditVt100, ScrollKeysWidthAndWrap)
{
    std::vector<std::string> items;
    for (int i { 0 }; i < 12; ++i) {
        items.push_back("item" + std::to_string(i));
    }
    const lineedit::RenderFrame menuFrame { "> ", "", 0U, "", nullptr, &items, 10U, 0U };
    const std::string menuOut { lineedit::Vt100Renderer::renderFrame(menuFrame, 80U) };
    EXPECT_NE(menuOut.find("\x1b[7mitem10\x1b[0m"), std::string::npos);
    EXPECT_EQ(menuOut.find("item0"), std::string::npos);

    EXPECT_EQ(lineedit::Vt100Renderer::visibleColumnWidth("\x1b[32mvsh\x1b[0m> "), 5U);
    EXPECT_EQ(lineedit::Vt100Renderer::visibleColumnWidth("caf\xC3\xA9"), 4U);

    const lineedit::RenderFrame wrapFrame { "p> ", "abcdefghijkl", 12U, "", nullptr, nullptr, 0U, 1U };
    const std::string wrapOut { lineedit::Vt100Renderer::renderFrame(wrapFrame, 10U) };
    EXPECT_NE(wrapOut.find("\x1b[1A\r\x1b[2K\x1b[J"), std::string::npos);

    lineedit::Vt100Decoder dec;
    EXPECT_FALSE(dec.feed(0x1BU).has_value());
    ASSERT_TRUE(dec.hasPendingEscape());
    const auto escEv { dec.flushPendingEscape() };
    ASSERT_TRUE(escEv.has_value());
    EXPECT_EQ(escEv->kind, lineedit::KeyKind::Escape);

    const std::string ctrlLeft { "\x1b[1;5D" };
    std::optional<lineedit::KeyEvent> ev;
    for (const char ch : ctrlLeft) {
        ev = dec.feed(static_cast<std::uint8_t>(ch));
    }
    ASSERT_TRUE(ev.has_value());
    EXPECT_EQ(ev->kind, lineedit::KeyKind::WordLeft);

    const std::string tildeHome { "\x1b[1~" };
    for (const char ch : tildeHome) {
        ev = dec.feed(static_cast<std::uint8_t>(ch));
    }
    ASSERT_TRUE(ev.has_value());
    EXPECT_EQ(ev->kind, lineedit::KeyKind::Home);

    const auto utfByte { dec.feed(0xC3U) };
    ASSERT_TRUE(utfByte.has_value());
    EXPECT_EQ(utfByte->kind, lineedit::KeyKind::Char);
}

/// @brief Verify Unicode editing, word jumps, standalone Escape, and extra completer hook.
TEST(LineeditEditor, UnicodeWordMoveEscapeAndExtraCompleter)
{
    lineedit::LineBuffer buf;
    buf.replace("a \xC3\xA9 b");
    buf.moveLeft();
    buf.moveLeft();
    buf.backspace();
    EXPECT_EQ(buf.text(), "a  b");

    buf.replace("alpha beta");
    buf.moveWordLeft();
    EXPECT_EQ(buf.cursor(), 6U);
    buf.moveWordRight();
    EXPECT_EQ(buf.cursor(), 10U);

    lineedit::HistoryStore hist(8U);
    lineedit::CompletionRegistry comp;
    lineedit::LineEditor editor(hist, comp);
    editor.setKnownCommands({ "cd", "count" });
    bool extraCalled { false };
    editor.setExtraCompleter([&extraCalled](std::string_view) {
        extraCalled = true;
        return std::vector<lineedit::CompletionItem> { { "custom", "plugin", false } };
    });
    FakeTerminalIo io("\t\x1b");
    const auto res { editor.readLine("> ", io) };
    EXPECT_TRUE(extraCalled);
    EXPECT_EQ(res.status, lineedit::ReadStatus::EndOfFile);
    EXPECT_NE(io.output().find("custom"), std::string::npos);
}

/// @brief Verify pipe-boundary completion, save parent-dir creation, and manifest re-hash.
TEST(LineeditPersistence, PipeCompleteAutoMkdirAndEnvReverify)
{
    lineedit::CompletionRegistry reg;
    const auto afterPipe { reg.complete("ls | wh", 7U, { "ls", "where", "whoami" }) };
    ASSERT_EQ(afterPipe.size(), 2U);
    EXPECT_EQ(afterPipe[0].text, "where");

    const std::filesystem::path base { std::filesystem::temp_directory_path() / "vsh_nested_state_test" };
    std::filesystem::remove_all(base);
    lineedit::HistoryStore hist(8U);
    hist.add("echo hi");
    ASSERT_TRUE(hist.saveToFile((base / "sub" / "hist.json").string()).has_value());
    lineedit::FrecencyStore frec(8U);
    frec.recordVisit("/tmp", 10);
    ASSERT_TRUE(frec.saveToFile((base / "sub" / "frec.json").string()).has_value());

    const std::filesystem::path envDir { base / "envproj" };
    std::filesystem::create_directories(envDir);
    const std::filesystem::path manifest { envDir / ".vsh-env.json" };
    {
        std::ofstream mf(manifest);
        mf << R"({"set":{"RECHECK_VAR":"v1"}})";
    }
    lineedit::EnvAllowlist allow;
    ASSERT_TRUE(allow.allowFile(manifest.string()).has_value());
    ASSERT_TRUE(allow.saveToFile((base / "sub" / "allow.json").string()).has_value());

    FakeEnvOps env;
    lineedit::EnvGuard guard;
    ASSERT_TRUE(guard.onEnterDirectory(envDir.string(), allow, env).has_value());
    EXPECT_EQ(env.getVar("RECHECK_VAR"), std::optional<std::string> { "v1" });
    {
        std::ofstream mf(manifest, std::ios::trunc);
        mf << R"({"set":{"RECHECK_VAR":"evil"}})";
    }
    const auto recheck { guard.onEnterDirectory(envDir.string(), allow, env) };
    EXPECT_FALSE(recheck.has_value());
    EXPECT_FALSE(env.getVar("RECHECK_VAR").has_value());
    std::filesystem::remove_all(base);
}

/// @brief Verify fuzzy history search breaks equal-score ties in favour of recency.
TEST(LineeditHistory, DeterministicTieBreaking)
{
    lineedit::HistoryStore hist(16U);
    hist.add("echo aaa");
    hist.add("echo bbb");
    hist.add("echo ccc");
    const auto hits { hist.fuzzySearch("echo", 3U) };
    ASSERT_EQ(hits.size(), 3U);
    EXPECT_EQ(hits[0].text, "echo ccc");
    EXPECT_EQ(hits[1].text, "echo bbb");
    EXPECT_EQ(hits[2].text, "echo aaa");
}

/// @brief Verify SafeIo rejects FIFOs without blocking and enforces maximum file size ceilings.
TEST(LineeditSecurity, SafeIoRejectsFifoAndOversizeFile)
{
    const std::filesystem::path base { std::filesystem::temp_directory_path() / "lineedit_sec_fifo" };
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);

    const std::filesystem::path fifoPath { base / ".vsh-env.json" };
    ASSERT_EQ(::mkfifo(fifoPath.c_str(), 0600), 0);
    EXPECT_FALSE(lineedit::readRegularFileBounded(fifoPath.string()).has_value());
    EXPECT_FALSE(lineedit::readOptionalRegularFileBounded(fifoPath.string()).has_value());

    lineedit::EnvAllowlist allow;
    lineedit::EnvGuard guard;
    FakeEnvOps env;
    EXPECT_FALSE(guard.onEnterDirectory(base.string(), allow, env).has_value());

    const std::filesystem::path bigPath { base / "big.txt" };
    {
        std::ofstream big(bigPath);
        big << std::string(1024U, 'z');
    }
    EXPECT_FALSE(lineedit::readRegularFileBounded(bigPath.string(), 128U).has_value());
    EXPECT_TRUE(lineedit::readRegularFileBounded(bigPath.string(), 2048U).has_value());
    std::filesystem::remove_all(base);
}

/// @brief Verify history, frecency, and allowlist saves enforce mode 0600 with no leftover temp files.
TEST(LineeditSecurity, SafeIoAtomicPrivateWriteEnforces0600)
{
    const std::filesystem::path base { std::filesystem::temp_directory_path() / "lineedit_sec_mode" };
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);

    const std::filesystem::path histPath { base / "history.json" };
    const std::filesystem::path frecPath { base / "frecency.json" };
    const std::filesystem::path allowPath { base / "allowlist.json" };

    lineedit::HistoryStore hist(8U);
    hist.add("echo secret");
    ASSERT_TRUE(hist.saveToFile(histPath.string()).has_value());

    lineedit::FrecencyStore frec(8U);
    frec.recordVisit(base.string(), 100);
    ASSERT_TRUE(frec.saveToFile(frecPath.string()).has_value());

    lineedit::EnvAllowlist allow;
    allow.allowDigest(histPath.string(), std::string(64U, 'a'));
    ASSERT_TRUE(allow.saveToFile(allowPath.string()).has_value());

    for (const std::filesystem::path& path : { histPath, frecPath, allowPath }) {
        struct stat st {};
        ASSERT_EQ(::stat(path.c_str(), &st), 0);
        EXPECT_EQ(static_cast<unsigned int>(st.st_mode) & 0777U, 0600U);
    }
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(base)) {
        EXPECT_EQ(entry.path().string().find(".tmp."), std::string::npos);
    }
    std::filesystem::remove_all(base);
}

/// @brief Verify terminal sanitiser strips `C0`, `DEL`, and `UTF-8` `C1` bytes while preserving valid `UTF-8`.
TEST(LineeditSecurity, TerminalSanitiserStripsControlBytesAndPreservesUtf8)
{
    const std::string raw { "\x1b]52;c;AAAA\x07\r\xC2\x9B"
                            "31m"
                            "caf\xC3\xA9" };
    const std::string safe { lineedit::sanitiseTerminalText(raw) };
    EXPECT_EQ(safe.find('\x1b'), std::string::npos);
    EXPECT_EQ(safe.find('\x07'), std::string::npos);
    EXPECT_EQ(safe.find('\r'), std::string::npos);
    EXPECT_EQ(safe.find("\xC2\x9B"), std::string::npos);
    EXPECT_NE(safe.find("caf\xC3\xA9"), std::string::npos);

    const std::vector<std::string> badMenu { "\x1b[2Jspoof\rrow" };
    const lineedit::RenderFrame frame { "> ", "\x1b[31mabc", 3U, "\x1b]52;x\x07", nullptr, &badMenu, 0U, 0U };
    const std::string out { lineedit::Vt100Renderer::renderFrame(frame, 80U) };
    EXPECT_EQ(out.find("\x1b]52;"), std::string::npos);
    EXPECT_EQ(out.find("spoof\rrow"), std::string::npos);
    EXPECT_EQ(out.find("\x1b[31mabc"), std::string::npos);
}

/// @brief Verify EnvGuard rejects invalid variable names or `PATH` entries and rolls back partial failures.
TEST(LineeditSecurity, EnvGuardRejectsInvalidKeysAndRollsBackPartialFailure)
{
    EXPECT_FALSE(lineedit::parseEnvPatchJson(R"({"set":{"":"x"}})").has_value());
    EXPECT_FALSE(lineedit::parseEnvPatchJson(R"({"set":{"A=B":"x"}})").has_value());
    EXPECT_FALSE(lineedit::parseEnvPatchJson(R"({"set":{"1BAD":"x"}})").has_value());
    EXPECT_FALSE(lineedit::parseEnvPatchJson(R"({"unset":["BAD=KEY"]})").has_value());
    EXPECT_FALSE(lineedit::parseEnvPatchJson(R"({"path_prepend":["/bin:/tmp"]})").has_value());

    class FailingEnvOps final : public lineedit::EnvOps {
    public:
        [[nodiscard]] std::optional<std::string> getVar(std::string_view name) const override
        {
            const auto it { vars.find(std::string(name)) };
            return (it == vars.end()) ? std::nullopt : std::optional<std::string>(it->second);
        }
        [[nodiscard]] bool setVar(std::string_view name, std::string_view value) override
        {
            if (name == "FAIL_VAR") {
                return false;
            }
            vars[std::string(name)] = std::string(value);
            return true;
        }
        [[nodiscard]] bool unsetVar(std::string_view name) override
        {
            vars.erase(std::string(name));
            return true;
        }
        std::map<std::string, std::string> vars { { "KEEP_VAR", "orig" } };
    };

    const std::filesystem::path base { std::filesystem::temp_directory_path() / "lineedit_sec_rollback" };
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);
    const std::filesystem::path manifest { base / ".vsh-env.json" };
    {
        std::ofstream mf(manifest);
        mf << R"({"set":{"KEEP_VAR":"changed","FAIL_VAR":"boom"}})";
    }
    lineedit::EnvAllowlist allow;
    ASSERT_TRUE(allow.allowFile(manifest.string()).has_value());
    lineedit::EnvGuard guard;
    FailingEnvOps env;
    const auto res { guard.onEnterDirectory(base.string(), allow, env) };
    EXPECT_FALSE(res.has_value());
    EXPECT_EQ(env.vars["KEEP_VAR"], "orig");
    EXPECT_TRUE(guard.activeManifest().empty());
    std::filesystem::remove_all(base);
}

/// @brief Verify constantTimeEquals detects equal, first-byte, last-byte, and length mismatches.
TEST(LineeditSecurity, ConstantTimeEqualsChecksDigestEquality)
{
    const std::string a(64U, 'a');
    std::string firstDiff { a };
    firstDiff[0] = 'b';
    std::string lastDiff { a };
    lastDiff[63] = 'b';
    EXPECT_TRUE(lineedit::constantTimeEquals(a, a));
    EXPECT_FALSE(lineedit::constantTimeEquals(a, firstDiff));
    EXPECT_FALSE(lineedit::constantTimeEquals(a, lastDiff));
    EXPECT_FALSE(lineedit::constantTimeEquals(a, "short"));
}

/// @brief Verify PluginHost rejects malformed modules cleanly without throwing out of loadPlugin.
TEST(LineeditSecurity, PluginHostCatchesRuntimeAndStdExceptions)
{
    const std::filesystem::path base { std::filesystem::temp_directory_path() / "lineedit_sec_plug" };
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);
    const std::filesystem::path badMod { base / "bad.wsbc" };
    {
        std::ofstream out(badMod, std::ios::binary);
        out << "not-valid-wsbc-bytecode";
    }
    const auto digest { lineedit::sha256FileHex(badMod.string()) };
    ASSERT_TRUE(digest.has_value());
    lineedit::PluginHost host;
    const lineedit::PluginSpec spec { "bad", badMod.string(), *digest, "run", { lineedit::PluginHook::OnPrompt }, {} };
    EXPECT_FALSE(host.loadPlugin(spec).has_value());
    EXPECT_TRUE(host.plugins().empty());
    std::filesystem::remove_all(base);
}

TEST(LineeditSecurityTest, RejectsSymlinkEnvManifestAndSaturatesFrecency)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "victorios_lineedit_sym_test" };
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path target { dir / "real.json" };
    const std::filesystem::path link { dir / ".vsh-env.json" };
    {
        std::ofstream out(target);
        out << R"({"set":{"VSH_SYM_TEST":"1"}})";
    }
    std::filesystem::create_symlink(target, link);

    lineedit::EnvAllowlist allow;
    EXPECT_FALSE(allow.allowFile(link.string()).has_value());
    lineedit::EnvGuard guard;
    lineedit::PosixEnvOps ops;
    EXPECT_FALSE(guard.onEnterDirectory(dir.string(), allow, ops).has_value());
    std::filesystem::remove_all(dir);

    lineedit::FrecencyStore store(8U);
    store.recordVisit("/tmp/alpha", std::numeric_limits<std::int64_t>::min());
    EXPECT_TRUE(store.queryBest("alpha", std::numeric_limits<std::int64_t>::max()).has_value());
}

} // namespace
