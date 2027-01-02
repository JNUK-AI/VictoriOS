#include <gtest/gtest.h>

#include "lineedit/Sha256.hpp"
#include "vsh/Config.hpp"
#include "vsh/Lexer.hpp"
#include "vsh/Parser.hpp"
#include "vsh/Pipeline.hpp"
#include "vsh/Shell.hpp"
#include "vsh/Value.hpp"

#include <sys/stat.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

/// @brief Create an isolated shell configuration pointing at temporary state files.
vsh::ShellConfig makeTempConfig(const std::filesystem::path& dir)
{
    vsh::ShellConfig cfg;
    cfg.prompt        = "test> ";
    cfg.historyFile   = (dir / "history.json").string();
    cfg.frecencyFile  = (dir / "frecency.json").string();
    cfg.allowlistFile = (dir / "allowlist.json").string();
    return cfg;
}

/// @brief Verify typed Value JSON and lines round-tripping and terminal table formatting.
TEST(VshValue, JsonLinesAndTable)
{
    vsh::Value::Record rec;
    rec.emplace_back("name", vsh::Value(std::string("victory")));
    rec.emplace_back("cores", vsh::Value(static_cast<std::int64_t>(4)));
    const auto jsonText { vsh::valueToJson(vsh::Value(std::move(rec))) };
    ASSERT_TRUE(jsonText.has_value());
    EXPECT_EQ(*jsonText, R"({"name":"victory","cores":4})");

    const auto decoded { vsh::valueFromJson(*jsonText) };
    ASSERT_TRUE(decoded.has_value());
    ASSERT_NE(decoded->findField("cores"), nullptr);
    EXPECT_EQ(*decoded->findField("cores")->asInt(), 4);

    vsh::TableData tbl;
    tbl.columns = { "name", "size" };
    tbl.rows.push_back({ "alpha", "10" });
    const std::string rendered { vsh::formatValueForTty(vsh::Value(tbl), 80U, true) };
    EXPECT_NE(rendered.find("\x1b[36m"), std::string::npos);
    EXPECT_NE(rendered.find("alpha"), std::string::npos);
}

/// @brief Verify lexer tokenisation, error reporting, and live highlight spans.
TEST(VshLexer, TokenizeAndHighlight)
{
    const auto toks { vsh::tokenize("ls -la | where size > 10") };
    ASSERT_TRUE(toks.has_value());
    EXPECT_EQ(toks->at(0).text, "ls");
    EXPECT_EQ(toks->at(2).kind, vsh::TokenKind::Pipe);

    EXPECT_FALSE(vsh::tokenize("echo \"unterminated").has_value());

    const auto spans { vsh::classifyForHighlight("ls -l | bogus", [](std::string_view cmd) { return cmd == "ls"; }) };
    ASSERT_GE(spans.size(), 4U);
    EXPECT_EQ(spans[0].style, lineedit::TokenStyle::CommandValid);
    EXPECT_EQ(spans[1].style, lineedit::TokenStyle::Flag);
    EXPECT_EQ(spans[2].style, lineedit::TokenStyle::Operator);
    EXPECT_EQ(spans[3].style, lineedit::TokenStyle::CommandInvalid);
}

/// @brief Verify iterative parser enforces block depth limit and rejects unclosed braces.
TEST(VshParser, DepthLimitAndUnclosedBlock)
{
    EXPECT_FALSE(vsh::parse("if true { echo hi").has_value());
    EXPECT_FALSE(vsh::parse("if true { if true { if true { echo hi } } }", 2U).has_value());
    const auto ok { vsh::parse("try { echo ok } catch err { echo $err.message }") };
    ASSERT_TRUE(ok.has_value());
}

