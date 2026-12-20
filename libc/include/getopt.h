#ifndef _VICTORIOS_GETOPT_H
#define _VICTORIOS_GETOPT_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Option takes no argument (`no_argument`).
#define no_argument 0
/// @brief Option requires an argument (`required_argument`).
#define required_argument 1
/// @brief Option takes an optional argument (`optional_argument`).
#define optional_argument 2

/// @brief Long option specification for `getopt_long`.
struct option {
    /// @brief Long option name string (`NULL` ends table).
    const char* name;
    /// @brief Argument requirement (`no_argument`, `required_argument`, `optional_argument`).
    int has_arg;
    /// @brief Optional pointer updated with `val` when matched.
    int* flag;
    /// @brief Value returned or stored when matched.
    int val;
};

/// @brief Argument string for current option, or `NULL`.
extern char* optarg;
/// @brief Index of next `argv` element to process.
extern int optind;
/// @brief Non-zero to print error messages to `stderr`.
extern int opterr;
/// @brief Unrecognized option character encountered by `getopt`.
extern int optopt;

/// @brief Parse short command-line options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @return Option character, `'?'`, `':'`, or `-1`.
int getopt(int argc, char* const argv[], const char* optstring);

/// @brief Parse short and long command-line options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @param longopts `NULL`-terminated array of `struct option`.
/// @param longindex Optional output pointer receiving matched long option index.
/// @return Option character, `0` when `flag` is set, `'?'`, `':'`, or `-1`.
int getopt_long(int argc, char* const argv[], const char* optstring, const struct option* longopts,
    int* longindex);

/// @brief Parse short and single-dash long options in `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @param longopts `NULL`-terminated array of `struct option`.
/// @param longindex Optional output pointer receiving matched long option index.
/// @return Option character, `0` when `flag` is set, `'?'`, `':'`, or `-1`.
int getopt_long_only(int argc, char* const argv[], const char* optstring,
    const struct option* longopts, int* longindex);

#ifdef __cplusplus
}
#endif

#endif
