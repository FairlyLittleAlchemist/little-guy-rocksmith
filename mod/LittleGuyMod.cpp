// An external mod for RSMods (github.com/Lovrom8/RSMods, DLL/ExternalMods). stdafx.h is included by its build.
#include "LittleGuyMod.hpp"

#include <tlhelp32.h>
#include <atomic>
#include <cstring>
#include <share.h>

#include "SongTuning.hpp"
#include "chords.h"
#include "hand.h"
#include "shared.h"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "LittleGuyEnabled"; // the setup recognises this DLL by this word
	constexpr char kVerdict[] = "LittleGuyVerdict";
	constexpr char kOverlay[] = "LittleGuyOverlay";
	constexpr char kRecord[] = "LittleGuyRecord";

	// The game's note check, Sept 2022 Remastered: (det, int expected[6], flag, frameOffset), answer in AL.
	// Address from RocksmithAudioBridge (MIT). Watched with hardware breakpoints; no game code is modified.
	constexpr uintptr_t kImageBase = 0x400000;
	constexpr uintptr_t kCheckVa = 0x4E7B30;
	constexpr uint8_t kCheckBytes[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x64, 0x0A, 0x00, 0x00 };
	constexpr uintptr_t kSongRootRva = 0x00F5F62C;
	constexpr DWORD kHoldMs = 150; // a note heard this recently counts, so a strum need not land all at once

	std::atomic<bool> g_active{ false }, g_useOurs{ false }, g_overlay{ true }, g_stop{ false };
	std::atomic<bool> g_record{ false };

	littleguy::Shared* g_shared = nullptr;
	uintptr_t g_base = 0, g_check = 0;
	std::thread g_worker;

	struct Record {
		std::atomic<bool> ready{ false };
		float songTime;
		int notes[6];
		int game, ours; // ours: -1 = no opinion (helper not running or no usable notes)
		char heard[96];
	};
	constexpr unsigned kSlots = 1u << 12;
	Record g_log[kSlots];
	std::atomic<unsigned> g_logHead{ 0 };

	std::atomic<int> g_wanted[6]; // the game's latest request, for the diagram
	std::atomic<DWORD> g_wantedAt{ 0 };
	std::atomic<int> g_open[6] = { 40, 45, 50, 55, 59, 64 }; // the song's open strings (MIDI), low E first

	__declspec(thread) int t_notes[6];
	__declspec(thread) uintptr_t t_stack;

	bool HelperAlive() {
		return g_shared && g_shared->alive && GetTickCount() - g_shared->alive < 1000;
	}

	// Writes the MIDI numbers heard recently and returns how many.
	int HeardText(char* out, size_t size) {
		const DWORD now = GetTickCount();
		int count = 0;
		size_t used = 0;
		if (size) out[0] = 0;
		for (int i = 0; i < littleguy::kNotes; ++i) {
			const DWORD at = g_shared->heard[i];
			if (!at || now - at >= kHoldMs) continue;
			++count;
			if (used + 5 < size) used += sprintf_s(out + used, size - used, "%d ", i + 21);
		}
		return count;
	}

	hand::Tuning OpenStrings() {
		hand::Tuning t;
		for (int k = 0; k < 6; ++k) t.open[k] = g_open[k].load();
		return t;
	}

	// The game's notes as frets. False if there are none, or one that this tuning does not have.
	bool ToPosition(const int* notes, const hand::Tuning& tuning, hand::Position& out) {
		bool any = false;
		for (int k = 0; k < 6; ++k) {
			if (notes[k] < 21 || notes[k] > 108) continue;
			const int fret = notes[k] - tuning.open[k];
			if (fret < 0 || fret > hand::kFrets) return false;
			out.fret[k] = fret;
			any = true;
		}
		return any;
	}

	// The hand position that explains best what he hears, near the one the game wants.
	hand::Position Heard(const hand::Position& wanted, const hand::Tuning& tuning) {
		float sure[littleguy::kNotes];
		for (int i = 0; i < littleguy::kNotes; ++i) sure[i] = g_shared->sure[i];
		return hand::Listener(sure, tuning).best(wanted);
	}

	// 1 = the wanted notes are part of that position, 0 = not, -1 = no opinion (the game's own answer stays).
	int Judge(const int* notes) {
		const hand::Tuning tuning = OpenStrings();
		hand::Position wanted;
		if (!ToPosition(notes, tuning, wanted)) return -1;
		return hand::holds(Heard(wanted, tuning), wanted, tuning) ? 1 : 0;
	}

	float SongTime() {
		__try {
			const uintptr_t root = *reinterpret_cast<uintptr_t*>(g_base + kSongRootRva);
			const uintptr_t song = *reinterpret_cast<uintptr_t*>(root + 0xB0);
			return *reinterpret_cast<float*>(song + 0x3B4);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { return -1.0f; }
	}

	void OnReturn(CONTEXT* c) {
		const int game = c->Eax & 1;
		char text[96] = "";
		int ours = -1;
		if (HelperAlive()) {
			HeardText(text, sizeof(text));
			ours = Judge(t_notes);
		}
		if (g_useOurs.load() && ours >= 0) c->Eax = (c->Eax & ~0xFFu) | static_cast<unsigned>(ours);

		for (int i = 0; i < 6; ++i) g_wanted[i].store(t_notes[i]);
		g_wantedAt.store(GetTickCount());

		Record& r = g_log[g_logHead.fetch_add(1) % kSlots];
		if (r.ready.load()) return; // writer is behind; drop
		r.songTime = SongTime();
		memcpy(r.notes, t_notes, sizeof(r.notes));
		r.game = game;
		r.ours = ours;
		memcpy(r.heard, text, sizeof(r.heard));
		r.ready.store(true);
	}

	LONG CALLBACK Handler(EXCEPTION_POINTERS* e) {
		if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
		CONTEXT* c = e->ContextRecord;
		if ((c->Dr6 & 1) && c->Eip == g_check) {
			if (g_active.load()) {
				__try {
					const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(c->Esp);
					memcpy(t_notes, reinterpret_cast<const int*>(sp[2]), sizeof(t_notes));
					t_stack = c->Esp;
					c->Dr2 = static_cast<DWORD>(sp[0]); // catch the return
					c->Dr7 |= 1u << 4;
				}
				__except (EXCEPTION_EXECUTE_HANDLER) { t_stack = 0; }
			}
		}
		else if ((c->Dr6 & 4) && c->Dr2 && c->Eip == c->Dr2) {
			if (t_stack && c->Esp > t_stack) { // only the matching frame
				if (g_active.load()) OnReturn(c);
				t_stack = 0;
				c->Dr7 &= ~(1u << 4);
			}
		}
		else return EXCEPTION_CONTINUE_SEARCH;
		c->Dr6 = 0;
		c->EFlags |= 0x10000; // resume flag
		return EXCEPTION_CONTINUE_EXECUTION;
	}

	void ArmThreads() {
		HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		if (snap == INVALID_HANDLE_VALUE) return;
		THREADENTRY32 te = { sizeof(te) };
		for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
			if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
			HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID);
			if (!t) continue;
			if (SuspendThread(t) != static_cast<DWORD>(-1)) {
				CONTEXT c = {};
				c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
				if (GetThreadContext(t, &c) && c.Dr0 != g_check) {
					c.Dr0 = static_cast<DWORD>(g_check);
					c.Dr7 |= 0x1;
					c.Dr7 &= ~0x000F0000u; // DR0: execute, 1 byte
					SetThreadContext(t, &c);
				}
				ResumeThread(t);
			}
			CloseHandle(t);
		}
		CloseHandle(snap);
	}

	// Guitar input, copied from RS_ASIO's capture client on its way to the game (48 kHz, 2 ch, 32-bit).
	using GetBuffer_t = HRESULT(__stdcall*)(void*, BYTE**, UINT32*, DWORD*, UINT64*, UINT64*);
	GetBuffer_t g_getBuffer = nullptr;
	void* volatile g_client = nullptr;

	HRESULT __stdcall HookGetBuffer(void* self, BYTE** data, UINT32* frames, DWORD* flags, UINT64* pos, UINT64* qpc) {
		const HRESULT hr = g_getBuffer(self, data, frames, flags, pos, qpc);
		if (hr != S_OK || !g_active.load() || !data || !*data || !frames) return hr;
		InterlockedCompareExchangePointer(&g_client, self, nullptr);
		if (g_client != self) return hr;
		const bool silent = flags && (*flags & 2 /* AUDCLNT_BUFFERFLAGS_SILENT */);
		const int32_t* in = reinterpret_cast<const int32_t*>(*data);
		static double energy[2] = {};
		static int channel = 0;
		double now[2] = {};
		for (UINT32 i = 0; i < *frames * 2; ++i) {
			const double v = in[i] / 2147483648.0;
			now[i & 1] += v * v;
		}
		for (int ch = 0; ch < 2; ++ch) energy[ch] = energy[ch] * 0.99 + now[ch] * 0.01;
		if (energy[1 - channel] > energy[channel] * 4) channel = 1 - channel; // follow the guitar's channel
		uint32_t at = g_shared->written;
		for (UINT32 i = 0; i < *frames; ++i, ++at)
			g_shared->audio[at % littleguy::kRing] = silent ? 0.0f : static_cast<float>(in[i * 2 + channel] / 2147483648.0);
		MemoryBarrier();
		g_shared->written = at;
		return hr;
	}

	// MSVC RTTI: type name -> type descriptor -> complete object locator -> vtable.
	void** FindVtable(HMODULE module, const char* typeName) {
		auto* base = reinterpret_cast<uint8_t*>(module);
		auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
		const uint32_t size = nt->OptionalHeader.SizeOfImage;
		const size_t length = strlen(typeName) + 1;
		auto readable = [](const uint8_t* p) {
			MEMORY_BASIC_INFORMATION m;
			return VirtualQuery(p, &m, sizeof(m)) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));
		};
		uint32_t descriptor = 0, locator = 0;
		for (uint32_t page = 0; page < size && !descriptor; page += 0x1000) {
			if (!readable(base + page)) continue;
			for (uint32_t i = page; i < page + 0x1000 && i + length <= size; i += 4)
				if (base[i] == '.' && memcmp(base + i, typeName, length) == 0) {
					descriptor = reinterpret_cast<uint32_t>(base + i - 8);
					break;
				}
		}
		if (!descriptor) return nullptr;
		for (int pass = 0; pass < 2; ++pass) {
			for (uint32_t page = 0; page < size; page += 0x1000) {
				if (!readable(base + page)) continue;
				auto* words = reinterpret_cast<uint32_t*>(base + page);
				for (uint32_t i = 0; i < 0x400; ++i) {
					if (pass == 0) {
						if (i >= 3 && words[i] == descriptor && words[i - 3] == 0 && words[i - 2] == 0)
							locator = reinterpret_cast<uint32_t>(&words[i - 3]);
					}
					else if (words[i] == locator)
						return reinterpret_cast<void**>(&words[i + 1]);
				}
			}
			if (!locator) break;
		}
		return nullptr;
	}

	bool HookCapture() {
		const HMODULE rsAsio = GetModuleHandleA("RS_ASIO.dll");
		if (!rsAsio) return false;
		void** vtable = FindVtable(rsAsio, ".?AVRSAsioAudioCaptureClient@@");
		DWORD old = 0;
		if (!vtable || !VirtualProtect(&vtable[3], sizeof(void*), PAGE_READWRITE, &old)) return false;
		g_getBuffer = reinterpret_cast<GetBuffer_t>(vtable[3]);
		InterlockedExchangePointer(&vtable[3], reinterpret_cast<void*>(&HookGetBuffer));
		VirtualProtect(&vtable[3], sizeof(void*), old, &old);
		g_shared->sampleRate = 48000;
		return true;
	}

	std::filesystem::path GameFolder() {
		wchar_t exe[MAX_PATH];
		GetModuleFileNameW(nullptr, exe, MAX_PATH);
		return std::filesystem::path(exe).parent_path();
	}

	bool StartHelper(PROCESS_INFORMATION& pi) {
		const std::filesystem::path helper = GameFolder() / L"LittleGuy" / L"LittleGuy.exe";
		std::wstring command = L"\"" + helper.wstring() + L"\" --listen " + std::to_wstring(GetCurrentProcessId());
		STARTUPINFOW si = { sizeof(si) };
		return CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
			nullptr, &si, &pi) != FALSE;
	}

	bool CheckPresent() {
		__try { return memcmp(reinterpret_cast<const void*>(g_check), kCheckBytes, sizeof(kCheckBytes)) == 0; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return false; }
	}

	void Work() {
		wchar_t name[64];
		littleguy::MappingName(name, 64, GetCurrentProcessId());
		const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
			sizeof(littleguy::Shared), name);
		auto* shared = mapping ? static_cast<littleguy::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0)) : nullptr;
		if (!shared) return;
		shared->version = littleguy::kVersion;
		g_shared = shared;

		g_base = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
		g_check = g_base + (kCheckVa - kImageBase);
		PROCESS_INFORMATION helper = {};
		const bool started = StartHelper(helper);
		const PVOID handler = AddVectoredExceptionHandler(1, Handler);
		FILE* csv = nullptr; // only when the player wants a record

		unsigned tail = 0;
		bool hooked = false, checked = false, matches = false;
		DWORD lastArm = 0;
		while (!g_stop.load()) {
			shared->record = g_record.load();
			if (g_record.load() && !csv) {
				csv = _wfsopen((GameFolder() / L"LittleGuy" / L"matches.csv").c_str(), L"a", _SH_DENYWR);
				if (csv) fprintf(csv, "# started, Little guy %s\ntick,song_time,n0,n1,n2,n3,n4,n5,game,ours,heard\n", started ? "launched" : "FAILED to launch");
			}
			if (g_active.load()) {
				if (!hooked) hooked = HookCapture();
				if (GetTickCount() - lastArm > 1000) { // new threads appear during loading
					lastArm = GetTickCount();
					if (const auto tuning = SongTuning::GetCurrentTuning())
						for (int k = 0; k < 6; ++k) g_open[k].store(hand::Tuning().open[k] + static_cast<int8_t>((*tuning)[k]));
					// The code is unpacked at run time, so look for the expected bytes until they appear.
					matches = CheckPresent();
					if (matches) {
						if (!checked && csv) fprintf(csv, "# game check found\n");
						checked = true;
						ArmThreads();
					}
				}
			}
			while (tail != g_logHead.load()) {
				Record& r = g_log[tail % kSlots];
				if (!r.ready.load()) break;
				if (csv) fprintf(csv, "%lu,%.3f,%d,%d,%d,%d,%d,%d,%d,%d,%s\n", GetTickCount(), r.songTime, r.notes[0],
					r.notes[1], r.notes[2], r.notes[3], r.notes[4], r.notes[5], r.game, r.ours, r.heard);
				r.ready.store(false);
				++tail;
			}
			if (csv) fflush(csv);
			Sleep(30);
		}
		(void)handler; // stays installed: armed threads must still be resumed past the breakpoint
		if (csv) fclose(csv);
		if (helper.hProcess) { CloseHandle(helper.hThread); CloseHandle(helper.hProcess); }
	}
}

