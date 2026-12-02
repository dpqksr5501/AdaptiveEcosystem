#include "AI/Policy/EcoTestRegionPolicy.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogEcoTestLearning, Log, All);

namespace EcoTestRegionPolicy
{
namespace
{
	// Changes to observation order, experiment masks, base network or reward semantics
	// require a new format. Historical sessions must never silently join the new batch.
	constexpr uint32 Format = 1;
	constexpr uint32 EpisodeMagic = 0x45524454;
	constexpr uint32 ModelMagic = 0x4d524454;
	constexpr uint32 R7eHash = 0x40d8710d;
	constexpr int32 MaxSamples = 1000000;
	constexpr int32 MaxEpisodeSamples = 100000;
	constexpr int32 HashBytes = 20;

	FString Root() { return FPaths::ProjectSavedDir() / TEXT("DeerTestRegion"); }
	FString EpisodeDir(const FString& Parent) { return Root() / TEXT("Episodes") / Parent; }
	FString ModelPath(const FString& Id) { return Root() / TEXT("Candidates") / (Id + TEXT(".bin")); }
	bool ValidId(const FString& Id)
	{
		if (Id.IsEmpty() || Id.Len() > 80) return false;
		for (const TCHAR C : Id)
			if (!(FChar::IsAlnum(C) || C == '-' || C == '_')) return false;
		return true;
	}

	bool WriteNew(const FString& Path, TArray<uint8>& Bytes, FString& Error)
	{
		uint8 Hash[HashBytes];
		FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num(), Hash);
		Bytes.Append(Hash, HashBytes);
		IFileManager& Files = IFileManager::Get();
		Files.MakeDirectory(*FPaths::GetPath(Path), true);
		const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp");
		if (Files.FileExists(*Path) || !FFileHelper::SaveArrayToFile(Bytes, *Temp)
			|| !Files.Move(*Path, *Temp, false))
		{
			Files.Delete(*Temp);
			Error = TEXT("Cannot publish new file: ") + Path;
			return false;
		}
		return true;
	}

