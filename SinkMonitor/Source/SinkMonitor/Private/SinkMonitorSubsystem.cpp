#include "SinkMonitorSubsystem.h"

#include "Buildables/FGBuildableConveyorBase.h"
#include "Buildables/FGBuildableResourceSink.h"
#include "Buildables/FGCentralStorageContainer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGCentralStorageSubsystem.h"
#include "FGFactoryConnectionComponent.h"
#include "FGInventoryComponent.h"
#include "FGPlayerController.h"
#include "FGRecipeManager.h"
#include "FGResourceSinkSubsystem.h"
#include "FGSchematicManager.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Registry/ModContentRegistry.h"
#include "SinkMonitorContent.h"
#include "SinkMonitorModule.h"
#include "SinkMonitorRemoteCallObject.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"

namespace
{
TAtomic<ASinkMonitorSubsystem*> GAuthoritySinkMonitorSubsystem{nullptr};
TAtomic<const UWorld*> GAuthoritySinkMonitorWorld{nullptr};

constexpr float SinkMonitorReplicationIntervalSeconds = 1.0f;
constexpr float SinkMonitorMaxSimDeltaSeconds = 0.25f;
constexpr float SinkMonitorSourceExpirySeconds = 600.0f;
constexpr int32 SinkMonitorMaxSourcesPerItem = 8;

std::size_t ResolveTrackerWindowSeconds(ESinkMonitorAvgWindow AvgWindow)
{
	switch (AvgWindow)
	{
	case ESinkMonitorAvgWindow::FiveMinutes:
		return SinkMonitorCore::kMediumWindowSeconds;
	case ESinkMonitorAvgWindow::TenMinutes:
		return SinkMonitorCore::kLongWindowSeconds;
	case ESinkMonitorAvgWindow::OneMinute:
	default:
		return SinkMonitorCore::kShortWindowSeconds;
	}
}

float ComputeSinkMaxInputRatePerMin(const AFGBuildableResourceSink* SinkActor)
{
	if (!IsValid(SinkActor))
	{
		return 0.0f;
	}

	float TotalMaxItemsPerMin = 0.0f;
	const TArray<UFGFactoryConnectionComponent*> Connections = SinkActor->GetConnectionComponents();
	for (const UFGFactoryConnectionComponent* Conn : Connections)
	{
		if (!Conn || Conn->GetDirection() != EFactoryConnectionDirection::FCD_INPUT)
		{
			continue;
		}

		const UFGFactoryConnectionComponent* Connected = Conn->GetConnection();
		if (!Connected)
		{
			continue;
		}

		AActor* Owner = Connected->GetOuterBuildable();
		if (!Owner)
		{
			Owner = Connected->GetOwner();
		}

		if (const AFGBuildableConveyorBase* Belt = Cast<AFGBuildableConveyorBase>(Owner))
		{
			const float SpeedCmPerSec = Belt->GetSpeed();
			if (SpeedCmPerSec > 0.0f && AFGBuildableConveyorBase::ITEM_SPACING > 0.0f)
			{
				TotalMaxItemsPerMin += (SpeedCmPerSec / AFGBuildableConveyorBase::ITEM_SPACING) * 60.0f;
			}
		}
	}

	return TotalMaxItemsPerMin;
}

const TCHAR* Tier2ResourceSinkSchematicPath =
	TEXT("/Game/FactoryGame/Schematics/Progression/Schematic_2-2.Schematic_2-2_C");
const TCHAR* VanillaResourceSinkRecipePath =
	TEXT("/Game/FactoryGame/Recipes/Buildings/Recipe_ResourceSink.Recipe_ResourceSink_C");
} // namespace

ASinkMonitorSubsystem::ASinkMonitorSubsystem()
{
	ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);

	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.bTickEvenWhenPaused = false;
}

ASinkMonitorSubsystem* ASinkMonitorSubsystem::Get(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	if (USubsystemActorManager* SubsystemManager = World->GetSubsystem<USubsystemActorManager>())
	{
		return SubsystemManager->GetSubsystemActor<ASinkMonitorSubsystem>();
	}
	return nullptr;
}

ASinkMonitorSubsystem* ASinkMonitorSubsystem::GetAuthorityInstanceThreadSafe(const UWorld* ExpectedWorld)
{
	ASinkMonitorSubsystem* Sub = GAuthoritySinkMonitorSubsystem.Load();
	if (!Sub)
	{
		return nullptr;
	}
	if (ExpectedWorld && GAuthoritySinkMonitorWorld.Load() != ExpectedWorld)
	{
		return nullptr;
	}
	return Sub;
}

ASinkMonitorSubsystem* ASinkMonitorSubsystem::GetSinkMonitorSubsystem(UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	return Get(WorldContext->GetWorld());
}

void ASinkMonitorSubsystem::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		GAuthoritySinkMonitorWorld.Store(GetWorld());
		GAuthoritySinkMonitorSubsystem.Store(this);
	}

	RefreshSinkableCatalog();

	if (HasAuthority())
	{
		if (bPendingSaveRestore)
		{
			RestoreSavedRecords();
		}
		BindSchematicDelegate();
		SyncTerminalSchematicUnlock();
		TryRegisterFactoryTickHandler();
		bReplicationDirty = true;
		RebuildReplicatedSnapshot();
	}
	else
	{
		RebuildClientLookupCaches();
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			DelayedSyncTimerHandle,
			this,
			&ASinkMonitorSubsystem::HandleDelayedInitSync,
			1.5f,
			false);
	}
}

void ASinkMonitorSubsystem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnregisterFactoryTickHandler();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DelayedSyncTimerHandle);

		if (bSchematicDelegateBound)
		{
			if (AFGSchematicManager* SchematicMgr = AFGSchematicManager::Get(World))
			{
				SchematicMgr->PurchasedSchematicDelegate.RemoveDynamic(
					this, &ASinkMonitorSubsystem::HandleSchematicPurchased);
			}
			bSchematicDelegateBound = false;
		}
	}

	if (HasAuthority() && GAuthoritySinkMonitorSubsystem.Load() == this)
	{
		GAuthoritySinkMonitorSubsystem.Store(nullptr);
		GAuthoritySinkMonitorWorld.Store(nullptr);
	}

	Super::EndPlay(EndPlayReason);
}

