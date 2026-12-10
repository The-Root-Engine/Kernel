// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/Containers/StaticArray.h"

#include "ComponentRegistry.h"
#include "Entity.h"
#include "EntityArray.h"

struct alignas(64) FArchetypeArrayItem
{
    FComponentMask Mask = 0;
    uint32 EntityCount = 0;
    
    TStaticArray<FEntityIndex, MAX_ARCHETYPE_ENTITIES> RowToEntityIndex;
    TStaticArray<void*, MAX_COMPONENT_TYPES> Columns;
    
    template<typename TComponent> /* */ TComponent* GetColumn() /* */ { return static_cast</* */ TComponent*>(Columns[TComponent::ComponentRegistryIndex]); }
    template<typename TComponent> const TComponent* GetColumn() const { return static_cast<const TComponent*>(Columns[TComponent::ComponentRegistryIndex]); }
};

struct GArchetypeArray
{
    
public:
    static inline TFixedArray<FArchetypeArrayItem, MAX_ARCHETYPES> Items;
    
    static FArchetypeIndex CreateArchetype(const FComponentMask InMask)
    {
        const FArchetypeIndex Index = Items.Num();
        
        FArchetypeArrayItem Item;
        Item.Mask = InMask;
        Item.EntityCount = 0;
        
        for(int32 CompID = 0; CompID < MAX_COMPONENT_TYPES; ++CompID)
        {
            if(InMask & (1ULL << CompID))
            {
                const FComponentRegistryItem& CompInfo = GComponentRegistry::Items[CompID];
                const size_t TotalBytes = static_cast<size_t>(CompInfo.Size) * MAX_ARCHETYPE_ENTITIES;
                Item.Columns[CompID] = FPlatformMemory::HeapAllocate(TotalBytes, 64);
                std::memset(Item.Columns[CompID], 0, TotalBytes);
            }
            else
            {
                Item.Columns[CompID] = nullptr;
            }
        }
        
        Items.Emplace(Item);
        return Index;
    }
    
    template<typename... TComponents>
    static FArchetypeIndex CreateArchetype()
    {
        static_assert(sizeof...(TComponents) > 0, "Archetype must have at least one component!");
        return CreateArchetype((GComponentRegistry::GetMask<TComponents>() | ...));
    }
    
    template<typename TComponent>
    static TComponent* GetComponent(const FEntity& InEntity)
    {
        const FEntityArrayItem* EntityItem = GEntityArray::GetItem(InEntity);
        if(!EntityItem) return nullptr;
        
        TComponent* ColumnPtr = Items[EntityItem->ArchetypeIndex].GetColumn<TComponent>();
        return ColumnPtr ? ColumnPtr + EntityItem->RowIndex : nullptr;
    }
};
