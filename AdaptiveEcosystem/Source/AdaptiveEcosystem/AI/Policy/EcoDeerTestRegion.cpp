#include "EcoDeerTestRegion.h"
#include "Animation/AnimSingleNodeInstance.h"

#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "DrawDebugHelpers.h"
#include "EcoTestRegionPolicy.h"
#include "EcoV3Brain.h"
#include "EcoWorldV3.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Mass/EcoMassFragments.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogEcoDeerTest, Log, All);

namespace
{
	namespace Native = EcoWorldV3;
	namespace Rep = EcoRepertoireV3;
	namespace Policy = EcoTestRegionPolicy;

	TAutoConsoleVariable<int32> TestMode(TEXT("eco.TestRegion.Mode"), 0,
		TEXT("1102 only, set before Play: 0 off, 1 R7e, 2 candidate, 3 collect, 4 R7e with the candidate action mask."));
	TAutoConsoleVariable<FString> TestCandidate(TEXT("eco.TestRegion.Candidate"), TEXT(""),
		TEXT("Candidate ID for mode 2 or optional collection parent for mode 3. Set before Play."));
	TAutoConsoleVariable<int32> TestSamplingSeed(TEXT("eco.TestRegion.SamplingSeed"), -1,
		TEXT("Set a repeatable sampling stream for collection; -1 generates a different stream each Play."));

	int32 StartupMode()
	{
		int32 Mode = TestMode.GetValueOnGameThread();
		FParse::Value(FCommandLine::Get(), TEXT("EcoTestRegionMode="), Mode);
		return Mode;
	}

	Native::FVec2 Direction(float Yaw)
	{
		const double Radians = FMath::DegreesToRadians(double(Yaw));
		return {FMath::Cos(Radians), FMath::Sin(Radians)};
	}

	FString MaskText(const uint8* Mask)
	{
		return FString::Printf(TEXT("%d%d%d%d%d"), Mask[0], Mask[1], Mask[2], Mask[3], Mask[4]);
	}
}

struct FEcoDeerTestRun
{
	Native::FReferenceWorld Sim;
	FEcoVitalsFragment DeerVitals;
	FEcoV3BrainRef Baseline = FEcoV3BrainRegistry::Default();
	Policy::FModel Model;
	FRandomStream SamplingRng;
	FString Session = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	FString Status;
	FString Trace;
	TArray<Policy::FSample> Samples;
	TOptional<Policy::FSample> Pending;
	TArray<int32> Seeds;
	int32 Mode = 0;
	int32 Episode = 0;
	int32 Seed = 0;
	int32 SamplingSeed = 0;
	int32 SamplingSalt = 0;
	int32 GroundRejects = 0;
	int32 Captures = 0;
	int32 Starvations = 0;
	int32 NaturalDrops = 0;
	int32 PursuitStarts = 0;
	int32 PursuitDrops = 0;
	int32 EpisodesWithPursuit = 0;
	int32 EpisodesWithResumption = 0;
	int32 EpisodesWithRecovery = 0;
	int32 EpisodesWithVigilance = 0;
	int32 EpisodesWithReacquisition = 0;
	int64 FirstDetect = -1;
	int64 FirstChase = -1;
	int64 FirstLossOfSight = -1;
	int64 FirstDrop = -1;
	int64 CaptureStep = -1;
	int64 FirstStopEating = -1;
	int64 FirstFeedAfterDrop = -1;
	int64 FirstFeedResumed = -1;
	int64 LastDrop = -1;
	int32 VigilanceTicks = 0;
	FString FiveSecondOutcome;
	double Intake = 0;
	double AfterDetectionIntake = 0;
	double WhileVisibleIntake = 0;
	double FeedAfterDropRecency = 0;
	double FirstFeedAfterDropDelay = 0;
	double Recovery = 0;
	double EnergyAtDrop = 0;
	bool bHunting = false;
	bool bSaw = false;
	bool bActive = false;
	bool bWaitingForGround = false;
	double GroundDeadline = 0.;
	bool bDecisionsValid = true;
	bool bVigilanceRewarded = false;
	bool bWasEating = false;
	bool bReacquired = false;
	bool bCameraSet = false;
	FVector StartGround[4]{};
	Native::FStepHooks Hooks;

	bool Collecting() const { return Mode == 3; }

	Policy::FSample MakeSample(const Native::FHerbView& H, const uint8* Mask) const
	{
		Policy::FSample Sample;
		const float* Obs = Native::Detail::NetInputOf(*H.Perception, Baseline->Net.ObsDim, Sample.Obs);
		if (Obs != Sample.Obs)
		{
			FMemory::Memcpy(Sample.Obs, Obs, 24 * sizeof(float));
		}
		Sample.Obs[24] = DeerVitals.HP / DeerVitals.MaxHP;
		FMemory::Memcpy(Sample.Mask, Mask, sizeof(Sample.Mask));
		EcoPolicyV3::ComputeLogits(Baseline->Net, Sample.Obs, Sample.BaseLogits);
		return Sample;
	}

	int32 Select(int64 Step, bool bRoute, const Native::FHerbView& H, const uint8* NativeMask)
	{
		Policy::FSample Sample = MakeSample(H, NativeMask);
		int32 Selection = INDEX_NONE;
		if (bRoute || Mode == 1)
		{
			Selection = EcoPolicyV3::SelectAction(Sample.BaseLogits, Sample.Mask);
		}
		else if (Policy::Decide(Model, Sample, Collecting() ? &SamplingRng : nullptr))
		{
			Selection = Sample.Action;
			if (Collecting())
			{
				Pending = Sample;
			}
		}
		if (Selection < 0 || Selection >= 5 || !Sample.Mask[Selection])
		{
			bDecisionsValid = false;
			return EcoPolicyV3::SelectAction(Sample.BaseLogits, Sample.Mask);
		}
		Trace += FString::Printf(TEXT("decision\t%lld\t%s\t%s\t%d\t%.9g\t%.9g"), Step,
			bRoute ? TEXT("route") : TEXT("action"), *MaskText(Sample.Mask), Selection,
			Sample.Obs[24], Collecting() && !bRoute ? Sample.OldLogProb : 0.f);
		for (int32 I = 0; I < 24; ++I)
		{
			Trace += FString::Printf(TEXT("\t%.9g"), Sample.Obs[I]);
		}
		Trace += TEXT("\n");
		return Selection;
	}
};

