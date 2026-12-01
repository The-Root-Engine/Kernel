// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/HAL/PlatformAtomics.h"
#include "../Basement/Misc/EnumClassFlags.h"
#include "../Basement/Misc/Thread.h"

#include "SystemRegistry.h"

#include <cstdio>
#include <cstring>

#define MAX_BATCHES         1024
#define MAX_UNLOCK_TARGETS  8
#define NUM_WORKERS         9

enum class EJobCardState : int32  // NOLINT(performance-enum-size)
{
    Free     = 0,
    Taken    = 1,
    Done     = 2
};
constexpr int32 operator+(EJobCardState InEnum) noexcept { return static_cast<int32>(InEnum); }

struct alignas(64) FJobGate
{
    volatile int32 PendingDependencies = 0;
};
static_assert(sizeof(FJobGate) == 64);

struct FJobSystemContext
{
    FSystemExecuteFunc ExecuteFunc = nullptr;
    uint32 SystemIndex = -1;
    uint32 ArchetypeIndex = -1;
    uint32 StartIndex = 0;
    uint32 Count = 0;
};

struct alignas(64) FJobCard
{
    FJobSystemContext SystemContext;
    volatile int32 State = +EJobCardState::Free;
    TFixedArray<int32, MAX_UNLOCK_TARGETS> UnlockSystemIndexes;
};
static_assert(sizeof(FJobCard) == 64);

struct GJobTaskScheduler
{
    
public:
    static inline FJobGate SystemGates[MAX_SYSTEMS];
    static inline TFixedArray<FJobCard, MAX_BATCHES> CardTable;
    
    static inline volatile int32 FinishedCards = 0;
    static inline volatile int32 FrameIndex = 0;
    
    static void Initialize()
    {
        for(auto& Worker : Workers) Worker.Start();
    }
    
    static uint32 AddCard(const FJobSystemContext& InSystemContext)
    {
        FJobCard Card;
        Card.State = +EJobCardState::Free;
        Card.SystemContext = InSystemContext;
        Card.UnlockSystemIndexes.Empty();
        CardTable.Emplace(Card);
        
        return CardTable.Num() - 1;
    }
    
    static void AddUnlockTarget(const uint32 InBatchIdx, const uint32 InTargetSystemID)
    {
        FJobCard& Card = CardTable[InBatchIdx];
        Card.UnlockSystemIndexes.Emplace(InTargetSystemID);
        SystemGates[InTargetSystemID].PendingDependencies++;
    }
    
    static void BuildFrameSchedule()
    {
        CardTable.Empty();
        for(auto& SystemGate : SystemGates) SystemGate.PendingDependencies = 0;
        
        const uint32 NumSystems = GSystemRegistry::Systems.Num();
        const uint32 NumArchetypes = GArchetypeArray::Items.Num();
        
        uint32 SysFirstBatch[MAX_SYSTEMS];
        uint32 SysBatchCount[MAX_SYSTEMS];
        
        for(uint32 SysIdx = 0; SysIdx < NumSystems; ++SysIdx)
        {
            const FSystemRegistryItem& SystemItem = GSystemRegistry::Systems[SysIdx];
            const FComponentMask RequiredMask = SystemItem.ReadMask | SystemItem.WriteMask;
            
            SysFirstBatch[SysIdx] = CardTable.Num();
            
            for(uint32 ArchetypeIndex = 0; ArchetypeIndex < NumArchetypes; ++ArchetypeIndex)
            {
                const FArchetypeArrayItem& ArchetypeItem = GArchetypeArray::Items[ArchetypeIndex];
                if(!EnumHasAllFlags(ArchetypeItem.Mask, RequiredMask) || ArchetypeItem.EntityCount == 0) continue;
                
                for(uint32 Start = 0; Start < ArchetypeItem.EntityCount; Start += SystemItem.BatchSize)
                {
                    const uint32 Count = FMath::Min(SystemItem.BatchSize, ArchetypeItem.EntityCount - Start);
                    AddCard(FJobSystemContext{ SystemItem.ExecuteFunc, SystemItem.ID, ArchetypeIndex, Start, Count });
                }
            }
            
            SysBatchCount[SysIdx] = CardTable.Num() - SysFirstBatch[SysIdx];
        }
        
        for(uint32 i = 0; i < NumSystems; ++i)
        {
            if(SysBatchCount[i] == 0) continue;
            
            for(uint32 j = i + 1; j < NumSystems; ++j)
            {
                if(SysBatchCount[j] == 0) continue;
                if(!GSystemRegistry::HasDataConflict(GSystemRegistry::Systems[i], GSystemRegistry::Systems[j])) continue;
                
                for(uint32 b = 0; b < SysBatchCount[i]; ++b)
                    AddUnlockTarget(SysFirstBatch[i] + b, j);
            }
        }
    }
    
