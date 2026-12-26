#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Zero-Standard Template Library (STL) freestanding C++23 core types and concepts.
namespace victorios::types {

#if defined(_MSC_VER)
/// @brief Empty-member layout optimisation attribute for Windows PE/COFF targets.
#define VICTORIOS_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
/// @brief Empty-member layout optimisation attribute for ELF targets.
#define VICTORIOS_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

/// @brief Trait that removes lvalue or rvalue reference qualifiers from type `T`.
/// @tparam T Candidate type with or without reference qualifiers.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> struct RemoveReference {
    /// @brief Underlying non-reference type.
    using Type = T;
};

/// @brief Specialisation that strips lvalue reference qualification from `T&`.
/// @tparam T Underlying referenced type.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> struct RemoveReference<T&> {
    /// @brief Underlying non-reference type.
    using Type = T;
};

/// @brief Specialisation that strips rvalue reference qualification from `T&&`.
/// @tparam T Underlying referenced type.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> struct RemoveReference<T&&> {
    /// @brief Underlying non-reference type.
    using Type = T;
};

/// @brief Alias yielding the non-reference type of `T`.
/// @tparam T Candidate type.
template <typename T> using RemoveReferenceT = typename RemoveReference<T>::Type;

/// @brief Cast `value` unconditionally to an rvalue reference for move transfer.
/// @tparam T Deduced value type.
/// @param value Source object to move from.
/// @return Rvalue reference bound to `value`.
/// @satisfies VICTORIOS-SEC-MEM-003-03
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - forwarding reference parameter required by move
template <typename T> constexpr RemoveReferenceT<T>&& move(T&& value) noexcept
{
    return static_cast<RemoveReferenceT<T>&&>(value);
}

/// @brief Forward an lvalue reference while preserving its original value category.
/// @tparam T Explicit template argument encoding the original value category.
/// @param value Lvalue reference to forward.
/// @return Reference cast to `T&&`.
/// @satisfies VICTORIOS-SEC-MEM-003-03
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - forwarding reference parameter required by forward
template <typename T> constexpr T&& forward(RemoveReferenceT<T>& value) noexcept
{
    return static_cast<T&&>(value);
}

/// @brief Forward an rvalue reference while preserving its rvalue category.
/// @tparam T Explicit template argument encoding the original value category.
/// @param value Rvalue reference to forward.
/// @return Reference cast to `T&&`.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> constexpr T&& forward(RemoveReferenceT<T>&& value) noexcept
{
    return static_cast<T&&>(value);
}

/// @brief Replace `target` with `newValue` and return the previous value of `target`.
/// @tparam T Stored target type.
/// @tparam U Replacement value type.
/// @param target Object whose value gets updated.
/// @param newValue Replacement value moved or copied into `target`.
/// @return Previous value held by `target`.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T, typename U = T> constexpr T exchange(T& target, U&& newValue) noexcept
{
    T previous = victorios::types::move(target);
    target     = victorios::types::forward<U>(newValue);
    return previous;
}

/// @brief Primary trait detecting raw object pointers and exposing their pointee type.
/// @tparam T Candidate type inspected by PointerType.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> struct PointerElement {
    /// @brief False value for non-pointer types.
    static constexpr bool isPointer = false;
    /// @brief Fallback identity type alias.
    using Type = T;
};

/// @brief Partial specialisation matching raw pointer types `T*`.
/// @tparam T Pointee type referenced by the pointer.
/// @satisfies VICTORIOS-SEC-MEM-003-03
template <typename T> struct PointerElement<T*> {
    /// @brief True value confirming `T*` is a raw pointer type.
    static constexpr bool isPointer = true;
    /// @brief Pointee type underlying `T*`.
    using Type = T;
};

/// @brief Concept satisfied when `T` is a raw pointer type `U*`.
/// @tparam T Candidate pointer type.
template <typename T>
concept PointerType = PointerElement<T>::isPointer;

/// @brief Empty tag type disambiguating freestanding placement `new` calls.
/// @satisfies VICTORIOS-SEC-MEM-003-03
struct PlacementTag {};