namespace {
	const char* const kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

	std::string NoteName(int midi) { return std::string(kNames[midi % 12]) + std::to_string(midi / 12 - 1); }

	// frets[k] < 0 = string not used. missing[k] draws that string's note in red.
	void Diagram(ImDrawList* draw, ImVec2 at, float s, const char* title, const int (&frets)[6], const bool (&missing)[6],
		const std::string& under) {
		const ImU32 ink = IM_COL32(235, 235, 235, 220), red = IM_COL32(255, 80, 70, 255), green = IM_COL32(50, 230, 100, 255);
		draw->AddRectFilled(at, ImVec2(at.x + 190 * s, at.y + 232 * s), IM_COL32(0, 0, 0, 225), 6.0f);
		draw->AddText(ImVec2(at.x + 12 * s, at.y + 6 * s), IM_COL32(255, 200, 80, 255), title);
		int lo = 99, hi = 0;
		for (int f : frets)
			if (f > 0) { lo = std::min(lo, f); hi = std::max(hi, f); }
		const int base = hi <= 4 ? 1 : lo;
		const float x0 = at.x + 38 * s, y0 = at.y + 50 * s, dx = 26 * s, dy = 34 * s;
		for (int k = 0; k < 6; ++k)
			draw->AddLine(ImVec2(x0 + k * dx, y0), ImVec2(x0 + k * dx, y0 + dy * 4), ink, 2.0f);
		for (int f = 0; f <= 4; ++f)
			draw->AddLine(ImVec2(x0, y0 + f * dy), ImVec2(x0 + dx * 5, y0 + f * dy), ink, f == 0 && base == 1 ? 6.0f : 2.0f);
		if (base > 1)
			draw->AddText(ImVec2(at.x + 6 * s, y0 + 8 * s), ink, (std::to_string(base) + "fr").c_str());
		for (int k = 0; k < 6; ++k) {
			const float x = x0 + k * dx;
			if (frets[k] <= 0) {
				draw->AddText(ImVec2(x - 4 * s, at.y + 27 * s), frets[k] < 0 || missing[k] ? red : green,
					frets[k] < 0 ? "X" : "O");
				continue;
			}
			if (frets[k] - base > 3) continue;
			draw->AddCircleFilled(ImVec2(x, y0 + (frets[k] - base + 0.5f) * dy), 10 * s, missing[k] ? red : green);
		}
		draw->AddText(ImVec2(at.x + 12 * s, at.y + 200 * s), ink, under.c_str());
	}

