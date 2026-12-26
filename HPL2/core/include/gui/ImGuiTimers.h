/*
 * Named timers of the HPL3 immediate-mode GUI (ImGui_AddTimer and friends).
 *
 * A port of retail hpl::cImGui's timer list (macOS Soma x86_64: AddTimer
 * 0x10033b2e0, RepeatTimer 0x10033b3a0, UpdateTimersEnd 0x1003378f0). Header
 * only, so it is tested without the engine (tests/gui/imgui_timers.cpp).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hpl {

	class cImGuiTimers
	{
	public:
		struct cTimer
		{
			uint64_t mlId = 0;
			float mfTime = 0;
			bool mbRepeat = false;
			bool mbUsed = false; // repeat timers: asked for this frame
			template <class A> void SerializeState(A& ar)
			{
				ar.Var("Id", mlId); ar.Var("Time", mfTime); ar.Var("Repeat", mbRepeat);
			}
		};

		void BeginFrame(float afTimeStep)
		{
			for(auto& timer : mvTimers) { timer.mfTime -= afTimeStep; timer.mbUsed = false; }
		}

		/** Expired timers go, so Over() is true only in the frame a timer runs
		 * out. So do repeat timers that nothing asked for. */
		void EndFrame()
		{
			for(size_t i = 0; i < mvTimers.size();)
			{
				if(mvTimers[i].mfTime <= 0 || (mvTimers[i].mbRepeat && mvTimers[i].mbUsed == false)) RemoveAt(i);
				else ++i;
			}
		}

		/** Does not restart a running timer: that one still runs out first. */
		void Add(uint64_t alId, float afTime) { mvTimers.push_back({alId, afTime, false, true}); }

		void Stop(uint64_t alId)
		{
			for(size_t i = 0; i < mvTimers.size();)
			{
				if(mvTimers[i].mlId == alId) RemoveAt(i);
				else ++i;
			}
		}

		bool Exists(uint64_t alId) const { return Find(alId) != nullptr; }

		bool Over(uint64_t alId) const
		{
			const cTimer* pTimer = Find(alId);
			return pTimer && pTimer->mfTime <= 0;
		}

		/** True each time afTime has passed. The first call only starts it. */
		bool Repeat(uint64_t alId, float afTime)
		{
			cTimer* pTimer = const_cast<cTimer*>(Find(alId));
			if(pTimer && pTimer->mfTime > 0) { pTimer->mbUsed = true; return false; }
			const bool bOver = pTimer != nullptr;
			mvTimers.push_back({alId, afTime, true, true});
			return bOver;
		}

		void Clear() { mvTimers.clear(); }

		std::vector<cTimer>& GetList() { return mvTimers; } // for save files

	private:
		const cTimer* Find(uint64_t alId) const
		{
			for(auto& timer : mvTimers) if(timer.mlId == alId) return &timer;
			return nullptr;
		}
		// Retail moves the last timer into the hole.
		void RemoveAt(size_t alIdx) { mvTimers[alIdx] = mvTimers.back(); mvTimers.pop_back(); }

		std::vector<cTimer> mvTimers;
	};

}