    static void ExecuteFrameAndWait()
    {
        if(CardTable.Num() == 0) return;
        
        FWindowsPlatformAtomics::StoreRelease(&FinishedCards, 0);
        FWindowsPlatformAtomics::Increment(&FrameIndex);
        
        while(static_cast<uint32>(FWindowsPlatformAtomics::LoadAcquire(&FinishedCards)) < CardTable.Num())
        {
            _mm_pause();
        }
    }
    
    // JUST FOR DEBUG!
    static void DumpToDot(const char* InFilePath)
    {
        FILE* File = nullptr;
        if(fopen_s(&File, InFilePath, "w") != 0 || !File) return;
        
        fprintf(File, "digraph SystemDataDependencies {\n");
        fprintf(File, "  rankdir=TB;\n");
        fprintf(File, "  bgcolor=\"#1E1F22\";\n");
        fprintf(File, "  splines=polyline;\n");
        fprintf(File, "  nodesep=0.5;\n");
        fprintf(File, "  ranksep=0.8;\n");
        fprintf(File, "  node [shape=record, style=\"filled,rounded\", fontname=\"Consolas\", fontsize=11, fontcolor=\"#DFE1E5\", penwidth=1.5];\n");
        fprintf(File, "  edge [fontname=\"Consolas\", fontsize=9, fontcolor=\"#A9B7C6\", penwidth=1.4];\n\n");
        
        const uint32 NumSystems = GSystemRegistry::Systems.Num();
        
        uint32 BatchCounts[MAX_SYSTEMS] = {};
        for(uint32 c = 0; c < CardTable.Num(); ++c)
        {
            const uint32 SysID = CardTable[c].SystemContext.SystemIndex;
            if(SysID < MAX_SYSTEMS) BatchCounts[SysID]++;
        }
        
        for(uint32 i = 0; i < NumSystems; ++i)
        {
            const FSystemRegistryItem& Sys = GSystemRegistry::Systems[i];
            const int32 Deps = SystemGates[i].PendingDependencies;
            
            const char* FillColor = "\"#2B2D30\"";
            const char* BorderColor = "\"#4E5157\"";
            
            if(BatchCounts[i] > 0)
            {
                if(Deps == 0)
                {
                    FillColor = "\"#1E3A2F\"";
                    BorderColor = "\"#499C54\"";
                }
                else
                {
                    FillColor = "\"#3D3223\"";
                    BorderColor = "\"#D9A343\"";
                }
            }
            
            fprintf(File,
                "  sys_%u [fillcolor=%s, color=%s, label=\"{ [%u] %s | { Read: 0x%llX | Write: 0x%llX } | { Batches: %u (Size: %u) | Wait Deps: %d } }\"];\n",
                i,
                FillColor,
                BorderColor,
                i,
                Sys.DebugName,
                static_cast<unsigned long long>(Sys.ReadMask),
                static_cast<unsigned long long>(Sys.WriteMask),
                BatchCounts[i],
                Sys.BatchSize,
                Deps
            );
        }
        
        fprintf(File, "\n");
        
        for(uint32 i = 0; i < NumSystems; ++i)
        {
            if(BatchCounts[i] == 0) continue;
            const FSystemRegistryItem& SysA = GSystemRegistry::Systems[i];
            
            for(uint32 j = i + 1; j < NumSystems; ++j)
            {
                if(BatchCounts[j] == 0) continue;
                const FSystemRegistryItem& SysB = GSystemRegistry::Systems[j];
                
                if(!GSystemRegistry::HasDataConflict(SysA, SysB)) continue;
                
                const uint64 RAW = static_cast<uint64>(SysA.WriteMask & SysB.ReadMask);
                const uint64 WAR = static_cast<uint64>(SysA.ReadMask & SysB.WriteMask);
                const uint64 WAW = static_cast<uint64>(SysA.WriteMask & SysB.WriteMask);
                
                fprintf(File, "  sys_%u -> sys_%u [color=\"#E06C75\", label=\"", i, j);
                bool bFirst = true;
                if(RAW) { fprintf(File, "RAW: 0x%llX", RAW); bFirst = false; }
                if(WAR) { fprintf(File, "%sWAR: 0x%llX", bFirst ? "" : "\\n", WAR); bFirst = false; }
                if(WAW) { fprintf(File, "%sWAW: 0x%llX", bFirst ? "" : "\\n", WAW); }
                fprintf(File, "\"];\n");
            }
        }
        
        fprintf(File, "}\n");
        fclose(File);
    }

private:
    class alignas(64) FJobWorker : public FThread<FJobWorker>
    {
        