	void Diagrams() {
		const DWORD now = GetTickCount(), asked = g_wantedAt.load();
		const hand::Tuning tuning = OpenStrings();
		int notes[6];
		for (int k = 0; k < 6; ++k) notes[k] = g_wanted[k].load();
		hand::Position wanted;
		const bool asking = asked && now - asked < 3000 && ToPosition(notes, tuning, wanted);

		// What he hears, kept a moment so it can be read.
		static hand::Position shown;
		static std::vector<int> shownNotes;
		static DWORD shownAt = 0;
		std::vector<int> ringing;
		for (int i = 0; i < littleguy::kNotes; ++i) {
			const DWORD at = g_shared->heard[i];
			if (at && now - at < kHoldMs) ringing.push_back(i + 21);
		}
		if (!ringing.empty()) {
			shownAt = now;
			shown = hand::Position();
			if (asking) {
				shown = Heard(wanted, tuning);
				ringing.clear();
				for (int k = 0; k < 6; ++k)
					if (shown.fret[k] >= 0) ringing.push_back(tuning.open[k] + shown.fret[k]);
			}
			else {
				const chords::Shape shape = chords::shape(ringing, tuning.open);
				std::copy(shape.fret, shape.fret + 6, shown.fret);
			}
			shownNotes = ringing;
		}
		else if (now - shownAt > 1500) shownNotes.clear();

		ImDrawList* draw = ImGui::GetForegroundDrawList();
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const float s = std::max(1.0f, screen.y / 900.0f);
		const ImVec2 heardAt(screen.x - 200 * s, screen.y * 0.38f), wantedAt(heardAt.x - 200 * s, heardAt.y);
		const auto names = [](const std::vector<int>& all) {
			std::string text;
			for (int note : all) text += NoteName(note) + " ";
			return text;
		};
		// Is the note on this string of one position also somewhere in the other?
		const auto in = [&](const hand::Position& other, int k, int fret) {
			hand::Position single;
			single.fret[k] = fret;
			return hand::holds(other, single, tuning);
		};
		bool red[6] = {};
		if (asking) {
			std::vector<int> all;
			for (int k = 0; k < 6; ++k) {
				if (wanted.fret[k] < 0) continue;
				red[k] = shownNotes.empty() || !in(shown, k, wanted.fret[k]);
				all.push_back(tuning.open[k] + wanted.fret[k]);
			}
			Diagram(draw, wantedAt, s, "GAME WANTS (red = not heard)", wanted.fret, red, names(all));
		}
		if (!shownNotes.empty()) {
			for (int k = 0; k < 6; ++k) red[k] = asking && shown.fret[k] >= 0 && !in(wanted, k, shown.fret[k]);
			Diagram(draw, heardAt, s, asking ? "HE HEARS (red = extra)" : "HE HEARS", shown.fret, red, names(shownNotes));
		}
	}
}