void ASinkMonitorSubsystem::TryRegisterFactoryTickHandler()
{
	if (!HasAuthority() || bFactoryTickHandlerRegistered)
	{
		return;
	}

	if (AFGBuildableSubsystem* BuildableSub = AFGBuildableSubsystem::Get(GetWorld()))
	{
		BuildableSub->AddFactoryTickHandler(this);
		RegisteredBuildableSubsystem = BuildableSub;
		bFactoryTickHandlerRegistered = true;
	}
}

void ASinkMonitorSubsystem::UnregisterFactoryTickHandler()
{
	if (bFactoryTickHandlerRegistered)
	{
		if (AFGBuildableSubsystem* BuildableSub = RegisteredBuildableSubsystem.Get())
		{
			BuildableSub->RemoveFactoryTickHandler(this);
		}
		else if (AFGBuildableSubsystem* FallbackSub = AFGBuildableSubsystem::Get(GetWorld()))
		{
			FallbackSub->RemoveFactoryTickHandler(this);
		}
	}

	RegisteredBuildableSubsystem.Reset();
	bFactoryTickHandlerRegistered = false;
	bHasReceivedFactoryTick = false;
}

void ASinkMonitorSubsystem::AdvanceSimulationStep(float DeltaSeconds)
{
	DrainPendingSinkEvents();
	const bool bSecondCompleted = TickTrackersAndPruneSources(DeltaSeconds);

	ReplicationAccumulatorSeconds += DeltaSeconds;
	if (bSecondCompleted || ReplicationAccumulatorSeconds >= SinkMonitorReplicationIntervalSeconds || bReplicationDirty)
	{
		ReplicationAccumulatorSeconds = 0.0f;
		bReplicationDirty = false;
		RebuildReplicatedSnapshot();
	}
}

void ASinkMonitorSubsystem::PostFactoryTick(AFGBuildableSubsystem* subsystem, float deltaTime)
{
	if (!HasAuthority())
	{
		return;
	}

	bHasReceivedFactoryTick = true;

	if (deltaTime > 0.0f && FMath::IsFinite(deltaTime))
	{
		AdvanceSimulationStep(deltaTime);
	}
	else if (bReplicationDirty)
	{
		ReplicationAccumulatorSeconds = 0.0f;
		bReplicationDirty = false;
		RebuildReplicatedSnapshot();
	}
}

void ASinkMonitorSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!HasAuthority())
	{
		return;
	}

	TryRegisterFactoryTickHandler();

	if (bHasReceivedFactoryTick)
	{
		if (bReplicationDirty)
		{
			ReplicationAccumulatorSeconds = 0.0f;
			bReplicationDirty = false;
			RebuildReplicatedSnapshot();
		}
		return;
	}

	AdvanceSimulationStep(FMath::Clamp(DeltaTime, 0.0f, SinkMonitorMaxSimDeltaSeconds));
}

void ASinkMonitorSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASinkMonitorSubsystem, ReplicatedItemStats);
	DOREPLIFETIME(ASinkMonitorSubsystem, ReplicatedActiveSources);
	DOREPLIFETIME(ASinkMonitorSubsystem, ReplicatedSessionElapsedSeconds);
}

int32 ASinkMonitorSubsystem::GetSessionElapsedSeconds() const
{
	return HasAuthority()
		? static_cast<int32>(FMath::Min<int64>(ItemTracker.GetSessionCompletedSeconds(), static_cast<int64>(MAX_int32)))
		: ReplicatedSessionElapsedSeconds;
}

void ASinkMonitorSubsystem::PreSaveGame_Implementation(int32 saveVersion, int32 gameVersion)
{
	SavedItemRecords.Reset();
	for (const TSubclassOf<UFGItemDescriptor>& ItemClass : RootedItemClasses)
	{
		UClass* RawClass = ItemClass.Get();
		if (!RawClass)
		{
			continue;
		}
		const SinkMonitorCore::FItemRateRingBuffer* Buffer = ItemTracker.Find(RawClass);
		const int64 Lifetime = Buffer ? Buffer->GetLifetimeTotal() : 0;
		const bool bPinned = PinnedItems.Contains(ItemClass);
		if (Lifetime > 0 || bPinned)
		{
			FSinkSavedItemRecord Record;
			Record.ItemClass = ItemClass;
			Record.LifetimeTotalSunk = Lifetime;
			Record.bIsPinned = bPinned;
			SavedItemRecords.Add(MoveTemp(Record));
		}
	}
}

void ASinkMonitorSubsystem::PostSaveGame_Implementation(int32 saveVersion, int32 gameVersion)
{
}

void ASinkMonitorSubsystem::PreLoadGame_Implementation(int32 saveVersion, int32 gameVersion)
{
}

void ASinkMonitorSubsystem::PostLoadGame_Implementation(int32 saveVersion, int32 gameVersion)
{
	bPendingSaveRestore = true;
}

void ASinkMonitorSubsystem::GatherDependencies_Implementation(TArray<UObject*>& out_dependentObjects)
{
}

bool ASinkMonitorSubsystem::NeedTransform_Implementation()
{
	return false;
}

bool ASinkMonitorSubsystem::ShouldSave_Implementation() const
{
	return true;
}

void ASinkMonitorSubsystem::EnqueueSunkItemFromFactoryThread(
	TSubclassOf<UFGItemDescriptor> ItemClass,
	uint64 SinkUniqueId,
	const FVector& SinkWorldLocation)
{
	if (!ItemClass)
	{
		return;
	}

	FSinkQueuedEvent Event;
	Event.ItemClass = ItemClass;
	Event.SinkUniqueId = SinkUniqueId;
	Event.SinkWorldLocation = SinkWorldLocation;
	PendingSinkEvents.Enqueue(Event);
}

void ASinkMonitorSubsystem::EnqueueDepotUploadFromAnyThread(TSubclassOf<UFGItemDescriptor> ItemClass)
{
	if (!ItemClass)
	{
		return;
	}

	PendingDepotUploadEvents.Enqueue(ItemClass);
}

