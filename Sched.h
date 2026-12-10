// Root Engine / Kernel

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/HAL/PlatformAtomics.h"
#include "../Basement/Misc/EnumClassFlags.h"
#include "../Basement/Misc/Thread.h"
#include "../Basement/Misc/Log.h"
#include "../Basement/Misc/FThreadMisc.h"
#include "../Basement/Math/Math.h"

#include "SystemRegistry.h"

#include <cstdio>
#include <cstring>

#define ROOT_ENGINE_KERNEL_SCHED_MAX_BATCHES        1024
#define ROOT_ENGINE_KERNEL_SCHED_MAX_WAKEUP_SYSTEMS 8
#define ROOT_ENGINE_KERNEL_SCHED_MAX_WORKERS    16

enum class ESchedUnitState : int32  // NOLINT(performance-enum-size)
{
    Free  = 0,
    Taken = 1,
    Done  = 2
};
constexpr int32 operator+(ESchedUnitState InEnum) noexcept { return static_cast<int32>(InEnum); }

struct alignas(64) FSchedBarrier
{
    volatile int32 Dependencies = 0;
};
static_assert(sizeof(FSchedBarrier) == 64);

struct FSchedSystemContext
{
    FSystemExecuteFunc ExecuteFunc = nullptr;
    
    FArchetypeIndex ArchetypeRegistryIndex = -1;
    FSystemIndex SystemRegistryIndex = -1;
    
    uint32 StartIndex = 0;
    uint32 Count = 0;
};

struct alignas(64) FSchedBatch
{
    FSchedSystemContext SystemContext;
    volatile int32 State = +ESchedUnitState::Free;
    TFixedArray<int32, ROOT_ENGINE_KERNEL_SCHED_MAX_WAKEUP_SYSTEMS> WakeupSystemIndices;
};
static_assert(sizeof(FSchedBatch) == 64);

class alignas(64) FSchedWorker : public FThread<FSchedWorker>
{
    
public:
    bool Initialize()
    {
        tracy::SetThreadName("SchedWorker");
        return true;
    }
    
    bool Tick();
    
    void Deinitialize() {}

private:
    uint32 LocalFrameIndex = 0;
};

struct GSched
{
    
public:
    alignas(64) static inline FSchedBarrier BarriersArray[MAX_SYSTEMS];
    alignas(64) static inline TFixedArray<FSchedBatch, ROOT_ENGINE_KERNEL_SCHED_MAX_BATCHES> BatchesArray;
    
    alignas(64) static inline volatile int32 CompletedBatches = 0;
    alignas(64) static inline volatile int32 FrameIndex = 0;
    alignas(64) static inline volatile int32 ActiveWorkers = 0;
    
    static void Initialize(const uint8 InWorkersNum = 9)
    {
        Workers.SetNum(InWorkersNum);
        for(auto& Worker : Workers) Worker.Start();
    }
    