SettingDefs LittleGuyMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, kEnabled, "Little guy: listen to my guitar", "Toggle Switches", "Toggle Switches", "on")
			.Hint("A tiny note detector listens to your guitar and shows what it hears. Needs RS ASIO.")
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::EnumChoice(kVerdict, "Toggle Switches", kVerdict, "Little guy: who judges notes", "the game",
			{ "the game", "Little guy" }, "Toggle Switches",
			"the game: Rocksmith judges as usual and Little guy only shows what he hears.\n"
			"Little guy: his answer counts. A chord passes when it explains best what he hears.")
			.WithVisibleWhen(kEnabled).Heading(Framework::SettingHeading::Audio),
		SettingDef::Toggle(kOverlay, kOverlay, "Little guy: show what he hears", "Toggle Switches", "Toggle Switches", "on")
			.WithVisibleWhen(kEnabled).Heading(Framework::SettingHeading::Audio),
		SettingDef::Toggle(kRecord, kRecord, "Little guy: record my playing for testing", "Toggle Switches", "Toggle Switches", "off")
			.Hint("Keeps up to ten minutes of your guitar (heard.wav) and every answer (matches.csv) in the game's LittleGuy folder. Nothing is sent anywhere.")
			.WithVisibleWhen(kEnabled).Heading(Framework::SettingHeading::Audio),
	};
}

