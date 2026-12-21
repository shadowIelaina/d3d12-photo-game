#pragma once
// =============================================================================
// 仅供 Linux 静态检查使用的最小 dbghelp 声明（不是真实 SDK！）
// 与真实 dbghelp.h 保持一致的函数名/参数顺序，用于 -fsyntax-only 检查。
// =============================================================================
#include "windows.h"

using PDWORD64 = DWORD64*;
using PDWORD = DWORD*;
using PCHAR = char*;

struct MINIDUMP_EXCEPTION_INFORMATION {
    DWORD ThreadId;
    EXCEPTION_POINTERS* ExceptionPointers;
    BOOL ClientPointers;
};

struct SYMBOL_INFO {
    unsigned int SizeOfStruct;
    unsigned int TypeIndex;
    ULONG64 Reserved[2];
    unsigned int Index;
    unsigned int Size;
    ULONG64 ModBase;
    unsigned int Flags;
    ULONG64 Value;
    ULONG64 Address;
    unsigned int Register;
    unsigned int Scope;
    unsigned int Tag;
    unsigned int NameLen;
    unsigned int MaxNameLen;
    char Name[1];
};
using PSYMBOL_INFO = SYMBOL_INFO*;

struct IMAGEHLP_LINE64 {
    DWORD SizeOfStruct;
    void* Key;
    DWORD LineNumber;
    PCHAR FileName;
    DWORD64 Address;
};
using PIMAGEHLP_LINE64 = IMAGEHLP_LINE64*;

struct IMAGEHLP_MODULE64 {
    DWORD SizeOfStruct;
    DWORD64 BaseOfImage;
    DWORD ImageSize;
    DWORD TimeDateStamp;
    DWORD CheckSum;
    DWORD NumSyms;
    char ModuleName[32];
};
using PIMAGEHLP_MODULE64 = IMAGEHLP_MODULE64*;

struct ADDRESS64 {
    DWORD64 Offset;
    unsigned short Segment;
    int Mode;
};

struct STACKFRAME64 {
    ADDRESS64 AddrPC;
    ADDRESS64 AddrReturn;
    ADDRESS64 AddrFrame;
    ADDRESS64 AddrStack;
    ADDRESS64 AddrBStore;
    void* FuncTableEntry;
    DWORD64 Params[4];
    BOOL Far;
    BOOL Virtual;
    DWORD64 Reserved[3];
};
using LPSTACKFRAME64 = STACKFRAME64*;

constexpr int AddrModeFlat = 3;
constexpr DWORD IMAGE_FILE_MACHINE_AMD64 = 0x8664;
constexpr DWORD SYMOPT_LOAD_LINES = 0x10;
constexpr DWORD SYMOPT_UNDNAME = 0x02;
constexpr DWORD SYMOPT_DEFERRED_LOADS = 0x04;
constexpr DWORD SYMOPT_NO_PROMPTS = 0x80000;
constexpr int MiniDumpNormal = 0;

using PFUNCTION_TABLE_ACCESS_ROUTINE64 = void* (*)(HANDLE, DWORD64);
using PGET_MODULE_BASE_ROUTINE64 = DWORD64 (*)(HANDLE, DWORD64);
using PREAD_PROCESS_MEMORY_ROUTINE64 = BOOL (*)(HANDLE, DWORD64, void*, DWORD, DWORD*);
using PTRANSLATE_ADDRESS_ROUTINE64 = DWORD64 (*)(HANDLE, HANDLE, ADDRESS64*);

BOOL SymInitialize(HANDLE process, LPCSTR searchPath, BOOL invadeProcess);
DWORD SymSetOptions(DWORD options);
DWORD SymGetOptions();
BOOL SymFromAddr(HANDLE process, DWORD64 address, PDWORD64 displacement, PSYMBOL_INFO symbol);
BOOL SymGetLineFromAddr64(HANDLE process, DWORD64 address, PDWORD displacement,
                          PIMAGEHLP_LINE64 line);
BOOL SymGetModuleInfo64(HANDLE process, DWORD64 address, PIMAGEHLP_MODULE64 moduleInfo);
void* SymFunctionTableAccess64(HANDLE process, DWORD64 address);
DWORD64 SymGetModuleBase64(HANDLE process, DWORD64 address);

BOOL StackWalk64(DWORD machineType, HANDLE process, HANDLE thread, LPSTACKFRAME64 stackFrame,
                 void* contextRecord, PREAD_PROCESS_MEMORY_ROUTINE64 readMemoryRoutine,
                 PFUNCTION_TABLE_ACCESS_ROUTINE64 functionTableAccessRoutine,
                 PGET_MODULE_BASE_ROUTINE64 getModuleBaseRoutine,
                 PTRANSLATE_ADDRESS_ROUTINE64 translateAddressRoutine);

BOOL MiniDumpWriteDump(HANDLE process, DWORD processId, HANDLE file, int dumpType,
                       const void* exceptionParam, const void* userStreamParam,
                       const void* callbackParam);