void ASinkMonitorSubsystem::RefreshSinkableCatalog()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AFGResourceSinkSubsystem* SinkSubsystem = AFGResourceSinkSubsystem::Get(World);
	if (!SinkSubsystem)
	{
		return;
	}

	// 1. Read all points already cached in AFGResourceSinkSubsystem (via AccessTransformers).
	for (const TPair<TSubclassOf<UFGItemDescriptor>, FResourceSinkValuePair32>& Pair : SinkSubsystem->mCachedResourceSinkPoints)
	{
		RegisterCatalogItem(Pair.Key, Pair.Value.Value, Pair.Value.TrackType);
	}

	// 2. Cross-check ModContentRegistry to catch late-registered or modded descriptors.
	if (UModContentRegistry* Registry = UModContentRegistry::Get(World))
	{
		const TArray<FGameObjectRegistration> LoadedItems = Registry->GetLoadedItemDescriptors();
		for (const FGameObjectRegistration& Reg : LoadedItems)
		{
			if (Reg.HasAnyFlags(EGameObjectRegistrationFlags::Removed))
			{
				continue;
			}
			UClass* ObjClass = Cast<UClass>(Reg.RegisteredObject.Get());
			if (!ObjClass || !ObjClass->IsChildOf(UFGItemDescriptor::StaticClass()))
			{
				continue;
			}

			TSubclassOf<UFGItemDescriptor> ItemClass(ObjClass);
			if (CatalogIndexByClass.Contains(ObjClass))
			{
				continue;
			}

			int32 Points = 0;
			EResourceSinkTrack Track = EResourceSinkTrack::RST_Default;
			if (SinkSubsystem->FindResourceSinkPointsForItem(ItemClass, Points, Track))
			{
				RegisterCatalogItem(ItemClass, Points, Track);
			}
		}
	}

	CatalogList.Sort([](const FCatalogItemMeta& A, const FCatalogItemMeta& B)
	{
		return A.DisplayName.ToString() < B.DisplayName.ToString();
	});

	CatalogIndexByClass.Reset();
	for (int32 Idx = 0; Idx < CatalogList.Num(); ++Idx)
	{
		if (CatalogList[Idx].ItemClass)
		{
			CatalogIndexByClass.Add(CatalogList[Idx].ItemClass.Get(), Idx);
		}
	}

	UE_LOG(LogSinkMonitor, Log, TEXT("Sinkable item catalog refreshed (%d valid items)."), CatalogList.Num());
}

void ASinkMonitorSubsystem::RegisterCatalogItem(
	TSubclassOf<UFGItemDescriptor> ItemClass,
	int32 PointValue,
	EResourceSinkTrack SinkTrack,
	bool bAllowNonSinkable)
{
	UClass* RawClass = ItemClass.Get();
	if (!RawClass || RawClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return;
	}

	if (!bAllowNonSinkable && PointValue <= 0)
	{
		return;
	}

	if (!bAllowNonSinkable && UFGItemDescriptor::GetForm(ItemClass) != EResourceForm::RF_SOLID)
	{
		return;
	}

	if (const int32* ExistingIdx = CatalogIndexByClass.Find(RawClass))
	{
		if (PointValue > 0)
		{
			CatalogList[*ExistingIdx].PointValue = PointValue;
			CatalogList[*ExistingIdx].SinkTrack = SinkTrack;
		}
		return;
	}

	FText DisplayName = UFGItemDescriptor::GetItemName(ItemClass);
	if (DisplayName.IsEmpty())
	{
		DisplayName = FText::FromString(RawClass->GetName());
	}

	FCatalogItemMeta Meta;
	Meta.ItemClass = ItemClass;
	Meta.DisplayName = MoveTemp(DisplayName);
	Meta.PointValue = PointValue > 0 ? PointValue : 0;
	Meta.SinkTrack = SinkTrack;

	const int32 NewIndex = CatalogList.Add(MoveTemp(Meta));
	CatalogIndexByClass.Add(RawClass, NewIndex);
	RootedItemClasses.AddUnique(ItemClass);
}

void ASinkMonitorSubsystem::RefreshSinkMaxRatesCache()
{
	if (!HasAuthority())
	{
		return;
	}

	SinkMaxRateByUniqueId.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<AFGBuildableResourceSink> It(World); It; ++It)
	{
		AFGBuildableResourceSink* SinkActor = *It;
		if (!IsValid(SinkActor))
		{
			continue;
		}
		SinkMaxRateByUniqueId.Add(
			static_cast<uint64>(SinkActor->GetUniqueID()),
			ComputeSinkMaxInputRatePerMin(SinkActor));
	}
}

void ASinkMonitorSubsystem::RefreshDepotUploaderCountsCache()
{
	if (!HasAuthority())
	{
		return;
	}

	DepotUploaderCountByItem.Reset();
	UWorld* World = GetWorld();
	AFGCentralStorageSubsystem* CentralSub = World ? AFGCentralStorageSubsystem::Get(World) : nullptr;
	if (!CentralSub)
	{
		return;
	}

	const TArray<AFGCentralStorageContainer*> Containers = CentralSub->GetCentralStorageContainers();
	for (AFGCentralStorageContainer* Container : Containers)
	{
		if (!IsValid(Container))
		{
			continue;
		}

		UFGInventoryComponent* Inv = Container->GetStorageInventory();
		if (!Inv)
		{
			continue;
		}

		TSet<UClass*> SeenInContainer;
		const int32 NumSlots = Inv->GetSizeLinear();
		for (int32 SlotIdx = 0; SlotIdx < NumSlots; ++SlotIdx)
		{
			FInventoryStack Stack;
			if (!Inv->GetStackFromIndex(SlotIdx, Stack) || !Stack.HasItems())
			{
				continue;
			}

			UClass* RawItemClass = Stack.Item.GetItemClass().Get();
			if (RawItemClass && !SeenInContainer.Contains(RawItemClass))
			{
				SeenInContainer.Add(RawItemClass);
				DepotUploaderCountByItem.FindOrAdd(RawItemClass) += 1;
			}
		}
	}
}