void FEcoDeerTestRunDeleter::operator()(FEcoDeerTestRun* State) const
{
	delete State;
}

AEcoDeerTestRegion::AEcoDeerTestRegion()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TestRegionRoot")));
	RegionBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("RegionBounds"));
	RegionBounds->SetupAttachment(GetRootComponent());
	RegionBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RegionBounds->SetGenerateOverlapEvents(false);
	RegionBounds->SetHiddenInGame(true);
	GroundStreamingSource = CreateDefaultSubobject<UWorldPartitionStreamingSourceComponent>(TEXT("TestGroundStreaming"));
	GroundStreamingSource->DisableStreamingSource();
	ObserverCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("TestObserverCamera"));
	ObserverCamera->SetupAttachment(GetRootComponent());
	ObserverCamera->SetFieldOfView(75.f);
	OccluderVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NativeSightOccluder"));
	OccluderVisual->SetupAttachment(GetRootComponent());
	OccluderVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OccluderVisual->SetGenerateOverlapEvents(false);
	OccluderVisual->SetHiddenInGame(true);
	DeerVisual = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DeerVisual"));
	WolfVisual = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("WolfVisual"));
	for (USkeletalMeshComponent* Visual : {DeerVisual.Get(), WolfVisual.Get()})
	{
		Visual->SetupAttachment(GetRootComponent());
		Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Visual->SetGenerateOverlapEvents(false);
		Visual->SetHiddenInGame(true);
	}

	FEcoDeerTestScenario Feed;
	Feed.Name = TEXT("FeedApproach");
	Feed.DeerYaw = 180;
	Feed.EnergyFraction = .28f;
	Scenarios.Add(Feed);

	FEcoDeerTestScenario Open = Feed;
	Open.Name = TEXT("OpenPursuit");
	Open.DeerStart = FVector2D(-350, 0);
	Open.WolfStart = FVector2D(1700, -180);
	Open.DeerYaw = 0;
	Scenarios.Add(Open);

	FEcoDeerTestScenario Cover = Open;
	Cover.Name = TEXT("OccludedPursuit");
	Cover.WolfStart = FVector2D(2000, -410);
	Cover.DeerYaw = 12;
	Cover.OccluderCenter = FVector2D(-195, 675);
	Cover.OccluderRadiusCm = 560.f;
	Scenarios.Add(Cover);

	FEcoDeerTestScenario Post = Cover;
	Post.Name = TEXT("ShortPursuitRecovery");
	Post.WolfStart = FVector2D(1210, -1200);
	Post.DeerYaw = -46;
	Post.OccluderCenter = FVector2D(-390, 675);
	Post.OccluderRadiusCm = 580.f;
	Scenarios.Add(Post);

	const TArray<FEcoDeerTestScenario> Setups = Scenarios;
	for (const FEcoDeerTestScenario& Original : Setups)
	{
		for (const bool bLowEnergy : {true, false})
		{
			if (!bLowEnergy)
			{
				FEcoDeerTestScenario HigherEnergy = Original;
				HigherEnergy.Name = FName(*FString::Printf(TEXT("%sHigherEnergy"), *Original.Name.ToString()));
				HigherEnergy.EnergyFraction = .60f;
				Scenarios.Add(HigherEnergy);
			}
			FEcoDeerTestScenario Injured = Original;
			Injured.Name = FName(*FString::Printf(TEXT("%sInjured%s"), *Original.Name.ToString(),
				bLowEnergy ? TEXT("") : TEXT("HigherEnergy")));
			Injured.HealthFraction = .35f;
			Injured.EnergyFraction = bLowEnergy ? Original.EnergyFraction : .60f;
			Scenarios.Add(Injured);
		}
	}
	Seeds = {6101, 6102};
	EvaluationSeeds = {6201, 6202};
}

AEcoDeerTestRegion::~AEcoDeerTestRegion() = default;

void AEcoDeerTestRegion::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RegionBounds->SetBoxExtent(FVector(RegionHalfSizeCm, RegionHalfSizeCm, 100));
	const FVector CameraPosition(-.78 * RegionHalfSizeCm, -.8 * RegionHalfSizeCm, 1.2 * RegionHalfSizeCm);
	ObserverCamera->SetRelativeLocationAndRotation(CameraPosition, (-CameraPosition).Rotation());
}

bool AEcoDeerTestRegion::IsRequested(const UWorld& World)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return World.IsGameWorld() && World.GetNetMode() != NM_Client && StartupMode() != 0
		&& UGameplayStatics::GetCurrentLevelName(&World, true) == TEXT("1102_Integration_JWJ")
		&& FPackageName::GetLongPackagePath(World.GetOutermost()->GetName()) == TEXT("/Game/JWJ");
#endif
}