    static void Build()
    {
        BatchesArray.Empty();
        for(auto& Barrier : BarriersArray) Barrier.Dependencies = 0;
        
        const uint32 NumSystems = GSystemRegistry::Systems.Num();
        const uint32 NumArchetypes = GArchetypeArray::Items.Num();
        
        uint32 SysFirstBatch[MAX_SYSTEMS] = {};
        uint32 SysBatchCount[MAX_SYSTEMS] = {};
        
        for(uint32 SysIdx = 0; SysIdx < NumSystems; ++SysIdx)
        {
            const FSystemRegistryItem& SystemItem = GSystemRegistry::Systems[SysIdx];
            const FSystemDescription& Desc = SystemItem.Description;
            
            SysFirstBatch[SysIdx] = BatchesArray.Num();
            
            if(EnumHasAnyFlags(Desc.Flags, ESystemFlags::Disabled))
            {
                SysBatchCount[SysIdx] = 0;
                continue;
            }
            
            if(EnumHasAnyFlags(Desc.Flags, ESystemFlags::NoArchetype))
            {
                AddBatch(FSchedSystemContext{ Desc.ExecuteFunc, 0, SystemItem.Index, 0, 0 });
                SysBatchCount[SysIdx] = 1;
                continue;
            }
            
            const FComponentMask RequiredMask = Desc.ReadMask | Desc.WriteMask;
            
            for(uint32 ArchetypeIndex = 0; ArchetypeIndex < NumArchetypes; ++ArchetypeIndex)
            {
                const FArchetypeArrayItem& ArchetypeItem = GArchetypeArray::Items[ArchetypeIndex];
                if(!EnumHasAllFlags(ArchetypeItem.Mask, RequiredMask) || ArchetypeItem.EntityCount == 0) continue;
                
                for(uint32 Start = 0; Start < ArchetypeItem.EntityCount; Start += Desc.BatchSize)
                    AddBatch(FSchedSystemContext{
                        Desc.ExecuteFunc,
                        ArchetypeIndex,
                        SystemItem.Index,
                        Start,
                        FMath::Min(Desc.BatchSize, ArchetypeItem.EntityCount - Start)
                    });
            }
            
            SysBatchCount[SysIdx] = BatchesArray.Num() - SysFirstBatch[SysIdx];
        }
        
        for(uint32 i = 0; i < NumSystems; ++i)
        {
            if(SysBatchCount[i] == 0) continue;
            const FSystemRegistryItem& SysA = GSystemRegistry::Systems[i];
            
            for(uint32 j = i + 1; j < NumSystems; ++j)
            {
                if(SysBatchCount[j] == 0) continue;
                const FSystemRegistryItem& SysB = GSystemRegistry::Systems[j];
                
                if(!GSystemRegistry::HasDataConflict(SysA, SysB) && !GSystemRegistry::HasExplicitDependency(SysA, SysB))
                    continue;
                
                for(uint32 b = 0; b < SysBatchCount[i]; ++b) AddBarrier(SysFirstBatch[i] + b, j);
            }
        }
    }
    
    static void ExecuteAndWait()
    {
        if(BatchesArray.Num() == 0) return;
        
        FPlatformAtomics::StoreRelease(&CompletedBatches, 0);
        FPlatformAtomics::Increment(&FrameIndex);
        
        RunExecution();
        
        while(FPlatformAtomics::LoadAcquire(&ActiveWorkers) > 0)
            FPlatformThread::Pause();
    }
    
    static void RunExecution()
    {
        while(static_cast<uint32>(FPlatformAtomics::LoadAcquire(&CompletedBatches)) < BatchesArray.Num())
            if(!TryExecuteNextBatch())
                FPlatformThread::Pause();
    }

private:
    static uint32 AddBatch(const FSchedSystemContext& InSystemContext)
    {
        FSchedBatch Batch;
        Batch.State = +ESchedUnitState::Free;
        Batch.SystemContext = InSystemContext;
        Batch.WakeupSystemIndices.Empty();
        BatchesArray.Emplace(Batch);
        
        return BatchesArray.Num() - 1;
    }
    
    static void AddBarrier(const uint32 InBatchIndex, const uint32 InTargetSystemID)
    {
        FSchedBatch& Batch = BatchesArray[InBatchIndex];
        Batch.WakeupSystemIndices.Emplace(InTargetSystemID);
        BarriersArray[InTargetSystemID].Dependencies++;
    }
    
    static bool TryExecuteNextBatch()
    {
        const bool bIsInMainThread = FThreadMisc::IsInMainThread();
        bool bFoundWork = false;
        
        for(uint32 i = 0; i < BatchesArray.Num(); ++i)
        {
            FSchedBatch& Card = BatchesArray[i];
            
            if(FPlatformAtomics::LoadAcquire(&Card.State) != +ESchedUnitState::Free)
                continue;
            
            const FSystemIndex SystemIndex = Card.SystemContext.SystemRegistryIndex;
            if(FPlatformAtomics::LoadAcquire(&BarriersArray[SystemIndex].Dependencies) > 0)
                continue;
            
            const ESystemFlags SystemFlags = GSystemRegistry::Systems[SystemIndex].Description.Flags;
            
            if(EnumHasAnyFlags(SystemFlags, ESystemFlags::OnlyInMainThread) && !bIsInMainThread)
                continue;
            
            if(EnumHasAnyFlags(SystemFlags, ESystemFlags::OnlyInSchedThread) && bIsInMainThread)
                continue;
            
            if(FPlatformAtomics::CompareExchange(&Card.State, +ESchedUnitState::Taken, +ESchedUnitState::Free) != +ESchedUnitState::Free)
                continue;
            
            bFoundWork = true;
            // RE_LOG_LOG("Work Found! LocalFrameIndex: %i", 12);
            
            {
                ZoneScoped;
                const char* SysName = GSystemRegistry::Systems[Card.SystemContext.SystemRegistryIndex].Description.DebugName;
                ZoneName(SysName, strlen(SysName));
                
                Card.SystemContext.ExecuteFunc(
                    Card.SystemContext.ArchetypeRegistryIndex,
                    Card.SystemContext.StartIndex,
                    Card.SystemContext.Count
                );
            }
            
            FPlatformAtomics::StoreRelease(&Card.State, +ESchedUnitState::Done);
            
            for(const uint32 UnlockSystemIndex : Card.WakeupSystemIndices)
                FPlatformAtomics::Decrement(&BarriersArray[UnlockSystemIndex].Dependencies);
            
            FPlatformAtomics::Increment(&CompletedBatches);
            break;
        }
        
        return bFoundWork;
    }
    