void ASinkMonitorSubsystem::DrainPendingSinkEvents()
{
	UWorld* World = GetWorld();
	const double NowWorldTime = World ? World->GetTimeSeconds() : 0.0;
	AFGResourceSinkSubsystem* SinkSubsystem = World ? AFGResourceSinkSubsystem::Get(World) : nullptr;

	FSinkQueuedEvent Event;
	while (PendingSinkEvents.Dequeue(Event))
	{
		UClass* RawClass = Event.ItemClass.Get();
		if (!RawClass)
		{
			continue;
		}

		RootedItemClasses.AddUnique(Event.ItemClass);

		// Lazy-discover dynamically registered items if they were not in initial catalog.
		if (!CatalogIndexByClass.Contains(RawClass) && SinkSubsystem)
		{
			int32 Points = 0;
			EResourceSinkTrack Track = EResourceSinkTrack::RST_Default;
			if (SinkSubsystem->FindResourceSinkPointsForItem(Event.ItemClass, Points, Track))
			{
				RegisterCatalogItem(Event.ItemClass, Points, Track);
			}
		}

		ItemTracker.RecordSunk(RawClass, 1);

		if (Event.SinkUniqueId != 0)
		{
			const FSinkSourceKey SourceKey{RawClass, Event.SinkUniqueId};
			SourceTracker.RecordSunk(SourceKey, 1);

			TArray<uint64>& SinkIds = ActiveSinkIdsByItem.FindOrAdd(RawClass);
			SinkIds.AddUnique(Event.SinkUniqueId);

			FSinkSourceRuntimeMeta& SourceMeta = SourceMetaMap.FindOrAdd(TPair<UClass*, uint64>(RawClass, Event.SinkUniqueId));
			SourceMeta.WorldLocation = Event.SinkWorldLocation;
			SourceMeta.LastSunkWorldTime = NowWorldTime;
		}
	}

	TSubclassOf<UFGItemDescriptor> DepotItemClass;
	while (PendingDepotUploadEvents.Dequeue(DepotItemClass))
	{
		UClass* RawClass = DepotItemClass.Get();
		if (!RawClass)
		{
			continue;
		}

		RootedItemClasses.AddUnique(DepotItemClass);

		if (!CatalogIndexByClass.Contains(RawClass))
		{
			int32 Points = 0;
			EResourceSinkTrack Track = EResourceSinkTrack::RST_Default;
			if (SinkSubsystem && SinkSubsystem->FindResourceSinkPointsForItem(DepotItemClass, Points, Track) && Points > 0)
			{
				RegisterCatalogItem(DepotItemClass, Points, Track);
			}
			else
			{
				RegisterCatalogItem(DepotItemClass, 0, EResourceSinkTrack::RST_Default, true);
			}
		}

		DepotTracker.RecordSunk(RawClass, 1);
	}
}

bool ASinkMonitorSubsystem::TickTrackersAndPruneSources(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.0f)
	{
		return false;
	}

	const int32 WholeSecondsAdvanced = ItemTracker.Tick(static_cast<double>(DeltaSeconds));
	if (WholeSecondsAdvanced <= 0)
	{
		return false;
	}

	// Advance SourceTracker and DepotTracker in lockstep so elapsed clocks stay aligned.
	SourceTracker.AdvanceWholeSeconds(WholeSecondsAdvanced);
	DepotTracker.AdvanceWholeSeconds(WholeSecondsAdvanced);

	const double NowWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (auto It = ActiveSinkIdsByItem.CreateIterator(); It; ++It)
	{
		UClass* RawClass = It->Key;
		TArray<uint64>& SinkIds = It->Value;

		for (int32 i = SinkIds.Num() - 1; i >= 0; --i)
		{
			const uint64 SinkId = SinkIds[i];
			const FSinkSourceKey SourceKey{RawClass, SinkId};
			const SinkMonitorCore::FItemRateRingBuffer* Buffer = SourceTracker.Find(SourceKey);
			const FSinkSourceRuntimeMeta* Meta = SourceMetaMap.Find(TPair<UClass*, uint64>(RawClass, SinkId));

			const bool bRateZero = !Buffer || !Buffer->HasRecentActivity();
			const bool bExpired = !Meta || (NowWorldTime - Meta->LastSunkWorldTime) > SinkMonitorSourceExpirySeconds;
			if (bRateZero && bExpired)
			{
				SourceMetaMap.Remove(TPair<UClass*, uint64>(RawClass, SinkId));
				SinkIds.RemoveAtSwap(i);
			}
		}

		if (SinkIds.IsEmpty())
		{
			It.RemoveCurrent();
		}
	}

	return true;
}

void ASinkMonitorSubsystem::ComputeAuthorityMaxSinkRates(
	UClass* RawClass,
	int64 SourceElapsed,
	float& OutMax1m,
	float& OutMax5m,
	float& OutMax10m,
	int32& OutActiveSinkCount) const
{
	OutMax1m = 0.0f;
	OutMax5m = 0.0f;
	OutMax10m = 0.0f;
	OutActiveSinkCount = 0;

	const TArray<uint64>* SinkIds = ActiveSinkIdsByItem.Find(RawClass);
	if (!SinkIds)
	{
		return;
	}

	for (uint64 SinkId : *SinkIds)
	{
		const SinkMonitorCore::FItemRateRingBuffer* SrcBuf = SourceTracker.Find(FSinkSourceKey{RawClass, SinkId});
		if (!SrcBuf)
		{
			continue;
		}

		const float SinkMaxRate = SinkMaxRateByUniqueId.FindRef(SinkId);
		if (SrcBuf->GetItemsPerMinute1m(SourceElapsed) > 0.0)
		{
			OutMax1m += SinkMaxRate;
		}
		if (SrcBuf->GetItemsPerMinute5m(SourceElapsed) > 0.0)
		{
			OutMax5m += SinkMaxRate;
		}
		if (SrcBuf->GetItemsPerMinute10m(SourceElapsed) > 0.0)
		{
			OutMax10m += SinkMaxRate;
			++OutActiveSinkCount;
		}
	}
}

