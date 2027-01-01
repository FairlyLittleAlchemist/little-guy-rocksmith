// An external mod for RSMods (github.com/Lovrom8/RSMods, DLL/ExternalMods). stdafx.h is included by its build.
#include "LittleGuyMod.hpp"

#include <tlhelp32.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <share.h>

#include "SongSession.hpp"
#include "SongTuning.hpp"
#include "box.h"
#include "chords.h"
#include "fingers.h"
#include "hand.h"
#include "shared.h"
#include "song.h"
#include "strum.h"
#include "place.h"
#include "tuned.h"

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	constexpr char kEnabled[] = "LittleGuyEnabled"; // the setup recognises this DLL by this word
	constexpr char kVerdict[] = "LittleGuyVerdict";
	constexpr char kOverlay[] = "LittleGuyOverlay";
	constexpr char kRecord[] = "LittleGuyRecord";
	constexpr char kWaitFor[] = "LittleGuyAnswerTime";
	constexpr char kSize[] = "LittleGuyBoxSize";
	constexpr char kAcross[] = "LittleGuyBoxAcross";
	constexpr char kDown[] = "LittleGuyBoxDown";

	// The game's note check, Sept 2022 Remastered: (det, int expected[6], flag, frameOffset), answer in AL.
	// Address from RocksmithAudioBridge (MIT). Watched with hardware breakpoints; no game code is modified.
	constexpr uintptr_t kImageBase = 0x400000;
	constexpr uintptr_t kCheckVa = 0x4E7B30;
	constexpr uint8_t kCheckBytes[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x64, 0x0A, 0x00, 0x00 };
	// The other judge, which lessons ask all the time: (det, int notes[], count, frameOffset, flag), is this chord sounding now?
	constexpr uintptr_t kChordVa = 0x4E6E90;
	constexpr uint8_t kChordBytes[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x70, 0x0A, 0x00, 0x00 };
	constexpr uintptr_t kSongRootRva = 0x00F5F62C;
	constexpr DWORD kHoldMs = 150; // a note heard this recently counts, so a strum need not land all at once

	std::atomic<bool> g_active{ false }, g_useOurs{ true }, g_overlay{ true }, g_stop{ false };
	std::atomic<bool> g_record{ false };
	std::atomic<int> g_across{ 100 }, g_down{ 50 }; // where the box is, in percent of the screen
	std::atomic<DWORD> g_movedAt{ 0 };              // when that was last changed, to show it for a moment
	std::atomic<float> g_size{ 1.0f };
	std::atomic<uint32_t> g_wait{ 1 }; // how long he may listen on before he answers

	littleguy::Shared* g_shared = nullptr;
	uintptr_t g_base = 0, g_check = 0, g_chord = 0; // g_chord 0 = not found, then the game judges lessons itself
	std::thread& g_worker = *new std::thread; // never cleaned up: if the game quits without stopping the mods, that would end in a crash

	struct Record {
		std::atomic<bool> ready{ false };
		float songTime;
		int notes[6];
		int game, ours; // ours: -1 = no opinion (helper not running or no usable notes)
		int sounds;     // his answer before the one-strum rule
		float noteTime; // the song's time of the note, or a huge negative number
		char heard[96];
	};
	constexpr unsigned kSlots = 1u << 12;
	Record g_log[kSlots];
	std::atomic<unsigned> g_logHead{ 0 };

	struct Question { // what the game last wanted played
		int notes[6] = {};
		hand::Position frets;
		song::Chord chord{};          // from the song, if named
		bool named = false;           // is it a chord of the song?
		bool games = false;           // a slide, bend, hammer-on or pull-off: Rocksmith judges it
		float noteTime = -1e9f;       // when the song wants it, if known
		DWORD at = 0, since = 0, hitAt = 0; // last asked, first asked, when it was right
		unsigned number = 0;
		bool lesson = false; // a lesson waits until this sounds for a moment
		bool heard = false, rings = false, game = false; // did he hear it, was it refused as only ringing, did Rocksmith say yes
		char last[96] = "";                               // what he heard at the last answer
	};
	SRWLOCK g_lock = SRWLOCK_INIT; // for the four below
	Question g_question;
	strum::Payments g_payments;
	std::shared_ptr<const song::Song> g_song; // none = he works without it
	strum::Turn g_turn;
	std::atomic<int> g_open[6] = { 40, 45, 50, 55, 59, 64 }; // the song's open strings (MIDI), low E first

	__declspec(thread) int t_notes[6];
	__declspec(thread) int t_count;
	__declspec(thread) bool t_chord;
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

	struct Answer { // what he handed over
		float sure[littleguy::kNotes];
		bool told[littleguy::kNotes], any;
		uint32_t number;
	};

	Answer Take() {
		Answer a;
		uint32_t told[3];
		for (int tries = 0; tries < 50; ++tries) { // a copy that was not changed half way
			a.number = g_shared->answers;
			MemoryBarrier();
			for (int i = 0; i < littleguy::kNotes; ++i) a.sure[i] = g_shared->sure[i];
			for (int i = 0; i < 3; ++i) told[i] = g_shared->told[i];
			MemoryBarrier();
			if (!(a.number & 1) && a.number == g_shared->answers) break;
			YieldProcessor();
		}
		for (int i = 0; i < littleguy::kNotes; ++i) a.told[i] = told[i / 32] >> (i % 32) & 1;
		a.any = told[0] || told[1] || told[2];
		return a;
	}

	// The hand position that explains best what he hears, near the one the game wants.
	hand::Position Heard(const Answer& a, const hand::Position& wanted, const hand::Tuning& tuning) {
		return hand::Listener(a.sure, tuning, static_cast<int>(g_wait.load()), a.any ? a.told : nullptr).best(wanted);
	}
	hand::Position Heard(const hand::Position& wanted, const hand::Tuning& tuning) { return Heard(Take(), wanted, tuning); }

	// 1 = the wanted notes are part of that position, 0 = not, -1 = no opinion (the game's own answer stays).
	int Sounds(const int* notes) {
		static __declspec(thread) struct { int notes[6]; uint32_t number; int answer; bool known; } t_last; // it often asks the same again before he has heard more
		if (t_last.known && t_last.number == g_shared->answers && !memcmp(t_last.notes, notes, sizeof(t_last.notes))) return t_last.answer;
		const hand::Tuning tuning = OpenStrings();
		hand::Position wanted;
		if (!ToPosition(notes, tuning, wanted)) return -1;
		const Answer a = Take();
		const int answer = hand::holds(Heard(a, wanted, tuning), wanted, tuning) ? 1 : 0;
		memcpy(t_last.notes, notes, sizeof(t_last.notes));
		t_last.number = a.number;
		t_last.answer = answer;
		t_last.known = true;
		return answer;
	}

	// Finds the question in the song and applies the one-strum rule. sounds: his answer so far. Returns the answer that counts.
	int Settle(const int* asked, int sounds, int game, float time, const char* text, float& noteTime) {
		const DWORD now = GetTickCount();
		int notes[6];
		for (int k = 0; k < 6; ++k) notes[k] = asked[k] < 21 || asked[k] > 108 ? 0 : asked[k];
		hand::Position frets;
		const bool playable = ToPosition(notes, OpenStrings(), frets);
		uint32_t began[littleguy::kNotes], struck[littleguy::kStrikes];
		for (int i = 0; i < littleguy::kNotes; ++i) began[i] = g_shared->began[i];
		const uint32_t strikes = g_shared->strikes;
		MemoryBarrier();
		for (uint32_t i = 0; i < littleguy::kStrikes; ++i) struck[i] = g_shared->struck[i];

		AcquireSRWLockExclusive(&g_lock);
		Question& q = g_question;
		const song::Note* note = g_song && playable ? g_song->find(frets.fret, time) : nullptr;
		if (note) noteTime = note->time;
		// After a miss it tries the neighbours of the chord. That is its own business, not something to play.
		const bool neighbour = !note && q.at && now - q.at < 100 && strum::slid(q.notes, notes);
		const bool games = note ? (note->mask & song::kGame) != 0 : g_song && playable && !neighbour && g_song->moving(frets.fret, time);
		int verdict = games ? -1 : sounds;
		bool rings = false;
		if (playable && !neighbour) {
			if (sounds >= 0 && (!games || game == 1)) {
				const bool excused = !note || note->mask & song::kNoStrum || g_turn.excused(note->time, now);
				bool on[littleguy::kNotes] = {};
				for (int n : notes) if (n) on[n - 21] = true;
				uint32_t bits[3];
				littleguy::Bits(on, bits);
				const bool counts = g_payments.ask(bits, now, games || sounds == 1, excused || games, began, struck, strikes); // what the game accepted has paid too
				if (!games) verdict = counts ? 1 : 0;
				rings = !games && !counts && sounds == 1;
				if (rings) g_turn.refused(note->time, now);
			}
			if (verdict == 0 && game == 1 && g_turn.waiting(now)) verdict = 1; // the song waits for the player: either yes will do
			const bool same = q.at && !memcmp(q.notes, notes, sizeof(notes)) && (note ? note->time == q.noteTime : !q.hitAt && now - q.at < 400);
			if (!same && (note || !q.lesson || now - q.at > 1000)) { // a lesson also asks for strings that must be silent
				const unsigned number = q.number + 1;
				q = Question();
				memcpy(q.notes, notes, sizeof(notes));
				q.frets = frets;
				q.number = number;
				q.since = now;
				q.games = games;
				if (note) {
					q.noteTime = note->time;
					if (note->chord >= 0) { q.chord = g_song->chords[note->chord]; q.named = true; }
				}
			}
			if (memcmp(q.notes, notes, sizeof(notes))) { ReleaseSRWLockExclusive(&g_lock); return verdict; }
			q.at = now;
			q.heard |= sounds == 1;
			q.rings |= rings;
			q.game |= game == 1;
			memcpy(q.last, text, sizeof(q.last));
			if (!q.hitAt && (g_useOurs.load() && verdict >= 0 ? verdict == 1 : game == 1)) {
				q.hitAt = now;
				if (note) g_turn.hit(note->time);
			}
		}
		ReleaseSRWLockExclusive(&g_lock);
		return verdict;
	}

	// Keeps a copy of the song that is on. Looks once a second whether it is still the same one.
	void ReadSong() {
		static uint32_t seen[48] = {};
		static DWORD changed = 0;
		static int reads = 0;
		const auto& memory = MemUtil::LiveMemory();
		const auto chart = static_cast<uint32_t>(SongSession::GetChart());
		uint32_t now[48] = {}; // where its lists are: another song has them elsewhere
		if (chart) { now[0] = chart; if (!memory.ReadBytes(chart + 0x40, now + 1, 47 * 4)) now[0] = 0; }
		if (memcmp(seen, now, sizeof(now))) { memcpy(seen, now, sizeof(now)); changed = GetTickCount(); reads = 0; }
		else if (!now[0] || reads > 1 || (reads == 1 && GetTickCount() - changed < 4000)) return; // read again when it has settled
		++reads;
		auto song = std::make_shared<song::Song>();
		const bool good = now[0] && song::Read(memory, chart, *song) && chart == static_cast<uint32_t>(SongSession::GetChart());
		if (now[0]) LOG_INFO("(LITTLE GUY) song " << (good ? "read: " : "NOT read: ") << song->notes.size() << " notes in all levels, " << song->chords.size() << " chords" << std::endl);
		AcquireSRWLockExclusive(&g_lock);
		if (reads == 1) { g_payments.clear(); g_question.at = 0; g_turn.clear(); }
		std::shared_ptr<const song::Song> next = good ? std::shared_ptr<const song::Song>(song) : nullptr;
		g_song.swap(next);
		ReleaseSRWLockExclusive(&g_lock);
	}
	// Tells him what the game asks for. Only a hint: he learned with wrong ones too.
	void Tell(const int* notes) {
		bool on[littleguy::kNotes] = {};
		for (int k = 0; k < 6; ++k) if (notes[k] >= 21 && notes[k] <= 108) on[notes[k] - 21] = true;
		uint32_t bits[3];
		littleguy::Bits(on, bits);
		for (int i = 0; i < 3; ++i) g_shared->wanted[i] = bits[i];
		MemoryBarrier();
		const DWORD now = GetTickCount();
		g_shared->wantedAt = now ? now : 1;
	}

	float SongTime() {
		__try {
			const uintptr_t root = *reinterpret_cast<uintptr_t*>(g_base + kSongRootRva);
			const uintptr_t song = *reinterpret_cast<uintptr_t*>(root + 0xB0);
			return *reinterpret_cast<float*>(song + 0x3B4);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) { return -1.0f; }
	}

	// What the song has the hand do around now.
	bool SongHand(float time, hand::Position& out, const std::vector<int>* sounding = nullptr) {
		AcquireSRWLockShared(&g_lock);
		const song::Note* n = g_song && !sounding ? g_song->around(time) : nullptr;
		if (n) std::copy(n->fret, n->fret + 6, out.fret);
		const bool known = n || (g_song && sounding && g_song->hand(*sounding, OpenStrings().open, time, out.fret));
		ReleaseSRWLockShared(&g_lock);
		return known;
	}

	// A lesson asks the whole time whether its chord sounds, and wrong ones too, to say what is wrong. One hearing answers them all.
	void OnChordReturn(CONTEXT* c) {
		if (!HelperAlive()) return;
		const int game = c->Eax & 1;
		const hand::Tuning tuning = OpenStrings();
		const float time = SongTime();
		const DWORD now = GetTickCount();
		hand::Position song, there, asked;
		const std::vector<int> wanted(t_notes, t_notes + t_count);
		const bool known = SongHand(time, song);
		if (!place::on(wanted, tuning, SongHand(time, there, &wanted) ? &there : nullptr, asked)) return;

		AcquireSRWLockExclusive(&g_lock);
		const song::Note* note = g_song ? g_song->find(asked.fret, time, 1.0f) : nullptr; // is it the one the lesson is about?
		if (note) {
			int notes[6];
			for (int k = 0; k < 6; ++k) notes[k] = asked.fret[k] < 0 ? 0 : tuning.open[k] + asked.fret[k];
			if (littleguy::kTicket) Tell(notes);
			Question& q = g_question;
			if (!q.lesson || q.noteTime != note->time || now - q.at > 1000) {
				const unsigned number = q.number + 1;
				q = Question();
				q.number = number;
				q.lesson = true;
				q.since = now;
				q.noteTime = note->time;
				memcpy(q.notes, notes, sizeof(notes));
				q.frets = asked;
				if (note->chord >= 0) { q.chord = g_song->chords[note->chord]; q.named = true; }
			}
			q.at = now;
		}
		ReleaseSRWLockExclusive(&g_lock);

		static __declspec(thread) struct { uint32_t number; hand::Position from, heard; bool known; } t_heard;
		const Answer a = Take();
		const hand::Position from = known ? song : asked;
		if (!t_heard.known || t_heard.number != a.number || memcmp(&t_heard.from, &from, sizeof(from))) {
			t_heard.heard = Heard(a, from, tuning);
			t_heard.from = from;
			t_heard.number = a.number;
			t_heard.known = true;
		}
		const bool ours = hand::holds(t_heard.heard, asked, tuning);
		const bool verdict = g_useOurs.load() ? ours || (note && game) : game == 1; // for the right chord either yes will do
		if (g_useOurs.load()) c->Eax = (c->Eax & ~0xFFu) | (verdict ? 1u : 0u);
		if (!note) return;
		char text[96] = "";
		HeardText(text, sizeof(text));
		AcquireSRWLockExclusive(&g_lock);
		Question& q = g_question;
		if (q.lesson) {
			q.heard |= ours;
			q.game |= game == 1;
			if (verdict) q.hitAt = now;
			memcpy(q.last, text, sizeof(q.last));
		}
		ReleaseSRWLockExclusive(&g_lock);
	}

	void OnReturn(CONTEXT* c) {
		const int game = c->Eax & 1;
		char text[96] = "";
		int sounds = -1, ours = -1;
		float noteTime = -1e9f;
		const float time = SongTime();
		if (HelperAlive()) {
			if (littleguy::kTicket) Tell(t_notes);
			HeardText(text, sizeof(text));
			sounds = Sounds(t_notes);
			ours = Settle(t_notes, sounds, game, time, text, noteTime);
		}
		if (g_useOurs.load() && ours >= 0) c->Eax = (c->Eax & ~0xFFu) | static_cast<unsigned>(ours);

		Record& r = g_log[g_logHead.fetch_add(1) % kSlots];
		if (r.ready.load()) return; // writer is behind; drop
		r.songTime = time;
		r.sounds = sounds;
		r.noteTime = noteTime;
		memcpy(r.notes, t_notes, sizeof(r.notes));
		r.game = game;
		r.ours = ours;
		memcpy(r.heard, text, sizeof(r.heard));
		r.ready.store(true);
	}

	LONG CALLBACK Handler(EXCEPTION_POINTERS* e) {
		if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
		CONTEXT* c = e->ContextRecord;
		const bool chord = (c->Dr6 & 2) && g_chord && c->Eip == g_chord;
		if (chord || ((c->Dr6 & 1) && c->Eip == g_check)) {
			if (g_active.load()) {
				__try {
					const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(c->Esp);
					t_count = chord ? static_cast<int>(sp[3]) : 6;
					if (t_count < 1 || t_count > 6) { t_stack = 0; c->Dr6 = 0; c->EFlags |= 0x10000; return EXCEPTION_CONTINUE_EXECUTION; }
					memcpy(t_notes, reinterpret_cast<const int*>(sp[2]), t_count * sizeof(int));
					t_chord = chord;
					t_stack = c->Esp;
					c->Dr2 = static_cast<DWORD>(sp[0]); // catch the return
					c->Dr7 |= 1u << 4;
				}
				__except (EXCEPTION_EXECUTE_HANDLER) { t_stack = 0; }
			}
		}
		else if ((c->Dr6 & 4) && c->Dr2 && c->Eip == c->Dr2) {
			if (t_stack && c->Esp > t_stack) { // only the matching frame
				if (g_active.load()) { if (t_chord) OnChordReturn(c); else OnReturn(c); }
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
				if (GetThreadContext(t, &c) && (c.Dr0 != g_check || (g_chord && c.Dr1 != g_chord))) {
					c.Dr0 = static_cast<DWORD>(g_check);
					c.Dr7 |= 0x1;
					c.Dr7 &= ~0x000F0000u; // DR0: execute, 1 byte
					if (g_chord) {
						c.Dr1 = static_cast<DWORD>(g_chord);
						c.Dr7 |= 0x4;
						c.Dr7 &= ~0x00F00000u; // DR1: the same
					}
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

	// Looks once a second how the guitar is tuned, and remembers it for the next start.
	void LookAtTuning() {
		static tuned::Guitar guitar;
		static bool first = true;
		const auto file = GameFolder() / L"LittleGuy" / L"tuning.txt";
		const auto use = [](const char* from) {
			for (int k = 0; k < 6; ++k) g_open[k].store(hand::Tuning().open[k] + guitar.now[k]);
			LOG_INFO("(LITTLE GUY) tuning from " << from << ": " << tuned::write(guitar.now) << std::endl);
		};
		if (first) {
			first = false;
			char text[64] = "";
			if (FILE* f = _wfsopen(file.c_str(), L"r", _SH_DENYNO)) { if (!fgets(text, sizeof(text), f)) text[0] = 0; fclose(f); }
			if (const auto last = tuned::read(text)) { guitar.now = *last; use("last time"); }
		}
		std::optional<tuned::Offsets> tuner, song;
		const Tuning asked = SongTuning::GetTuningAtTuner(false);
		if (asked.lowE != Tuning().lowE) {
			const byte strings[] = { asked.lowE, asked.strA, asked.strD, asked.strG, asked.strB, asked.highE };
			tuner.emplace();
			for (int k = 0; k < 6; ++k) (*tuner)[k] = static_cast<int8_t>(strings[k]);
		}
		const auto chart = static_cast<uint32_t>(SongSession::GetChart());
		if (const auto now = SongTuning::GetCurrentTuning()) {
			song.emplace();
			for (int k = 0; k < 6; ++k) (*song)[k] = static_cast<int8_t>((*now)[k]);
		}
		if (!guitar.look(tuner, song, chart)) return;
		use(tuner ? "the tuner" : "the song");
		if (FILE* f = _wfsopen(file.c_str(), L"w", _SH_DENYWR)) { fputs(tuned::write(guitar.now).c_str(), f); fclose(f); }
	}

	// Follows the song's clock, and writes down what was missed and why, so that a player who is stuck can be helped.
	void FollowSong() {
		static unsigned written = 0, lines = 0;
		const DWORD now = GetTickCount();
		const float time = SongTime();
		AcquireSRWLockExclusive(&g_lock);
		g_turn.clock(time, now);
		const bool waiting = g_turn.waiting(now);
		const Question q = g_question;
		ReleaseSRWLockExclusive(&g_lock);
		if (q.lesson && q.at && now - q.at < 600) { // how a lesson goes: at the start, when he hears it, and now and then while it waits
			static unsigned number = 0;
			static DWORD next = 0;
			static bool right = false;
			if (number != q.number) { number = q.number; next = now + 300; right = false; }
			const bool good = q.hitAt && now - q.hitAt < 100;
			if ((good && !right) || static_cast<LONG>(now - next) >= 0) {
				next = now + 5000;
				right = good;
				if (++lines <= 500) LOG_INFO("(LITTLE GUY) the lesson wants " << (q.named ? q.chord.name : "a note") << " at " << time << " s: " << (good ? "right" : "waiting")
					<< ", Little guy " << (q.heard ? "has" : "has not") << " heard it, Rocksmith " << (q.game ? "has" : "has not") << ", he hears: " << q.last << std::endl);
			}
			return;
		}
		if (q.lesson || !q.at || q.hitAt || q.number == written || now - q.at < 600) return;
		written = q.number;
		if (++lines > 500) return;
		std::string frets;
		for (int f : q.frets.fret) frets += (frets.empty() ? "" : " ") + (f < 0 ? std::string("x") : std::to_string(f));
		LOG_INFO("(LITTLE GUY) missed " << (q.named ? q.chord.name : "") << " [" << frets << "] at " << time << " s" << (waiting ? ", the song waits" : "")
			<< ": " << (q.games ? "Rocksmith judged" : q.rings ? "only ringing" : q.heard ? "heard it, but not counted" : "not heard")
			<< ", Rocksmith said " << (q.game ? "yes" : "no") << ", he heard: " << q.last << std::endl);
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

	uintptr_t ChordPresent() {
		const uintptr_t at = g_base + (kChordVa - kImageBase);
		__try { return memcmp(reinterpret_cast<const void*>(at), kChordBytes, sizeof(kChordBytes)) == 0 ? at : 0; }
		__except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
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
			shared->wait = g_wait.load();
			if (g_record.load() && !csv) {
				csv = _wfsopen((GameFolder() / L"LittleGuy" / L"matches.csv").c_str(), L"a", _SH_DENYWR);
				if (csv) fprintf(csv, "# started, Little guy %s\ntick,song_time,n0,n1,n2,n3,n4,n5,game,ours,heard,sounds,note_time\n", started ? "launched" : "FAILED to launch");
			}
			if (g_active.load()) {
				FollowSong();
				if (!hooked) hooked = HookCapture();
				if (GetTickCount() - lastArm > 1000) { // new threads appear during loading
					lastArm = GetTickCount();
					LookAtTuning();
					ReadSong();
					// The code is unpacked at run time, so look for the expected bytes until they appear.
					matches = CheckPresent();
					if (matches) {
						if (!checked) g_chord = ChordPresent();
						if (!checked && csv) fprintf(csv, "# game check found\n");
						checked = true;
						ArmThreads();
					}
				}
			}
			while (tail != g_logHead.load()) {
				Record& r = g_log[tail % kSlots];
				if (!r.ready.load()) break;
				if (csv) fprintf(csv, "%lu,%.3f,%d,%d,%d,%d,%d,%d,%d,%d,%s,%d,%.3f\n", GetTickCount(), r.songTime, r.notes[0],
					r.notes[1], r.notes[2], r.notes[3], r.notes[4], r.notes[5], r.game, r.ours, r.heard, r.sounds, r.noteTime);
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

	std::string OpenName(const hand::Tuning& t, int k) { return tuned::name(k, t.open[k], t.open[k] - hand::Tuning().open[k]); }

	ImFont* g_font = nullptr;

	// Fills the box. What to play comes from the question and the song, what he hears only colours it in.
	void Box() {
		const DWORD now = GetTickCount();
		const hand::Tuning tuning = OpenStrings();
		AcquireSRWLockShared(&g_lock);
		const Question q = g_question;
		ReleaseSRWLockShared(&g_lock);
		box::View view;
		view.asking = q.at && now - std::max(q.at, q.hitAt) < 3000;
		view.wanted = q.frets;

		std::vector<int> ringing;
		for (int i = 0; i < littleguy::kNotes; ++i) {
			const DWORD at = g_shared->heard[i];
			if (at && now - at < kHoldMs) ringing.push_back(i + 21);
		}
		static hand::Position shown;
		static DWORD shownAt = 0;
		static std::vector<int> last; // what rang at the last look, and since when
		static DWORD changedAt = 0;
		static bool silent = true;
		if (ringing.empty() || view.asking) { last.clear(); silent = true; }
		if (view.asking) {
			// A new question starts with an empty box. A string that was right stays right until the next one.
			static unsigned number = 0;
			static bool got[6] = {};
			static DWORD gotAt[6] = {};
			const bool hit = q.hitAt && (!q.lesson || now - q.hitAt < 600); // a lesson wants it to go on sounding
			static struct { int fret; DWORD since, last; } extra[6] = {}; // it must last a moment before it is shown
			if (number != q.number) {
				number = q.number;
				for (int k = 0; k < 6; ++k) { got[k] = false; gotAt[k] = 0; extra[k] = { -1, 0, 0 }; }
			}
			const auto in = [&](const hand::Position& other, int k, int fret) { // is this note anywhere in the other position?
				hand::Position single;
				single.fret[k] = fret;
				return hand::holds(other, single, tuning);
			};
			if (q.lesson) for (int k = 0; k < 6; ++k) got[k] = gotAt[k] && now - gotAt[k] < 250;
			if (!hit && !ringing.empty()) {
				const hand::Position heard = Heard(q.frets, tuning);
				for (int k = 0; k < 6; ++k) {
					if (q.frets.fret[k] >= 0 && in(heard, k, q.frets.fret[k])) { got[k] = true; gotAt[k] = now; }
					const int f = heard.fret[k];
					if (q.games || f < 0 || in(q.frets, k, f)) continue; // a bent string is not an extra note
					if (extra[k].fret != f || now - extra[k].last > 100) extra[k] = { f, now, now };
					extra[k].last = now;
				}
			}
			std::string missing;
			for (int k = 0; k < 6; ++k) {
				view.got[k] = q.frets.fret[k] >= 0 && (hit || got[k]);
				if (q.frets.fret[k] >= 0 && !view.got[k]) missing += (missing.empty() ? "" : " ") + OpenName(tuning, k);
				view.extra[k] = !hit && extra[k].fret >= 0 && extra[k].last - extra[k].since >= 80 && now - extra[k].last < 200;
				if (view.extra[k]) view.heard.fret[k] = extra[k].fret;
			}
			view.fingers = q.named && std::any_of(q.chord.finger, q.chord.finger + 6, [](int8_t f) { return f > 0; });
			for (int k = 0; k < 6; ++k) view.finger[k] = q.chord.finger[k];
			int strings = 0, note = 0;
			for (int n : q.notes) if (n) { ++strings; note = n; }
			view.title = q.named && !q.chord.name.empty() ? q.chord.name : strings == 1 ? NoteName(note) : "Chord";
			// The words follow the verdict that counts, not the dots.
			const bool tried = !q.games && now - q.since > 150 && std::any_of(got, got + 6, [](bool g) { return g; });
			view.mood = hit ? 1 : tried ? 2 : 0;
			view.state = hit ? "Hit" : !tried ? "" : missing.empty() ? (q.lesson ? "Let it ring" : "Strum again") : "Missing " + missing;
			shownAt = 0;
		}
		else {
			if (!ringing.empty()) {
				hand::Position song;
				if (ringing != last) { last = ringing; changedAt = now; }
				if (SongHand(SongTime(), song, &ringing)) { // the song knows where the hand is
					silent = true;
					shown = hand::Position();
					if (place::on(ringing, tuning, &song, shown)) shownAt = now;
				}
				else if (now - changedAt >= 50) { // it doesn't: the most likely place, once a strum has settled
					static fingers::Hand likely;
					fingers::Frets open;
					std::copy(tuning.open, tuning.open + 6, open.begin());
					const fingers::Shape s = likely.next(ringing, GetTickCount64() / 1000.0, !silent, open);
					silent = false;
					shown = hand::Position();
					if (s.found) { std::copy(s.fret.begin(), s.fret.end(), shown.fret); shownAt = now; }
					else if (place::on(ringing, tuning, nullptr, shown)) shownAt = now;
				}
			}
			else if (!shownAt || now - shownAt > 1500) {
				const DWORD moved = g_movedAt.load();
				if (!moved || now - moved > 5000) return;
				shown = hand::Position();
				view.state = "Chord box position";
			}
			view.heard = shown;
			view.title = "Heard";
			for (int k = 0; k < 6; ++k)
				if (shown.fret[k] >= 0) view.state += NoteName(tuning.open[k] + shown.fret[k]) + " ";
		}
		static std::string names[6];
		for (int k = 0; k < 6; ++k) { // the song's own strings, so drop D says D
			names[k] = OpenName(tuning, k);
			view.names[k] = names[k].c_str();
		}
		const ImVec2 screen = ImGui::GetIO().DisplaySize;
		const float s = std::max(1.0f, screen.y / 900.0f) * g_size.load();
		box::Draw(ImGui::GetForegroundDrawList(), box::Place(screen, s, g_across.load(), g_down.load()), s, g_font ? g_font : ImGui::GetFont(), view);
	}
}

SettingDefs LittleGuyMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, kEnabled, "Enable Little guy", "Toggle Switches", "Toggle Switches", "on")
			.EntryTitle("Little guy")
			.Hint("Chord detection for Rocksmith. Needs RS ASIO.")
			.Heading(Framework::SettingHeading::Practice),
		SettingDef::EnumChoice(kVerdict, "Toggle Switches", kVerdict, "Who checks chords", "Little guy",
			{ "Little guy", "the game" }, "Toggle Switches",
			"Little guy: chords are checked by Little guy. Single notes, slides and bends are still checked by the game.\n"
			"the game: Rocksmith checks everything. Little guy only shows what it hears.")
			.WithVisibleWhen(kEnabled),
		SettingDef::EnumChoice(kWaitFor, "Toggle Switches", kWaitFor, "Detection delay", "20 ms",
			{ "0 ms", "20 ms", "40 ms", "80 ms" }, "Toggle Switches",
			"Higher is more accurate but slower to react. Too high and you will miss fast parts.")
			.WithVisibleWhen(kEnabled),
		SettingDef::Toggle(kOverlay, kOverlay, "Show chord box", "Toggle Switches", "Toggle Switches", "on")
			.Hint("Hollow dot: note to play. Filled dot: note detected. X: extra note.")
			.WithVisibleWhen(kEnabled),
		SettingDef::EnumChoice(kSize, "Toggle Switches", kSize, "Chord box size", "medium",
			{ "small", "medium", "large" }, "Toggle Switches", "Size of the chord box on screen.")
			.WithVisibleWhen(kEnabled),
		SettingDef::Numeric(kAcross, "Mod Settings", kAcross, "Chord box horizontal position", "100", 0, 100, std::nullopt,
			"Toggle Switches", "0 = left, 100 = right.")
			.WithVisibleWhen(kEnabled),
		SettingDef::Numeric(kDown, "Mod Settings", kDown, "Chord box vertical position", "50", 0, 100, std::nullopt,
			"Toggle Switches", "0 = top, 100 = bottom. The box shows up for a few seconds in game when you change this.")
			.WithVisibleWhen(kEnabled),
		SettingDef::Toggle(kRecord, kRecord, "Record for debugging", "Toggle Switches", "Toggle Switches", "off")
			.Hint("Saves up to 10 minutes of guitar (heard.wav) and every chord check (matches.csv) to the LittleGuy folder in the game folder.")
			.WithVisibleWhen(kEnabled),
	};
}

bool LittleGuyMod::IsEnabled(const ModContext& context) const {
	return context.IsOn(kEnabled);
}

void LittleGuyMod::Apply(const ModContext& context) {
	g_useOurs.store(context.Value(kVerdict) == "Little guy");
	g_record.store(context.IsOn(kRecord));
	g_overlay.store(context.IsOn(kOverlay));
	const std::string size = context.Value(kSize);
	g_size.store(size == "small" ? 0.8f : size == "large" ? 1.3f : 1.0f);
	const std::string wait = context.Value(kWaitFor);
	g_wait.store(wait == "0 ms" ? 0 : wait == "40 ms" ? 2 : wait == "80 ms" ? 3 : 1);
	g_across.store(context.Int(kAcross));
	g_down.store(context.Int(kDown));
}

void LittleGuyMod::OnInitialize(ModContext& context) {
	Apply(context);
	context.Menu().RegisterOverlay("little-guy", 0, [this] { DrawOverlay(); });
	context.Menu().RegisterFonts([] {
		wchar_t windows[MAX_PATH] = L"";
		GetWindowsDirectoryW(windows, MAX_PATH);
		const auto file = std::filesystem::path(windows) / L"Fonts" / L"seguisb.ttf";
		std::error_code gone;
		if (std::filesystem::exists(file, gone)) g_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(file.string().c_str(), 26.0f);
	});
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
	const int across = g_across.load(), down = g_down.load();
	const float size = g_size.load();
	Apply(context);
	if (across != g_across.load() || down != g_down.load() || size != g_size.load()) g_movedAt.store(GetTickCount());
}

void LittleGuyMod::OnShutdown(ModContext&) {
	g_active.store(false);
	g_stop.store(true);
	if (g_worker.joinable()) g_worker.join();
}

void LittleGuyMod::DrawOverlay() {
	if (!g_overlay.load() || !g_shared) return;
	std::string text = "Little guy: ";
	if (!HelperAlive()) text += g_shared->sampleRate ? "not running" : "no guitar signal";
	else {
		const DWORD now = GetTickCount();
		for (int i = 0; i < littleguy::kNotes; ++i) {
			const DWORD at = g_shared->heard[i];
			if (at && now - at < kHoldMs) text += NoteName(i + 21) + " ";
		}
	}
	Box();
	ImDrawList* draw = ImGui::GetForegroundDrawList();
	const ImVec2 at(10.0f, ImGui::GetIO().DisplaySize.y - 30.0f);
	draw->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 220), text.c_str());
	draw->AddText(at, IM_COL32(210, 210, 210, 255), text.c_str());
}

static Framework::ModRegistrar<LittleGuyMod> _littleGuyModReg;