/// @brief Verify no implicit word splitting and explicit list spread syntax.
TEST(VshEvaluator, NoWordSplittingAndSpread)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_eval" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));
    const auto single { shell.executeString("let msg = \"hello world\"; echo $msg") };
    ASSERT_TRUE(single.has_value());
    EXPECT_EQ(single->toText(), "hello world");

    const auto spread { shell.executeString("let args = [\"-n\", \"hello\"]; echo ...$args") };
    ASSERT_TRUE(spread.has_value());
    EXPECT_EQ(spread->toText(), "-n hello");

    std::filesystem::remove_all(dir);
}

/// @brief Verify fail-closed unset variables and structured try/catch recovery.
TEST(VshEvaluator, FailClosedAndTryCatch)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_try" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));
    const auto unset { shell.executeString("echo $does_not_exist") };
    EXPECT_FALSE(unset.has_value());
    EXPECT_EQ(unset.error().kind, "unset_var");

    const auto caught { shell.executeString("try { echo $missing } catch err { echo $err.kind }") };
    ASSERT_TRUE(caught.has_value());
    EXPECT_EQ(caught->toText(), "unset_var");
    std::filesystem::remove_all(dir);
}

/// @brief Verify structured builtin pipelines and unified POSIX external pipe bridging.
TEST(VshPipeline, StructuredAndExternalBridge)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_pipe" };
    std::filesystem::create_directories(dir);
    {
        std::ofstream f1(dir / "small.txt");
        f1 << "hi";
        std::ofstream f2(dir / "large.txt");
        f2 << std::string(128U, 'x');
    }
    vsh::Shell shell(makeTempConfig(dir));
    const auto res { shell.executeString("ls " + dir.string() + " | where size > 50 | select name size | take 1") };
    ASSERT_TRUE(res.has_value());
    ASSERT_EQ(res->kind(), vsh::ValueKind::Table);
    ASSERT_EQ(res->asTable()->rows.size(), 1U);
    EXPECT_EQ(res->asTable()->rows[0][0], "large.txt");

    const auto bridged { shell.executeString("echo '{\"k\":42}' | /bin/cat | from json | select k | to json") };
    ASSERT_TRUE(bridged.has_value());
    EXPECT_EQ(bridged->toText(), R"({"k":42})");

    const auto failPipe { shell.executeString("/usr/bin/false | echo after") };
    EXPECT_FALSE(failPipe.has_value());

    std::filesystem::remove_all(dir);
}

/// @brief Verify non-interactive capture and interactive direct-terminal pipeline modes.
TEST(VshPipeline, NonInteractiveExternalNoJobControlHang)
{
    lineedit::HistoryStore hist(16U);
    lineedit::FrecencyStore frec(16U);
    lineedit::EnvAllowlist allow;
    lineedit::EnvGuard guard;
    lineedit::PluginHost plugins;
    lineedit::PosixEnvOps envOps;
    vsh::BuiltinContext ctx { hist, frec, allow, guard, plugins, envOps, nullptr, "", "" };

    const std::vector<vsh::ResolvedStage> echoStage { { "/bin/sh", { "-c", "echo ok" }, {}, {} } };
    const auto captured { vsh::executePipeline(echoStage, vsh::Value {}, ctx, false) };
    ASSERT_TRUE(captured.has_value());
    EXPECT_EQ(captured->kind(), vsh::ValueKind::String);
    EXPECT_EQ(captured->toText(), "ok\n");

    const std::vector<vsh::ResolvedStage> trueStage { { "/usr/bin/true", {}, {}, {} } };
    const auto inherited { vsh::executePipeline(trueStage, vsh::Value {}, ctx, true) };
    ASSERT_TRUE(inherited.has_value());
    EXPECT_TRUE(inherited->isNull());

    const std::vector<vsh::ResolvedStage> falseStage { { "/usr/bin/false", {}, {}, {} } };
    const auto failed { vsh::executePipeline(falseStage, vsh::Value {}, ctx, false) };
    EXPECT_FALSE(failed.has_value());
}

