#include "Game/JIPBlowFx.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

UJIPBlowFx::UJIPBlowFx()
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Quad(TEXT("/Game/JokerInThePack/Models/Fx/SM_Fx_Quad.SM_Fx_Quad"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Game/JokerInThePack/Models/Fx/SM_Fx_Stream.SM_Fx_Stream"));
	QuadMesh = Quad.Object;
	ConeMesh = Cone.Object;
	Dust.SetNum(NumDust);
	Bits.SetNum(NumBits);
}

void UJIPBlowFx::BeginPlay()
{
	Super::BeginPlay();
	auto Setup = [this](UStaticMeshComponent* C, UStaticMesh* Mesh)
	{
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetCastShadow(false);
		C->SetupAttachment(this);
		C->RegisterComponent();
		C->SetWorldTransform(FTransform::Identity);
		C->SetVisibility(false);
	};
	Motes = NewObject<UInstancedStaticMeshComponent>(GetOwner());
	Motes->SetNumCustomDataFloats(3);
	Motes->SetTranslucentSortPriority(2);
	Setup(Motes, QuadMesh);
	TArray<FTransform> Hidden;
	Hidden.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), NumDust + NumBits);
	Motes->AddInstances(Hidden, false, true);
	for (int32 I = 0; I < 2; ++I)
	{
		Stream[I] = NewObject<UStaticMeshComponent>(GetOwner());
		Setup(Stream[I], ConeMesh);
		StreamMat[I] = Stream[I]->CreateDynamicMaterialInstance(0);
		if (StreamMat[I]) { StreamMat[I]->SetScalarParameterValue(TEXT("Spin"), I == 0 ? 1.f : -1.f); }
	}
}

void UJIPBlowFx::SpawnDust(const FState& S, const FVector& Out)
{
	FMote* M = Dust.FindByPredicate([](const FMote& X) { return X.Life <= 0.f; });
	if (!M) { return; }
	// 当たった所から、風下へ扇のように転がり出て、ふくらみながら浮く
	const FVector Side = FVector::CrossProduct(S.Normal, Out).GetSafeNormal();
	const float Fan = Rng.FRandRange(-1.f, 1.f);
	const FVector Dir = (Out + Side * Fan * 1.1f).GetSafeNormal();
	*M = FMote();
	M->Pos = S.End + Dir * Rng.FRandRange(0.1f, 0.6f) * S.Radius + S.Normal * Rng.FRandRange(5.f, 12.f);
	M->Vel = Dir * Rng.FRandRange(90.f, 260.f) * (0.6f + 0.4f * S.Power) + S.Normal * Rng.FRandRange(25.f, 95.f);
	M->Life = Rng.FRandRange(0.7f, 1.5f);
	M->Size = Rng.FRandRange(9.f, 18.f);
	M->Grow = Rng.FRandRange(38.f, 74.f);
	M->Alpha = Rng.FRandRange(0.45f, 0.88f) * (0.55f + 0.45f * S.Power);
	M->Roll = Rng.FRandRange(0.f, 360.f);
	M->Spin = Rng.FRandRange(-40.f, 40.f);
	M->Tone = Rng.FRandRange(0.85f, 1.12f);
	M->Kind = Rng.RandRange(0, 3);
	M->Base = S.End;
	M->Up = S.Normal;
}

void UJIPBlowFx::SpawnBit(const FState& S, const FVector& Out, bool bInStream)
{
	FMote* M = Bits.FindByPredicate([](const FMote& X) { return X.Life <= 0.f; });
	if (!M) { return; }
	*M = FMote();
	M->Kind = 4;
	M->Tone = Rng.FRandRange(0.7f, 1.1f);
	M->Roll = Rng.FRandRange(0.f, 360.f);
	if (bInStream)
	{
		// 風に乗って筒から先へ走る細かい物
		const FVector Aim = S.End + Rng.VRand() * S.Radius * 0.55f - S.Tip;
		const float Dist = FMath::Max(30.f, static_cast<float>(Aim.Size()));
		const float Speed = Rng.FRandRange(620.f, 980.f);
		M->Pos = S.Tip + Aim * Rng.FRandRange(0.02f, 0.25f);
		M->Vel = Aim / Dist * Speed;
		M->Life = FMath::Min(0.5f, 0.85f * Dist / Speed);
		M->Size = Rng.FRandRange(0.16f, 0.34f);
		M->Alpha = 0.5f;
		return;
	}
	// 当たった所から跳ね飛ぶ紙くず
	const FVector Side = FVector::CrossProduct(S.Normal, Out).GetSafeNormal();
	const FVector Dir = (Out + Side * Rng.FRandRange(-1.2f, 1.2f)).GetSafeNormal();
	M->Pos = S.End + FVector::VectorPlaneProject(Rng.VRand() * S.Radius * 0.4f, S.Normal) + S.Normal * 4.f;
	M->Vel = Dir * Rng.FRandRange(90.f, 360.f) + S.Normal * Rng.FRandRange(70.f, 260.f);
	M->Life = Rng.FRandRange(0.5f, 1.2f);
	M->Size = Rng.FRandRange(0.5f, 1.2f);
	M->Spin = Rng.FRandRange(-700.f, 700.f);
	M->Alpha = 0.9f;
	M->Base = S.End;
	M->Up = S.Normal;
}