	bool ReadChecked(const FString& Path, int64 MaxBytes, TArray<uint8>& Bytes, FString& Error)
	{
		const int64 Size = IFileManager::Get().FileSize(*Path);
		if (Size > HashBytes && Size <= MaxBytes && FFileHelper::LoadFileToArray(Bytes, *Path)
			&& Bytes.Num() == Size)
		{
			uint8 Hash[HashBytes];
			FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num() - HashBytes, Hash);
			if (FMemory::Memcmp(Hash, Bytes.GetData() + Bytes.Num() - HashBytes, HashBytes) == 0)
			{
				Bytes.SetNum(Bytes.Num() - HashBytes);
				return true;
			}
		}
		Error = TEXT("Missing, incomplete or incompatible file: ") + Path;
		return false;
	}

	bool Header(FArchive& Ar, uint32 Expected)
	{
		uint32 Magic = Expected, Version = Format, Base = R7eHash;
		Ar << Magic << Version << Base;
		return !Ar.IsError() && Magic == Expected && Version == Format && Base == R7eHash;
	}

	float Linear(const float* Weights, const float* Obs)
	{
		float Sum = Weights[Inputs];
		for (int32 J = 0; J < Inputs; ++J) Sum += Weights[J] * Obs[J];
		return Sum;
	}

	bool Distribution(const FModel& Model, const FSample& S, double (&P)[Actions])
	{
		double Peak = -DBL_MAX;
		for (float X : S.Obs) if (!FMath::IsFinite(X)) return false;
		for (int32 A = 0; A < Actions; ++A)
		{
			if (S.Mask[A] > 1 || !FMath::IsFinite(S.BaseLogits[A])) return false;
			P[A] = double(S.BaseLogits[A]) + Linear(Model.Actor[A], S.Obs);
			if (!FMath::IsFinite(P[A])) return false;
			if (S.Mask[A]) Peak = FMath::Max(Peak, P[A]);
		}
		if (Peak == -DBL_MAX) return false;
		double Z = 0;
		for (int32 A = 0; A < Actions; ++A)
		{
			P[A] = S.Mask[A] ? FMath::Exp(P[A] - Peak) : 0;
			Z += P[A];
		}
		for (double& X : P) X /= Z;
		return true;
	}

	void SerializeSample(FArchive& Ar, FSample& S)
	{
		for (float& V : S.Obs) Ar << V;
		for (float& V : S.BaseLogits) Ar << V;
		for (uint8& V : S.Mask) Ar << V;
		Ar << S.Action << S.OldLogProb << S.Value << S.Reward;
	}

	bool Matches(const FModel& Model, const FSample& S)
	{
		double P[Actions];
		return S.Action >= 0 && S.Action < Actions && S.Mask[S.Action]
			&& FMath::IsFinite(S.Reward) && Distribution(Model, S, P) && P[S.Action] > 0
			&& FMath::IsNearlyEqual(S.OldLogProb, float(FMath::Loge(P[S.Action])), 0.0002f)
			&& FMath::IsNearlyEqual(S.Value, Linear(Model.Critic, S.Obs), 0.0002f);
	}

	struct FTrainingRow { FSample Sample; float Advantage = 0; float Return = 0; };

	bool ReadEpisode(const FString& Path, const FModel& Model, TArray<FTrainingRow>& Rows, FString& Error)
	{
		TArray<uint8> Bytes;
		if (!ReadChecked(Path, 32 * 1024 * 1024, Bytes, Error)) return false;
		FMemoryReader Ar(Bytes);
		Ar.ArMaxSerializeSize = 4096;
		FString Parent;
		int32 Count = 0;
		uint8 Terminal = 0;
		float NextValue = 0;
		Error = TEXT("Invalid episode or rollout policy: ") + Path;
		if (!Header(Ar, EpisodeMagic)) return false;
		Ar << Parent << Count << Terminal << NextValue;
		if (Ar.IsError() || Parent != Model.Id || Count <= 0 || Count > MaxEpisodeSamples
			|| Rows.Num() > MaxSamples - Count || Terminal > 1 || !FMath::IsFinite(NextValue)
			|| (Terminal && NextValue != 0)) return false;
		const int32 Start = Rows.Num();
		for (int32 I = 0; I < Count; ++I)
		{
			auto& S = Rows.AddDefaulted_GetRef().Sample;
			SerializeSample(Ar, S);
			if (Ar.IsError() || !Matches(Model, S)) return false;
		}
		if (Ar.Tell() != Ar.TotalSize()) return false;
		float NextAdvantage = 0;
		for (int32 I = Rows.Num() - 1; I >= Start; --I)
		{
			auto& R = Rows[I];
			const float Delta = R.Sample.Reward + .99f * NextValue - R.Sample.Value;
			R.Advantage = Delta + .99f * .95f * NextAdvantage;
			R.Return = R.Advantage + R.Sample.Value;
			if (!FMath::IsFinite(R.Return)) return false;
			NextValue = R.Sample.Value;
			NextAdvantage = R.Advantage;
		}
		return true;
	}

	bool ModelWeights(FArchive& Ar, FModel& Model)
	{
		for (auto& Row : Model.Actor)
			for (float& W : Row) { Ar << W; if (!FMath::IsFinite(W)) return false; }
		for (float& W : Model.Critic) { Ar << W; if (!FMath::IsFinite(W)) return false; }
		return !Ar.IsError();
	}

	// Clipped PPO actor surrogate, linear value regression and episode-local GAE.
	// The branch adapted here is deliberately small enough for CPU training.
	bool Optimize(FModel& Model, TArray<FTrainingRow>& Rows)
	{
		double Sum = 0, Squares = 0;
		for (const auto& R : Rows) { Sum += R.Advantage; Squares += double(R.Advantage) * R.Advantage; }
		const double Mean = Sum / Rows.Num();
		const double Std = FMath::Sqrt(FMath::Max(0.0, Squares / Rows.Num() - Mean * Mean) + 1e-8);
		FRandomStream Shuffle(76361);
		constexpr int32 BatchSize = 64;
		for (int32 Epoch = 0; Epoch < 4; ++Epoch)
		{
			for (int32 I = Rows.Num() - 1; I > 0; --I) Rows.Swap(I, Shuffle.RandRange(0, I));
			for (int32 Start = 0; Start < Rows.Num(); Start += BatchSize)
			{
				double ActorGrad[Actions][Features]{}, ValueGrad[Features]{};
				const int32 End = FMath::Min(Start + BatchSize, Rows.Num());
				for (int32 I = Start; I < End; ++I)
				{
					const auto& R = Rows[I];
					const auto& S = R.Sample;
					double P[Actions];
					if (!Distribution(Model, S, P)) return false;
					const double Ratio = P[S.Action] / FMath::Exp(double(S.OldLogProb));
					const double Adv = (R.Advantage - Mean) / Std;
					const bool Clipped = (Adv >= 0 && Ratio > 1.2) || (Adv < 0 && Ratio < 0.8);
					const double ActorSignal = Clipped ? 0. : Ratio * Adv;
					const double CriticSignal = FMath::Clamp(double(R.Return) - Linear(Model.Critic, S.Obs), -10., 10.);
					for (int32 J = 0; J < Features; ++J)
					{
						const double X = J == Inputs ? 1. : S.Obs[J];
						ValueGrad[J] += CriticSignal * X;
						for (int32 A = 0; A < Actions; ++A)
							ActorGrad[A][J] += ActorSignal * ((A == S.Action ? 1. : 0.) - P[A]) * X;
					}
				}
				for (int32 J = 0; J < Features; ++J)
				{
					Model.Critic[J] += float(.01 * ValueGrad[J] / (End - Start));
					for (int32 A = 0; A < Actions; ++A)
						Model.Actor[A][J] += float(.01 * ActorGrad[A][J] / (End - Start));
				}
			}
		}
		return true;
	}

	FString Train(const FString& Parent)
	{
		FModel Model;
		FString Error;
		if (!LoadModel(Parent, Model, Error)) return Error;
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(EpisodeDir(Parent) / TEXT("*.bin")), true, false);
		Files.Sort();
		TArray<FTrainingRow> Rows;
		for (const FString& File : Files)
			if (!ReadEpisode(EpisodeDir(Parent) / File, Model, Rows, Error)) return Error;
		if (Rows.Num() < 2) return TEXT("Need at least two completed training decisions for ") + Parent;
		const FModel Original = Model;
		if (!Optimize(Model, Rows)) return TEXT("Invalid optimizer state");
		if (!FMemory::Memcmp(Model.Actor, Original.Actor, sizeof(Model.Actor)))
			return TEXT("No policy update: the collected batch produced no actor gradient");
		Model.Id = TEXT("candidate-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<uint8> Bytes;
		FMemoryWriter Ar(Bytes);
		Header(Ar, ModelMagic);
		FString ParentCopy = Parent;
		int32 EpisodeCount = Files.Num(), Decisions = Rows.Num();
		Ar << Model.Id << ParentCopy << EpisodeCount << Decisions;
		if (!ModelWeights(Ar, Model)) return TEXT("Non-finite candidate");
		if (!WriteNew(ModelPath(Model.Id), Bytes, Error)) return Error;
		return FString::Printf(TEXT("Saved %s, parent=%s episodes=%d decisions=%d"), *Model.Id, *Parent, EpisodeCount, Decisions);
	}
}