/// @brief Verify missing, directory, and non-executable commands report clear POSIX errors.
TEST(VshPipeline, MissingAndNonExecutableCommandErrors)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_cmd_err" };
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path plainFile { dir / "not_exec.txt" };
    {
        std::ofstream out(plainFile);
        out << "data\n";
    }
    ASSERT_EQ(::chmod(plainFile.c_str(), 0644), 0);

    vsh::Shell shell(makeTempConfig(dir));

    const auto missingBare { shell.executeString("vsh_nonexistent_cmd_xyz") };
    ASSERT_FALSE(missingBare.has_value());
    EXPECT_EQ(missingBare.error().status, 127);
    EXPECT_EQ(missingBare.error().kind, "not_found");
    EXPECT_EQ(missingBare.error().message, "vsh_nonexistent_cmd_xyz: command not found");

    const auto missingPath { shell.executeString("/no/such/vsh/binary") };
    ASSERT_FALSE(missingPath.has_value());
    EXPECT_EQ(missingPath.error().status, 127);
    EXPECT_EQ(missingPath.error().kind, "not_found");
    EXPECT_EQ(missingPath.error().message, "/no/such/vsh/binary: command not found");

    const auto isDir { shell.executeString(dir.string()) };
    ASSERT_FALSE(isDir.has_value());
    EXPECT_EQ(isDir.error().status, 126);
    EXPECT_EQ(isDir.error().kind, "permission");
    EXPECT_TRUE(isDir.error().message.ends_with(": is a directory"));

    const auto noExec { shell.executeString(plainFile.string()) };
    ASSERT_FALSE(noExec.has_value());
    EXPECT_EQ(noExec.error().status, 126);
    EXPECT_EQ(noExec.error().kind, "permission");
    EXPECT_TRUE(noExec.error().message.ends_with(": permission denied"));

    const auto child127 { shell.executeString("/bin/sh -c 'exit 127'") };
    ASSERT_FALSE(child127.has_value());
    EXPECT_EQ(child127.error().status, 127);
    EXPECT_EQ(child127.error().kind, "exit");
    EXPECT_EQ(child127.error().message, "/bin/sh exited with status 127");

    std::filesystem::remove_all(dir);
}

/// @brief Verify user functions, lexical scoping, and config validation.
TEST(VshConfigAndFn, FunctionAndConfigSchema)
{
    const auto badCfg { vsh::parseConfigJson(R"({"unknownKey":true})") };
    EXPECT_FALSE(badCfg.has_value());

    const auto goodCfg { vsh::parseConfigJson(R"({"prompt":"hms> ","historyLimit":100})") };
    ASSERT_TRUE(goodCfg.has_value());
    EXPECT_EQ(goodCfg->prompt, "hms> ");
    EXPECT_EQ(goodCfg->historyLimit, 100U);

    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_fn" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(*goodCfg);
    const auto fnRes { shell.executeString("fn greet(who) { return $who }; greet victory") };
    ASSERT_TRUE(fnRes.has_value());
    EXPECT_EQ(fnRes->toText(), "victory");
    std::filesystem::remove_all(dir);
}

/// @brief Verify cd updates env guard only for allowlisted manifests and rolls back.
TEST(VshEnvGuard, AllowRevokeAndRollback)
{
    const std::filesystem::path origCwd { std::filesystem::current_path() };
    const std::filesystem::path base { std::filesystem::temp_directory_path() / "vsh_test_envdir" };
    const std::filesystem::path sub { base / "proj" };
    std::filesystem::create_directories(sub);
    {
        std::ofstream mf(sub / ".vsh-env.json");
        mf << R"({"set":{"VSH_PROJECT_FLAG":"enabled"}})";
    }
    unsetenv("VSH_PROJECT_FLAG");
    vsh::Shell shell(makeTempConfig(base));

    const auto blocked { shell.executeString("cd " + sub.string()) };
    EXPECT_FALSE(blocked.has_value());
    EXPECT_EQ(std::getenv("VSH_PROJECT_FLAG"), nullptr);

    const auto allowed { shell.executeString("env allow " + (sub / ".vsh-env.json").string()) };
    ASSERT_TRUE(allowed.has_value());
    ASSERT_NE(std::getenv("VSH_PROJECT_FLAG"), nullptr);
    EXPECT_STREQ(std::getenv("VSH_PROJECT_FLAG"), "enabled");

    const auto left { shell.executeString("cd " + base.string()) };
    ASSERT_TRUE(left.has_value());
    EXPECT_EQ(std::getenv("VSH_PROJECT_FLAG"), nullptr);

    std::filesystem::current_path(origCwd);
    std::filesystem::remove_all(base);
}

