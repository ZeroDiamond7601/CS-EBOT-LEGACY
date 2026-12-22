#include <ebot_bridge.h>
#include <resource.h>
#include <chrono>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#define AMXX_EXPORT extern "C" __declspec(dllexport)
#else
#include <dlfcn.h>
#include <link.h>
#define AMXX_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#ifdef EBOT_BRIDGE_TEST
extern "C" const EBotBridge::Core* EBot_ConnectBridgeV1(unsigned, unsigned, const EBotBridge::Host*);
#endif

namespace
{
using namespace Amxx;
using namespace EBotBridge;
constexpr int InterfaceVersion = 4;
constexpr int Ok = 0;
constexpr int InterfaceMismatch = 1;
constexpr int InvalidParameter = 2;
constexpr int MissingFunction = 3;

const Core* core = nullptr;
Host host{};
RegisterForward registerForward = nullptr;
ExecuteForward executeForward = nullptr;
Cell (*prepareArray)(Cell*, unsigned) = nullptr;
using Clock = std::chrono::steady_clock;
Clock::time_point nextLookup{};

struct Forward
{
	const char* name;
	int cells;
	bool array{};
	int id{-1};
	Forward(const char* name, int cells, bool array = false) : name(name), cells(cells), array(array) {}
};

Forward forwards[] = {
	{"ebot_on_bot_spawn", 1},
	{"ebot_on_bot_process_changed", 3},
	{"ebot_on_bot_stuck", 1},
	{"ebot_on_bot_ready", 1},
	{"ebot_on_move_goal_finished", 3},
	{"ebot_on_breakable_target_changed", 3},
	{"ebot_on_hazard_detected", 3},
	{"ebot_on_jump_rejected", 2, true},
	{"ebot_on_reload_started", 2},
	{"ebot_on_reload_interrupted", 2},
	{"ebot_on_reload_finished", 2}
};
static_assert(sizeof(forwards) / sizeof(forwards[0]) == static_cast<unsigned>(Event::Count), "Forward table must match bridge events");

void Emit(Event event, int bot, int first, int second, Cell* point)
{
	const auto index = static_cast<unsigned>(event);
	if (index >= static_cast<unsigned>(Event::Count) || !executeForward)
		return;
	const auto& forward = forwards[index];
	if (forward.id < 0)
		return;
	if (forward.array)
	{
		if (prepareArray && point)
			executeForward(forward.id, bot, first, prepareArray(point, 3));
	}
	else if (forward.cells == 1)
		executeForward(forward.id, bot);
	else if (forward.cells == 2)
		executeForward(forward.id, bot, first);
	else
		executeForward(forward.id, bot, first, second);
}

void Disconnected()
{
	core = nullptr;
	nextLookup = Clock::time_point{};
}

bool TryConnect(Connect connect)
{
	if (connect)
		core = connect(Version, static_cast<unsigned>(NativeId::Count), &host);
	return core != nullptr;
}

void FindCore()
{
#ifdef EBOT_BRIDGE_TEST
	TryConnect(&EBot_ConnectBridgeV1);
#elif defined(_WIN32)
	// Search the loaded DLLs so the Metamod plugin may use any filename.
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (snapshot == INVALID_HANDLE_VALUE)
		return;
	MODULEENTRY32 module{};
	module.dwSize = sizeof(module);
	for (BOOL more = Module32First(snapshot, &module); more; more = Module32Next(snapshot, &module))
	{
		if (!module.hModule)
			continue;
		const auto symbol = GetProcAddress(module.hModule, ConnectSymbol);
		// FARPROC is the generic Windows function pointer returned for any export.
		const auto connect = reinterpret_cast<Connect>(reinterpret_cast<void (*)()>(symbol));
		if (TryConnect(connect))
			break;
	}
	CloseHandle(snapshot);
#else
	dl_iterate_phdr([](dl_phdr_info* info, size_t, void*) -> int {
		if (!info->dlpi_name || !*info->dlpi_name)
			return 0;
		void* module = dlopen(info->dlpi_name, RTLD_LAZY | RTLD_NOLOAD);
		if (!module)
			return 0;
		void* symbol = dlsym(module, ConnectSymbol);
		Dl_info owner{};
		// dlsym also searches dependencies. Accept only the exporting image.
		const bool found = symbol && dladdr(symbol, &owner) &&
			owner.dli_fbase == reinterpret_cast<void*>(info->dlpi_addr) &&
			TryConnect(reinterpret_cast<Connect>(symbol));
		dlclose(module);
		return found ? 1 : 0;
	}, nullptr);
#endif
}

void ConnectIfAvailable()
{
	if (core || !host.address)
		return;
#ifndef EBOT_BRIDGE_TEST
	const auto now = Clock::now();
	if (now < nextLookup)
		return;
	nextLookup = now + std::chrono::seconds(1);
#endif
	FindCore();
}

template<NativeId id, Cell failure>
Cell Invoke(Vm* vm, Cell* args)
{
	ConnectIfAvailable();
	return core ? core->invoke(id, vm, args) : failure;
}

NativeInfo natives[] = {
#define NATIVE_ENTRY(name, required, maximum, failure) {#name, &Invoke<NativeId::name, failure>},
	EBOT_AMXX_NATIVES(NATIVE_ENTRY)
#undef NATIVE_ENTRY
	{nullptr, nullptr}
};

void ClearForwards()
{
	for (auto& forward : forwards)
		forward.id = -1;
	if (core)
		core->clearScripts();
}
}