    static inline TFixedArray<FSchedWorker, ROOT_ENGINE_KERNEL_SCHED_MAX_WORKERS> Workers;
};

inline bool FSchedWorker::Tick()
{
    const uint32 CurrentFrameIndex = FPlatformAtomics::LoadAcquire(&GSched::FrameIndex);
    if(CurrentFrameIndex == LocalFrameIndex)
    {
        FPlatformThread::Yield();
        return true;
    }
    
    FPlatformAtomics::Increment(&GSched::ActiveWorkers);
    GSched::RunExecution();
    LocalFrameIndex = CurrentFrameIndex;
    FPlatformAtomics::Decrement(&GSched::ActiveWorkers);
    
    return true;
}

static void SchedDump(const char* InFilePath)
{
    FILE* File = std::fopen(InFilePath, "w");
    if(!File) return;
    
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
    for(uint32 c = 0; c < GSched::BatchesArray.Num(); ++c)
    {
        const uint32 SysID = GSched::BatchesArray[c].SystemContext.SystemRegistryIndex;
        if(SysID < MAX_SYSTEMS) BatchCounts[SysID]++;
    }
    
    for(uint32 i = 0; i < NumSystems; ++i)
    {
        const FSystemRegistryItem& Sys = GSystemRegistry::Systems[i];
        const FSystemDescription& Desc = Sys.Description;
        const int32 WaitBatches = GSched::BarriersArray[i].Dependencies;
        
        const char* FillColor = "\"#2B2D30\"";
        const char* BorderColor = "\"#4E5157\"";
        
        if(BatchCounts[i] > 0)
        {
            if(WaitBatches == 0)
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
            "  sys_%u [fillcolor=%s, color=%s, label=\"{ [%u] %s | { Read: 0x%llX | Write: 0x%llX } | { Batches: %u (Size: %u) | Wait Batches: %d } }\"];\n",
            i,
            FillColor,
            BorderColor,
            i,
            Desc.DebugName,
            static_cast<unsigned long long>(Desc.ReadMask),
            static_cast<unsigned long long>(Desc.WriteMask),
            BatchCounts[i],
            Desc.BatchSize,
            WaitBatches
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
            
            const bool bConflict = GSystemRegistry::HasDataConflict(SysA, SysB);
            const bool bExplicit = GSystemRegistry::HasExplicitDependency(SysA, SysB);
            if(!bConflict && !bExplicit) continue;
            
            const uint64 RAW = static_cast<uint64>(SysA.Description.WriteMask & SysB.Description.ReadMask);
            const uint64 WAR = static_cast<uint64>(SysA.Description.ReadMask & SysB.Description.WriteMask);
            const uint64 WAW = static_cast<uint64>(SysA.Description.WriteMask & SysB.Description.WriteMask);
            
            fprintf(File, "  sys_%u -> sys_%u [color=\"%s\", label=\"", i, j, bConflict ? "#E06C75" : "#61AFEF");
            bool bFirst = true;
            if(bExplicit) { fprintf(File, "After"); bFirst = false; }
            if(RAW) { fprintf(File, "%sRAW: 0x%llX", bFirst ? "" : "\\n", RAW); bFirst = false; }
            if(WAR) { fprintf(File, "%sWAR: 0x%llX", bFirst ? "" : "\\n", WAR); bFirst = false; }
            if(WAW) { fprintf(File, "%sWAW: 0x%llX", bFirst ? "" : "\\n", WAW); }
            fprintf(File, "\"];\n");
        }
    }
    
    fprintf(File, "}\n");
    fclose(File);
}
