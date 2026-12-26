#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Zero-Standard Template Library (STL) freestanding C++23 core types and concepts.
namespace victorios::types {

/// @brief Compile-time type identity trait that evaluates to false for distinct types.
/// @tparam T First type to compare.
/// @tparam U Second type to compare.
/// @satisfies VICTORIOS-SEC-MEM-003-02
template <typename T, typename U> struct IsSame {
    /// @brief False value when T and U are distinct types.
    static constexpr bool value = false;
};

/// @brief Compile-time type identity trait specialisation that evaluates to true for identical types.
/// @tparam T Type to compare against itself.
/// @satisfies VICTORIOS-SEC-MEM-003-02
template <typename T> struct IsSame<T, T> {
    /// @brief True value when both template arguments are identical.
    static constexpr bool value = true;
};

/// @brief Concept satisfied when types T and U are identical.
/// @tparam T First type to compare.
/// @tparam U Second type to compare.
template <typename T, typename U>
concept SameAs = IsSame<T, U>::value && IsSame<U, T>::value;

/// @brief Concept satisfied by contiguous containers that convert to Span<T>.
/// @tparam Container Candidate container type.
/// @tparam T Element type of the target Span.
template <typename Container, typename T>
concept ContiguousRangeFor = requires(Container& c) {
    { c.data() } -> SameAs<T*>;
    { c.size() } -> SameAs<size_t>;
};

/// @brief Non-owning view over a contiguous sequence of elements.
/// @tparam T Element type referenced by the span.
/// @satisfies VICTORIOS-SEC-MEM-003-02
template <typename T> class Span {
public:
    /// @brief Construct an empty Span that references no elements.
    constexpr Span() noexcept = default;

    /// @brief Construct a Span from a raw pointer and element count.
    /// @param data Pointer to the first element.
    /// @param size Number of contiguous elements.
    constexpr Span(T* data, size_t size) noexcept
        : m_data(data)
        , m_size(size)
    {
    }

    /// @brief Construct a Span from a fixed-size C array.
    /// @tparam N Number of elements in the array.
    /// @param arr Reference to the fixed-size array.
    template <size_t N>
    // misra-cpp23-exempt: MISRA-M23-014 (ranges-cpp23) - implicit non-owning view matches std::span
    constexpr Span(T (&arr)[N]) noexcept
        : m_data(arr)
        , m_size(N)
    {
    }

    /// @brief Construct a Span from a contiguous container such as std::vector.
    /// @tparam Container Container that provides data() and size().
    /// @param container Source container whose storage outlives the Span.
    template <ContiguousRangeFor<T> Container>
    // misra-cpp23-exempt: MISRA-M23-014 (ranges-cpp23) - implicit non-owning view matches std::span
    constexpr Span(Container& container) noexcept
        : m_data(container.data())
        , m_size(container.size())
    {
    }

    /// @brief Construct a Span from a const contiguous container when T is const-qualified.
    /// @tparam Container Const container that provides data() and size().
    /// @param container Source const container whose storage outlives the Span.
    template <typename Container>
        requires requires(const Container& c) {
            { c.data() } -> SameAs<T*>;
            { c.size() } -> SameAs<size_t>;
        }
    // misra-cpp23-exempt: MISRA-M23-014 (ranges-cpp23) - implicit non-owning view matches std::span
    constexpr Span(const Container& container) noexcept
        : m_data(container.data())
        , m_size(container.size())
    {
    }

    /// @brief Return a pointer to the first element.
    /// @return Pointer to the first element, or nullptr when empty.
    constexpr T* data() const noexcept
    {
        return m_data;
    }

    /// @brief Return the number of elements in the sequence.
    /// @return Element count.
    constexpr size_t size() const noexcept
    {
        return m_size;
    }

    /// @brief Check whether the Span contains zero elements.
    /// @return True when size() equals zero.
    constexpr bool empty() const noexcept
    {
        return m_size == 0U;
    }

    /// @brief Access an element by zero-based index.
    /// @param index Element index strictly less than size().
    /// @return Reference to the element at index.
    constexpr T& operator[](size_t index) const noexcept
    {
        return m_data[index];
    }

    /// @brief Return an iterator pointer to the first element.
    /// @return Pointer to the first element.
    constexpr T* begin() const noexcept
    {
        return m_data;
    }

    /// @brief Return an iterator pointer one past the last element.
    /// @return Pointer equal to data() + size().
    constexpr T* end() const noexcept
    {
        return m_data + m_size;
    }

    /// @brief Return a sub-span starting at offset with up to count elements.
    /// @param offset Starting element offset inside this Span.
    /// @param count Requested number of elements in the sub-span.
    /// @return Sub-span clamped to the bounds of this Span.
    constexpr Span<T> subspan(size_t offset, size_t count) const noexcept
    {
        if (offset >= m_size)
            return Span<T> {};
        const size_t available = m_size - offset;
        const size_t clamped   = count < available ? count : available;
        return Span<T>(m_data + offset, clamped);
    }

private:
    /// @brief Pointer to the first element of the sequence.
    T* m_data { nullptr };
    /// @brief Number of elements in the sequence.
    size_t m_size { 0U };
};

/// @brief Non-owning view over a contiguous character buffer.
/// @satisfies VICTORIOS-SEC-MEM-003-02
class StringView {
public:
    /// @brief Construct an empty StringView.
    constexpr StringView() noexcept = default;

    /// @brief Construct a StringView from a pointer and explicit length.
    /// @param data Pointer to the first character.
    /// @param size Number of characters in the view.
    constexpr StringView(const char* data, size_t size) noexcept
        : m_data(data)
        , m_size(size)
    {
    }

    /// @brief Construct a StringView from a null-terminated C string.
    /// @param cstr Null-terminated string pointer, or nullptr for an empty view.
    // misra-cpp23-exempt: MISRA-M23-014 (ranges-cpp23) - implicit conversion matches std::string_view
    constexpr StringView(const char* cstr) noexcept
        : m_data(cstr)
        , m_size(computeLength(cstr))
    {
    }

    /// @brief Return a pointer to the character buffer.
    /// @return Character pointer, or nullptr when empty.
    constexpr const char* data() const noexcept
    {
        return m_data;
    }

    /// @brief Return the number of characters in the view.
    /// @return Character count.
    constexpr size_t size() const noexcept
    {
        return m_size;
    }

    /// @brief Check whether the StringView contains zero characters.
    /// @return True when size() equals zero.
    constexpr bool empty() const noexcept
    {
        return m_size == 0U;
    }

    /// @brief Access a character by zero-based index.
    /// @param index Character index strictly less than size().
    /// @return Character at index.
    constexpr char operator[](size_t index) const noexcept
    {
        return m_data[index];
    }

    /// @brief Return an iterator pointer to the first character.
    /// @return Pointer to the first character.
    constexpr const char* begin() const noexcept
    {
        return m_data;
    }

    /// @brief Return an iterator pointer one past the last character.
    /// @return Pointer equal to data() + size().
    constexpr const char* end() const noexcept
    {
        return m_data + m_size;
    }

private:
    /// @brief Compute the length of a null-terminated C string.
    /// @param cstr Null-terminated string pointer or nullptr.
    /// @return Number of characters before the null terminator.
    static constexpr size_t computeLength(const char* cstr) noexcept
    {
        if (cstr == nullptr)
            return 0U;
        size_t len = 0U;
        while (cstr[len] != '\0')
            ++len;
        return len;
    }

    /// @brief Pointer to the start of the character buffer.
    const char* m_data { nullptr };
    /// @brief Number of characters in the view.
    size_t m_size { 0U };
};

} // namespace victorios::types
