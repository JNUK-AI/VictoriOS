#ifndef _VICTORIOS_SYS_TTYDEFAULTS_H
#define _VICTORIOS_SYS_TTYDEFAULTS_H

/// @brief Convert ASCII letter `x` into its control character code.
#define CTRL(x) ((x) & 037)

/// @brief Default interrupt character (`Ctrl-C`).
#define CINTR CTRL('c')
/// @brief Default quit character (`Ctrl-\\`).
#define CQUIT 034
/// @brief Default erase character (`DEL`).
#define CERASE 0177
/// @brief Default kill-line character (`Ctrl-U`).
#define CKILL CTRL('u')
/// @brief Default end-of-file character (`Ctrl-D`).
#define CEOF CTRL('d')
/// @brief Default end-of-line character (`0`).
#define CEOL 0
/// @brief Default stop output character (`Ctrl-S`).
#define CSTOP CTRL('s')
/// @brief Default start output character (`Ctrl-Q`).
#define CSTART CTRL('q')
/// @brief Default suspend character (`Ctrl-Z`).
#define CSUSP CTRL('z')

#endif