/// @brief Move-only exclusive owner for a heap or firmware object pointer.
/// @tparam T Managed object type or `void`.
/// @tparam Deleter Callable invoked with `T*` when releasing ownership.
/// @satisfies VICTORIOS-SEC-MEM-003-04
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename T, typename Deleter> class UniquePtr {
public:
    /// @brief Construct an empty UniquePtr holding `nullptr`.
    constexpr UniquePtr() noexcept = default;

    /// @brief Construct a UniquePtr taking ownership of `ptr` with a default-constructed deleter.
    /// @param ptr Raw pointer to manage, or `nullptr`.
    explicit constexpr UniquePtr(T* ptr) noexcept
        : m_ptr(ptr)
    {
    }

    /// @brief Construct a UniquePtr taking ownership of `ptr` with an explicit deleter.
    /// @param ptr Raw pointer to manage, or `nullptr`.
    /// @param deleter Custom deleter instance copied or moved into this owner.
    constexpr UniquePtr(T* ptr, Deleter deleter) noexcept
        : m_ptr(ptr)
        , m_deleter(victorios::types::move(deleter))
    {
    }

    /// @brief Delete copy construction to enforce single ownership at compile time.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    UniquePtr(const UniquePtr&) = delete;

    /// @brief Delete copy assignment to enforce single ownership at compile time.
    UniquePtr& operator=(const UniquePtr&) = delete;

    /// @brief Move-construct a UniquePtr by transferring ownership from `other`.
    /// @param other Source UniquePtr left holding `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    constexpr UniquePtr(UniquePtr&& other) noexcept
        : m_ptr(other.release())
        , m_deleter(victorios::types::move(other.m_deleter))
    {
    }

    /// @brief Move-assign a UniquePtr after releasing any currently managed object.
    /// @param other Source UniquePtr left holding `nullptr`.
    /// @return Reference to `*this`.
    constexpr UniquePtr& operator=(UniquePtr&& other) noexcept
    {
        if (this != &other) {
            reset();
            m_deleter = victorios::types::move(other.m_deleter);
            m_ptr     = other.release();
        }
        return *this;
    }

    /// @brief Destroy the managed object through `m_deleter` when non-null.
    constexpr ~UniquePtr() noexcept
    {
        reset();
    }

    /// @brief Return the underlying raw pointer without releasing ownership.
    /// @return Managed raw pointer, or `nullptr` when empty.
    constexpr T* get() const noexcept
    {
        return m_ptr;
    }

    /// @brief Return true when this UniquePtr manages a non-null pointer.
    /// @return True if `m_ptr != nullptr`, or false otherwise.
    explicit constexpr operator bool() const noexcept
    {
        return m_ptr != nullptr;
    }

    /// @brief Access the stored deleter mutably.
    /// @return Mutable reference to `m_deleter`.
    constexpr Deleter& deleter() noexcept
    {
        return m_deleter;
    }

    /// @brief Access the stored deleter in read-only context.
    /// @return Const reference to `m_deleter`.
    constexpr const Deleter& deleter() const noexcept
    {
        return m_deleter;
    }

    /// @brief Relinquish ownership and return the raw pointer to the caller.
    /// @return Previously managed raw pointer.
    [[nodiscard]] constexpr T* release() noexcept
    {
        T* current = m_ptr;
        m_ptr      = nullptr;
        return current;
    }

    /// @brief Replace the managed pointer with `nextPtr` and destroy any previous object.
    /// @param nextPtr New pointer to own, or `nullptr` to clear.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - transfers mutable ptr ownership
    constexpr void reset(T* nextPtr = nullptr) noexcept
    {
        T* current = m_ptr;
        m_ptr      = nextPtr;
        if (current != nullptr)
            m_deleter(current);
    }

    /// @brief Dereference the managed object when `T` is not `void`.
    /// @tparam U Defaulted pointee type excluding `void`.
    /// @return Reference to `*m_ptr`.
    template <typename U = T>
        requires(!IsSame<U, void>::value)
    constexpr U& operator*() const noexcept
    {
        return *m_ptr;
    }

    /// @brief Access members of the managed object when `T` is not `void`.
    /// @tparam U Defaulted pointee type excluding `void`.
    /// @return Managed pointer `m_ptr`.
    template <typename U = T>
        requires(!IsSame<U, void>::value)
    constexpr U* operator->() const noexcept
    {
        return m_ptr;
    }

private:
    /// @brief Owned raw pointer, or `nullptr` when empty.
    T* m_ptr { nullptr };
    /// @brief Policy deleter invoked when resetting or destroying a non-null pointer.
    VICTORIOS_NO_UNIQUE_ADDRESS Deleter m_deleter {};
};

