#pragma once

// Prints where a test crashed, as offsets in the program for
// addr2line -Cfpi -e <test>.exe <image base + offset>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstdio>
#include <windows.h>
// Names tests use themselves
#undef near
#undef far

inline LONG WINAPI printCrash(EXCEPTION_POINTERS *info)
{
	const auto base = (unsigned long long)GetModuleHandleW(nullptr);
	fprintf(stderr, "CRASH %08lx at +%llx\n", info->ExceptionRecord->ExceptionCode,
	        (unsigned long long)info->ExceptionRecord->ExceptionAddress - base);
	void *frames[48];
	const int count = CaptureStackBackTrace(0, 48, frames, nullptr);
	for (int i = 0; i < count; i++)
	{
		fprintf(stderr, "  +%llx\n", (unsigned long long)frames[i] - base);
	}
	fflush(stderr);
	return EXCEPTION_CONTINUE_SEARCH;
}

inline void traceCrashes() { SetUnhandledExceptionFilter(printCrash); }
#else
inline void traceCrashes() {}
#endif
