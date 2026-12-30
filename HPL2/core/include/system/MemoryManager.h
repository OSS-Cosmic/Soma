/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */
#ifndef HPL_MEMORY_MANAGER_H
#define HPL_MEMORY_MANAGER_H

#include <cstddef>
#include <cstdlib>
#include <string>

namespace hpl {
struct sMemoryStatistics {
	std::size_t totalReportedMemory, totalActualMemory, peakReportedMemory, peakActualMemory;
	std::size_t accumulatedReportedMemory, accumulatedActualMemory, accumulatedAllocUnitCount;
	std::size_t totalAllocUnitCount, peakAllocUnitCount;
	bool enabled;
};

// Reports on the FluidStudios allocation tracker. With --memory-tracking=yes the
// global operators in MemoryOperators.cpp route every new/delete through it, so
// allocate with plain new/delete; malloc/free are not tracked.
class cMemoryManager {
public:
	static bool IsValid(const void *apData);
	static void LogResults();
	static void SetReportPath(const char *apPath);
	static void SetReportPath(const std::wstring &asPath);
	// Statistics use size_t for long-running processes.
	static sMemoryStatistics GetStatistics();
	static sMemoryStatistics GetMemoryStatistics(); // compatibility alias
};
} // namespace hpl
#endif // HPL_MEMORY_MANAGER_H
