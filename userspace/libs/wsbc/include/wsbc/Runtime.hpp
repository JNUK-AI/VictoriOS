#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <wsbc/Value.hpp>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Host value alias sharing immutable layout with virtual machine values.
/// @satisfies VICTORIOS-WSBC-134
using HostValue = VmValue;

/// Describe one synchronous host capability object and its callback handler.
/// @satisfies VICTORIOS-WSBC-134
struct HostCap final {
    /// Capability identifier, plain flag, and ordered operation descriptors.
    /// @satisfies VICTORIOS-WSBC-134
    std::tuple<std::string, bool, std::vector<std::tuple<std::string, bool, bool>>> meta;
    /// Synchronous callback receiving operation name and cloned arguments.
    /// @satisfies VICTORIOS-WSBC-134
    std::function<HostValue(const std::string&, const std::vector<HostValue>&)> cb;
};

/// @brief Build one host integer value for in-process virtual machine calls.
/// @satisfies VICTORIOS-WSBC-134
/// @param value Value.
/// @return Tagged signed integer.
inline HostValue makeHostInt(std::int32_t value)
{
    return HostValue { VmStorage { 0, static_cast<std::int64_t>(value), 0.0, {}, {}, {} } };
}
/// Result record returned by one virtual machine invocation.
/// @satisfies VICTORIOS-WSBC-135
struct VmOutcome final {
    /// Status flag, category string, value, and consumed budget units.
    /// @satisfies VICTORIOS-WSBC-135
    std::tuple<bool, std::string, HostValue, std::int64_t> result;
    /// Ordered capability transcript entries recorded during execution.
    /// @satisfies VICTORIOS-WSBC-135
    std::vector<std::tuple<std::string, std::string, std::vector<HostValue>, std::string, HostValue>> transcript;
};

/// @brief Refer to a capability in the invocation grant table.
/// @satisfies VICTORIOS-WSBC-134
/// @param id Operation identifier.
/// @return Capability token without authority of its own.
inline HostValue capability(const std::string& id)
{
    return HostValue { VmStorage { 10, 0, 0.0, std::u16string(id.begin(), id.end()), {}, {} } };
}
/// Own a verified module and its synchronous execution state.
/// @satisfies VICTORIOS-WSBC-136
class Runtime final {
public:
    /// @brief Verify the complete module or throw std::runtime_error.
    /// @satisfies VICTORIOS-WSBC-136
    /// @param bytes Encoded bytes.
    explicit Runtime(const std::string& bytes);
    /// Release the module after the instance.
    /// @satisfies VICTORIOS-WSBC-136
    ~Runtime();
    /// Keep each module bound to one instance.
    Runtime(const Runtime&) = delete;
    /// Prevent copying execution state.
    Runtime& operator=(const Runtime&) = delete;
    /// Keep callback addresses stable.
    Runtime(Runtime&&) = delete;
    /// Prevent replacement during dispatch.
    Runtime& operator=(Runtime&&) = delete;
    /// @brief Invoke one export with the specified grants.
    /// @satisfies VICTORIOS-WSBC-135
    /// @param name Name.
    /// @param args Positional arguments.
    /// @param grants Explicit capability bindings.
    /// @return Result, charged units and ordered transcript.
    VmOutcome invoke(
        const std::string& name, std::span<const HostValue> args, const std::map<std::string, HostCap>& grants = {});

private:
    /// Private module and instance.
    /// @satisfies VICTORIOS-WSBC-136
    struct Impl;
    /// Keep module addresses stable.
    /// @satisfies VICTORIOS-WSBC-136
    std::unique_ptr<Impl> impl_;
};
/// @brief Run a bytecode batch and return zero on success.
/// @satisfies VICTORIOS-WSBC-131
/// @param input Input.
/// @param output Output.
/// @param diagnostic Diagnostic.
/// @return Zero on success or one for a rejected request.
int runBatch(const std::string& input, std::string& output, std::string& diagnostic);

} // namespace wsbc