/// @brief Move-only exclusive owner for non-pointer resources such as physical frames.
/// @tparam Handle Resource handle type such as `uint64_t`.
/// @tparam Deleter Callable invoked with `Handle` when releasing ownership.
/// @tparam InvalidValue Sentinel handle value representing an empty state.
/// @satisfies VICTORIOS-SEC-MEM-003-04
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Handle, typename Deleter, Handle InvalidValue = Handle {}> class OwnedResource {
public:
    /// @brief Construct an empty OwnedResource holding `InvalidValue`.
    constexpr OwnedResource() noexcept = default;

    /// @brief Construct an OwnedResource taking ownership of `handle` with a default deleter.
    /// @param handle Resource handle to manage, or `InvalidValue`.
    explicit constexpr OwnedResource(Handle handle) noexcept
        : m_handle(handle)
    {
    }

    /// @brief Construct an OwnedResource taking ownership of `handle` and `deleter`.
    /// @param handle Resource handle to manage, or `InvalidValue`.
    /// @param deleter Custom deleter invoked on release.
    constexpr OwnedResource(Handle handle, Deleter deleter) noexcept
        : m_handle(handle)
        , m_deleter(victorios::types::move(deleter))
    {
    }

    /// @brief Delete copy construction to enforce single handle ownership.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    OwnedResource(const OwnedResource&) = delete;

    /// @brief Delete copy assignment to enforce single handle ownership.
    OwnedResource& operator=(const OwnedResource&) = delete;

    /// @brief Move-construct an OwnedResource by transferring the handle from `other`.
    /// @param other Source OwnedResource left holding `InvalidValue`.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    constexpr OwnedResource(OwnedResource&& other) noexcept
        : m_handle(other.release())
        , m_deleter(victorios::types::move(other.m_deleter))
    {
    }

    /// @brief Move-assign an OwnedResource after releasing any currently held handle.
    /// @param other Source OwnedResource left holding `InvalidValue`.
    /// @return Reference to `*this`.
    constexpr OwnedResource& operator=(OwnedResource&& other) noexcept
    {
        if (this != &other) {
            reset();
            m_deleter = victorios::types::move(other.m_deleter);
            m_handle  = other.release();
        }
        return *this;
    }

    /// @brief Release the owned handle through `m_deleter` when valid.
    constexpr ~OwnedResource() noexcept
    {
        reset();
    }

    /// @brief Return the underlying handle without releasing ownership.
    /// @return Managed handle, or `InvalidValue` when empty.
    constexpr Handle get() const noexcept
    {
        return m_handle;
    }

    /// @brief Return true when this OwnedResource holds a valid handle.
    /// @return True when `m_handle != InvalidValue`, or false otherwise.
    explicit constexpr operator bool() const noexcept
    {
        return m_handle != InvalidValue;
    }

    /// @brief Access the stored deleter mutably.
    /// @return Mutable reference to `m_deleter`.
    constexpr Deleter& deleter() noexcept
    {
        return m_deleter;
    }

    /// @brief Access the stored deleter in read-only context.
    /// @return Const reference to `m_deleter`.
    constexpr const Deleter& deleter() const noexcept
    {
        return m_deleter;
    }

    /// @brief Relinquish ownership and return the handle to the caller.
    /// @return Previously managed handle.
    [[nodiscard]] constexpr Handle release() noexcept
    {
        Handle current = m_handle;
        m_handle       = InvalidValue;
        return current;
    }

    /// @brief Replace the managed handle with `nextHandle` and free any previous handle.
    /// @param nextHandle New handle to own, or `InvalidValue` to clear.
    constexpr void reset(Handle nextHandle = InvalidValue) noexcept
    {
        Handle current = m_handle;
        m_handle       = nextHandle;
        if (current != InvalidValue)
            m_deleter(current);
    }

private:
    /// @brief Owned resource handle, or `InvalidValue` when empty.
    Handle m_handle { InvalidValue };
    /// @brief Policy deleter invoked when resetting or destroying a valid handle.
    VICTORIOS_NO_UNIQUE_ADDRESS Deleter m_deleter {};
};

