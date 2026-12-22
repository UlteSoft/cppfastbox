/**
 * @file strlen.h
 * @brief 实现strlen
 *
 * @copyright Copyright (c) 2024-present Trajectronix Open Source Group
 *
 */
#pragma once
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

/**
 * @brief strlen标量支持
 *
 */
namespace cppfastbox::libc::detail
{
    constexpr inline ::std::uintptr_t strlen_page_size{4096};

    template <typename char_type>
    constexpr inline bool strlen_char_type{
        ::std::same_as<::std::remove_cv_t<char_type>, char> || ::std::same_as<::std::remove_cv_t<char_type>, signed char> ||
        ::std::same_as<::std::remove_cv_t<char_type>, unsigned char> || ::std::same_as<::std::remove_cv_t<char_type>, char8_t> ||
        ::std::same_as<::std::remove_cv_t<char_type>, char16_t> || ::std::same_as<::std::remove_cv_t<char_type>, char32_t> ||
        ::std::same_as<::std::remove_cv_t<char_type>, wchar_t>};

    template <typename char_type>
    [[nodiscard]] inline bool strlen_load_crosses_page(const char_type* str, ::std::size_t load_size) noexcept
    {
        const auto offset{reinterpret_cast<::std::uintptr_t>(str) & (::cppfastbox::libc::detail::strlen_page_size - 1)};
        return offset > ::cppfastbox::libc::detail::strlen_page_size - load_size;
    }

    template <typename char_type>
    [[nodiscard]] inline ::std::size_t strlen_scan_until_load_safe(const char_type*& str, const char_type* copy, ::std::size_t load_size) noexcept
    {
        while(::cppfastbox::libc::detail::strlen_load_crosses_page(str, load_size))
        {
            if(*str == char_type{}) { return static_cast<::std::size_t>(str - copy); }
            ++str;
        }
        return static_cast<::std::size_t>(-1);
    }

    template <typename char_type>
    [[nodiscard]] inline ::std::size_t strlen_scalar(const char_type* str) noexcept
    {
        const auto* const copy = str;
        if constexpr(sizeof(char_type) == 1 && ::std::endian::native == ::std::endian::little)
        {
            constexpr ::std::size_t lo{~::std::size_t{} / 0xff};
            constexpr ::std::size_t hi{lo << 7};

            while(true)
            {
                if(const auto guarded_result{
                       ::cppfastbox::libc::detail::strlen_scan_until_load_safe(str, copy, sizeof(::std::size_t))};
                   guarded_result != static_cast<::std::size_t>(-1))
                {
                    return guarded_result;
                }

                ::std::size_t word{};
                ::std::memcpy(&word, str, sizeof(word));
                const auto zero_mask{(word - lo) & ~word & hi};
                if(zero_mask != 0)
                {
                    return static_cast<::std::size_t>(str - copy) + static_cast<::std::size_t>(::std::countr_zero(zero_mask) / 8);
                }
                str += sizeof(::std::size_t);
            }
        }
        else
        {
            while(*str++);
            return static_cast<::std::size_t>(str - copy - 1);
        }
    }
}  // namespace cppfastbox::libc::detail

/**
 * @brief x86 strlen向量支持
 *
 */
namespace cppfastbox::libc::detail
{
    constexpr inline auto support_strlen_simd{
#if defined(__SSE2__) && (defined(__GNUC__) || defined(__clang__))
        true
#else
        false
#endif
    };

    template <typename char_type>
    [[nodiscard]] inline ::std::size_t strlen_simd(const char_type* str) noexcept
    {
        const auto* const copy{str};
#if defined(__SSE2__) && (defined(__GNUC__) || defined(__clang__))
        while(true)
        {
#if defined(__AVX2__)
            constexpr ::std::size_t vector_size{32};
    #else
            constexpr ::std::size_t vector_size{16};
    #endif
            if(const auto guarded_result{::cppfastbox::libc::detail::strlen_scan_until_load_safe(str, copy, vector_size)};
               guarded_result != static_cast<::std::size_t>(-1))
            {
                return guarded_result;
            }
            const auto offset{reinterpret_cast<::std::uintptr_t>(str) & (::cppfastbox::libc::detail::strlen_page_size - 1)};
            auto safe_loads{(::cppfastbox::libc::detail::strlen_page_size - offset - vector_size) / vector_size + 1};

            using lane_type = ::std::conditional_t<sizeof(char_type) == 1,
                                                   signed char,
                                                   ::std::conditional_t<sizeof(char_type) == 2, short, int>>;
            using vi [[__gnu__::__vector_size__(vector_size)]] = lane_type;
            using vi8 [[__gnu__::__vector_size__(vector_size)]] = char;
            do
            {
                vi vc{};
                ::std::memcpy(&vc, str, vector_size);  //< sse or avx
                vc = vc == vi{};                       //< sse2 or avx2
#if defined(__AVX2__)
                unsigned int result{static_cast<unsigned int>(__builtin_ia32_pmovmskb256(::std::bit_cast<vi8>(vc)))};  //< avx2
    #else
                unsigned int result{static_cast<unsigned int>(__builtin_ia32_pmovmskb128(::std::bit_cast<vi8>(vc)))};  //< sse2
    #endif
                if(result != 0)
                {
                    return static_cast<::std::size_t>(str - copy) + static_cast<::std::size_t>(::std::countr_zero(result) / sizeof(char_type));
                }
                str += vector_size / sizeof(char_type);
            } while(--safe_loads != 0);
        }
#else
        return ::cppfastbox::libc::detail::strlen_scalar(str);
#endif
    }
}  // namespace cppfastbox::libc::detail

namespace cppfastbox::libc
{
    template <typename char_type>
    requires(::cppfastbox::libc::detail::strlen_char_type<char_type>)
    constexpr inline ::std::size_t strlen(const char_type* str) noexcept
    {
        if consteval
        {
            const auto copy{str};
            while(*str++);
            return static_cast<::std::size_t>(str - copy - 1);
        }
        else
        {
            if constexpr(::cppfastbox::libc::detail::support_strlen_simd) { return ::cppfastbox::libc::detail::strlen_simd(str); }
            else { return ::cppfastbox::libc::detail::strlen_scalar(str); }
        }
    }
}  // namespace cppfastbox::libc
