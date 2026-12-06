// DiskLens — rules.h
// Safety-rules engine (spec items 4 + 5): green/yellow/red verdicts,
// plain-English "why does this exist" explanations, likely-app guesses,
// owning application and file owner. All pattern-based, all in one place
// so new rules plug in without touching the UI or scanner.
#ifndef DISKLENS_RULES_H
#define DISKLENS_RULES_H
#include "common.h"

typedef enum { VERDICT_GREEN, VERDICT_YELLOW, VERDICT_RED } Verdict;

const wchar_t* VerdictName(Verdict v);            // "Safe" / "Caution" / "Don't touch"
COLORREF       VerdictColor(Verdict v);

// Verdict + one-line reason for a path. reason is filled in.
Verdict VerdictForPath(const wchar_t* path, wchar_t* reason, int cchReason);
// Plain-English explanation of why a file exists.
void    WhyForPath(const wchar_t* path, wchar_t* out, int cch);
// Best-guess app from the path ("Google Chrome", "Windows Update", ...).
void    LikelyAppForPath(const wchar_t* path, wchar_t* out, int cch);
// Friendly owning app for a file extension (AssocQueryString). FALSE if unknown.
BOOL    OwningAppForFile(const wchar_t* path, wchar_t* out, int cch);
// File owner account name ("DOMAIN\\user"). FALSE if it cannot be read.
BOOL    OwnerForFile(const wchar_t* path, wchar_t* out, int cch);

// Case-insensitive substring test (NULL-safe).
BOOL    PathContains(const wchar_t* path, const wchar_t* sub);

#endif