void UJIPBlowFx::Advance(float DeltaSeconds, const FState& S)
{
	if (!Motes || !Stream[0] || !Stream[1]) { return; }
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	Flow = FMath::FInterpTo(Flow, S.bBlowing ? 1.f : 0.f, Dt, S.bBlowing ? 9.f : 7.f);
	if (S.bBlowing) { LastEnd = S.End; }

	// 風下の向き (面に沿う向き。山の斜面なら、斜面を上っていく)。真下へ吹いているときは、四方へ
	const FVector Blow = (LastEnd - S.Tip).GetSafeNormal();
	FVector Out = FVector::VectorPlaneProject(Blow, S.Normal);
	if (Out.Size() < 0.25) { Out = FVector::VectorPlaneProject(Rng.VRand(), S.Normal); }
	Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);

	if (S.bBlowing)
	{
		StreamDebt += Dt * 34.f;
		for (; StreamDebt >= 1.f; StreamDebt -= 1.f) { SpawnBit(S, Out, true); }
		if (S.bHit)
		{
			DustDebt += Dt * (26.f + 22.f * S.Power);
			BitDebt += Dt * (18.f + 26.f * S.Power);
			for (; DustDebt >= 1.f; DustDebt -= 1.f) { SpawnDust(S, Out); }
			for (; BitDebt >= 1.f; BitDebt -= 1.f) { SpawnBit(S, Out, false); }
		}
	}

	auto Move = [Dt](FMote& M, float Drag, float Gravity, float Clear)
	{
		if (M.Life <= 0.f) { return; }
		M.Age += Dt;
		if (M.Age >= M.Life) { M.Life = 0.f; return; }
		M.Vel *= FMath::Exp(-Drag * Dt);
		M.Vel.Z += Gravity * Dt;
		M.Pos += M.Vel * Dt;
		M.Roll += M.Spin * Dt;
		// 山や床にもぐらせない
		const double Above = FVector::DotProduct(M.Pos - M.Base, M.Up);
		if (Clear > 0.f && Above < Clear) { M.Pos += M.Up * (Clear - Above); }
	};
	for (FMote& M : Dust) { Move(M, 2.6f, 14.f, 6.f + 0.22f * (M.Size + M.Grow * M.Age)); }
	for (FMote& M : Bits) { Move(M, M.Spin != 0.f ? 2.2f : 0.f, M.Spin != 0.f ? -260.f : 0.f, M.Spin != 0.f ? 1.f : 0.f); }
	Draw(S.Camera);

	const bool bStream = Flow > 0.02f && StreamMat[0];
	for (int32 I = 0; I < 2; ++I)
	{
		if (Stream[I]->IsVisible() != bStream) { Stream[I]->SetVisibility(bStream); }
		if (!bStream) { continue; }
		// 内側は細く速く、外側は広くうすく
		const FVector Axis = LastEnd - S.Tip;
		const float Len = FMath::Max(40.f, static_cast<float>(Axis.Size()) * 1.04f);
		const float Wide = FMath::Clamp(S.Radius * (I == 0 ? 0.42f : 0.78f), 9.f, 60.f) / 10.f;
		Stream[I]->SetWorldTransform(FTransform(Axis.ToOrientationQuat(), S.Tip, FVector(Len / 100.f, Wide, Wide)));
		StreamMat[I]->SetScalarParameterValue(TEXT("Strength"), Flow * (I == 0 ? 4.2f : 2.6f) * (0.6f + 0.4f * S.Power));
	}
}

void UJIPBlowFx::Draw(const FVector& Camera)
{
	bool bAny = false;
	for (const FMote& M : Dust) { bAny |= M.Life > 0.f; }
	for (const FMote& M : Bits) { bAny |= M.Life > 0.f; }
	if (Motes->IsVisible() != bAny) { Motes->SetVisibility(bAny); }
	if (!bAny && !bDrawn) { return; }
	bDrawn = bAny;

	At.Reset(NumDust + NumBits);
	auto Add = [&](const FMote& M)
	{
		const int32 Index = At.Num();
		if (M.Life <= 0.f)
		{
			At.Add(FTransform(FQuat::Identity, LastEnd, FVector::ZeroVector));
			return;
		}
		const float U = M.Age / M.Life;
		const FVector Face = (Camera - M.Pos).GetSafeNormal();
		FVector Scale;
		FQuat Rot;
		float Alpha = M.Alpha;
		if (M.Kind < 4)
		{
			const float Size = M.Size + M.Grow * FMath::Sqrt(U);
			Scale = FVector(1.f, Size, Size);
			Rot = Face.ToOrientationQuat() * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(M.Roll));
			Alpha *= FMath::SmoothStep(0.f, 0.12f, U) * FMath::Pow(1.f - U, 1.4f);
		}
		else if (M.Spin == 0.f)
		{
			// 速い物は、進む向きへ細く伸ばす
			const FVector Dir = M.Vel.GetSafeNormal();
			const FVector Up = FVector::CrossProduct(Face, Dir).GetSafeNormal();
			Rot = FRotationMatrix::MakeFromXY(FVector::CrossProduct(Dir, Up), Dir).ToQuat();
			Scale = FVector(1.f, static_cast<float>(M.Vel.Size()) * 0.011f, M.Size);
			Alpha *= FMath::Sin(PI * U);
		}
		else
		{
			// ひらひら回る紙くず
			const float R = FMath::DegreesToRadians(M.Roll);
			Rot = Face.ToOrientationQuat() * FQuat(FVector::ForwardVector, R);
			Scale = FVector(1.f, M.Size, M.Size * (0.25f + 0.75f * FMath::Abs(FMath::Sin(R * 1.7f))));
			Alpha *= 1.f - FMath::SmoothStep(0.7f, 1.f, U);
		}
		At.Add(FTransform(Rot, M.Pos, Scale));
		const float Data[3] = { Alpha, static_cast<float>(M.Kind), M.Tone };
		Motes->SetCustomData(Index, TArrayView<const float>(Data, 3), false);
	};
	for (const FMote& M : Dust) { Add(M); }
	for (const FMote& M : Bits) { Add(M); }
	Motes->BatchUpdateInstancesTransforms(0, At, true, false, true);
}