void ASinkMonitorSubsystem::PopulateItemEntry(
	UClass* RawClass,
	const FCatalogItemMeta& Meta,
	FSinkableItemEntry& OutEntry) const
{
	OutEntry.ItemClass = Meta.ItemClass;
	OutEntry.DisplayName = Meta.DisplayName;
	OutEntry.PointValue = Meta.PointValue;
	OutEntry.SinkTrack = Meta.SinkTrack;

	if (HasAuthority())
	{
		const int64 SessionElapsed = ItemTracker.GetSessionCompletedSeconds();
		const int64 SourceElapsed = SourceTracker.GetSessionCompletedSeconds();
		const int64 DepotElapsed = DepotTracker.GetSessionCompletedSeconds();

		if (const SinkMonitorCore::FItemRateRingBuffer* Buffer = ItemTracker.Find(RawClass))
		{
			OutEntry.CurrentItemsPerMin = static_cast<float>(Buffer->GetItemsPerMinute1m(SessionElapsed));
			OutEntry.ItemsPerMin5m = static_cast<float>(Buffer->GetItemsPerMinute5m(SessionElapsed));
			OutEntry.ItemsPerMin10m = static_cast<float>(Buffer->GetItemsPerMinute10m(SessionElapsed));
			OutEntry.SessionTotalSunk = Buffer->GetSessionTotal();
			OutEntry.LifetimeTotalSunk = Buffer->GetLifetimeTotal();
		}
		else
		{
			OutEntry.CurrentItemsPerMin = 0.0f;
			OutEntry.ItemsPerMin5m = 0.0f;
			OutEntry.ItemsPerMin10m = 0.0f;
			OutEntry.SessionTotalSunk = 0;
			OutEntry.LifetimeTotalSunk = 0;
		}

		if (const SinkMonitorCore::FItemRateRingBuffer* DepotBuf = DepotTracker.Find(RawClass))
		{
			OutEntry.DepotItemsPerMin = static_cast<float>(DepotBuf->GetItemsPerMinute1m(DepotElapsed));
			OutEntry.DepotItemsPerMin5m = static_cast<float>(DepotBuf->GetItemsPerMinute5m(DepotElapsed));
			OutEntry.DepotItemsPerMin10m = static_cast<float>(DepotBuf->GetItemsPerMinute10m(DepotElapsed));
		}
		else
		{
			OutEntry.DepotItemsPerMin = 0.0f;
			OutEntry.DepotItemsPerMin5m = 0.0f;
			OutEntry.DepotItemsPerMin10m = 0.0f;
		}

		OutEntry.DepotUploaderCount = DepotUploaderCountByItem.FindRef(RawClass);
		OutEntry.bIsPinned = PinnedItems.Contains(Meta.ItemClass);
		ComputeAuthorityMaxSinkRates(
			RawClass,
			SourceElapsed,
			OutEntry.MaxSinkItemsPerMin,
			OutEntry.MaxSinkItemsPerMin5m,
			OutEntry.MaxSinkItemsPerMin10m,
			OutEntry.ActiveSinkCount);
	}
	else if (const FSinkReplicatedItemStat* Stat = ClientStatsCache.Find(RawClass))
	{
		OutEntry.CurrentItemsPerMin = Stat->CurrentItemsPerMin;
		OutEntry.ItemsPerMin5m = Stat->ItemsPerMin5m;
		OutEntry.ItemsPerMin10m = Stat->ItemsPerMin10m;
		OutEntry.MaxSinkItemsPerMin = Stat->MaxSinkItemsPerMin;
		OutEntry.MaxSinkItemsPerMin5m = Stat->MaxSinkItemsPerMin5m;
		OutEntry.MaxSinkItemsPerMin10m = Stat->MaxSinkItemsPerMin10m;
		OutEntry.DepotItemsPerMin = Stat->DepotItemsPerMin;
		OutEntry.DepotItemsPerMin5m = Stat->DepotItemsPerMin5m;
		OutEntry.DepotItemsPerMin10m = Stat->DepotItemsPerMin10m;
		OutEntry.DepotUploaderCount = Stat->DepotUploaderCount;
		OutEntry.SessionTotalSunk = Stat->SessionTotalSunk;
		OutEntry.LifetimeTotalSunk = Stat->LifetimeTotalSunk;
		OutEntry.ActiveSinkCount = Stat->ActiveSinkCount;
		OutEntry.bIsPinned = Stat->bIsPinned;
	}
	else
	{
		OutEntry.CurrentItemsPerMin = 0.0f;
		OutEntry.ItemsPerMin5m = 0.0f;
		OutEntry.ItemsPerMin10m = 0.0f;
		OutEntry.MaxSinkItemsPerMin = 0.0f;
		OutEntry.MaxSinkItemsPerMin5m = 0.0f;
		OutEntry.MaxSinkItemsPerMin10m = 0.0f;
		OutEntry.DepotItemsPerMin = 0.0f;
		OutEntry.DepotItemsPerMin5m = 0.0f;
		OutEntry.DepotItemsPerMin10m = 0.0f;
		OutEntry.DepotUploaderCount = 0;
		OutEntry.SessionTotalSunk = 0;
		OutEntry.LifetimeTotalSunk = 0;
		OutEntry.ActiveSinkCount = 0;
		OutEntry.bIsPinned = false;
	}

	const float PtsEach = static_cast<float>(OutEntry.PointValue);
	OutEntry.CurrentPointsPerMin = OutEntry.CurrentItemsPerMin * PtsEach;
	OutEntry.PointsPerMin5m = OutEntry.ItemsPerMin5m * PtsEach;
	OutEntry.PointsPerMin10m = OutEntry.ItemsPerMin10m * PtsEach;
}

