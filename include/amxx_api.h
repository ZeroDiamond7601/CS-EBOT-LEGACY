#pragma once

#include <cstdint>

// AMX Mod X module interface v4 with 32-bit Pawn cells.
namespace Amxx
{
using Cell = int32_t;
struct Vm;
using Native = Cell (*)(Vm*, Cell*);
using RequestFunction = void* (*)(const char*);

enum ForwardExecType { IgnoreReturn = 0 };
enum ForwardParam { EndParams = -1, CellParam = 0, ArrayParam = 4 };
using RegisterForward = int (*)(const char*, ForwardExecType, ...);
using ExecuteForward = int (*)(int, ...);

struct NativeInfo
{
	const char* name;
	Native function;
};

struct ModuleInfo
{
	const char* name;
	const char* author;
	const char* version;
	int reload;
	const char* logTag;
	const char* library;
	const char* libraryClass;
};

// Prefix of the packed AMX VM used to validate Pawn references before GetAmxAddr.
#pragma pack(push, 1)
struct Vm
{
	unsigned char* base;
	unsigned char* data;
	int (*callback)(Vm*, Cell, Cell*, Cell*);
	int (*debug)(Vm*);
	Cell cip;
	Cell frm;
	Cell hea;
	Cell hlw;
	Cell stk;
	Cell stp;
};
#pragma pack(pop)
}