void AEcoDeerTestRegion::BeginPlay()
{
	Super::BeginPlay();
	if (!IsRequested(*GetWorld()))
	{
		return;
	}
	for (TActorIterator<AEcoDeerTestRegion> It(GetWorld()); It; ++It)
	{
		if (*It != this)
		{
			Fail(TEXT("Expected exactly one loaded TestRegion actor."));
			return;
		}
	}
	Run.Reset(new FEcoDeerTestRun());
	Run->Mode = StartupMode();
	Run->SamplingSalt = TestSamplingSeed.GetValueOnGameThread();
	FParse::Value(FCommandLine::Get(), TEXT("EcoTestRegionSamplingSeed="), Run->SamplingSalt);
	if (Run->SamplingSalt < 0)
	{
		Run->SamplingSalt = static_cast<int32>(GetTypeHash(Run->Session) & MAX_int32);
	}
	Run->Seeds = Run->Collecting() ? Seeds : EvaluationSeeds;
	if (Run->Mode < 1 || Run->Mode > 4 || Scenarios.IsEmpty() || Run->Seeds.IsEmpty()
		|| !FMath::IsFinite(RegionHalfSizeCm) || RegionHalfSizeCm < 1200 || RegionHalfSizeCm > 10000
		|| !FMath::IsFinite(EpisodeSeconds) || EpisodeSeconds < 6 || EpisodeSeconds > 120
		|| !FMath::IsFinite(SimSpeed) || SimSpeed < .1f || SimSpeed > 10.f
		|| !FMath::IsNearlyZero(GetActorRotation().Pitch) || !FMath::IsNearlyZero(GetActorRotation().Roll))
	{
		Fail(TEXT("Invalid mode, empty scenario/seed set, or invalid region/time configuration."));
		return;
	}
	if (Run->Baseline->Id != TEXT("v3_r7_g995_s1_20m@40d8710d") || Run->Baseline->Net.ObsDim != 24)
	{
		Fail(TEXT("Built-in R7e identity or dimensions do not match the experiment."));
		return;
	}
	FString RequestedModel = TestCandidate.GetValueOnGameThread();
	FParse::Value(FCommandLine::Get(), TEXT("EcoTestRegionCandidate="), RequestedModel);
	if (RequestedModel.IsEmpty())
	{
		RequestedModel = CandidateId;
	}
	if (Run->Mode == 1 || Run->Mode == 4 || (Run->Collecting() && RequestedModel.IsEmpty()))
	{
		RequestedModel = TEXT("R7e");
	}
	if (Run->Mode == 2 && (RequestedModel.IsEmpty() || RequestedModel.Equals(TEXT("R7e"), ESearchCase::IgnoreCase)))
	{
		Fail(TEXT("Candidate observation requires an explicit saved candidate ID."));
		return;
	}
	FString Error;
	if (!Policy::LoadModel(RequestedModel, Run->Model, Error))
	{
		Fail(Error);
		return;
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		DeerVisual->SetSkeletalMesh(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimalVarietyPack/DeerStagAndDoe/Meshes/SK_DeerDoe.SK_DeerDoe")));
		WolfVisual->SetSkeletalMesh(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimalVarietyPack/Wolf/Meshes/SK_Wolf.SK_Wolf")));
		OccluderVisual->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		for (const TCHAR* Name : {TEXT("IdleLookAround"), TEXT("Walk"), TEXT("Run"), TEXT("WalkGraze")})
		{
			Animations.Add(LoadObject<UAnimationAsset>(nullptr, *FString::Printf(TEXT("/Game/AnimalVarietyPack/DeerStagAndDoe/Animations/ANIM_DeerDoe_%s.ANIM_DeerDoe_%s"), Name, Name)));
		}
		for (const TCHAR* Name : {TEXT("IdleBreathe"), TEXT("Walk"), TEXT("Run")})
		{
			Animations.Add(LoadObject<UAnimationAsset>(nullptr, *FString::Printf(TEXT("/Game/AnimalVarietyPack/Wolf/Animations/ANIM_Wolf_%s.ANIM_Wolf_%s"), Name, Name)));
		}
	}

	Run->Hooks.User = this;
	Run->Hooks.HerbMove = [](void* User, int32, const Native::FVec2& From, const Native::FVec2& To)
	{
		auto& Actor = *static_cast<AEcoDeerTestRegion*>(User);
		const double Half = Actor.RegionHalfSizeCm;
		FVector A, B;
		const bool bValid = Actor.Ground({From.X * Rep::kUnitCm - Half, From.Y * Rep::kUnitCm - Half}, A)
			&& Actor.Ground({To.X * Rep::kUnitCm - Half, To.Y * Rep::kUnitCm - Half}, B)
			&& FMath::Abs(B.Z - A.Z) <= 65;
		Actor.Run->GroundRejects += !bValid;
		return bValid;
	};
	Run->Hooks.ThreatMove = [](void* User, int32, double Ax, double Ay, double Bx, double By)
	{
		const Native::FVec2 A{Ax, Ay}, B{Bx, By};
		return static_cast<AEcoDeerTestRegion*>(User)->Run->Hooks.HerbMove(User, 0, A, B);
	};
	Run->Hooks.HerbDecision.User = Run.Get();
	Run->Hooks.HerbDecision.Select = [](void* User, int32, int64 Step, bool bRoute, const Native::FHerbView& H,
		const uint8* Mask, double, double)
	{
		return static_cast<FEcoDeerTestRun*>(User)->Select(Step, bRoute, H, Mask);
	};
	if (GetWorld()->GetWorldPartition())
	{
		FStreamingSourceShape Shape;
		Shape.bUseGridLoadingRange = false;
		Shape.Radius = 2.f * RegionHalfSizeCm + 3000.f;
		GroundStreamingSource->Shapes = {Shape};
		GroundStreamingSource->EnableStreamingSource();
		Run->bWaitingForGround = true;
		Run->GroundDeadline = FPlatformTime::Seconds() + 30.;
		SetActorTickEnabled(true);
	}
	else if (BeginEpisode())
	{
		SetActorTickEnabled(true);
	}
}

bool AEcoDeerTestRegion::Ground(const FVector2D& Local, FVector& Out) const
{
	const FVector Offset = FRotator(0, GetActorRotation().Yaw, 0).RotateVector(FVector(Local.X, Local.Y, 0));
	const FVector P = GetActorLocation() + Offset;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(EcoDeerTestRegionGround), false, this);
	Query.MobilityType = EQueryMobilityType::Static;
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 3000), P - FVector(0, 0, 3000), ECC_WorldStatic, Query)
		|| Hit.ImpactNormal.Z < .70)
	{
		return false;
	}
	Out = Hit.ImpactPoint;
	return true;
}

