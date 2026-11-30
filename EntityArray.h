// Root Engine / Packet Hero

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/Containers/FixedArray.h"

#include "Define.h"
#include "Entity.h"

struct FEntityArrayItem
{
    uint32 ArchetypeIndex = UINT32_MAX;
    uint32 RowIndex = UINT32_MAX;
    uint32 Generation = 0;
};

struct GEntityArray
{
    
public:
    static FEntity AllocateItem(const FArchetypeIndex InArchetypeIndex, const uint32 InRowIndex)
    {
        uint32 Index = Items.Num();
        
        for(uint32 i = 0; i < Index; ++i)
            if(Items[i].ArchetypeIndex == UINT32_MAX)
            {
                Index = i;
                break;
            }
        
        if(Index == Items.Num()) Items.Emplace();
        
        FEntityArrayItem& Item = Items[Index];
        Item.ArchetypeIndex = InArchetypeIndex;
        Item.RowIndex = InRowIndex;
        
        FEntity Handle;
        Handle.Index = Index;
        Handle.Generation = Item.Generation;
        return Handle;
    }
    
    static void FreeItem(const uint32 InIndex)
    {
        if(!Items.IsValidIndex(InIndex)) return;
        Items[InIndex].ArchetypeIndex = -1;
        Items[InIndex].RowIndex = -1;
        Items[InIndex].Generation++;
    }
    
    static bool IsAlive(const FEntity& InEntity) { return GetItem(InEntity) != nullptr; }
    
    static FEntityArrayItem* GetItem(const FEntity& InEntity)
    {
        if(!Items.IsValidIndex(InEntity.Index)) return nullptr;
        if(Items[InEntity.Index].ArchetypeIndex == UINT32_MAX) return nullptr;
        if(Items[InEntity.Index].Generation != InEntity.Generation) return nullptr;
        return &Items[InEntity.Index];
    }
    
    static FEntityArrayItem& GetItemUnsafe(const uint32 InIndex)
    {
        return Items[InIndex];
    }

private:
    static inline TFixedArray<FEntityArrayItem, MAX_ENTITIES> Items;
};
