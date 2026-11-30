// Root Engine / Packet Hero

#pragma once

#include "ComponentRegistry.h"

struct FSystemRegistryItem
{
    uint32 ID = -1;
    FSystemExecuteFunc ExecuteFunc = nullptr;
    FComponentMask ReadMask = 0;
    FComponentMask WriteMask = 0;
    uint32 BatchSize = 64;
    const char* DebugName = nullptr;
};

struct GSystemRegistry
{
    
public:
    static inline TFixedArray<FSystemRegistryItem, MAX_SYSTEMS> Systems;
    
    static uint32 RegisterSystem(const char* InDebugName, const FSystemExecuteFunc InExecuteFunc, const FComponentMask InReadMask, const FComponentMask InWriteMask, const int32 InBatchSize = 64)
    {
        const uint32 ID = Systems.Num();
        
        FSystemRegistryItem Item;
        Item.ID = ID;
        Item.ExecuteFunc = InExecuteFunc;
        Item.ReadMask = InReadMask;
        Item.WriteMask = InWriteMask;
        Item.BatchSize = InBatchSize;
        Item.DebugName = InDebugName;
        Systems.Emplace(Item);
        
        return ID;
    }
    
    static bool HasDataConflict(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    {
        const FComponentMask TotalA = InSysA.ReadMask | InSysA.WriteMask;
        const FComponentMask TotalB = InSysB.ReadMask | InSysB.WriteMask;
        
        return ((InSysA.WriteMask & TotalB) != 0) || ((InSysB.WriteMask & TotalA) != 0);
    }
};
