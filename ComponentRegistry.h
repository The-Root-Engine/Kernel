// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/Containers/FixedArray.h"

#include "Define.h"

constexpr bool EnumHasAllFlags(const FComponentMask InFlags, const FComponentMask InContains) { return (InFlags & InContains) == InContains; }

struct FComponentRegistryItem
{
    uint32 Index = -1;
    uint8 Size = 0;
    uint8 Alignment = 16;
    const char* DebugName = nullptr;
};

struct GComponentRegistry
{
    
public:
    static inline TFixedArray<FComponentRegistryItem, MAX_COMPONENT_TYPES> Items;
    
    template<typename T>
    static uint32 RegisterComponent(const char* InDebugName, const int8 InAlignment = alignof(T))
    {
        const uint32 Index = Items.Num();
        
        T::ComponentRegistryIndex = Index;
        
        FComponentRegistryItem Item;
        Item.Index = Index;
        Item.Size = sizeof(T);
        Item.Alignment = InAlignment;
        Item.DebugName = InDebugName;
        Items.Emplace(Item);
        
        return Index;
    }
    
    // template<typename TComponent> static FComponentMask GetMask() { return (1ULL << TComponent::ComponentRegistryIndex); }
    
    template<typename... TComponents>
    static constexpr FComponentMask GetMask()
    {
        static_assert(sizeof...(TComponents) > 0, "At least one component type is required!");
        return ((1ULL << TComponents::ComponentRegistryIndex) | ...);
    }
};