void ASinkMonitorSubsystem::RebuildReplicatedSnapshot()
{
	if (!HasAuthority())
	{
		return;
	}

	RefreshSinkMaxRatesCache();
	RefreshDepotUploaderCountsCache();

	ReplicatedSessionElapsedSeconds = GetSessionElapsedSeconds();
	ReplicatedItemStats.Reset();
	ReplicatedActiveSources.Reset();

	const int64 SessionElapsed = ItemTracker.GetSessionCompletedSeconds();
	const int64 SourceElapsed = SourceTracker.GetSessionCompletedSeconds();
	const int64 DepotElapsed = DepotTracker.GetSessionCompletedSeconds();
	for (const TSubclassOf<UFGItemDescriptor>& ItemClass : RootedItemClasses)
	{
		UClass* RawClass = ItemClass.Get();
		if (!RawClass)
		{
			continue;
		}

		const SinkMonitorCore::FItemRateRingBuffer* Buffer = ItemTracker.Find(RawClass);
		const float Rate1m = Buffer ? static_cast<float>(Buffer->GetItemsPerMinute1m(SessionElapsed)) : 0.0f;
		const float Rate5m = Buffer ? static_cast<float>(Buffer->GetItemsPerMinute5m(SessionElapsed)) : 0.0f;
		const float Rate10m = Buffer ? static_cast<float>(Buffer->GetItemsPerMinute10m(SessionElapsed)) : 0.0f;
		const int64 SessionTotal = Buffer ? Buffer->GetSessionTotal() : 0;
		const int64 LifetimeTotal = Buffer ? Buffer->GetLifetimeTotal() : 0;

		const SinkMonitorCore::FItemRateRingBuffer* DepotBuf = DepotTracker.Find(RawClass);
		const float Depot1m = DepotBuf ? static_cast<float>(DepotBuf->GetItemsPerMinute1m(DepotElapsed)) : 0.0f;
		const float Depot5m = DepotBuf ? static_cast<float>(DepotBuf->GetItemsPerMinute5m(DepotElapsed)) : 0.0f;
		const float Depot10m = DepotBuf ? static_cast<float>(DepotBuf->GetItemsPerMinute10m(DepotElapsed)) : 0.0f;
		const int32 UploaderCount = DepotUploaderCountByItem.FindRef(RawClass);

		const bool bPinned = PinnedItems.Contains(ItemClass);

		float MaxSink1m = 0.0f;
		float MaxSink5m = 0.0f;
		float MaxSink10m = 0.0f;
		int32 ActiveSinkCount = 0;
		ComputeAuthorityMaxSinkRates(RawClass, SourceElapsed, MaxSink1m, MaxSink5m, MaxSink10m, ActiveSinkCount);

		const bool bAnySinkRate = Rate1m > 0.0f || Rate5m > 0.0f || Rate10m > 0.0f;
		const bool bAnyDepotActivity = Depot1m > 0.0f || Depot5m > 0.0f || Depot10m > 0.0f || UploaderCount > 0;

		if (bAnySinkRate || bAnyDepotActivity || SessionTotal > 0 || LifetimeTotal > 0 || bPinned || ActiveSinkCount > 0)
		{
			TArray<FSinkActiveSourceInfo> ItemSources = GetActiveSinksForItem(ItemClass);

			FSinkReplicatedItemStat Stat;
			Stat.ItemClass = ItemClass;
			Stat.CurrentItemsPerMin = Rate1m;
			Stat.ItemsPerMin5m = Rate5m;
			Stat.ItemsPerMin10m = Rate10m;
			Stat.MaxSinkItemsPerMin = MaxSink1m;
			Stat.MaxSinkItemsPerMin5m = MaxSink5m;
			Stat.MaxSinkItemsPerMin10m = MaxSink10m;
			Stat.DepotItemsPerMin = Depot1m;
			Stat.DepotItemsPerMin5m = Depot5m;
			Stat.DepotItemsPerMin10m = Depot10m;
			Stat.DepotUploaderCount = UploaderCount;
			Stat.SessionTotalSunk = SessionTotal;
			Stat.LifetimeTotalSunk = LifetimeTotal;
			Stat.ActiveSinkCount = ActiveSinkCount;
			Stat.bIsPinned = bPinned;
			ReplicatedItemStats.Add(Stat);

			const int32 SourceLimit = FMath::Min(ItemSources.Num(), SinkMonitorMaxSourcesPerItem);
			for (int32 i = 0; i < SourceLimit; ++i)
			{
				FSinkReplicatedSourceEntry Entry;
				Entry.ItemClass = ItemClass;
				Entry.WorldLocation = FVector_NetQuantize(ItemSources[i].WorldLocation);
				Entry.ItemsPerMin = ItemSources[i].ItemsPerMin;
				Entry.ItemsPerMin5m = ItemSources[i].ItemsPerMin5m;
				Entry.ItemsPerMin10m = ItemSources[i].ItemsPerMin10m;
				Entry.MaxSinkItemsPerMin = ItemSources[i].MaxSinkItemsPerMin;
				Entry.SecondsSinceLastSunk = ItemSources[i].SecondsSinceLastSunk;
				ReplicatedActiveSources.Add(Entry);
			}
		}
	}

	ForceNetUpdate();
	OnSinkStatsUpdated.Broadcast();
}

void ASinkMonitorSubsystem::RebuildClientLookupCaches()
{
	ClientStatsCache.Reset();
	for (const FSinkReplicatedItemStat& Stat : ReplicatedItemStats)
	{
		if (Stat.ItemClass)
		{
			UClass* RawClass = Stat.ItemClass.Get();
			ClientStatsCache.Add(RawClass, Stat);
			if (!CatalogIndexByClass.Contains(RawClass))
			{
				RegisterCatalogItem(Stat.ItemClass, 0, EResourceSinkTrack::RST_Default, true);
			}
		}
	}

	ClientSourcesCache.Reset();
	for (const FSinkReplicatedSourceEntry& Entry : ReplicatedActiveSources)
	{
		if (!Entry.ItemClass)
		{
			continue;
		}
		FSinkActiveSourceInfo Info;
		Info.WorldLocation = FVector(Entry.WorldLocation);
		Info.ItemsPerMin = Entry.ItemsPerMin;
		Info.ItemsPerMin5m = Entry.ItemsPerMin5m;
		Info.ItemsPerMin10m = Entry.ItemsPerMin10m;
		Info.MaxSinkItemsPerMin = Entry.MaxSinkItemsPerMin;
		Info.SecondsSinceLastSunk = Entry.SecondsSinceLastSunk;
		ClientSourcesCache.FindOrAdd(Entry.ItemClass.Get()).Add(Info);
	}
}

void ASinkMonitorSubsystem::OnRep_ReplicatedStats()
{
	RebuildClientLookupCaches();
	OnSinkStatsUpdated.Broadcast();
}

void ASinkMonitorSubsystem::OnRep_ReplicatedSources()
{
	RebuildClientLookupCaches();
	OnSinkStatsUpdated.Broadcast();
}

TArray<FSinkableItemEntry> ASinkMonitorSubsystem::GetAllSinkableItems() const
{
	TArray<FSinkableItemEntry> Result;
	Result.Reserve(CatalogList.Num());

	for (const FCatalogItemMeta& Meta : CatalogList)
	{
		FSinkableItemEntry Entry;
		PopulateItemEntry(Meta.ItemClass.Get(), Meta, Entry);
		Result.Add(MoveTemp(Entry));
	}

	return Result;
}

bool ASinkMonitorSubsystem::GetStatsForItem(
	TSubclassOf<UFGItemDescriptor> ItemClass,
	FSinkableItemEntry& OutEntry) const
{
	UClass* RawClass = ItemClass.Get();
	if (!RawClass)
	{
		return false;
	}

	const int32* IndexPtr = CatalogIndexByClass.Find(RawClass);
	if (!IndexPtr || !CatalogList.IsValidIndex(*IndexPtr))
	{
		return false;
	}

	PopulateItemEntry(RawClass, CatalogList[*IndexPtr], OutEntry);
	return true;
}

