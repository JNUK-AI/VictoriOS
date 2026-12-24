#ifndef _VICTORIOS_NL_TYPES_H
#define _VICTORIOS_NL_TYPES_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Opaque message catalogue descriptor.
typedef int nl_catd;
/// @brief Item identifier for `nl_langinfo`.
typedef int nl_item;

/// @brief Open a message catalogue.
/// @param name Catalogue name (`NLSPATH` form or locale name).
/// @param oflag Flags (ignored; `0`).
/// @return Catalogue descriptor, or `-1` on error.
nl_catd nl_catopen(const char* name, int oflag);

/// @brief Retrieve a message from a catalogue.
/// @param catalogue Catalogue descriptor.
/// @param set Message set number.
/// @param msg Message number.
/// @param s Default string returned when the catalogue lacks the message.
/// @return Catalogue string, or `s`.
const char* nl_catgets(nl_catd catalog, int set, int msg, const char* s);

/// @brief Close a message catalogue.
/// @param catalogue Catalogue descriptor.
/// @return Zero on success, or `-1`.
int nl_catclose(nl_catd catalog);

/// @brief Message catalogue constants.
#define NL_SETD 1
#define NL_CAT_LOCALE 1

/// @brief Open a message catalogue.
/// @param name Catalogue name.
/// @param oflag `NL_CAT_LOCALE` flag.
/// @return Catalogue descriptor, or `(nl_catd)-1` with `errno` set.
nl_catd catopen(const char* name, int oflag);
/// @brief Read a message from a catalogue.
/// @param catalogue Catalogue descriptor.
/// @param set_id Message set id.
/// @param msg_id Message id.
/// @param s Default message string.
/// @return The message string.
char* catgets(nl_catd catalog, int set_id, int msg_id, const char* s);
/// @brief Close a message catalogue.
/// @param catalogue Catalogue descriptor.
/// @return Zero on success, or `-1` with `errno` set.
int catclose(nl_catd catalog);
#ifdef __cplusplus
}
#endif

#endif
