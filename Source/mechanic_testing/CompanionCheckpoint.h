#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CompanionCheckpoint.generated.h"

class UArrowComponent;
class UBoxComponent;

UCLASS()
class MECHANIC_TESTING_API ACompanionCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	ACompanionCheckpoint();
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Checkpoint")
	TObjectPtr<UBoxComponent> Trigger;

	// Place the base of the arrow at floor height. Its direction is the spawn facing.
	UPROPERTY(VisibleAnywhere, Category = "Checkpoint")
	TObjectPtr<UArrowComponent> RespawnPoint;
};