bool LoadModel(const FString& Id, FModel& Out, FString& Error)
{
	if (Id == TEXT("R7e")) { Out = FModel(); return true; }
	if (!ValidId(Id)) { Error = TEXT("Invalid candidate ID"); return false; }
	TArray<uint8> Bytes;
	if (!ReadChecked(ModelPath(Id), 8192, Bytes, Error)) return false;
	FMemoryReader Ar(Bytes);
	Ar.ArMaxSerializeSize = 4096;
	FModel Candidate;
	FString Parent;
	int32 Episodes = 0, Decisions = 0;
	Error = TEXT("Incompatible candidate: ") + Id;
	if (!Header(Ar, ModelMagic)) return false;
	Ar << Candidate.Id << Parent << Episodes << Decisions;
	if (Candidate.Id != Id || !ValidId(Parent) || Episodes < 1 || Decisions < 2
		|| !ModelWeights(Ar, Candidate) || Ar.Tell() != Ar.TotalSize()) return false;
	Out = MoveTemp(Candidate);
	return true;
}

bool Decide(const FModel& Model, FSample& Sample, FRandomStream* Rng)
{
	double P[Actions];
	if (!Distribution(Model, Sample, P)) return false;
	double Left = Rng ? Rng->GetFraction() : 0;
	int32 Action = INDEX_NONE;
	for (int32 A = 0; A < Actions; ++A)
	{
		if (P[A] <= 0) continue;
		if (Rng)
		{
			Action = A;
			Left -= P[A];
			if (Left < 0) break;
		}
		else if (Action == INDEX_NONE || P[A] > P[Action]) Action = A;
	}
	if (Action == INDEX_NONE) return false;
	Sample.Action = Action;
	Sample.OldLogProb = float(FMath::Loge(P[Action]));
	Sample.Value = Linear(Model.Critic, Sample.Obs);
	return FMath::IsFinite(Sample.Value);
}

