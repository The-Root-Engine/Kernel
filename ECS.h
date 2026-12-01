// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/Structures/Vector2D.h"

#include "Define.h"
#include "ArchetypeArray.h"
#include "ComponentRegistry.h"
#include "Entity.h"
#include "EntityArray.h"
#include "SystemRegistry.h"

static FEntity CreateEntity(const FArchetypeIndex InArchetypeIndex)
{
    FArchetypeArrayItem& ArchetypeItem = GArchetypeArray::Items[InArchetypeIndex];
    const uint32 NewRow = ArchetypeItem.EntityCount++;
    
    const FEntity Entity = GEntityArray::AllocateItem(InArchetypeIndex, NewRow);
    ArchetypeItem.RowToEntityIndex[NewRow] = Entity.Index;
    
    return Entity;
}

static bool DestroyEntity(const FEntity& InEntity)
{
    const FEntityArrayItem* EntityItem = GEntityArray::GetItem(InEntity);
    if(!EntityItem) return false;
    
    FArchetypeArrayItem& ArchetypeItem = GArchetypeArray::Items[EntityItem->ArchetypeIndex];
    
    const uint32 RowToRemove = EntityItem->RowIndex;
    const uint32 LastRow = --ArchetypeItem.EntityCount;
    
    if(RowToRemove != LastRow)
    {
        for(int32 ComponentIndex = 0; ComponentIndex < MAX_COMPONENT_TYPES; ++ComponentIndex)
        {
            if(!ArchetypeItem.Columns[ComponentIndex]) continue;
            
            const uint8 ElemSize = GComponentRegistry::Items[ComponentIndex].Size;
            uint8* ColumnBytes = static_cast<uint8*>(ArchetypeItem.Columns[ComponentIndex]);
            
            void* Dst = ColumnBytes + (static_cast<size_t>(RowToRemove) * ElemSize);
            const void* Src = ColumnBytes + (static_cast<size_t>(LastRow) * ElemSize);
            std::memcpy(Dst, Src, ElemSize);
        }
        
        const uint32 MovedEntityIndex = ArchetypeItem.RowToEntityIndex[LastRow];
        ArchetypeItem.RowToEntityIndex[RowToRemove] = MovedEntityIndex;
        GEntityArray::GetItemUnsafe(MovedEntityIndex).RowIndex = RowToRemove;
    }
    
    GEntityArray::FreeItem(InEntity.Index);
    return true;
}

template<typename TComponent>
static TComponent* EntityGetComponent(const FEntity& InEntity)
{
    FEntityArrayItem* EntityItem = GEntityArray::GetItem(InEntity);
    if(!EntityItem) return nullptr;
    
    FArchetypeArrayItem& Archetype = GArchetypeArray::Items[EntityItem->ArchetypeIndex];
    if((Archetype.Mask & GComponentRegistry::GetMask<TComponent>()) == 0) return nullptr;
    
    TComponent* Column = static_cast<TComponent*>(Archetype.Columns[TComponent::ComponentRegistryIndex]);
    return &Column[EntityItem->RowIndex];
}

template<typename TComponent>
static TComponent& EntityGetComponentUnsafe(const FEntity& InEntity)
{
    const FEntityArrayItem& EntityItem = GEntityArray::GetItemUnsafe(InEntity.Index);
    FArchetypeArrayItem& Archetype = GArchetypeArray::Items[EntityItem.ArchetypeIndex];
    TComponent* Column = static_cast<TComponent*>(Archetype.Columns[TComponent::ComponentRegistryIndex]);
    return Column[EntityItem.RowIndex];
}

template<typename TComponent>
static bool EntityHasComponent(const FEntity& InEntity)
{
    const FEntityArrayItem* EntityItem = GEntityArray::GetItem(InEntity);
    if(!EntityItem) return false;

    const FArchetypeArrayItem& Archetype = GArchetypeArray::Items[EntityItem->ArchetypeIndex];
    return (Archetype.Mask & GComponentRegistry::GetMask<TComponent>()) != 0;
}
