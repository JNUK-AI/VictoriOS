#if defined(__cpp_exceptions)
#include "Batch.hpp"

/// Warspite bytecode verification and execution.
namespace wsbc {
/// @brief Return only modules that pass both admission checks.
/// @satisfies VICTORIOS-WSBC-136
/// @param bytes Encoded bytes.
/// @return Only modules that pass both admission checks.
static BcModule admit(const std::string& bytes)
{
    BcModule module;
    std::string error;
    if (!decodeBytecodeModule(bytes, module, error) || !verifyBytecodeModule(module, error)) {
        throw std::runtime_error(error);
    }
    return module;
}

/// Store the verified module for the lifetime of its instance.
/// @satisfies VICTORIOS-WSBC-136
struct Runtime::Impl final {
    /// Immutable verified module.
    /// @satisfies VICTORIOS-WSBC-136
    const BcModule module;
    /// Synchronous execution state.
    /// @satisfies VICTORIOS-WSBC-128
    VmInstance instance;
    /// @brief Initialise the machine after verification.
    /// @satisfies VICTORIOS-WSBC-136
    /// @param bytes Encoded bytes.
    explicit Impl(const std::string& bytes)
        : module(admit(bytes))
        , instance(module)
    {
    }
};

Runtime::Runtime(const std::string& bytes)
    : impl_(std::make_unique<Impl>(bytes))
{
}
Runtime::~Runtime() = default;
/// @brief Copy the supplied grants into canonical key order before dispatch.
VmOutcome Runtime::invoke(
    const std::string& name, std::span<const HostValue> args, const std::map<std::string, HostCap>& grants)
{
    return impl_->instance.invoke(name, args, StringMap<HostCap>(grants.begin(), grants.end()));
}
/// @brief Clear the transport buffers and execute a verified envelope.
int runBatch(const std::string& input, std::string& output, std::string& diagnostic)
{
    output.clear();
    diagnostic.clear();
    try {
        const int status = runVmStdio(input, false, true, output, diagnostic);
        if (status != 0) {
            output.clear();
        }
        return status;
    } catch (const std::exception& error) {
        output.clear();
        diagnostic = error.what();
        return 1;
    }
}
}
#else
#include "wsbc/Runtime.hpp"

/// Warspite bytecode verification and execution (fail-closed stub without C++ exceptions).
namespace wsbc {

/// Empty runtime state when compiled without C++ exception support.
/// @satisfies VICTORIOS-WSBC-136
struct Runtime::Impl final {};

Runtime::Runtime(const std::string& bytes)
    : impl_(nullptr)
{
    (void)bytes;
}

Runtime::~Runtime() = default;

/// @brief Reject module invocation cleanly when exceptions are disabled.
VmOutcome Runtime::invoke(
    const std::string& name, std::span<const HostValue> args, const std::map<std::string, HostCap>& grants)
{
    (void)name;
    (void)args;
    (void)grants;
    VmOutcome out {};
    out.result = { false, "exceptions_disabled", HostValue {}, 0 };
    return out;
}

/// @brief Reject batch execution cleanly when exceptions are disabled.
int runBatch(const std::string& input, std::string& output, std::string& diagnostic)
{
    (void)input;
    output.clear();
    diagnostic = "wsbc requires C++ exception support";
    return 1;
}

} // namespace wsbc
#endif