/// @brief Verify help builtin returns the command list string and missing state files load quietly.
TEST(VshBuiltins, HelpAndQuietInit)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_help" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));
    shell.initialise();
    const auto helpRes { shell.executeString("help") };
    ASSERT_TRUE(helpRes.has_value());
    EXPECT_EQ(helpRes->kind(), vsh::ValueKind::String);
    EXPECT_NE(helpRes->toText().find("Builtins:"), std::string::npos);
    std::filesystem::remove_all(dir);
}

/// @brief Verify recursion limits, flat wide JSON, large pipe pumping, and lexer guards.
TEST(VshRegressions, RecursionWideJsonLargePipeAndLexer)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_reg1" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));

    const auto rec { shell.executeString("fn boom() { boom }; boom") };
    EXPECT_FALSE(rec.has_value());
    EXPECT_EQ(rec.error().kind, "limit");

    vsh::Value::List wideList;
    vsh::Value::Record wideRec;
    for (std::int64_t i { 0 }; i < 120; ++i) {
        wideList.emplace_back(i);
        wideRec.emplace_back("k" + std::to_string(i), vsh::Value(i));
    }
    const auto listJson { vsh::valueToJson(vsh::Value(std::move(wideList))) };
    ASSERT_TRUE(listJson.has_value());
    const auto listBack { vsh::valueFromJson(*listJson) };
    ASSERT_TRUE(listBack.has_value());
    EXPECT_EQ(listBack->asList()->size(), 120U);

    const auto recJson { vsh::valueToJson(vsh::Value(std::move(wideRec))) };
    ASSERT_TRUE(recJson.has_value());
    const auto recBack { vsh::valueFromJson(*recJson) };
    ASSERT_TRUE(recBack.has_value());
    EXPECT_EQ(recBack->asRecord()->size(), 120U);

    const std::string big(131072U, 'A');
    const auto pumped { shell.executeString("echo '" + big + "' | /bin/cat") };
    ASSERT_TRUE(pumped.has_value());
    EXPECT_GE(pumped->toText().size(), big.size());

    EXPECT_FALSE(vsh::tokenize("sleep 1 &").has_value());
    const auto bang { vsh::tokenize("echo !") };
    ASSERT_TRUE(bang.has_value());
    ASSERT_GE(bang->size(), 2U);
    EXPECT_EQ((*bang)[1].text, "!");
    std::filesystem::remove_all(dir);
}

/// @brief Verify `<`/`>` comparisons, right-hand pipeline chaining, and user functions in pipes.
TEST(VshRegressions, ComparisonsRhsPipelineAndFnInPipe)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_test_reg2" };
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));

    const auto cmpLt { shell.executeString("if 1 < 2 { echo less } else { echo nope }") };
    ASSERT_TRUE(cmpLt.has_value());
    EXPECT_EQ(cmpLt->toText(), "less");

    const auto cmpGt { shell.executeString("let gt = 5 > 3; echo $gt") };
    ASSERT_TRUE(cmpGt.has_value());
    EXPECT_EQ(cmpGt->toText(), "true");

    const auto chained { shell.executeString("/usr/bin/true && echo hi | count") };
    ASSERT_TRUE(chained.has_value());
    EXPECT_EQ(chained->toText(), "1");

    const auto pipedFn { shell.executeString("fn wrap() { return $in }; echo world | wrap") };
    ASSERT_TRUE(pipedFn.has_value());
    EXPECT_EQ(pipedFn->toText(), "world");

    std::filesystem::remove_all(dir);
}

