#include "Breach/DLBreachLayout.h"

int32 FDLBreachLayout::FindRoomAt(const FIntPoint& Cell) const
{
	const int32* Found = CellToRoom.Find(Cell);
	return Found ? *Found : INDEX_NONE;
}

void FDLBreachLayout::Connect(int32 A, int32 B)
{
	const FIntPoint D = Rooms[B].Cell - Rooms[A].Cell;
	for (int32 Bit = 0; Bit < 4; ++Bit)
	{
		if (DLBreachDoor::Step(Bit) == D)
		{
			Rooms[A].DoorMask |= (1 << Bit);
			Rooms[B].DoorMask |= (1 << DLBreachDoor::Opposite(Bit));
			return;
		}
	}
	checkf(false, TEXT("Breach layout: rooms %d and %d are not neighbours"), A, B);
}

bool FDLBreachLayout::FreeNeighbours(const FIntPoint& Cell, TArray<int32, TInlineAllocator<4>>& OutBits) const
{
	OutBits.Reset();
	for (int32 Bit = 0; Bit < 4; ++Bit)
	{
		if (!CellToRoom.Contains(Cell + DLBreachDoor::Step(Bit)))
		{
			OutBits.Add(Bit);
		}
	}
	return OutBits.Num() > 0;
}

bool FDLBreachLayout::Generate(int32 Seed, int32 CombatRooms, int32 MaxVaults)
{
	Rooms.Reset();
	CellToRoom.Reset();
	FRandomStream Rand(Seed);

	auto AddRoom = [this](const FIntPoint& Cell, EDLBreachRoomKind Kind, int32 Depth, int32 Parent) -> int32
	{
		FDLBreachLayoutRoom& R = Rooms.AddDefaulted_GetRef();
		R.Cell = Cell;
		R.Kind = Kind;
		R.Depth = Depth;
		R.Parent = Parent;
		const int32 Index = Rooms.Num() - 1;
		CellToRoom.Add(Cell, Index);
		if (Parent != INDEX_NONE)
		{
			Connect(Parent, Index);
		}
		return Index;
	};

	// Number of occupied cells around a cell: the walk prefers cells with few neighbours so the plan
	// snakes outward instead of balling up (rooms that touch without a door just share a wall).
	auto Crowding = [this](const FIntPoint& Cell)
	{
		int32 N = 0;
		for (int32 Bit = 0; Bit < 4; ++Bit) { N += CellToRoom.Contains(Cell + DLBreachDoor::Step(Bit)) ? 1 : 0; }
		return N;
	};

	AddRoom(FIntPoint(0, 0), EDLBreachRoomKind::Entrance, 0, INDEX_NONE);

	// Main path: CombatRooms combat rooms, then the Heart.
	int32 Current = 0;
	const int32 PathLength = FMath::Max(1, CombatRooms) + 1;
	TArray<int32, TInlineAllocator<4>> Bits;
	for (int32 Step = 1; Step <= PathLength; ++Step)
	{
		int32 From = Current;
		if (!FreeNeighbours(Rooms[From].Cell, Bits))
		{
			// Boxed in: branch from the deepest main-path room that still has room around it.
			From = INDEX_NONE;
			for (int32 i = Rooms.Num() - 1; i >= 0; --i)
			{
				if (Rooms[i].Kind != EDLBreachRoomKind::Vault && FreeNeighbours(Rooms[i].Cell, Bits))
				{
					From = i;
					break;
				}
			}
			if (From == INDEX_NONE)
			{
				return false;
			}
		}
		// Weighted pick: weight 4 - crowding (an empty surrounding = 4, a tight spot = 1).
		int32 Total = 0;
		for (int32 Bit : Bits) { Total += FMath::Max(1, 4 - Crowding(Rooms[From].Cell + DLBreachDoor::Step(Bit))); }
		int32 Roll = Rand.RandRange(0, Total - 1);
		int32 Chosen = Bits[0];
		for (int32 Bit : Bits)
		{
			Roll -= FMath::Max(1, 4 - Crowding(Rooms[From].Cell + DLBreachDoor::Step(Bit)));
			if (Roll < 0) { Chosen = Bit; break; }
		}
		const EDLBreachRoomKind Kind = (Step == PathLength) ? EDLBreachRoomKind::Heart : EDLBreachRoomKind::Combat;
		Current = AddRoom(Rooms[From].Cell + DLBreachDoor::Step(Chosen), Kind, Rooms[From].Depth + 1, From);
	}

	// Side vaults hang off combat rooms (never off the entrance or the Heart).
	const int32 Vaults = MaxVaults > 0 ? Rand.RandRange(0, MaxVaults) : 0;
	for (int32 v = 0; v < Vaults; ++v)
	{
		TArray<int32> Candidates;
		for (int32 i = 0; i < Rooms.Num(); ++i)
		{
			if (Rooms[i].Kind == EDLBreachRoomKind::Combat && FreeNeighbours(Rooms[i].Cell, Bits))
			{
				Candidates.Add(i);
			}
		}
		if (Candidates.IsEmpty())
		{
			break;
		}
		const int32 Host = Candidates[Rand.RandRange(0, Candidates.Num() - 1)];
		FreeNeighbours(Rooms[Host].Cell, Bits);
		const int32 Bit = Bits[Rand.RandRange(0, Bits.Num() - 1)];
		AddRoom(Rooms[Host].Cell + DLBreachDoor::Step(Bit), EDLBreachRoomKind::Vault, Rooms[Host].Depth + 1, Host);
	}
	return true;
}