TArray<FSinkActiveSourceInfo> ASinkMonitorSubsystem::GetActiveSinksForItem(
	TSubclassOf<UFGItemDescriptor> ItemClass) const
{
	TArray<FSinkActiveSourceInfo> Results;
	UClass* RawClass = ItemClass.Get();
	if (!RawClass)
	{
		return Results;
	}

	if (!HasAuthority())
	{
		if (const TArray<FSinkActiveSourceInfo>* Cached = ClientSourcesCache.Find(RawClass))
		{
			Results = *Cached;
		}
		return Results;
	}

	const TArray<uint64>* SinkIds = ActiveSinkIdsByItem.Find(RawClass);
	if (!SinkIds)
	{
		return Results;
	}

	const double NowWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const int64 SourceElapsed = SourceTracker.GetSessionCompletedSeconds();
	for (uint64 SinkId : *SinkIds)
	{
		const SinkMonitorCore::FItemRateRingBuffer* Buffer = SourceTracker.Find(FSinkSourceKey{RawClass, SinkId});
		if (!Buffer)
		{
			continue;
		}

		const double Rate10m = Buffer->GetItemsPerMinute10m(SourceElapsed);
		if (Rate10m <= 0.0)
		{
			continue;
		}

		const FSinkSourceRuntimeMeta* Meta = SourceMetaMap.Find(TPair<UClass*, uint64>(RawClass, SinkId));
		FSinkActiveSourceInfo Info;
		Info.WorldLocation = Meta ? Meta->WorldLocation : FVector::ZeroVector;
		Info.ItemsPerMin = static_cast<float>(Buffer->GetItemsPerMinute1m(SourceElapsed));
		Info.ItemsPerMin5m = static_cast<float>(Buffer->GetItemsPerMinute5m(SourceElapsed));
		Info.ItemsPerMin10m = static_cast<float>(Rate10m);
		Info.MaxSinkItemsPerMin = SinkMaxRateByUniqueId.FindRef(SinkId);
		Info.SecondsSinceLastSunk = Meta ? static_cast<float>(FMath::Max(0.0, NowWorldTime - Meta->LastSunkWorldTime)) : 0.0f;
		Results.Add(Info);
	}

	Results.Sort([](const FSinkActiveSourceInfo& A, const FSinkActiveSourceInfo& B)
	{
		if (!FMath::IsNearlyEqual(A.ItemsPerMin5m, B.ItemsPerMin5m, 0.05f))
		{
			return A.ItemsPerMin5m > B.ItemsPerMin5m;
		}
		if (!FMath::IsNearlyEqual(A.ItemsPerMin10m, B.ItemsPerMin10m, 0.05f))
		{
			return A.ItemsPerMin10m > B.ItemsPerMin10m;
		}
		return A.ItemsPerMin > B.ItemsPerMin;
	});
	return Results;
}

void ASinkMonitorSubsystem::GetGlobalSummary(
	float& OutTotalPointsPerMin,
	int32& OutActiveItemCount,
	int32& OutTotalActiveSinkCount) const
{
	GetGlobalSummaryForWindow(
		ESinkMonitorAvgWindow::OneMinute,
		OutTotalPointsPerMin,
		OutActiveItemCount,
		OutTotalActiveSinkCount);
}

void ASinkMonitorSubsystem::GetGlobalSummaryForWindow(
	ESinkMonitorAvgWindow AvgWindow,
	float& OutTotalPointsPerMin,
	int32& OutActiveItemCount,
	int32& OutTotalActiveSinkCount) const
{
	OutTotalPointsPerMin = 0.0f;
	OutActiveItemCount = 0;
	OutTotalActiveSinkCount = 0;

	const TArray<FSinkableItemEntry> Entries = GetAllSinkableItems();
	for (const FSinkableItemEntry& Entry : Entries)
	{
		if (Entry.GetItemsPerMin(AvgWindow) > 0.0f)
		{
			++OutActiveItemCount;
			OutTotalPointsPerMin += Entry.GetPointsPerMin(AvgWindow);
		}
	}

	if (HasAuthority())
	{
		const std::size_t WindowSeconds = ResolveTrackerWindowSeconds(AvgWindow);
		const int64 SourceElapsed = SourceTracker.GetSessionCompletedSeconds();
		TSet<uint64> UniqueActiveSinks;
		for (const TPair<UClass*, TArray<uint64>>& Pair : ActiveSinkIdsByItem)
		{
			UClass* RawClass = Pair.Key;
			for (uint64 SinkId : Pair.Value)
			{
				const SinkMonitorCore::FItemRateRingBuffer* SrcBuf = SourceTracker.Find(FSinkSourceKey{RawClass, SinkId});
				if (SrcBuf && SrcBuf->GetItemsPerMinute(WindowSeconds, SourceElapsed) > 0.0)
				{
					UniqueActiveSinks.Add(SinkId);
				}
			}
		}
		OutTotalActiveSinkCount = UniqueActiveSinks.Num();
	}
	else
	{
		TSet<FIntVector> UniqueLocations;
		for (const TPair<UClass*, TArray<FSinkActiveSourceInfo>>& Pair : ClientSourcesCache)
		{
			for (const FSinkActiveSourceInfo& Info : Pair.Value)
			{
				if (Info.GetItemsPerMin(AvgWindow) > 0.0f)
				{
					UniqueLocations.Add(FIntVector(
						FMath::RoundToInt(Info.WorldLocation.X),
						FMath::RoundToInt(Info.WorldLocation.Y),
						FMath::RoundToInt(Info.WorldLocation.Z)));
				}
			}
		}
		OutTotalActiveSinkCount = UniqueLocations.Num();
	}
}

void ASinkMonitorSubsystem::TogglePinItem(TSubclassOf<UFGItemDescriptor> ItemClass)
{
	if (!ItemClass)
	{
		return;
	}

	if (HasAuthority())
	{
		TogglePinItemAuthoritative(ItemClass);
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (AFGPlayerController* LocalPC = Cast<AFGPlayerController>(World->GetFirstPlayerController()))
		{
			if (USinkMonitorRemoteCallObject* RCO = LocalPC->GetRemoteCallObjectOfClass<USinkMonitorRemoteCallObject>())
			{
				RCO->Server_TogglePinItem(ItemClass);
			}
		}
	}
}

