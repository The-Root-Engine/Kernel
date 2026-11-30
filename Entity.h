// Root Engine / Packet Hero

#pragma once

#include "../Basement/Aliases/Common.h"

struct FEntity
{
    uint32 Index = 0xFFFFFFFF;
    uint32 Generation = 0;
    
    bool IsValid() const { return Index != 0xFFFFFFFF; }
    bool operator==(const FEntity& InOther) const { return Index == InOther.Index && Generation == InOther.Generation; }
};