bool AEcoDeerTestRegion::BeginEpisode()
{
	auto& R = *Run;
	const auto& S = Scenarios[R.Episode % Scenarios.Num()];
	R.StartGround[3] = FVector::ZeroVector;
	const double Half = RegionHalfSizeCm;
	const auto LocalFits = [Half](FVector2D P, double Margin)
	{
		return !P.ContainsNaN() && FMath::Abs(P.X) + Margin < Half && FMath::Abs(P.Y) + Margin < Half;
	};
	if (S.Name.IsNone() || !FMath::IsFinite(S.HealthFraction) || S.HealthFraction <= 0 || S.HealthFraction > 1
		|| !FMath::IsFinite(S.EnergyFraction) || S.EnergyFraction <= 0 || S.EnergyFraction > 1
		|| !FMath::IsFinite(S.DeerYaw) || !FMath::IsFinite(S.WolfYaw)
		|| !FMath::IsFinite(S.FoodRadiusCm) || S.FoodRadiusCm < 200
		|| !FMath::IsFinite(S.OccluderRadiusCm) || S.OccluderRadiusCm < 0
		|| !LocalFits(S.DeerStart, 15) || !LocalFits(S.WolfStart, 15) || !LocalFits(S.FoodCenter, S.FoodRadiusCm)
		|| (S.OccluderRadiusCm > 0 && (!LocalFits(S.OccluderCenter, S.OccluderRadiusCm)
			|| FVector2D::Distance(S.DeerStart, S.OccluderCenter) < S.OccluderRadiusCm + 20
			|| FVector2D::Distance(S.WolfStart, S.OccluderCenter) < S.OccluderRadiusCm + 20))
		|| !Ground(S.DeerStart, R.StartGround[0]) || !Ground(S.WolfStart, R.StartGround[1])
		|| !Ground(S.FoodCenter, R.StartGround[2])
		|| (S.OccluderRadiusCm > 0 && !Ground(S.OccluderCenter, R.StartGround[3])))
	{
		Fail(FString::Printf(TEXT("Scenario %s has invalid starts/food/occlusion or missing walkable ground."), *S.Name.ToString()));
		return false;
	}

	const auto NativePos = [Half](FVector2D P) -> Native::FVec2
	{
		return {(P.X + Half) / Rep::kUnitCm, (P.Y + Half) / Rep::kUnitCm};
	};
	R.Seed = R.Seeds[R.Episode / Scenarios.Num()];
	R.SamplingSeed = static_cast<int32>(HashCombineFast(GetTypeHash(R.Seed), GetTypeHash(R.SamplingSalt)));
	R.SamplingRng.Initialize(R.SamplingSeed);
	R.Samples.Reset();
	R.Pending.Reset();
	R.GroundRejects = R.VigilanceTicks = 0;
	R.Intake = R.AfterDetectionIntake = R.WhileVisibleIntake = R.Recovery = R.EnergyAtDrop = 0;
	R.FeedAfterDropRecency = R.FirstFeedAfterDropDelay = -1;
	R.FirstDetect = R.FirstChase = R.FirstLossOfSight = R.FirstDrop = R.CaptureStep = -1;
	R.FirstStopEating = R.FirstFeedAfterDrop = R.FirstFeedResumed = R.LastDrop = -1;
	R.bReacquired = false;
	R.FiveSecondOutcome.Reset();
	R.bHunting = R.bSaw = R.bVigilanceRewarded = R.bWasEating = false;
	R.bDecisionsValid = true;
	R.Status = TEXT("Running");
	R.DeerVitals = FEcoVitalsFragment();
	R.DeerVitals.HP = R.DeerVitals.MaxHP * S.HealthFraction;

	Native::FWorldConfig C;
	C.WorldSize = 2 * Half / Rep::kUnitCm;
	C.Seed = R.Seed;
	C.NumHerbivores = 1;
	C.NumStalkers = C.NumRanged = C.NumNocturnal = 0;
	C.NumChasers = 1;
	C.bRespawnDead = false;
	C.bPlayerProxy = false;
	C.DayPeriod = 0;
	C.WildFlight.bEnabled = true;
	C.bFlightStats = true;
	C.FoodCell = 400.0 / Rep::kUnitCm;
	C.Obstacles.bEnabled = S.OccluderRadiusCm > 0;
	const Native::FVec2 Occluder = NativePos(S.OccluderCenter);
	if (C.Obstacles.bEnabled)
	{
		C.Obstacles.Discs = {Occluder.X, Occluder.Y, S.OccluderRadiusCm / Rep::kUnitCm};
		C.Obstacles.Detour.bEnabled = true;
		const double Radius = S.OccluderRadiusCm / Rep::kUnitCm;
		C.Covers.push_back({Occluder.X, Occluder.Y + Radius + 1, 1});
	}
	R.Sim.Init(C);
	auto& W = R.Sim.World;
	auto& H = R.Sim.Views[0];
	auto& Wolf = R.Sim.Threats[0];
	uint8 Allowed[5];
	FMemory::Memcpy(Allowed, R.Baseline->Allowed, sizeof(Allowed));
	Allowed[Rep::kFreeze] = R.Mode != 1;
	Native::SetModelAllowed(W, Allowed);
	Native::SetModelObsDim(W, 24);
	Native::SetModelRoute(W, true);
	Native::SetModelFleeGate(W, true);

	const Native::FVec2 Food = NativePos(S.FoodCenter);
	auto& Grid = W.Food;
	const double FoodRadius = S.FoodRadiusCm / Rep::kUnitCm;
	for (int32 Y = 0; Y < Grid.Gw; ++Y)
	{
		for (int32 X = 0; X < Grid.Gw; ++X)
		{
			const int32 I = Y * Grid.Gw + X;
			const double Dx = (X + .5) * Grid.Cell - Food.X;
			const double Dy = (Y + .5) * Grid.Cell - Food.Y;
			const bool bFood = Dx * Dx + Dy * Dy <= FoodRadius * FoodRadius;
			Grid.Cap[I] = Grid.Food[I] = bFood ? 1.0 : 0.0;
			Grid.Regen[I] = 0.0;
		}
	}
	Grid.ComputeFields(W.ObsCfg.SeeR);
	Native::AdoptHerb(W, H, NativePos(S.DeerStart), Direction(S.DeerYaw), Rep::MakeAgentKey(0, 0));
	H.Body->Energy = S.EnergyFraction * W.RepCfg.MaxEnergy;
	Rep::InitAgent(*H.Rep, S.EnergyFraction, W.Dark, W.Config.Seed, Rep::MakeAgentKey(0, 0), W.RepCfg);
	const auto WolfStart = NativePos(S.WolfStart);
	const auto WolfDir = Direction(S.WolfYaw);
	const auto WolfSpec = Wolf.Spec;
	Native::AdoptThreat(W, Wolf, WolfSpec, WolfStart.X, WolfStart.Y, WolfDir.X, WolfDir.Y);

	R.Trace = FString::Printf(TEXT("run\t%s\tepisode\t%d\tscenario\t%s\tseed\t%d\tmode\t%d\tbase\t%s\tmodel\t%s\tallowed\t%s\tHP\t%.5g\tMaxHP\t%.5g\tenergy\t%.5g\thalfCm\t%.6g\ttimeLimit\t%.6g\tyaw\t%.6g\n"),
		*R.Session, R.Episode, *S.Name.ToString(), R.Seed, R.Mode, *R.Baseline->Id, *R.Model.Id, *MaskText(W.Allowed),
		R.DeerVitals.HP, R.DeerVitals.MaxHP, H.Body->Energy, Half, EpisodeSeconds, GetActorRotation().Yaw);
	R.Trace += FString::Printf(TEXT("setup\tdeer\t%s\t%.6g\twolf\t%s\t%.6g\tfood\t%s\t%.6g\toccluder\t%s\t%.6g\n"),
		*R.StartGround[0].ToString(), S.DeerYaw, *R.StartGround[1].ToString(), S.WolfYaw,
		*R.StartGround[2].ToString(), S.FoodRadiusCm, *R.StartGround[3].ToString(), S.OccluderRadiusCm);
	R.Trace += TEXT("rules\tNativeChaser\tWildFlight\tR7eRouteGate\tGroundStatic\tFoodPatchFixed\tNoRespawn\tNoPlayerInputs\n");
	if (R.Collecting())
	{
		R.Trace += FString::Printf(TEXT("sampling_seed\t%d\t%d\n"), R.SamplingSeed, R.SamplingSalt);
	}
	R.Trace += TEXT("tick_fields\tstep\ttime\tdeer_x\tdeer_y\tdeer_hx\tdeer_hy\twolf_x\twolf_y\twolf_hx\twolf_hy\twolf_target\twolf_chasing\tdeer_sight\tdeer_hearing\tdeer_detected\tthreat_recency\tmemory_away_x\tmemory_away_y\tHP\tMaxHP\tenergy\trequest\tcommitted_mask\treflex\texecuted\tintake\n");
	Native::ObserveAll(W, R.Sim.Views.data(), 1, R.Sim.ThreatPtrs.data(), 1);
	R.bSaw = H.Perception->Threat.bNearestSight;
	if (H.Perception->Threat.PredCount > 0)
	{
		R.FirstDetect = 0;
		R.Trace += TEXT("event\t0\t0\tdeer_detected\n");
	}
	Native::DecideHerb(W, H, R.Baseline->Net, &R.Hooks.HerbDecision);
	R.bActive = true;
	DeerVisual->SetHiddenInGame(false);
	WolfVisual->SetHiddenInGame(false);
	OccluderVisual->SetHiddenInGame(S.OccluderRadiusCm <= 0);
	if (S.OccluderRadiusCm > 0)
	{
		OccluderVisual->SetWorldLocation(R.StartGround[3] + FVector(0, 0, 140));
		OccluderVisual->SetWorldScale3D(FVector(S.OccluderRadiusCm / 50, S.OccluderRadiusCm / 50, 2.8));
	}
	UE_LOG(LogEcoDeerTest, Display, TEXT("[EcoTestRegion] Ready run=%s encounter=%d %s seed=%d mode=%d model=%s deer=1 wolf=1"),
		*R.Session, R.Episode, *S.Name.ToString(), R.Seed, R.Mode, *R.Model.Id);
	return true;
}

