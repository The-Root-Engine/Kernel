// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"

#include "Define.h"

struct FEntity
{
    FEntityIndex Index = 0xFFFFFFFF;
    uint32 Generation = 0;
    
    bool IsValid() const { return Index != 0xFFFFFFFF; }
    bool operator==(const FEntity& InOther) const { return Index == InOther.Index && Generation == InOther.Generation; }
};