void ASinkMonitorSubsystem::RequestResetSessionStats()
{
	if (HasAuthority())
	{
		ResetSessionStatsAuthoritative();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (AFGPlayerController* LocalPC = Cast<AFGPlayerController>(World->GetFirstPlayerController()))
		{
			if (USinkMonitorRemoteCallObject* RCO = LocalPC->GetRemoteCallObjectOfClass<USinkMonitorRemoteCallObject>())
			{
				RCO->Server_ResetSessionStats();
			}
		}
	}
}

void ASinkMonitorSubsystem::RequestStatsSync()
{
	if (HasAuthority())
	{
		RebuildReplicatedSnapshot();
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (AFGPlayerController* LocalPC = Cast<AFGPlayerController>(World->GetFirstPlayerController()))
		{
			if (USinkMonitorRemoteCallObject* RCO = LocalPC->GetRemoteCallObjectOfClass<USinkMonitorRemoteCallObject>())
			{
				RCO->Server_RequestStatsSync();
			}
		}
	}
}

void ASinkMonitorSubsystem::TogglePinItemAuthoritative(TSubclassOf<UFGItemDescriptor> ItemClass)
{
	if (!HasAuthority() || !ItemClass)
	{
		return;
	}

	RootedItemClasses.AddUnique(ItemClass);
	if (PinnedItems.Contains(ItemClass))
	{
		PinnedItems.Remove(ItemClass);
	}
	else
	{
		PinnedItems.Add(ItemClass);
	}

	bReplicationDirty = true;
	RebuildReplicatedSnapshot();
}

void ASinkMonitorSubsystem::ResetSessionStatsAuthoritative()
{
	if (!HasAuthority())
	{
		return;
	}

	ItemTracker.ResetSession();
	SourceTracker.ResetSession();
	DepotTracker.ResetSession();
	ActiveSinkIdsByItem.Reset();
	SourceMetaMap.Reset();
	bReplicationDirty = true;
	RebuildReplicatedSnapshot();
}

void ASinkMonitorSubsystem::ForceReplicationSync()
{
	if (HasAuthority())
	{
		RebuildReplicatedSnapshot();
	}
}

void ASinkMonitorSubsystem::RestoreSavedRecords()
{
	bPendingSaveRestore = false;

	for (const FSinkSavedItemRecord& Record : SavedItemRecords)
	{
		UClass* LoadedClass = Record.ItemClass.LoadSynchronous();
		if (!LoadedClass || !LoadedClass->IsChildOf(UFGItemDescriptor::StaticClass()))
		{
			continue;
		}

		TSubclassOf<UFGItemDescriptor> ItemClass(LoadedClass);
		RootedItemClasses.AddUnique(ItemClass);
		if (Record.LifetimeTotalSunk > 0)
		{
			ItemTracker.GetOrAdd(LoadedClass).SetLifetimeTotal(Record.LifetimeTotalSunk);
		}
		if (Record.bIsPinned)
		{
			PinnedItems.Add(ItemClass);
		}
	}

	bReplicationDirty = true;
}

void ASinkMonitorSubsystem::BindSchematicDelegate()
{
	if (bSchematicDelegateBound || !HasAuthority())
	{
		return;
	}

	if (AFGSchematicManager* SchematicMgr = AFGSchematicManager::Get(GetWorld()))
	{
		SchematicMgr->PurchasedSchematicDelegate.AddDynamic(
			this, &ASinkMonitorSubsystem::HandleSchematicPurchased);
		bSchematicDelegateBound = true;
	}
}

void ASinkMonitorSubsystem::HandleSchematicPurchased(TSubclassOf<UFGSchematic> PurchasedSchematic)
{
	if (HasAuthority())
	{
		SyncTerminalSchematicUnlock();
	}
}

void ASinkMonitorSubsystem::SyncTerminalSchematicUnlock()
{
	if (!HasAuthority())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AFGSchematicManager* SchematicMgr = AFGSchematicManager::Get(World);
	AFGRecipeManager* RecipeMgr = AFGRecipeManager::Get(World);
	if (!SchematicMgr)
	{
		return;
	}

	const TSubclassOf<UFGSchematic> MonitorSchematic = USinkMonitorSchematic::StaticClass();
	const TSubclassOf<UFGRecipe> MonitorRecipe = USinkMonitorRecipe::StaticClass();
	const bool bHasSchematic = SchematicMgr->IsSchematicPurchased(MonitorSchematic);
	const bool bHasRecipe = RecipeMgr && RecipeMgr->IsRecipeAvailable(MonitorRecipe);
	if (bHasSchematic && bHasRecipe)
	{
		return;
	}

	const TSubclassOf<UFGSchematic> Tier2Schematic =
		LoadClass<UFGSchematic>(nullptr, Tier2ResourceSinkSchematicPath);
	const bool bTier2Unlocked = Tier2Schematic && SchematicMgr->IsSchematicPurchased(Tier2Schematic);

	const TSubclassOf<UFGRecipe> VanillaSinkRecipe =
		LoadClass<UFGRecipe>(nullptr, VanillaResourceSinkRecipePath);
	const bool bSinkRecipeAvailable = RecipeMgr && VanillaSinkRecipe && RecipeMgr->IsRecipeAvailable(VanillaSinkRecipe);

	if (!bTier2Unlocked && !bSinkRecipeAvailable)
	{
		return;
	}

	if (!bHasSchematic)
	{
		SchematicMgr->GiveAccessToSchematic(
			MonitorSchematic,
			nullptr,
			ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages);
		UE_LOG(LogSinkMonitor, Log,
			TEXT("Granted USinkMonitorSchematic automatically (Tier2Unlocked=%d, SinkRecipeAvailable=%d)."),
			bTier2Unlocked ? 1 : 0,
			bSinkRecipeAvailable ? 1 : 0);
	}

	if (RecipeMgr && !RecipeMgr->IsRecipeAvailable(MonitorRecipe))
	{
		RecipeMgr->AddAvailableRecipe(MonitorRecipe);
		UE_LOG(LogSinkMonitor, Log, TEXT("Added USinkMonitorRecipe to RecipeManager."));
	}
}

void ASinkMonitorSubsystem::HandleDelayedInitSync()
{
	RefreshSinkableCatalog();

	if (HasAuthority())
	{
		if (bPendingSaveRestore)
		{
			RestoreSavedRecords();
		}
		BindSchematicDelegate();
		SyncTerminalSchematicUnlock();
		TryRegisterFactoryTickHandler();
		bReplicationDirty = true;
		RebuildReplicatedSnapshot();
	}
	else
	{
		RequestStatsSync();
	}
}