void AEcoDeerTestRegion::Advance()
{
	auto& R = *Run;
	auto& W = R.Sim.World;
	const auto& H = R.Sim.Views[0];
	const auto& Wolf = R.Sim.Threats[0];
	const float HungerBeforeStep = 1.f - FMath::Clamp(float(H.Body->Energy / W.RepCfg.MaxEnergy), 0.f, 1.f);
	const float InjuryWeight = 2.f - FMath::Clamp(R.DeerVitals.HP / R.DeerVitals.MaxHP, 0.f, 1.f);
	if (R.Pending.IsSet())
	{
		R.Samples.Add(R.Pending.GetValue());
		R.Pending.Reset();
	}
	const auto Report = Native::Step(W, R.Sim.Views.data(), 1, R.Sim.ThreatPtrs.data(), 1, R.Baseline->Net, &R.Hooks);
	const auto& P = H.Perception->Threat;
	const auto& B = *H.Body;
	const auto& D = *H.Decision;
	const bool bChasing = Wolf.Last.bRunning && Wolf.Last.Target == 0;
	const bool bDetected = P.PredCount > 0;
	const bool bSight = bDetected && P.bNearestSight;
	const bool bDead = Report.Caught || Report.Starved;
	if (bDead)
	{
		R.DeerVitals.HP = 0;
	}
	const int64 T = W.T;
	// Value actual intake even in episodes without a chase. As perceived danger
	// fades, the benefit of food increases continuously for a hungry animal.
	const float ThreatMemory = FMath::Clamp(float(H.Rep->Recency), 0.f, 1.f);
	float Reward = float(B.LastIntake) * HungerBeforeStep * (1.f - ThreatMemory);
	const auto Event = [&R, T](const TCHAR* Name)
	{
		R.Trace += FString::Printf(TEXT("event\t%lld\t%.6f\t%s\n"), T, T * Rep::kStepSeconds, Name);
	};
	if (bDetected && R.FirstDetect < 0)
	{
		R.FirstDetect = T;
		Event(TEXT("deer_detected"));
	}
	if (R.bSaw && !bSight)
	{
		if (R.FirstLossOfSight < 0)
		{
			R.FirstLossOfSight = T;
		}
		Event(TEXT("deer_lost_sight"));
	}
	R.bSaw = bSight;
	if (bChasing && !R.bHunting)
	{
		++R.PursuitStarts;
		R.bReacquired |= R.FirstDrop >= 0;
		if (R.FirstChase < 0)
		{
			R.FirstChase = T;
		}
		Event(TEXT("wolf_chase_started"));
	}
	if (!bChasing && R.bHunting && !bDead)
	{
		++R.PursuitDrops;
		if (R.FirstDrop < 0)
		{
			R.FirstDrop = T;
		}
		R.LastDrop = T;
		R.EnergyAtDrop = B.Energy;
		Event(TEXT("wolf_chase_dropped"));
	}
	R.bHunting = bChasing;
	if (Report.Caught)
	{
		R.CaptureStep = T;
		Event(TEXT("captured"));
	}
	if (Report.Starved)
	{
		Event(TEXT("starved"));
	}
	R.Intake += B.LastIntake;
	R.WhileVisibleIntake += bSight ? B.LastIntake : 0;
	if (R.FirstDetect >= 0)
	{
		R.AfterDetectionIntake += B.LastIntake;
		if (bDetected)
		{
			Reward -= InjuryWeight * float(B.LastIntake);
		}
		if (R.FirstStopEating < 0 && R.bWasEating && B.LastIntake <= 0)
		{
			R.FirstStopEating = T;
			Event(TEXT("feeding_stopped_after_detection"));
		}
	}
	R.bWasEating = B.LastIntake > 0;
	if (R.LastDrop >= 0 && !bDead && !bChasing)
	{
		R.Recovery = FMath::Max(R.Recovery, B.Energy - R.EnergyAtDrop);
		const auto& Away = H.Rep->Away;
		const double FacingLastThreat = -(B.Head.X * Away.X + B.Head.Y * Away.Y);
		if (T - R.LastDrop <= 15 && D.ExecutedBehavior == Rep::kFreeze && FacingLastThreat >= .7)
		{
			++R.VigilanceTicks;
			if (!R.bVigilanceRewarded)
			{
				R.bVigilanceRewarded = true;
				Reward += .1f * InjuryWeight;
				Event(TEXT("facing_last_threat_while_still"));
			}
		}
		if (B.LastIntake > 0 && R.FirstFeedAfterDrop < 0)
		{
			R.FirstFeedAfterDrop = T;
			R.FirstFeedAfterDropDelay = (T - R.LastDrop) * Rep::kStepSeconds;
			R.FeedAfterDropRecency = H.Rep->Recency;
			Event(TEXT("first_actual_feeding_after_chase"));
		}
		if (B.LastIntake > 0 && !bDetected && H.Rep->Recency < .2)
		{
			if (R.FirstFeedResumed < 0)
			{
				R.FirstFeedResumed = T;
				Event(TEXT("feeding_resumed_after_chase"));
			}
		}
	}
	if (bDead)
	{
		Reward -= Report.Caught ? InjuryWeight : 1.f;
	}
	if (!R.Samples.IsEmpty())
	{
		R.Samples.Last().Reward += Reward;
	}

	const auto& WS = Wolf.State;
	R.Trace += FString::Printf(TEXT("tick\t%lld\t%.6f\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%d\t%d\t%d\t%d\t%d\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%.6g\t%d\t%s\t%d\t%d\t%.6g\n"),
		T, T * Rep::kStepSeconds, B.Pos.X, B.Pos.Y, B.Head.X, B.Head.Y,
		WS.PosX, WS.PosY, WS.HeadX, WS.HeadY, Wolf.Last.Target, bChasing, bSight, P.bNearestHeard, bDetected,
		H.Rep->Recency, H.Rep->Away.X, H.Rep->Away.Y, R.DeerVitals.HP, R.DeerVitals.MaxHP, B.Energy,
		D.CommittedRequest, *MaskText(D.CommittedMask), D.KeepActive, D.ExecutedBehavior, B.LastIntake);
	if (R.FiveSecondOutcome.IsEmpty() && R.FirstChase >= 0
		&& (bDead || (T - R.FirstChase) * Rep::kStepSeconds >= 5.0))
	{
		R.FiveSecondOutcome = Report.Caught ? TEXT("captured") : Report.Starved ? TEXT("starved")
			: bChasing ? TEXT("pursuit_in_progress") : R.FirstDrop >= 0 ? TEXT("naturally_disengaged") : TEXT("no_active_pursuit");
		R.Trace += FString::Printf(TEXT("chase_5s\t%lld\t%.6f\t%s\t%d\n"), T,
			(T - R.FirstChase) * Rep::kStepSeconds, *R.FiveSecondOutcome, bDead);
	}

	if (!R.bDecisionsValid)
	{
		Fail(TEXT("The decision hook did not produce a valid action. Encounter discarded."));
		return;
	}
	if (bDead || T * Rep::kStepSeconds >= EpisodeSeconds)
	{
		FinishEpisode(bDead);
	}
}

