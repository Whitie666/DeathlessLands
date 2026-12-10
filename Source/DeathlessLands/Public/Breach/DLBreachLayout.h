// Deterministic Breach floor plan: a chain of rooms on a 2D grid from one seed.
//   Entrance -> 3..20 combat rooms (random walk, no overlaps) -> Heart, plus 0..N side vaults.
// Pure C++ (no UObjects) so it can be unit-tested; _generator/simulate_layout.py is a line-by-line twin
// used to check every tier builds without dead ends.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Breach/DLBreachTypes.h"

/** Door bits in grid space: 0 = +X, 1 = +Y, 2 = -X, 3 = -Y. */
namespace DLBreachDoor
{
	constexpr int32 PX = 1, PY = 2, NX = 4, NY = 8;

	inline FIntPoint Step(int32 Bit)
	{
		switch (Bit)
		{
		case 0: return FIntPoint(1, 0);
		case 1: return FIntPoint(0, 1);
		case 2: return FIntPoint(-1, 0);
		default: return FIntPoint(0, -1);
		}
	}
	/** Rotate a door mask by Quarter * 90 degrees of yaw (+X turns into +Y). */
	inline int32 Rotate(int32 Mask, int32 Quarter)
	{
		Quarter = ((Quarter % 4) + 4) % 4;
		return ((Mask << Quarter) | (Mask >> (4 - Quarter))) & 0xF;
	}
	inline int32 Opposite(int32 Bit) { return (Bit + 2) % 4; }
	inline int32 CountBits(int32 Mask) { return static_cast<int32>(FMath::CountBits64(static_cast<uint64>(Mask & 0xF))); }
}

struct FDLBreachLayoutRoom
{
	FIntPoint Cell = FIntPoint::ZeroValue;
	EDLBreachRoomKind Kind = EDLBreachRoomKind::Combat;
	/** Doors this room must have (grid space). */
	int32 DoorMask = 0;
	/** Steps from the entrance along the main path (vaults: parent depth + 1). */
	int32 Depth = 0;
	int32 Parent = INDEX_NONE;
};

struct DEATHLESSLANDS_API FDLBreachLayout
{
	TArray<FDLBreachLayoutRoom> Rooms;

	/** Builds the plan. Returns false only if the walk got completely stuck (never happens on an open grid). */
	bool Generate(int32 Seed, int32 CombatRooms, int32 MaxVaults);

	int32 FindRoomAt(const FIntPoint& Cell) const;

private:
	void Connect(int32 A, int32 B);
	bool FreeNeighbours(const FIntPoint& Cell, TArray<int32, TInlineAllocator<4>>& OutBits) const;
	TMap<FIntPoint, int32> CellToRoom;
};
