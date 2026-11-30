// Root Engine / Packet Hero

#pragma once

#include "../Basement/Aliases/Common.h"
#include "../Basement/HAL/PlatformAtomics.h"
#include "../Basement/Misc/EnumClassFlags.h"
#include "../Basement/Misc/Thread.h"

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

private:
    class alignas(64) FJobWorker : public FThread<FJobWorker>
    {
        
    public:
        uint32 LocalFrameIndex = 0;
        
        bool Initialize() { return true; }
        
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
                    
                    Card.SystemContext.ExecuteFunc(Card.SystemContext.ArchetypeIndex, Card.SystemContext.StartIndex, Card.SystemContext.Count);
                    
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