void AEcoDeerTestRegion::FinishEpisode(bool bTerminated)
{
	auto& R = *Run;
	auto& W = R.Sim.World;
	const auto& H = R.Sim.Views[0];
	const TCHAR* Reason = H.Body->DeathCause == Native::kDeathCaught ? TEXT("captured")
		: H.Body->DeathCause == Native::kDeathStarved ? TEXT("starved") : TEXT("time_limit");
	if (R.FiveSecondOutcome.IsEmpty())
	{
		R.FiveSecondOutcome = R.FirstChase < 0 ? TEXT("pursuit_never_started") : TEXT("time_limit_before_five_seconds");
		R.Trace += FString::Printf(TEXT("chase_5s\t%lld\t%.6f\t%s\t0\n"), W.T,
			R.FirstChase >= 0 ? (W.T - R.FirstChase) * Rep::kStepSeconds : 0., *R.FiveSecondOutcome);
	}
	R.Trace += FString::Printf(TEXT("summary\t%s\tfirst_detect\t%lld\tfirst_chase\t%lld\tfirst_sight_loss\t%lld\tfirst_wolf_drop\t%lld\tstop_eating_delay\t%.6f\tfeed_resumed\t%lld\twatch_ticks\t%d\tintake\t%.8g\tafter_detection_intake\t%.8g\tenergy_recovered\t%.8g\tground_rejects\t%d\n"),
		Reason, R.FirstDetect, R.FirstChase, R.FirstLossOfSight, R.FirstDrop,
		R.FirstStopEating >= 0 ? (R.FirstStopEating - R.FirstDetect) * Rep::kStepSeconds : -1., R.FirstFeedResumed,
		R.VigilanceTicks, R.Intake, R.AfterDetectionIntake, R.Recovery, R.GroundRejects);
	const FString Directory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("DeerTestRegion"), TEXT("Traces"));
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString File = FPaths::Combine(Directory, FString::Printf(TEXT("%s_%04d.tsv"), *R.Session, R.Episode));
	if (!FFileHelper::SaveStringToFile(R.Trace, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Fail(FString::Printf(TEXT("Could not save encounter trace: %s"), *File));
		return;
	}
	const auto& S = Scenarios[R.Episode % Scenarios.Num()];
	const FString SummaryFile = FPaths::Combine(Directory, R.Session + TEXT("_summary.tsv"));
	const FString Header = TEXT("episode\tscenario\tseed\tsampling_seed\tstart_hp_ratio\tstart_energy_ratio\ttermination\tchase_5s\tfirst_detect_step\tfirst_chase_step\tfirst_sight_loss_step\tfirst_drop_step\tvisible_intake\tintake_since_detect\tfirst_feed_after_drop_step\tfirst_feed_after_drop_delay\tfirst_feed_after_drop_recency\tlow_recency_feed_resumed_step\tenergy_recovered\twatch_ticks\treacquired\ttrace\n");
	const FString SummaryRow = FString::Printf(TEXT("%d\t%s\t%d\t%d\t%.5g\t%.5g\t%s\t%s\t%lld\t%lld\t%lld\t%lld\t%.8g\t%.8g\t%lld\t%.8g\t%.8g\t%lld\t%.8g\t%d\t%d\t%s\n"),
		R.Episode, *S.Name.ToString(), R.Seed, R.Collecting() ? R.SamplingSeed : 0, S.HealthFraction, S.EnergyFraction,
		Reason, *R.FiveSecondOutcome, R.FirstDetect, R.FirstChase, R.FirstLossOfSight, R.FirstDrop, R.WhileVisibleIntake,
		R.AfterDetectionIntake, R.FirstFeedAfterDrop, R.FirstFeedAfterDropDelay, R.FeedAfterDropRecency, R.FirstFeedResumed,
		R.Recovery, R.VigilanceTicks, R.bReacquired, *File);
	if (!FFileHelper::SaveStringToFile((R.Episode == 0 ? Header : FString()) + SummaryRow, *SummaryFile,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append))
	{
		Fail(FString::Printf(TEXT("Could not append session summary: %s"), *SummaryFile));
		return;
	}
	if (R.Collecting() && !R.Samples.IsEmpty())
	{
		float Bootstrap = 0;
		if (!bTerminated)
		{
			uint8 Mask[5];
			FMemory::Memcpy(Mask, W.Allowed, sizeof(Mask));
			Policy::FSample Next = R.MakeSample(H, Mask);
			if (!Policy::Decide(R.Model, Next, nullptr))
			{
				Fail(TEXT("Truncation bootstrap could not evaluate the final state."));
				return;
			}
			Bootstrap = Next.Value;
		}
		FString Error;
		if (!Policy::SaveEpisode(R.Session, R.Episode, R.Model, R.Samples, bTerminated, Bootstrap, Error))
		{
			Fail(Error);
			return;
		}
	}

	R.Captures += H.Body->DeathCause == Native::kDeathCaught;
	R.Starvations += H.Body->DeathCause == Native::kDeathStarved;
	R.EpisodesWithPursuit += R.FirstChase >= 0;
	R.NaturalDrops += R.FirstDrop >= 0;
	R.EpisodesWithResumption += R.FirstFeedResumed >= 0;
	R.EpisodesWithRecovery += R.Recovery > 0;
	R.EpisodesWithVigilance += R.VigilanceTicks > 0;
	R.EpisodesWithReacquisition += R.bReacquired;
	UE_LOG(LogEcoDeerTest, Display,
		TEXT("[EcoTestRegion] Completed %d reason=%s chase5s=%s watch=%d feedResumed=%lld intake=%.5f groundRejects=%d samples=%d trace=%s"),
		R.Episode, Reason, *R.FiveSecondOutcome, R.VigilanceTicks, R.FirstFeedResumed, R.Intake, R.GroundRejects, R.Samples.Num(), *File);
	R.bActive = false;
	++R.Episode;
	if (R.Episode >= Scenarios.Num() * R.Seeds.Num())
	{
		R.Status = FString::Printf(TEXT("Complete n=%d caught=%d starved=%d pursued=%d dropped=%d reacquired=%d vigilance=%d intake resumed=%d energy recovered=%d"),
			R.Episode, R.Captures, R.Starvations, R.EpisodesWithPursuit, R.NaturalDrops, R.EpisodesWithReacquisition,
			R.EpisodesWithVigilance, R.EpisodesWithResumption, R.EpisodesWithRecovery);
		UE_LOG(LogEcoDeerTest, Display, TEXT("[EcoTestRegion] %s | pursuit starts=%d drops=%d"), *R.Status, R.PursuitStarts, R.PursuitDrops);
		DeerVisual->SetHiddenInGame(true);
		WolfVisual->SetHiddenInGame(true);
		OccluderVisual->SetHiddenInGame(true);
		if (GEngine && GetNetMode() != NM_DedicatedServer)
		{
			GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()), 20.f, FColor::Green, R.Status);
		}
		SetActorTickEnabled(false);
		return;
	}
	BeginEpisode();
}

