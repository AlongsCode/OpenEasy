/* Settings for the MSVC and glibc targets used by OpenEasy. */
#pragma once
#define ENABLE_EXTRA 1
#define ICONV_CONST const
#define HAVE_STDDEF_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SETLOCALE 1
#ifndef _WIN32
# define HAVE_LANGINFO_CODESET 1
#endif
