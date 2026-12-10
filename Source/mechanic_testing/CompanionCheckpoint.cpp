#include "CompanionCheckpoint.h"

#include "CompanionCharacterBase.h"
#include "CompanionSwitchPlayerController.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"

ACompanionCheckpoint::ACompanionCheckpoint()
{
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	SetRootComponent(Trigger);
	Trigger->InitBoxExtent(FVector(100.0, 150.0, 120.0));
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Trigger->SetGenerateOverlapEvents(true);

	RespawnPoint = CreateDefaultSubobject<UArrowComponent>(TEXT("RespawnPoint"));
	RespawnPoint->SetupAttachment(Trigger);
	RespawnPoint->SetRelativeLocation(FVector(175.0, 0.0, -120.0));
}

void ACompanionCheckpoint::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	ACompanionCharacterBase* PlayerCharacter = Cast<ACompanionCharacterBase>(OtherActor);
	if (!HasAuthority() || !IsValid(PlayerCharacter) || !PlayerCharacter->IsPlayerControlled())
	{
		return;
	}

	const FTransform Checkpoint = RespawnPoint->GetComponentTransform();
	PlayerCharacter->SetRespawnCheckpoint(Checkpoint);
	if (const ACompanionSwitchPlayerController* PlayerController = Cast<ACompanionSwitchPlayerController>(PlayerCharacter->GetController()))
	{
		if (ACompanionCharacterBase* Follower = Cast<ACompanionCharacterBase>(PlayerController->GetFollowerCompanion()))
		{
			Follower->SetRespawnCheckpoint(Checkpoint);
		}
	}
}
