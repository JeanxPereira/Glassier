#pragma once

// The system's ICU: icu.dll and its one header on Windows, icu-uc and icu-i18n elsewhere.
#ifdef _WIN32
#include <windows.h>
#include <icu.h>
#else
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/ucol.h>
#include <unicode/udat.h>
#include <unicode/udatpg.h>
#include <unicode/uldnames.h>
#include <unicode/uloc.h>
#include <unicode/unumberformatter.h>
#include <unicode/upluralrules.h>
#include <unicode/uscript.h>
#include <unicode/usearch.h>
#include <unicode/ustring.h>
#endif
