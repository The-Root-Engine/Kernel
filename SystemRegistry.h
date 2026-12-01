// Root Engine / Kernel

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
    
    template<typename TSystem>
    static uint32 RegisterSystem(const char* InDebugName, const FComponentMask InReadMask, const FComponentMask InWriteMask, const int32 InBatchSize = 64)
    {
        return RegisterSystem(InDebugName, &TSystem::Execute, InReadMask, InWriteMask, InBatchSize);
    }
    
    static bool HasDataConflict(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    {
        const FComponentMask TotalA = InSysA.ReadMask | InSysA.WriteMask;
        const FComponentMask TotalB = InSysB.ReadMask | InSysB.WriteMask;

        // 1. Быстрая проверка: если нет пересечения по компонентам вообще — конфликта точно нет
        const bool bComponentOverlap = ((InSysA.WriteMask & TotalB) != 0) || ((InSysB.WriteMask & TotalA) != 0);
        if(!bComponentOverlap)
        {
            return false;
        }

        // 2. Проверяем, существует ли хотя бы один активный архетип, который затрагивают ОБЕ системы
        const uint32 NumArchetypes = GArchetypeArray::Items.Num();
        for(uint32 ArchIdx = 0; ArchIdx < NumArchetypes; ++ArchIdx)
        {
            const FArchetypeArrayItem& Arch = GArchetypeArray::Items[ArchIdx];
            if(Arch.EntityCount == 0) continue;

            if(EnumHasAllFlags(Arch.Mask, TotalA) && EnumHasAllFlags(Arch.Mask, TotalB))
            {
                return true; // Нашли общий архетип — они действительно лезут в одну память
            }
        }

        return false; // Системы работают с полностью разными архетипами
    }

    // static bool HasDataConflict(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    // {
    //     const FComponentMask TotalA = InSysA.ReadMask | InSysA.WriteMask;
    //     const FComponentMask TotalB = InSysB.ReadMask | InSysB.WriteMask;
    //     
    //     return ((InSysA.WriteMask & TotalB) != 0) || ((InSysB.WriteMask & TotalA) != 0);
    // }
};