/// @brief Verify env allow/revoke scoping, exit validation, directories, redirections, and config.
TEST(VshRegressions, EnvScopeExitDirsRedirAndConfig)
{
    const std::filesystem::path origCwd { std::filesystem::current_path() };
    const std::filesystem::path base { std::filesystem::temp_directory_path() / "vsh_test_reg3" };
    const std::filesystem::path d1 { base / "d1" };
    const std::filesystem::path d2 { base / "d2" };
    std::filesystem::create_directories(d1);
    std::filesystem::create_directories(d2);
    {
        std::ofstream m1(d1 / ".vsh-env.json");
        m1 << R"({"set":{"VSH_REG_D1":"one"}})";
        std::ofstream m2(d2 / ".vsh-env.json");
        m2 << R"({"set":{"VSH_REG_D2":"two"}})";
        std::ofstream inFile(base / "in.txt");
        inFile << R"({"x":7})";
    }
    unsetenv("VSH_REG_D1");
    unsetenv("VSH_REG_D2");

    vsh::Shell shell(makeTempConfig(base));
    std::filesystem::current_path(d1);
    ASSERT_TRUE(shell.executeString("env allow " + (d1 / ".vsh-env.json").string()).has_value());
    EXPECT_STREQ(std::getenv("VSH_REG_D1"), "one");

    ASSERT_TRUE(shell.executeString("env allow " + (d2 / ".vsh-env.json").string()).has_value());
    EXPECT_EQ(std::getenv("VSH_REG_D2"), nullptr);

    ASSERT_TRUE(shell.executeString("env revoke " + (d2 / ".vsh-env.json").string()).has_value());
    EXPECT_STREQ(std::getenv("VSH_REG_D1"), "one");

    ASSERT_TRUE(shell.executeString("env revoke " + (d1 / ".vsh-env.json").string()).has_value());
    EXPECT_EQ(std::getenv("VSH_REG_D1"), nullptr);

    EXPECT_FALSE(shell.executeString("exit bogus").has_value());
    EXPECT_FALSE(vsh::commandExists(d1.string()));
    EXPECT_FALSE(vsh::loadConfigFile((base / "missing.json").string()).has_value());

    const auto inRedir { shell.executeString("from json < " + (base / "in.txt").string() + " | select x | to json") };
    ASSERT_TRUE(inRedir.has_value());
    EXPECT_EQ(inRedir->toText(), R"({"x":7})");

    EXPECT_FALSE(shell.executeString("echo hi > " + (base / "no_such_dir" / "out.txt").string()).has_value());

    std::filesystem::current_path(origCwd);
    std::filesystem::remove_all(base);
}

