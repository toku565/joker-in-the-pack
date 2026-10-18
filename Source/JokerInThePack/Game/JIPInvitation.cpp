#include "Game/JIPInvitation.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Game/JIPEnvironment.h"
#include "Core/JIPRules.h"
#include "Game/JIPGameMode.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

AJIPInvitation::AJIPInvitation()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh, const FVector& Loc, const FVector& SizeCm, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* P = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		P->SetupAttachment(Root);
		P->SetStaticMesh(Mesh);
		P->SetRelativeLocation(Loc);
		P->SetRelativeRotation(Rot);
		P->SetRelativeScale3D(SizeCm / 100.f);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->CastShadow = false;
	};
	// 封筒 (金縁) と、赤い封蝋
	Part(TEXT("IGold"), CubeFinder.Object, FVector(0.f, 0.f, 0.3f), FVector(31.f, 21.f, 0.6f), FRotator(0.f, 20.f, 0.f));
	Part(TEXT("IPaper"), CubeFinder.Object, FVector(0.f, 0.f, 0.7f), FVector(29.f, 19.f, 0.6f), FRotator(0.f, 20.f, 0.f));
	Part(TEXT("IFlap"), CubeFinder.Object, FVector(0.f, 0.f, 1.05f), FVector(20.f, 0.4f, 0.2f), FRotator(0.f, 20.f, 0.f));
	Part(TEXT("ISeal"), CylFinder.Object, FVector(0.f, 0.f, 1.3f), FVector(4.5f, 4.5f, 0.8f));

	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(0.f, 0.f, 30.f));
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetIntensity(0.6f);
	Glow->SetLightColor(FLinearColor(1.f, 0.8f, 0.4f));
	Glow->SetAttenuationRadius(150.f);
	Glow->SetCastShadows(false);
}

void AJIPInvitation::BeginPlay()
{
	Super::BeginPlay();
	UMaterialInstanceDynamic* Gold = AJIPEnvironment::MakeSolid(this, FLinearColor(0.6f, 0.42f, 0.13f), 0.28f, 1.f, FLinearColor(0.15f, 0.1f, 0.02f));
	UMaterialInstanceDynamic* Paper = AJIPEnvironment::MakeSolid(this, FLinearColor(0.75f, 0.68f, 0.52f), 0.8f, 0.f, FLinearColor(0.06f, 0.05f, 0.03f));
	UMaterialInstanceDynamic* Wax = AJIPEnvironment::MakeSolid(this, FLinearColor(0.35f, 0.02f, 0.02f), 0.3f);
	TInlineComponentArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* P : Parts)
	{
		const FString N = P->GetName();
		P->SetMaterial(0, N == TEXT("IGold") ? Gold : (N == TEXT("ISeal") ? Wax : (N == TEXT("IFlap") ? Gold : Paper)));
	}
}

void AJIPInvitation::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Cooldown -= DeltaSeconds;
	if (Cooldown > 0.f) { return; }
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	AJIPGameMode* GM = GetWorld()->GetAuthGameMode<AJIPGameMode>();
	if (!Pawn || !GM || GM->GetPhase() != EJIPPhase::Playing) { return; }
	if (FVector::DistXY(Pawn->GetActorLocation(), GetActorLocation()) > 160.f || Pawn->GetActorLocation().Z > 160.f) { return; }
	Cooldown = 30.f;
	GM->AddToast(jip::IsJapanese() ? FString(TEXT("赤い封蝋の招待状: 「次の舞台へ、ようこそ」 (準備中)")) : FString(TEXT("An invitation sealed in red wax: \"The next stage awaits.\" (coming soon)")), FLinearColor(1.f, 0.82f, 0.35f), 6.f, true);
}
