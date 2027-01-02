#include <cctype>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ios>
#include <iostream>
#include <istream>
#include <locale>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <unistd.h>
#include <utility>

namespace {

/// @brief Build a classic ASCII `ctype_base::mask` table using VictoriOS `libc`.
/// @param table Destination 256-entry classification array.
/// @satisfies VICTORIOS-CXXABI-005-02
void initClassicCtypeTable(std::ctype_base::mask table[256]) noexcept
{
    for (int ch = 0; ch < 256; ++ch) {
        std::ctype_base::mask bits = 0U;
        if (ch < 128) {
            if (std::isspace(ch) != 0)
                bits |= std::ctype_base::space;
            if (std::isprint(ch) != 0)
                bits |= std::ctype_base::print;
            if (std::iscntrl(ch) != 0)
                bits |= std::ctype_base::cntrl;
            if (std::isupper(ch) != 0)
                bits |= std::ctype_base::upper;
            if (std::islower(ch) != 0)
                bits |= std::ctype_base::lower;
            if (std::isalpha(ch) != 0)
                bits |= std::ctype_base::alpha;
            if (std::isdigit(ch) != 0)
                bits |= std::ctype_base::digit;
            if (std::ispunct(ch) != 0)
                bits |= std::ctype_base::punct;
            if (std::isxdigit(ch) != 0)
                bits |= std::ctype_base::xdigit;
            if (std::isblank(ch) != 0)
                bits |= std::ctype_base::blank;
        }
        table[ch] = bits;
    }
}

/// @brief Return the static classic ASCII `ctype<char>` mask table.
/// @return Pointer to 256-entry mask array.
/// @satisfies VICTORIOS-CXXABI-005-02
const std::ctype_base::mask* classicCtypeTable() noexcept
{
    struct TableHolder final {
        /// @brief Classic 256-entry classification mask array.
        std::ctype_base::mask entries[256] {};
        /// @brief Initialise the classic ASCII classification table once.
        TableHolder() noexcept
        {
            initClassicCtypeTable(entries);
        }
    };
    static const TableHolder s_holder {};
    return s_holder.entries;
}

/// @brief Return a static immortal classic `ctype<char>` facet singleton.
/// @return Non-null pointer to classic `ctype<char>`.
/// @satisfies VICTORIOS-CXXABI-005-02
const std::ctype<char>* classicCtypeFacet() noexcept
{
    alignas(std::ctype<char>) static unsigned char s_storage[sizeof(std::ctype<char>)] {};
    static const std::ctype<char>* const s_facet = ::new (s_storage) std::ctype<char>(classicCtypeTable(), false, 1U);
    return s_facet;
}

/// @brief Return a static immortal classic `numpunct<char>` facet singleton.
/// @return Non-null pointer to classic `numpunct<char>`.
/// @satisfies VICTORIOS-CXXABI-005-02
const std::numpunct<char>* classicNumpunctFacet() noexcept
{
    alignas(std::numpunct<char>) static unsigned char s_storage[sizeof(std::numpunct<char>)] {};
    static const std::numpunct<char>* const s_facet = ::new (s_storage) std::numpunct<char>(1U);
    return s_facet;
}

/// @brief Return a static immortal classic `num_put<char>` facet singleton.
/// @return Non-null pointer to classic `num_put<char>`.
/// @satisfies VICTORIOS-CXXABI-005-02
const std::num_put<char>* classicNumPutFacet() noexcept
{
    alignas(std::num_put<char>) static unsigned char s_storage[sizeof(std::num_put<char>)] {};
    static const std::num_put<char>* const s_facet = ::new (s_storage) std::num_put<char>(1U);
    return s_facet;
}

/// @brief Return a static immortal classic `num_get<char>` facet singleton.
/// @return Non-null pointer to classic `num_get<char>`.
/// @satisfies VICTORIOS-CXXABI-005-02
const std::num_get<char>* classicNumGetFacet() noexcept
{
    alignas(std::num_get<char>) static unsigned char s_storage[sizeof(std::num_get<char>)] {};
    static const std::num_get<char>* const s_facet = ::new (s_storage) std::num_get<char>(1U);
    return s_facet;
}

/// @brief Write all bytes in `[data, data + len)` to POSIX descriptor `fd`.
/// @param fd Open writable descriptor.
/// @param data Source byte pointer.
/// @param len Byte count to write.
/// @return True when all bytes were written cleanly.
/// @satisfies VICTORIOS-CXXABI-005-02
bool writeAllToFd(int fd, const char* data, std::size_t len) noexcept
{
    std::size_t off = 0U;
    while (off < len) {
        const ssize_t n = ::write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

/// @brief Minimal `std::streambuf` wrapping one POSIX file descriptor (`0`, `1`, or `2`).
/// @satisfies VICTORIOS-CXXABI-005-02
class PosixFdStreamBuf final : public std::streambuf {
public:
    /// @brief Construct descriptor-backed stream buffer.
    /// @param fd Underlying POSIX file descriptor.
    explicit PosixFdStreamBuf(int fd) noexcept
        : m_fd(fd)
    {
        setg(m_inBuf, m_inBuf, m_inBuf);
    }

protected:
    /// @brief Write one character directly to `m_fd`.
    /// @param ch Character value or `EOF`.
    /// @return Written byte value, or `EOF` on error.
    int_type overflow(int_type ch) override
    {
        if (traits_type::eq_int_type(ch, traits_type::eof()))
            return traits_type::not_eof(ch);
        const char byte = traits_type::to_char_type(ch);
        return writeAllToFd(m_fd, &byte, 1U) ? ch : traits_type::eof();
    }

    /// @brief Write a contiguous byte span directly to `m_fd`.
    /// @param s Source byte pointer.
    /// @param count Number of bytes to emit.
    /// @return Number of bytes emitted.
    std::streamsize xsputn(const char* s, std::streamsize count) override
    {
        if ((s == nullptr) || (count <= 0))
            return 0;
        const auto len = static_cast<std::size_t>(count);
        return writeAllToFd(m_fd, s, len) ? count : 0;
    }

    /// @brief Refill input buffer from `m_fd` retrying on `EINTR`.
    /// @return Next unsigned byte value, or `EOF` at end-of-file.
    int_type underflow() override
    {
        if (gptr() < egptr())
            return traits_type::to_int_type(*gptr());
        for (;;) {
            const ssize_t n = ::read(m_fd, m_inBuf, sizeof(m_inBuf));
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return traits_type::eof();
            }
            if (n == 0)
                return traits_type::eof();
            setg(m_inBuf, m_inBuf, m_inBuf + n);
            return traits_type::to_int_type(*gptr());
        }
    }

    /// @brief Flush pending output (unbuffered writes complete immediately).
    /// @return Always zero.
    int sync() override
    {
        return 0;
    }

private:
    /// @brief Wrapped POSIX file descriptor.
    int m_fd;
    /// @brief Fixed input buffer for descriptor reads.
    char m_inBuf[256] {};
};

/// @brief Standard input buffer wrapping descriptor `0`.
__attribute__((init_priority(101))) PosixFdStreamBuf g_cinBuf(STDIN_FILENO);
/// @brief Standard output buffer wrapping descriptor `1`.
__attribute__((init_priority(101))) PosixFdStreamBuf g_coutBuf(STDOUT_FILENO);
/// @brief Standard error buffer wrapping descriptor `2`.
__attribute__((init_priority(101))) PosixFdStreamBuf g_cerrBuf(STDERR_FILENO);

} // namespace

/// @cond LIBCXX_IMPL
_LIBCPP_BEGIN_NAMESPACE_STD

// @brief Monotonic counter backing `locale::id`.
int32_t locale::id::__next_id = 0;

// @brief Assign and return a unique identifier for this locale facet.
long locale::id::__get()
{
    int32_t val = __atomic_load_n(&__id_, __ATOMIC_ACQUIRE);
    if (val == 0) {
        const int32_t fresh = __atomic_add_fetch(&__next_id, 1, __ATOMIC_SEQ_CST);
        int32_t expected    = 0;
        if (__atomic_compare_exchange_n(&__id_, &expected, fresh, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            val = fresh;
        else
            val = expected;
    }
    return static_cast<long>(val);
}

// @brief Destroy base locale facet object.
locale::facet::~facet() = default;

// @brief Destroy dynamically allocated facet when shared count hits zero.
void locale::facet::__on_zero_shared() noexcept
{
    delete this;
}

// @brief Construct classic `"C"` locale handle.
locale::locale() noexcept
    : __locale_(nullptr)
{
}

// @brief Copy locale handle (no-op for static classic `"C"` locale).
locale::locale(const locale& other) noexcept
    : __locale_(other.__locale_)
{
}

// @brief Destroy locale handle (no-op for static classic `"C"` locale).
locale::~locale() = default;

// @brief Copy-assign locale handle.
const locale& locale::operator=(const locale& other) noexcept
{
    __locale_ = other.__locale_;
    return *this;
}

// @brief Return singleton classic `"C"` locale object.
const locale& locale::classic()
{
    static const locale s_classic {};
    return s_classic;
}

// @brief Return true if classic facet `facetId` is supported.
bool locale::has_facet(id& facetId) const
{
    const long target = facetId.__get();
    return (target == ::std::ctype<char>::id.__get()) || (target == ::std::numpunct<char>::id.__get())
        || (target == ::std::num_put<char>::id.__get()) || (target == ::std::num_get<char>::id.__get());
}

// @brief Resolve requested classic locale facet singleton by identity.
const locale::facet* locale::use_facet(id& facetId) const
{
    const long target = facetId.__get();
    if (target == ::std::ctype<char>::id.__get())
        return classicCtypeFacet();
    if (target == ::std::numpunct<char>::id.__get())
        return classicNumpunctFacet();
    if (target == ::std::num_put<char>::id.__get())
        return classicNumPutFacet();
    if (target == ::std::num_get<char>::id.__get())
        return classicNumGetFacet();
    std::abort();
}

// @brief Static identifier for `numpunct<char>`.
locale::id numpunct<char>::id;

// @brief Construct classic `"C"` numeric punctuation facet.
numpunct<char>::numpunct(size_t refs)
    : locale::facet(refs)
    , __decimal_point_('.')
    , __thousands_sep_(',')
    , __grouping_()
{
}

// @brief Destroy numeric punctuation facet.
numpunct<char>::~numpunct() = default;

// @brief Return classic decimal point character `'.'`.
char numpunct<char>::do_decimal_point() const
{
    return __decimal_point_;
}

// @brief Return classic thousands separator character `','`.
char numpunct<char>::do_thousands_sep() const
{
    return __thousands_sep_;
}

// @brief Return empty grouping rule for the classic `"C"` locale.
string numpunct<char>::do_grouping() const
{
    return __grouping_;
}

// @brief Return classic boolean true name `"true"`.
string numpunct<char>::do_truename() const
{
    return string("true");
}

// @brief Return classic boolean false name `"false"`.
string numpunct<char>::do_falsename() const
{
    return string("false");
}

// @brief Static identifier for `ctype<char>`.
locale::id ctype<char>::id;

// @brief Construct `ctype<char>` facet using supplied or classic table.
ctype<char>::ctype(const mask* tab, bool del, size_t refs)
    : locale::facet(refs)
    , __tab_(tab != nullptr ? tab : classicCtypeTable())
    , __del_(del)
{
}

// @brief Destroy `ctype<char>` facet and optional owned mask table.
ctype<char>::~ctype()
{
    if (__del_ && (__tab_ != nullptr))
        delete[] __tab_;
}

// @brief Return classic ASCII mask table pointer.
const ctype_base::mask* ctype<char>::classic_table() noexcept
{
    return classicCtypeTable();
}

// @brief Convert one character to uppercase under classic ASCII rules.
char ctype<char>::do_toupper(char ch) const
{
    return static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
}

// @brief Convert a character range to uppercase in place.
const char* ctype<char>::do_toupper(char* low, const char* high) const
{
    for (; low < high; ++low)
        *low = static_cast<char>(std::toupper(static_cast<unsigned char>(*low)));
    return low;
}

// @brief Convert one character to lowercase under classic ASCII rules.
char ctype<char>::do_tolower(char ch) const
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

// @brief Convert a character range to lowercase in place.
const char* ctype<char>::do_tolower(char* low, const char* high) const
{
    for (; low < high; ++low)
        *low = static_cast<char>(std::tolower(static_cast<unsigned char>(*low)));
    return low;
}

// @brief Widen a single character unchanged.
char ctype<char>::do_widen(char ch) const
{
    return ch;
}

// @brief Copy widened character range unchanged.
const char* ctype<char>::do_widen(const char* low, const char* high, char* to) const
{
    const auto len = static_cast<size_t>(high - low);
    if (len > 0U)
        std::memcpy(to, low, len);
    return high;
}

// @brief Narrow a single character unchanged.
char ctype<char>::do_narrow(char ch, char) const
{
    return ch;
}

// @brief Copy narrowed character range unchanged.
const char* ctype<char>::do_narrow(const char* low, const char* high, char, char* to) const
{
    const auto len = static_cast<size_t>(high - low);
    if (len > 0U)
        std::memcpy(to, low, len);
    return high;
}

// @brief Initialise `ios_base` state fields and bind stream buffer pointer.
void ios_base::init(void* sb)
{
    __fmtflags_    = skipws | dec;
    __precision_   = 6;
    __width_       = 0;
    __rdstate_     = sb != nullptr ? goodbit : badbit;
    __exceptions_  = goodbit;
    __rdbuf_       = sb;
    __loc_         = nullptr;
    __fn_          = nullptr;
    __index_       = nullptr;
    __event_size_  = 0U;
    __event_cap_   = 0U;
    __iarray_      = nullptr;
    __iarray_size_ = 0U;
    __iarray_cap_  = 0U;
    __parray_      = nullptr;
    __parray_size_ = 0U;
    __parray_cap_  = 0U;
}

// @brief Destroy `ios_base` dynamic callback and storage arrays.
ios_base::~ios_base()
{
    std::free(__fn_);
    std::free(__index_);
    std::free(__iarray_);
    std::free(__parray_);
}

// @brief Replace stream state flags, marking `badbit` when buffer is absent.
void ios_base::clear(iostate state)
{
    __rdstate_ = __rdbuf_ != nullptr ? state : (state | badbit);
}

// @brief Return classic locale copy bound to this stream.
locale ios_base::getloc() const
{
    return locale::classic();
}

// @brief Record `badbit` on stream error without throwing under `-fno-exceptions`.
void ios_base::__set_badbit_and_consider_rethrow()
{
    __rdstate_ |= badbit;
}

// @brief Record `failbit` on stream error without throwing under `-fno-exceptions`.
void ios_base::__set_failbit_and_consider_rethrow()
{
    __rdstate_ |= failbit;
}

// @brief Invoke registered `ios_base` event callbacks in reverse order.
void ios_base::__call_callbacks(event ev)
{
    for (size_t i = __event_size_; i > 0U; --i) {
        if (__fn_[i - 1U] != nullptr)
            __fn_[i - 1U](ev, *this, __index_[i - 1U]);
    }
}

// @brief Exchange scalar formatting and callback buffers with `rhs`.
void ios_base::swap(ios_base& rhs) noexcept
{
    if (this == &rhs)
        return;
    std::swap(__fmtflags_, rhs.__fmtflags_);
    std::swap(__precision_, rhs.__precision_);
    std::swap(__width_, rhs.__width_);
    std::swap(__rdstate_, rhs.__rdstate_);
    std::swap(__exceptions_, rhs.__exceptions_);
    std::swap(__rdbuf_, rhs.__rdbuf_);
    std::swap(__loc_, rhs.__loc_);
    std::swap(__fn_, rhs.__fn_);
    std::swap(__index_, rhs.__index_);
    std::swap(__event_size_, rhs.__event_size_);
    std::swap(__event_cap_, rhs.__event_cap_);
    std::swap(__iarray_, rhs.__iarray_);
    std::swap(__iarray_size_, rhs.__iarray_size_);
    std::swap(__iarray_cap_, rhs.__iarray_cap_);
    std::swap(__parray_, rhs.__parray_);
    std::swap(__parray_size_, rhs.__parray_size_);
    std::swap(__parray_cap_, rhs.__parray_cap_);
}

// @brief Copy formatting flags, precision, width, and exception mask from `rhs`.
void ios_base::copyfmt(const ios_base& rhs)
{
    if (this == &rhs)
        return;
    __call_callbacks(erase_event);
    __fmtflags_  = rhs.__fmtflags_;
    __precision_ = rhs.__precision_;
    __width_     = rhs.__width_;
    __loc_       = rhs.__loc_;
    __call_callbacks(copyfmt_event);
    __exceptions_ = rhs.__exceptions_;
}

/// @brief Global standard input stream bound to descriptor `0`.
__attribute__((init_priority(101))) istream cin(&g_cinBuf);
/// @brief Global standard output stream bound to descriptor `1`.
__attribute__((init_priority(101))) ostream cout(&g_coutBuf);
/// @brief Global standard error stream bound to descriptor `2`.
__attribute__((init_priority(101))) ostream cerr(&g_cerrBuf);

/// @brief Return null classic C locale handle (ignored by VictoriOS `libc`).
locale_t __cloc()
{
    return nullptr;
}

// @brief Build a `printf` format string tail for integral `num_put` output.
void __num_put_base::__format_int(char* fmt, const char* len, bool signd, ios_base::fmtflags flags)
{
    if (signd && ((flags & ios_base::showpos) != 0U))
        *fmt++ = '+';
    if ((flags & ios_base::showbase) != 0U)
        *fmt++ = '#';
    while ((len != nullptr) && (*len != '\0'))
        *fmt++ = *len++;
    const ios_base::fmtflags base = flags & ios_base::basefield;
    if (base == ios_base::hex)
        *fmt++ = ((flags & ios_base::uppercase) != 0U) ? 'X' : 'x';
    else if (base == ios_base::oct)
        *fmt++ = 'o';
    else
        *fmt++ = signd ? 'd' : 'u';
    *fmt = '\0';
}

// @brief Build a `printf` format string tail for floating-point `num_put` output.
bool __num_put_base::__format_float(char* fmt, const char* len, ios_base::fmtflags flags)
{
    if ((flags & ios_base::showpos) != 0U)
        *fmt++ = '+';
    if ((flags & ios_base::showpoint) != 0U)
        *fmt++ = '#';
    const ios_base::fmtflags ff = flags & ios_base::floatfield;
    const bool specifyPrec      = (ff != (ios_base::fixed | ios_base::scientific));
    if (specifyPrec) {
        *fmt++ = '.';
        *fmt++ = '*';
    }
    while ((len != nullptr) && (*len != '\0'))
        *fmt++ = *len++;
    const bool upper = (flags & ios_base::uppercase) != 0U;
    if (ff == ios_base::fixed) {
        *fmt++ = upper ? 'F' : 'f';
    } else if (ff == ios_base::scientific) {
        *fmt++ = upper ? 'E' : 'e';
    } else if (!specifyPrec) {
        *fmt++ = upper ? 'A' : 'a';
    } else {
        *fmt++ = upper ? 'G' : 'g';
    }
    *fmt = '\0';
    return specifyPrec;
}

// @brief Locate padding insertion point inside formatted number buffer `[nb, ne)`.
char* __num_put_base::__identify_padding(char* nb, char* ne, const ios_base& iob)
{
    if (nb == ne)
        return ne;
    const ios_base::fmtflags adj = iob.flags() & ios_base::adjustfield;
    if (adj == ios_base::left)
        return ne;
    if (adj != ios_base::internal)
        return nb;
    if ((*nb == '+') || (*nb == '-'))
        ++nb;
    if (((ne - nb) >= 2) && (nb[0] == '0') && ((nb[1] == 'x') || (nb[1] == 'X')))
        nb += 2;
    return nb;
}

// @brief Digit alphabet table expected by `libc++` `num_get`.
const char __num_get_base::__src[33] = "0123456789abcdefABCDEFxX+-pPiInN";

// @brief Resolve numeric base from stream format flags.
int __num_get_base::__get_base(ios_base& iob)
{
    const ios_base::fmtflags base = iob.flags() & ios_base::basefield;
    if (base == ios_base::oct)
        return 8;
    if (base == ios_base::hex)
        return 16;
    if (base == 0)
        return 0;
    return 10;
}

// @brief Validate digit grouping (no-op for classic `"C"` locale).
void __check_grouping(const string&, unsigned*, unsigned*, ios_base::iostate&) {}

template struct __num_put<char>;
template struct __num_get<char>;
template class num_put<char>;
template class num_get<char>;
template class basic_streambuf<char>;
template class basic_ios<char>;
template class basic_istream<char>;
template class basic_ostream<char>;
template class basic_stringbuf<char>;
template class basic_istringstream<char>;
template class basic_ostringstream<char>;

_LIBCPP_END_NAMESPACE_STD

namespace std {

/// @brief Report active uncaught exception state (always false without exceptions).
bool uncaught_exception() noexcept
{
    return false;
}

/// @brief Return count of active uncaught exceptions (always zero without exceptions).
int uncaught_exceptions() noexcept
{
    return 0;
}

/// @brief Abort on out-of-memory when C++ exceptions are disabled.
[[noreturn]] void __throw_bad_alloc()
{
    std::abort();
}

} // namespace std
/// @endcond
