// Root Engine / Kernel

#pragma once

#define MAX_ARCHETYPES          32
#define MAX_ENTITIES            16384
#define MAX_SYSTEMS             64
#define MAX_COMPONENT_TYPES     64
#define MAX_ARCHETYPE_ENTITIES  4096

#define BATCH_MAX_ENTITIES_SMTH_IDK MAX_ARCHETYPE_ENTITIES

using FArchetypeIndex = uint32;
using FSystemIndex = uint32;
using FComponentIndex = uint32;

using FComponentMask = uint64;
using FSystemMask = uint64;

using FSystemExecuteFunc = void(*)(FArchetypeIndex InArchetypeIndex, uint32 InStartIndex, uint32 InCount);