    public:
        uint32 LocalFrameIndex = 0;
        
        bool Initialize()
        {
            tracy::SetThreadName("JobWorker");
            return true;
        }
        
        bool Tick()
        {
            const uint32 CurrentFrameIndex = FWindowsPlatformAtomics::LoadAcquire(&FrameIndex);
            if(CurrentFrameIndex == LocalFrameIndex)
            {
                ::SwitchToThread();
                return true;
            }
            
            while(static_cast<uint32>(FWindowsPlatformAtomics::LoadAcquire(&FinishedCards)) < CardTable.Num())
            {
                bool bFoundWork = false;
                
                for(uint32 i = 0; i < CardTable.Num(); ++i)
                {
                    FJobCard& Card = CardTable[i];
                    
                    if(FWindowsPlatformAtomics::LoadAcquire(&Card.State) != +EJobCardState::Free)
                        continue;
                    
                    if(FWindowsPlatformAtomics::LoadAcquire(&SystemGates[Card.SystemContext.SystemIndex].PendingDependencies) > 0)
                        continue;
                    
                    if(FWindowsPlatformAtomics::CompareExchange(&Card.State, +EJobCardState::Taken, +EJobCardState::Free) != +EJobCardState::Free)
                        continue;
                    
                    bFoundWork = true;
                    {
                        ZoneScoped;
                        const char* SysName = GSystemRegistry::Systems[Card.SystemContext.SystemIndex].DebugName;
                        ZoneName(SysName, strlen(SysName));

                        Card.SystemContext.ExecuteFunc(
                            Card.SystemContext.ArchetypeIndex,
                            Card.SystemContext.StartIndex,
                            Card.SystemContext.Count
                        );
                    }
                    
                    FWindowsPlatformAtomics::StoreRelease(&Card.State, +EJobCardState::Done);
                    
                    for(const uint32 UnlockSystemIndex : Card.UnlockSystemIndexes)
                        FWindowsPlatformAtomics::Decrement(&SystemGates[UnlockSystemIndex].PendingDependencies);
                    
                    FWindowsPlatformAtomics::Increment(&FinishedCards);
                    break;
                }
                
                if(!bFoundWork)
                {
                    _mm_pause();
                }
            }
            
            LocalFrameIndex = CurrentFrameIndex;
            return true;
        }
        
        void Deinitialize() {}
    };
    
    static inline TStaticArray<FJobWorker, NUM_WORKERS> Workers;
};