void AEcoDeerTestRegion::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Run)
	{
		return;
	}
	if (Run->bWaitingForGround)
	{
		if (GroundStreamingSource->IsStreamingCompleted())
		{
			Run->bWaitingForGround = false;
			BeginEpisode();
		}
		else if (FPlatformTime::Seconds() >= Run->GroundDeadline)
		{
			Fail(TEXT("TestRegion ground streaming did not finish within 30 seconds."));
		}
		return;
	}
	if (!Run->bActive)
	{
		return;
	}
	if (bUseObserverCamera && !Run->bCameraSet && GetNetMode() != NM_DedicatedServer)
	{
		if (APlayerController* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->IsLocalController())
		{
			Controller->SetViewTarget(this);
			Run->bCameraSet = true;
		}
	}
	Carry = FMath::Min(Carry + DeltaSeconds * SimSpeed, 8 * Rep::kStepSeconds);
	for (int32 I = 0; I < 8 && Carry >= Rep::kStepSeconds && Run->bActive; ++I)
	{
		Carry -= Rep::kStepSeconds;
		Advance();
	}
	if (Run->bActive)
	{
		DrawTrace();
	}
}

void AEcoDeerTestRegion::DrawTrace() const
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const auto& R = *Run;
	const auto& H = R.Sim.Views[0];
	const auto& Wolf = R.Sim.Threats[0].State;
	const auto& S = Scenarios[R.Episode % Scenarios.Num()];
	const double Half = RegionHalfSizeCm;
	const auto DrawAgent = [&](USkeletalMeshComponent* Mesh, Native::FVec2 P, Native::FVec2 Head, Native::FVec2 BodyFacing, FColor Color)
	{
		FVector Here;
		if (Ground({P.X * Rep::kUnitCm - Half, P.Y * Rep::kUnitCm - Half}, Here))
		{
			const double Yaw = GetActorRotation().Yaw + FMath::RadiansToDegrees(FMath::Atan2(Head.Y, Head.X));
			// The AnimalVarietyPack doe and wolf skeletons face local +Y.
			const double MeshYaw = GetActorRotation().Yaw + FMath::RadiansToDegrees(FMath::Atan2(BodyFacing.Y, BodyFacing.X)) - 90.0;
			Mesh->SetWorldLocationAndRotation(Here, FRotator(0, MeshYaw, 0));
			const FVector Marker = Here + FVector(0, 0, 105);
			const FVector Forward = FRotator(0, Yaw, 0).Vector();
			DrawDebugDirectionalArrow(GetWorld(), Marker, Marker + Forward * 120, 35, Color, false, -1, 0, 3);
			if (!Mesh->GetSkeletalMeshAsset())
			{
				DrawDebugCapsule(GetWorld(), Here + FVector(0, 0, 55), 55, 25, FQuat::Identity, Color);
			}
		}
	};
	const Native::FVec2 DeerTravel = Rep::Sub(H.Body->Pos, H.Body->PrevPos);
	const bool bMove = Rep::IsNonZero(DeerTravel);
	DrawAgent(DeerVisual, H.Body->Pos, H.Body->Head, bMove ? DeerTravel : H.Body->Head, FColor::Cyan);
	const Native::FVec2 WolfHead{Wolf.HeadX, Wolf.HeadY};
	DrawAgent(WolfVisual, {Wolf.PosX, Wolf.PosY}, WolfHead, WolfHead, FColor::Red);
	const auto Animate = [this](USkeletalMeshComponent* Mesh, int32 Slot)
	{
		UAnimSingleNodeInstance* Instance = Mesh->GetSingleNodeInstance();
		if (Animations.IsValidIndex(Slot) && Animations[Slot] && (!Instance || Instance->GetCurrentAsset() != Animations[Slot].Get()))
		{
			Mesh->PlayAnimation(Animations[Slot], true);
		}
	};
	const bool bPanic = H.Decision->ExecutedBehavior == Rep::kFlee;
	Animate(DeerVisual, bPanic && bMove ? 2 : H.Body->LastIntake > 0 ? 3 : bMove ? 1 : 0);
	const bool bWolfMoving = FMath::Abs(Wolf.VelX) + FMath::Abs(Wolf.VelY) > .01;
	Animate(WolfVisual, !bWolfMoving ? 4 : R.bHunting ? 6 : 5);
	DrawDebugBox(GetWorld(), GetActorLocation(), FVector(Half, Half, 80), GetActorQuat(), FColor::Cyan, false, -1, 0, 4);
	DrawDebugCylinder(GetWorld(), R.StartGround[2], R.StartGround[2] + FVector(0, 0, 12),
		S.FoodRadiusCm, 32, FColor::Green, false, -1, 0, 4);
	if (S.OccluderRadiusCm > 0)
	{
		DrawDebugCylinder(GetWorld(), R.StartGround[3], R.StartGround[3] + FVector(0, 0, 280),
			S.OccluderRadiusCm, 24, FColor::Orange, false, -1, 0, 8);
	}
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()), .2f, FColor::Cyan,
			FString::Printf(TEXT("TestRegion %d/%d %s seed=%d %.2fs | HP %.0f/%.0f energy %.2f | action %d/%d | chase=%d | intake=%.3f"),
			R.Episode + 1, Scenarios.Num() * R.Seeds.Num(), *S.Name.ToString(), R.Seed,
			R.Sim.World.T * Rep::kStepSeconds, R.DeerVitals.HP, R.DeerVitals.MaxHP, H.Body->Energy,
			H.Decision->CommittedRequest, H.Decision->ExecutedBehavior, R.bHunting, R.Intake));
	}
}

void AEcoDeerTestRegion::Fail(const FString& Reason)
{
	if (Run)
	{
		Run->bActive = false;
		Run->bWaitingForGround = false;
		Run->Status = Reason;
	}
	GroundStreamingSource->DisableStreamingSource();
	UE_LOG(LogEcoDeerTest, Error, TEXT("[EcoTestRegion] Rejected: %s"), *Reason);
	if (GEngine && GetNetMode() != NM_DedicatedServer)
	{
		GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()), 20.f, FColor::Red, Reason);
	}
	DeerVisual->SetHiddenInGame(true);
	WolfVisual->SetHiddenInGame(true);
	OccluderVisual->SetHiddenInGame(true);
	SetActorTickEnabled(false);
}

void AEcoDeerTestRegion::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Run && Run->bActive)
	{
		UE_LOG(LogEcoDeerTest, Display, TEXT("[EcoTestRegion] Interrupted run=%s encounter=%d; incomplete decisions discarded."),
			*Run->Session, Run->Episode);
	}
	Run.Reset();
	Super::EndPlay(Reason);
}