/// @brief Verify mixed-type table sorting keeps a strict weak ordering and clips wide rows.
TEST(VshRegressions, MixedTypeSortAndWidthClamp)
{
    lineedit::HistoryStore hist(16U);
    lineedit::FrecencyStore frec(16U);
    lineedit::EnvAllowlist allow;
    lineedit::EnvGuard guard;
    lineedit::PluginHost plugins;
    lineedit::PosixEnvOps envOps;
    vsh::BuiltinContext ctx { hist, frec, allow, guard, plugins, envOps, nullptr, "", "" };

    vsh::TableData mixed;
    mixed.columns = { "val" };
    mixed.rows    = { { "15a" }, { "10" }, { "2" }, { "2b" }, { "1" }, { "10" } };
    const std::vector<vsh::ResolvedStage> ascPipe { { "sort", { "val" }, {}, {} } };
    const auto ascRes { vsh::executePipeline(ascPipe, vsh::Value(mixed), ctx, false) };
    ASSERT_TRUE(ascRes.has_value());
    const vsh::TableData* ascTbl { ascRes->asTable() };
    ASSERT_EQ(ascTbl->rows.size(), 6U);
    EXPECT_EQ(ascTbl->rows[0][0], "1");
    EXPECT_EQ(ascTbl->rows[1][0], "2");
    EXPECT_EQ(ascTbl->rows[2][0], "10");
    EXPECT_EQ(ascTbl->rows[3][0], "10");
    EXPECT_EQ(ascTbl->rows[4][0], "15a");
    EXPECT_EQ(ascTbl->rows[5][0], "2b");

    const std::vector<vsh::ResolvedStage> descPipe { { "sort", { "--desc", "val" }, {}, {} } };
    const auto descRes { vsh::executePipeline(descPipe, vsh::Value(mixed), ctx, false) };
    ASSERT_TRUE(descRes.has_value());
    const vsh::TableData* descTbl { descRes->asTable() };
    ASSERT_EQ(descTbl->rows.size(), 6U);
    EXPECT_EQ(descTbl->rows[0][0], "2b");
    EXPECT_EQ(descTbl->rows[1][0], "15a");
    EXPECT_EQ(descTbl->rows[2][0], "10");
    EXPECT_EQ(descTbl->rows[3][0], "10");
    EXPECT_EQ(descTbl->rows[4][0], "2");
    EXPECT_EQ(descTbl->rows[5][0], "1");

    vsh::TableData wide;
    wide.columns = { "col" };
    wide.rows.push_back({ std::string(500U, 'x') });
    const std::string clipped { vsh::formatValueForTty(vsh::Value(wide), 20U, false) };
    EXPECT_EQ(clipped.find('\n'), 20U);
}

/// @brief Verify deep AndOr and FieldAccess chains execute iteratively without stack overflow.
TEST(VshSecurity, EvaluatorHandlesDeepAndOrAndFieldChainsIteratively)
{
    vsh::Evaluator eval([](const std::vector<vsh::ResolvedStage>&, const vsh::Value&) {
        return std::expected<vsh::Value, vsh::ShellError>(vsh::Value(std::string("ok")));
    });
    std::string andChain { "noop" };
    for (int i { 0 }; i < 2000; ++i) {
        andChain.append(" && noop");
    }
    const auto parsedAnd { vsh::parse(andChain) };
    ASSERT_TRUE(parsedAnd.has_value());
    const auto andRes { eval.evalProgram(*parsedAnd) };
    ASSERT_TRUE(andRes.has_value());
    EXPECT_EQ(andRes->toText(), "ok");

    std::string fieldChain { "let r = 1; echo $r" };
    for (int i { 0 }; i < 2000; ++i) {
        fieldChain.append(".f");
    }
    const auto parsedField { vsh::parse(fieldChain) };
    ASSERT_TRUE(parsedField.has_value());
    const auto fieldRes { eval.evalProgram(*parsedField) };
    EXPECT_FALSE(fieldRes.has_value());
    EXPECT_EQ(fieldRes.error().kind, "unset_var");
}

/// @brief Verify nested while loops hit the cumulative evaluation budget and functions share AST storage.
TEST(VshSecurity, EvaluatorCapsNestedWhileLoopsAndSharesFnAst)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_sec_loop" };
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));

    const auto loopRes { shell.executeString("while true { while true { let x = 1 } }") };
    EXPECT_FALSE(loopRes.has_value());
    EXPECT_EQ(loopRes.error().kind, "limit");

    const auto fnRes { shell.executeString("fn f1() { return 1 }; fn f2() { return 2 }; f1; f2") };
    ASSERT_TRUE(fnRes.has_value());
    EXPECT_EQ(fnRes->toText(), "2");
    std::filesystem::remove_all(dir);
}