bool SaveEpisode(const FString& SessionId, int32 EpisodeIndex, const FModel& Model,
	const TArray<FSample>& Samples, bool bTerminated, float BootstrapValue, FString& Error)
{
	if (!ValidId(SessionId) || !ValidId(Model.Id) || EpisodeIndex < 0 || Samples.IsEmpty()
		|| Samples.Num() > MaxEpisodeSamples || !FMath::IsFinite(BootstrapValue))
	{
		Error = TEXT("Invalid episode metadata"); return false;
	}
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	Header(Ar, EpisodeMagic);
	FString Parent = Model.Id;
	int32 Count = Samples.Num();
	uint8 Terminal = bTerminated ? 1 : 0;
	if (bTerminated) BootstrapValue = 0;
	Ar << Parent << Count << Terminal << BootstrapValue;
	for (FSample S : Samples)
	{
		if (!Matches(Model, S)) { Error = TEXT("Sample does not match rollout policy"); return false; }
		SerializeSample(Ar, S);
	}
	const FString Name = FString::Printf(TEXT("%s-%06d.bin"), *SessionId, EpisodeIndex);
	return WriteNew(EpisodeDir(Parent) / Name, Bytes, Error);
}

#if !UE_BUILD_SHIPPING
namespace
{
	FCriticalSection TrainLock;
	struct FTrainWorker
	{
		TFuture<void> Future;
		~FTrainWorker() { if (Future.IsValid()) Future.Wait(); }
	} Training;
	FAutoConsoleCommandWithWorldAndArgs TrainCommand(TEXT("eco.TestRegion.Train"),
		TEXT("Train a new local candidate from completed collection episodes: eco.TestRegion.Train R7e|candidate-id"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (World && World->GetNetMode() == NM_Client) return;
			FScopeLock Guard(&TrainLock);
			if (Training.Future.IsValid() && !Training.Future.IsReady())
			{
				UE_LOG(LogEcoTestLearning, Warning, TEXT("Candidate training in progress"));
				return;
			}
			if (Args.Num() != 1 || !ValidId(Args[0]))
			{
				UE_LOG(LogEcoTestLearning, Warning, TEXT("Usage: eco.TestRegion.Train R7e|candidate-id")); return;
			}
			Training.Future = Async(EAsyncExecution::ThreadPool, [Parent = Args[0]]
			{
				const FString Result = Train(Parent);
				UE_LOG(LogEcoTestLearning, Display, TEXT("%s"), *Result);
			});
		}));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTestRegionPolicyUpdate,
	"AdaptiveEcosystem.TestRegion.MaskedHPUpdate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTestRegionPolicyUpdate::RunTest(const FString&)
{
	FModel Model;
	FSample S;
	S.Mask[0] = S.Mask[3] = 1;
	S.BaseLogits[4] = 100; // A blocked action cannot consume probability.
	S.Obs[24] = 0.2f;
	TestTrue(TEXT("Zero adapter is a valid greedy policy"), Decide(Model, S, nullptr));
	TestEqual(TEXT("Unmasked first maximum"), S.Action, 0);
	TestTrue(TEXT("Rollout has matching behavior probability"), Matches(Model, S));
	TArray<FTrainingRow> Rows;
	for (int32 I = 0; I < 64; ++I)
	{
		auto& R = Rows.AddDefaulted_GetRef();
		R.Sample = S;
		R.Sample.Action = I % 2 ? 3 : 0;
		R.Sample.Obs[24] = I % 4 < 2 ? 0.2f : 0.9f;
		const bool bPreferred = (R.Sample.Action == 3) == (R.Sample.Obs[24] < 0.5f);
		R.Advantage = R.Return = bPreferred ? 1.f : -1.f;
	}
	TestTrue(TEXT("Native optimizer trains the residual"), Optimize(Model, Rows));
	double Hurt[Actions], Healthy[Actions];
	TestTrue(TEXT("Low HP distribution"), Distribution(Model, S, Hurt));
	S.Obs[24] = 0.9f;
	TestTrue(TEXT("High HP distribution"), Distribution(Model, S, Healthy));
	TestTrue(TEXT("Same 24 features, different learned FREEZE probability"), Hurt[3] > Healthy[3]);
	TestEqual(TEXT("Reserved action stays masked"), Healthy[4], 0.);
	return true;
}
#endif
}
