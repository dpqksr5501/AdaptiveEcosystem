#pragma once

#include "CoreMinimal.h"

namespace EcoTestRegionPolicy
{
	constexpr int32 Inputs = 25;
	constexpr int32 Actions = 5;
	constexpr int32 Features = Inputs + 1; // last coefficient is the bias

	// Actor residual on top of frozen R7e logits. The critic is training-only.
	struct FModel
	{
		FString Id = TEXT("R7e");
		float Actor[Actions][Features]{};
		float Critic[Features]{};
	};

	struct FSample
	{
		float Obs[Inputs]{};
		float BaseLogits[Actions]{};
		uint8 Mask[Actions]{};
		int32 Action = INDEX_NONE;
		float OldLogProb = 0;
		float Value = 0;
		float Reward = 0;
	};

	bool LoadModel(const FString& Id, FModel& Out, FString& Error);
	bool Decide(const FModel& Model, FSample& Sample, FRandomStream* Rng);
	bool SaveEpisode(const FString& SessionId, int32 EpisodeIndex, const FModel& Model,
		const TArray<FSample>& Samples, bool bTerminated, float BootstrapValue, FString& Error);
}