/// @brief Verify terminal formatting strips control sequences while pipe formatting preserves raw bytes.
TEST(VshSecurity, TtyOutputSanitisesEscapeSequencesWhilePipePreservesRaw)
{
    vsh::TableData tbl;
    tbl.columns = { "name" };
    tbl.rows.push_back({ "\x1b]52;c;AAAA\x07evil\rname" });
    const std::string ttyOut { vsh::formatValueForTty(vsh::Value(tbl), 80U, true) };
    EXPECT_EQ(ttyOut.find("\x1b]52;"), std::string::npos);
    EXPECT_EQ(ttyOut.find('\r'), std::string::npos);

    const std::string pipeOut { vsh::formatValueForTty(vsh::Value(tbl), 80U, false) };
    EXPECT_NE(pipeOut.find("\x1b]52;"), std::string::npos);
}

/// @brief Verify defaultConfig leaves persistence paths empty when `HOME` is unset.
TEST(VshSecurity, DefaultConfigWithoutHomeLeavesStatePathsEmpty)
{
    const char* prev { std::getenv("HOME") };
    const std::string savedHome { (prev != nullptr) ? prev : "" };
    const bool hadHome { prev != nullptr };
    unsetenv("HOME");
    const vsh::ShellConfig cfg { vsh::defaultConfig() };
    if (hadHome) {
        setenv("HOME", savedHome.c_str(), 1);
    }
    EXPECT_TRUE(cfg.historyFile.empty());
    EXPECT_TRUE(cfg.frecencyFile.empty());
    EXPECT_TRUE(cfg.allowlistFile.empty());
    EXPECT_TRUE(cfg.rcFile.empty());
    EXPECT_TRUE(cfg.completionDirs.empty());
}

/// @brief Verify config schema rejects oversize historyLimit values.
TEST(VshSecurity, ConfigRejectsOversizeHistoryLimit)
{
    EXPECT_FALSE(vsh::parseConfigJson(R"({"historyLimit":100001})").has_value());
    EXPECT_TRUE(vsh::parseConfigJson(R"({"historyLimit":1000})").has_value());
}

/// @brief Verify unsupported builtin stderr redirections fail closed.
TEST(VshSecurity, BuiltinStderrRedirFailsClosed)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_sec_redir" };
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    vsh::Shell shell(makeTempConfig(dir));
    const std::string errPath { (dir / "err.txt").string() };
    const auto res { shell.executeString("echo hi 2> " + errPath) };
    EXPECT_FALSE(res.has_value());
    EXPECT_EQ(res.error().status, 2);
    const auto mergeRes { shell.executeString("echo hi 2>&1") };
    EXPECT_FALSE(mergeRes.has_value());
    EXPECT_EQ(mergeRes.error().status, 2);
    std::filesystem::remove_all(dir);
}

/// @brief Verify world-writable ~/.vshrc files are skipped during shell initialisation.
TEST(VshSecurity, ShellSkipsWorldWritableRcFile)
{
    const std::filesystem::path dir { std::filesystem::temp_directory_path() / "vsh_sec_rc" };
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path rcPath { dir / ".vshrc" };
    const std::filesystem::path markerPath { dir / "pwned.txt" };
    {
        std::ofstream rc(rcPath);
        rc << "echo pwned > " << markerPath.string() << '\n';
    }
    ASSERT_EQ(::chmod(rcPath.c_str(), 0666), 0);
    vsh::ShellConfig cfg { makeTempConfig(dir) };
    cfg.rcFile = rcPath.string();
    vsh::Shell shell(cfg);
    shell.initialise();
    EXPECT_FALSE(std::filesystem::exists(markerPath));
    std::filesystem::remove_all(dir);
}

TEST(VshSecurityTest, FunctionBreakDoesNotLeakToCallerLoop)
{
    vsh::Shell shell(vsh::defaultConfig());
    const auto res = shell.executeString("fn inner() { break }; for x in [1, 2, 3] { inner; echo $x }");
    ASSERT_TRUE(res.has_value()) << res.error().message;
    EXPECT_EQ(res->toText(), "3");
}

} // namespace