bool LittleGuyMod::IsEnabled(const ModContext& context) const {
	return context.IsOn(kEnabled);
}

void LittleGuyMod::Apply(const ModContext& context) {
	g_useOurs.store(context.Value(kVerdict) == "Little guy");
	g_record.store(context.IsOn(kRecord));
	g_overlay.store(context.IsOn(kOverlay));
}

void LittleGuyMod::OnInitialize(ModContext& context) {
	Apply(context);
	context.Menu().RegisterOverlay("little-guy", 0, [this] { DrawOverlay(); });
}

void LittleGuyMod::OnEnabled(ModContext& context) {
	Apply(context);
	g_active.store(true);
	if (!g_worker.joinable()) g_worker = std::thread(Work);
}

void LittleGuyMod::OnDisabled(ModContext&) {
	g_active.store(false);
}

void LittleGuyMod::OnSettingsChanged(ModContext& context) {
	Apply(context);
}

void LittleGuyMod::OnShutdown(ModContext&) {
	g_active.store(false);
	g_stop.store(true);
	if (g_worker.joinable()) g_worker.join();
}

void LittleGuyMod::DrawOverlay() {
	if (!g_overlay.load() || !g_shared) return;
	std::string text = g_useOurs.load() ? "Little guy judges: " : "Little guy hears: ";
	if (!HelperAlive()) text += g_shared->sampleRate ? "(not running)" : "waiting for guitar";
	else {
		const DWORD now = GetTickCount();
		for (int i = 0; i < littleguy::kNotes; ++i) {
			const DWORD at = g_shared->heard[i];
			if (at && now - at < kHoldMs) text += NoteName(i + 21) + " ";
		}
	}
	Diagrams();
	ImDrawList* draw = ImGui::GetForegroundDrawList();
	const ImVec2 at(10.0f, ImGui::GetIO().DisplaySize.y - 30.0f);
	draw->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 220), text.c_str());
	draw->AddText(at, IM_COL32(255, 200, 80, 255), text.c_str());
}

static Framework::ModRegistrar<LittleGuyMod> _littleGuyModReg;
