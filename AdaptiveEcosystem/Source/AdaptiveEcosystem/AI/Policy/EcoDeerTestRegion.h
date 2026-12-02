#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EcoDeerTestRegion.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UAnimationAsset;
class UCameraComponent;
class UBoxComponent;
class UWorldPartitionStreamingSourceComponent;
struct FEcoDeerTestRun;
struct FEcoDeerTestRunDeleter
{
	void operator()(FEcoDeerTestRun* State) const;
};

USTRUCT(BlueprintType)
struct FEcoDeerTestScenario
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Test Region")
	FName Name;
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="0.01", ClampMax="1.0"))
	float HealthFraction = 1.f;
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="0.01", ClampMax="1.0"))
	float EnergyFraction = .48f;
	UPROPERTY(EditAnywhere, Category="Test Region")
	FVector2D DeerStart = FVector2D(-550, 0);
	UPROPERTY(EditAnywhere, Category="Test Region")
	FVector2D WolfStart = FVector2D(2400, -100);
	UPROPERTY(EditAnywhere, Category="Test Region")
	float DeerYaw = 0;
	UPROPERTY(EditAnywhere, Category="Test Region")
	float WolfYaw = 180;
	UPROPERTY(EditAnywhere, Category="Test Region")
	FVector2D FoodCenter = FVector2D(-550, 0);
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="200.0"))
	float FoodRadiusCm = 600.f;
	UPROPERTY(EditAnywhere, Category="Test Region")
	FVector2D OccluderCenter = FVector2D(300, 450);
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="0.0"))
	float OccluderRadiusCm = 0;
};

UCLASS()
class ADAPTIVEECOSYSTEM_API AEcoDeerTestRegion : public AActor
{
	GENERATED_BODY()

public:
	AEcoDeerTestRegion();
	virtual ~AEcoDeerTestRegion() override;
	static bool IsRequested(const UWorld& World);
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="1200.0", ClampMax="10000.0"))
	float RegionHalfSizeCm = 4000;
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="0.1", ClampMax="10.0"))
	float SimSpeed = 1.f;
	UPROPERTY(EditAnywhere, Category="Test Region", meta=(ClampMin="6.0", ClampMax="120.0"))
	float EpisodeSeconds = 30.f;
	UPROPERTY(EditAnywhere, Category="Test Region")
	TArray<FEcoDeerTestScenario> Scenarios;
	UPROPERTY(EditAnywhere, Category="Test Region")
	TArray<int32> Seeds;
	UPROPERTY(EditAnywhere, Category="Test Region")
	TArray<int32> EvaluationSeeds;
	UPROPERTY(EditAnywhere, Category="Test Region")
	FString CandidateId;
	UPROPERTY(EditAnywhere, Category="Test Region")
	bool bUseObserverCamera = true;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	bool BeginEpisode();
	bool Ground(const FVector2D& Local, FVector& Out) const;
	void Advance();
	void FinishEpisode(bool bTerminated);
	void DrawTrace() const;
	void Fail(const FString& Reason);

	UPROPERTY(VisibleAnywhere, Category="Test Region")
	TObjectPtr<USkeletalMeshComponent> DeerVisual;
	UPROPERTY(VisibleAnywhere, Category="Test Region")
	TObjectPtr<USkeletalMeshComponent> WolfVisual;
	UPROPERTY(VisibleAnywhere, Category="Test Region")
	TObjectPtr<UStaticMeshComponent> OccluderVisual;
	UPROPERTY(VisibleAnywhere, Category="Test Region")
	TObjectPtr<UCameraComponent> ObserverCamera;
	UPROPERTY(VisibleAnywhere, Category="Test Region")
	TObjectPtr<UBoxComponent> RegionBounds;
	UPROPERTY()
	TObjectPtr<UWorldPartitionStreamingSourceComponent> GroundStreamingSource;
	UPROPERTY()
	TArray<TObjectPtr<UAnimationAsset>> Animations;

	TUniquePtr<FEcoDeerTestRun, FEcoDeerTestRunDeleter> Run;
	double Carry = 0;
};