/// @brief Non-owning pointer wrapper forbidding default and `nullptr` construction at compile time.
/// @tparam Ptr Raw pointer type satisfying `PointerType`.
/// @satisfies VICTORIOS-SEC-MEM-003-04
template <PointerType Ptr> class NotNull {
public:
    /// @brief Pointee type underlying `Ptr`.
    using ElementType = typename PointerElement<Ptr>::Type;

    /// @brief Delete default construction so uninitialized instances cannot exist.
    NotNull() = delete;

    /// @brief Delete construction from `nullptr` literal.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - deleted nullptr ctor blocks null
    NotNull(decltype(nullptr)) = delete;

    /// @brief Delete assignment from `nullptr` literal.
    NotNull& operator=(decltype(nullptr)) = delete;

    /// @brief Construct a guaranteed non-null wrapper from an object reference.
    /// @tparam U Defaulted non-void pointee type.
    /// @param ref Valid object reference whose address stays non-null.
    template <typename U = ElementType>
        requires(!IsSame<U, void>::value && !IsSame<U, const void>::value)
    explicit constexpr NotNull(U& ref) noexcept
        : m_ptr(&ref)
    {
    }

    /// @brief Wrap a raw pointer explicitly asserted by the caller to be non-null.
    /// @param raw Pre-validated non-null raw pointer.
    /// @return NotNull instance wrapping `raw`.
    static constexpr NotNull assumeNonNull(Ptr raw) noexcept
    {
        return NotNull(raw);
    }

    /// @brief Default copy constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    constexpr NotNull(const NotNull&) noexcept = default;

    /// @brief Default move constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    constexpr NotNull(NotNull&&) noexcept = default;

    /// @brief Default copy assignment operator.
    /// @return Reference to `*this`.
    constexpr NotNull& operator=(const NotNull&) noexcept = default;

    /// @brief Default move assignment operator.
    /// @return Reference to `*this`.
    constexpr NotNull& operator=(NotNull&&) noexcept = default;

    /// @brief Return the wrapped non-null pointer.
    /// @return Stored pointer `m_ptr`.
    constexpr Ptr get() const noexcept
    {
        return m_ptr;
    }

    /// @brief Dereference the wrapped object when `ElementType` is not `void`.
    /// @tparam U Defaulted non-void pointee type.
    /// @return Reference to `*m_ptr`.
    template <typename U = ElementType>
        requires(!IsSame<U, void>::value && !IsSame<U, const void>::value)
    constexpr U& operator*() const noexcept
    {
        return *m_ptr;
    }

    /// @brief Access members of the referenced object when `ElementType` is not `void`.
    /// @tparam U Defaulted non-void pointee type.
    /// @return Stored pointer `m_ptr`.
    template <typename U = ElementType>
        requires(!IsSame<U, void>::value && !IsSame<U, const void>::value)
    constexpr Ptr operator->() const noexcept
    {
        return m_ptr;
    }

private:
    /// @brief Private unchecked constructor used by `assumeNonNull`.
    /// @param raw Validated non-null raw pointer.
    explicit constexpr NotNull(Ptr raw) noexcept
        : m_ptr(raw)
    {
    }

    /// @brief Wrapped non-null raw pointer.
    Ptr m_ptr;
};

/// @brief Scope-bound cleanup guard invoking a callable on scope exit unless dismissed.
/// @tparam Fn Callable type taking zero arguments.
/// @satisfies VICTORIOS-SEC-MEM-003-04
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Fn> class ScopeExit {
public:
    /// @brief Construct an active ScopeExit guard wrapping `fn`.
    /// @param fn Cleanup callable invoked on destruction while active.
    explicit constexpr ScopeExit(Fn&& fn) noexcept
        : m_fn(victorios::types::move(fn))
    {
    }

    /// @brief Delete copy construction to prevent duplicate cleanup runs.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopeExit(const ScopeExit&) = delete;

    /// @brief Delete copy assignment to prevent duplicate cleanup runs.
    ScopeExit& operator=(const ScopeExit&) = delete;

    /// @brief Move-construct a ScopeExit guard and deactivate `other`.
    /// @param other Source guard whose active state transfers to `*this`.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    constexpr ScopeExit(ScopeExit&& other) noexcept
        : m_fn(victorios::types::move(other.m_fn))
        , m_active(victorios::types::exchange(other.m_active, false))
    {
    }

    /// @brief Delete move assignment to avoid complex active-state merging.
    ScopeExit& operator=(ScopeExit&&) = delete;

    /// @brief Invoke `m_fn` on destruction when the guard remains active.
    constexpr ~ScopeExit() noexcept
    {
        if (m_active)
            m_fn();
    }

    /// @brief Deactivate this guard so destruction performs no cleanup.
    constexpr void dismiss() noexcept
    {
        m_active = false;
    }

    /// @brief Check whether this guard will execute on scope exit.
    /// @return True while active, or false after move or `dismiss()`.
    constexpr bool active() const noexcept
    {
        return m_active;
    }

private:
    /// @brief Stored cleanup callable invoked on exit.
    Fn m_fn;
    /// @brief Active flag tracking whether cleanup runs upon destruction.
    bool m_active { true };
};

/// @brief Create a ScopeExit guard deducing the callable type cleanly.
/// @tparam Fn Deduced callable type.
/// @param fn Cleanup callable moved into the returned ScopeExit guard.
/// @return Active ScopeExit guard managing `fn`.
/// @satisfies VICTORIOS-SEC-MEM-003-04
template <typename Fn> [[nodiscard]] constexpr ScopeExit<RemoveReferenceT<Fn>> makeScopeExit(Fn&& fn) noexcept
{
    return ScopeExit<RemoveReferenceT<Fn>>(victorios::types::forward<Fn>(fn));
}

} // namespace victorios::types

/// @brief Tagged placement construction operator requiring no host STL headers.
/// @param size Object size in bytes supplied by the compiler.
/// @param ptr Target storage address.
/// @param tag Disambiguating freestanding placement tag.
/// @return Unchanged storage pointer `ptr`.
/// @satisfies VICTORIOS-SEC-MEM-003-04
// misra-cpp23-exempt: MISRA-M23-004 (constexpr-cpp23) - freestanding placement new without host STL
inline void* operator new(size_t size, void* ptr, victorios::types::PlacementTag tag) noexcept
{
    (void)size;
    (void)tag;
    return ptr;
}
