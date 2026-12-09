// Root Engine / Kernel

#pragma once

#include "ComponentRegistry.h"

#include "../Basement/Misc/EnumClassFlags.h"

enum class ESystemFlags : uint8
{
    None              = 0,
    NoArchetype       = 1 << 0,
    Disabled          = 1 << 1,
    OnlyInMainThread  = 1 << 2,
    OnlyInSchedThread = 1 << 3
};
ENUM_CLASS_FLAGS(ESystemFlags)

struct FSystemDescription
{
    const char* DebugName = nullptr;
    FSystemExecuteFunc ExecuteFunc = nullptr;
    
    FComponentMask ReadMask = 0;
    FComponentMask WriteMask = 0;
    FSystemMask AfterMask = 0;
    
    uint32 BatchSize = 64;
    ESystemFlags Flags = ESystemFlags::None;
    
    // FSystemDescription& SetRead(const FComponentMask InMask)  { ReadMask = InMask; return *this; }
    // FSystemDescription& SetWrite(const FComponentMask InMask) { WriteMask = InMask; return *this; }
    // FSystemDescription& SetAfter(const FSystemMask InMask)    { AfterMask = InMask; return *this; }
    // FSystemDescription& SetBatchSize(const uint32 InSize)     { BatchSize = InSize; return *this; }
    // FSystemDescription& SetFlags(const ESystemFlags InFlags)  { Flags = InFlags; return *this; }
};

struct FSystemRegistryItem
{
    FSystemDescription Description;
    
    uint32 Index = -1;
};

struct GSystemRegistry
{
    
public:
    static inline TFixedArray<FSystemRegistryItem, MAX_SYSTEMS> Systems;
    
    template<typename T>
    static FSystemIndex RegisterSystem(const FSystemDescription& InDescription)
    {
        const FSystemIndex Index = Systems.Num();
        
        T::SystemRegistryIndex = Index;
        
        FSystemRegistryItem Item;
        Item.Description = InDescription;
        Item.Index = Index;
        Systems.Emplace(Item);
        
        return Index;
    }
    
    template<typename... TSystems>
    static FSystemMask GetMask()
    {
        static_assert(sizeof...(TSystems) > 0, "At least one system type is required!");
        return ((1ULL << TSystems::SystemRegistryIndex) | ...);
    }
    
    static bool HasDataConflict(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    {
        const FComponentMask TotalA = InSysA.Description.ReadMask | InSysA.Description.WriteMask;
        const FComponentMask TotalB = InSysB.Description.ReadMask | InSysB.Description.WriteMask;
        
        const bool bComponentOverlap = ((InSysA.Description.WriteMask & TotalB) != 0) || ((InSysB.Description.WriteMask & TotalA) != 0);
        if(!bComponentOverlap)
            return false;
        
        const uint32 NumArchetypes = GArchetypeArray::Items.Num();
        for(uint32 ArchIdx = 0; ArchIdx < NumArchetypes; ++ArchIdx)
        {
            const FArchetypeArrayItem& Arch = GArchetypeArray::Items[ArchIdx];
            if(Arch.EntityCount == 0) continue;
            
            if(EnumHasAllFlags(Arch.Mask, TotalA) && EnumHasAllFlags(Arch.Mask, TotalB))
                return true;
        }

        return false;
    }
    
    static bool HasExplicitDependency(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    {
        return (InSysB.Description.AfterMask & (1ULL << InSysA.Index)) != 0;
    }
    
    // static bool HasDataConflict(const FSystemRegistryItem& InSysA, const FSystemRegistryItem& InSysB)
    // {
    //     const FComponentMask TotalA = InSysA.ReadMask | InSysA.WriteMask;
    //     const FComponentMask TotalB = InSysB.ReadMask | InSysB.WriteMask;
    //     
    //     return ((InSysA.WriteMask & TotalB) != 0) || ((InSysB.WriteMask & TotalA) != 0);
    // }
};