AMXX_EXPORT int AMXX_Query(int* version, Amxx::ModuleInfo* info)
{
	if (!version || !info)
		return InvalidParameter;
	if (*version != InterfaceVersion)
	{
		*version = InterfaceVersion;
		return InterfaceMismatch;
	}
	*info = Amxx::ModuleInfo{"E-Bot AMXX Bridge", PRODUCT_AUTHOR, PRODUCT_VERSION, 0, "ebot", "ebot", ""};
	return Ok;
}

AMXX_EXPORT int AMXX_Attach(Amxx::RequestFunction request)
{
	if (!request)
		return InvalidParameter;
	const auto addNatives = reinterpret_cast<int (*)(Amxx::NativeInfo*)>(request("AddNatives"));
	const auto address = reinterpret_cast<Amxx::Cell* (*)(Amxx::Vm*, Amxx::Cell)>(request("GetAmxAddr"));
	if (!address || !addNatives || !addNatives(natives))
		return MissingFunction;

	host = Host{address, reinterpret_cast<int (*)(const Amxx::Vm*)>(request("FindAmxScriptByAmx")),
		&Emit, &Disconnected};
	registerForward = reinterpret_cast<Amxx::RegisterForward>(request("RegisterForward"));
	executeForward = reinterpret_cast<Amxx::ExecuteForward>(request("ExecuteForward"));
	prepareArray = reinterpret_cast<Amxx::Cell (*)(Amxx::Cell*, unsigned)>(request("PrepareCellArray"));
	nextLookup = Clock::time_point{};
	ConnectIfAvailable();
	return Ok;
}

AMXX_EXPORT int AMXX_Detach()
{
	if (core)
		core->detach();
	Disconnected();
	host = Host{};
	for (auto& forward : forwards)
		forward.id = -1;
	registerForward = nullptr;
	executeForward = nullptr;
	prepareArray = nullptr;
	return Ok;
}

AMXX_EXPORT void AMXX_PluginsUnloading()
{
	ClearForwards();
}

AMXX_EXPORT void AMXX_PluginsLoaded()
{
	nextLookup = Clock::time_point{};
	ConnectIfAvailable();
	if (!registerForward || !executeForward)
		return;
	for (auto& forward : forwards)
	{
		if (forward.id >= 0)
			continue;
		if (forward.array)
		{
			if (prepareArray)
				forward.id = registerForward(forward.name, IgnoreReturn, CellParam, CellParam, ArrayParam, EndParams);
		}
		else if (forward.cells == 1)
			forward.id = registerForward(forward.name, IgnoreReturn, CellParam, EndParams);
		else if (forward.cells == 2)
			forward.id = registerForward(forward.name, IgnoreReturn, CellParam, CellParam, EndParams);
		else
			forward.id = registerForward(forward.name, IgnoreReturn, CellParam, CellParam, CellParam, EndParams);
	}
}
