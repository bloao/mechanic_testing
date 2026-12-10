#include "CompanionCharacterBase.h"

#include "CompanionCharacterMovementComponent.h"
#include "CompanionGameMode.h"
#include "CollisionQueryParams.h"
#include "Components/InputComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Controller.h"
#include "InputAction.h"
#include "SmashableInterface.h"
#include "TimerManager.h"

ACompanionCharacterBase::ACompanionCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UCompanionCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bCanDoubleJump = false;
	MaxJumpCount = 2;
	bCanSmash = false;
	SmashRange = 180.0f;
	SmashRadius = 90.0f;
	SmashCooldown = 0.4f;
	LastSmashTime = -DBL_MAX;

	ApplyJumpSettings();
}

void ACompanionCharacterBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyJumpSettings();
}

void ACompanionCharacterBase::BeginPlay()
{
	SpawnFeetLocation = GetActorLocation() - FVector::UpVector * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	SpawnRotation = GetActorRotation();
	Super::BeginPlay();
}

void ACompanionCharacterBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && GetCharacterMovement()->IsFalling())
	{
		const ACompanionGameMode* GameMode = GetWorld()->GetAuthGameMode<ACompanionGameMode>();
		if (GameMode && GameMode->IsBelowFallRespawnHeight(GetActorLocation().Z))
		{
			RespawnAfterFall();
		}
	}
}

void ACompanionCharacterBase::FellOutOfWorld(const UDamageType& DamageType)
{
	if (HasAuthority() && !RespawnAfterFall())
	{
		Super::FellOutOfWorld(DamageType);
	}
}

void ACompanionCharacterBase::SetRespawnCheckpoint(const FTransform& Checkpoint)
{
	RespawnCheckpoint = Checkpoint;
}

bool ACompanionCharacterBase::TryRespawnAt(const FVector& FeetLocation, const FRotator& Rotation)
{
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector SpawnLocation = FeetLocation + FVector::UpVector * HalfHeight;
	// If another pawn is occupying the point, try above it and let movement handle landing.
	return TeleportTo(SpawnLocation, Rotation)
		|| TeleportTo(SpawnLocation + FVector::UpVector * (2.0f * HalfHeight + 10.0f), Rotation);
}

bool ACompanionCharacterBase::RespawnAfterFall()
{
	if (!HasActorBegunPlay())
	{
		return false;
	}

	// Copy before teleporting, since the move can overlap another checkpoint.
	const TOptional<FTransform> Checkpoint = RespawnCheckpoint;
	const bool bReachedCheckpoint = Checkpoint.IsSet()
		&& TryRespawnAt(Checkpoint->GetLocation(), FRotator(0.0, Checkpoint->Rotator().Yaw, 0.0));
	if (!bReachedCheckpoint && !TryRespawnAt(SpawnFeetLocation, SpawnRotation))
	{
		return false;
	}

	if (AController* PawnController = GetController())
	{
		PawnController->StopMovement();
	}
	StopJumping();
	ConsumeMovementInputVector();
	UCompanionCharacterMovementComponent* Movement = CastChecked<UCompanionCharacterMovementComponent>(GetCharacterMovement());
	Movement->StopWallRun();
	Movement->StopMovementImmediately();
	Movement->ClearAccumulatedForces();
	Movement->SetDefaultMovementMode();
	ResetJumpState();
	return true;
}

void ACompanionCharacterBase::ApplyTemporarySize(float SizeMultiplier, float Duration)
{
	if (!GetWorld() || !FMath::IsFinite(SizeMultiplier) || SizeMultiplier <= 0.0f
		|| !FMath::IsFinite(Duration) || Duration <= 0.0f)
	{
		return;
	}
	if (!bHasTemporarySize)
	{
		OriginalActorScale = GetActorScale3D();
		bHasTemporarySize = true;
	}
	SetSizeKeepingFeetPosition(OriginalActorScale * SizeMultiplier);
	GetWorldTimerManager().SetTimer(SizeRestoreTimer, this,
		&ACompanionCharacterBase::RestoreOriginalSize, Duration, false);
}

void ACompanionCharacterBase::RestoreOriginalSize()
{
	if (GetWorld())
	{
		GetWorldTimerManager().ClearTimer(SizeRestoreTimer);
	}
	if (bHasTemporarySize)
	{
		SetSizeKeepingFeetPosition(OriginalActorScale);
		bHasTemporarySize = false;
	}
}

bool ACompanionCharacterBase::HasTemporaryGrowth() const
{
	return bHasTemporarySize && GetActorScale3D().GetAbsMax() > OriginalActorScale.GetAbsMax();
}

void ACompanionCharacterBase::SetSizeKeepingFeetPosition(const FVector& NewScale)
{
	const float PreviousHalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	SetActorScale3D(NewScale);
	// Scale the capsule and mesh together, keeping the feet at their current height.
	const float HeightChange = GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - PreviousHalfHeight;
	AddActorWorldOffset(FVector(0.0, 0.0, HeightChange));
}

void ACompanionCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(SizeRestoreTimer);
	Super::EndPlay(EndPlayReason);
}

void ACompanionCharacterBase::ConfigureAgileAbilities(bool bIsAgile, int32 AgileJumpCount)
{
	bCanDoubleJump = bIsAgile;
	bCanSmash = !bIsAgile;
	MaxJumpCount = FMath::Max(AgileJumpCount, 2);
	ApplyJumpSettings();
	if (UCompanionCharacterMovementComponent* Movement = Cast<UCompanionCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->SetWallRunEnabled(bIsAgile);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("WallRun [%s]: movement component is %s, not CompanionCharacterMovementComponent. Recompile the character Blueprint after restarting the editor."),
			*GetName(), *GetNameSafe(GetCharacterMovement()->GetClass()));
	}
}

void ACompanionCharacterBase::Jump()
{
	if (bJumpInputHeld)
	{
		return;
	}
	bJumpInputHeld = true;
	if (UCompanionCharacterMovementComponent* Movement = Cast<UCompanionCharacterMovementComponent>(GetCharacterMovement()))
	{
		// Unreal clears bPressedJump itself; track the physical press until StopJumping.
		if (Movement->JumpOffWall())
		{
			Super::StopJumping();
			return;
		}
	}
	Super::Jump();
}

void ACompanionCharacterBase::StopJumping()
{
	bJumpInputHeld = false;
	Super::StopJumping();
}

void ACompanionCharacterBase::UnPossessed()
{
	StopJumping();
	if (UCompanionCharacterMovementComponent* Movement = Cast<UCompanionCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->StopWallRun();
	}
	Super::UnPossessed();
}

void ACompanionCharacterBase::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (SmashInputAction)
	{
		if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent))
		{
			EnhancedInput->BindAction(SmashInputAction, ETriggerEvent::Started, this, &ACompanionCharacterBase::HandleSmashInput);
		}
	}
}

bool ACompanionCharacterBase::PerformSmash()
{
	if (!CanPerformSmash())
	{
		return false;
	}

	LastSmashTime = GetWorld()->GetTimeSeconds();

	const FVector Start = GetActorLocation();
	const FVector End = Start + GetActorForwardVector() * SmashRange;
	FCollisionObjectQueryParams ObjectQuery;
	ObjectQuery.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectQuery.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectQuery.AddObjectTypesToQuery(ECC_PhysicsBody);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CompanionSmash), false, this);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(
		Hits,
		Start,
		End,
		FQuat::Identity,
		ObjectQuery,
		FCollisionShape::MakeSphere(SmashRadius),
		QueryParams);

	bool bHitBreakable = false;
	TSet<AActor*> ProcessedActors;
	for (const FHitResult& Hit : Hits)
	{
		AActor* Target = Hit.GetActor();
		if (!IsValid(Target)
			|| ProcessedActors.Contains(Target)
			|| !Target->GetClass()->ImplementsInterface(USmashableInterface::StaticClass()))
		{
			continue;
		}
		ProcessedActors.Add(Target);

		if (ISmashableInterface::Execute_CanBeSmashedBy(Target, this))
		{
			ISmashableInterface::Execute_ReceiveSmash(Target, this);
			bHitBreakable = true;
		}
	}

	BP_OnSmashPerformed(bHitBreakable);
	return bHitBreakable;
}

bool ACompanionCharacterBase::CanPerformSmash() const
{
	return bCanSmash
		&& GetWorld()
		&& GetWorld()->GetTimeSeconds() - LastSmashTime >= SmashCooldown;
}

void ACompanionCharacterBase::ApplyJumpSettings()
{
	JumpMaxCount = bCanDoubleJump ? FMath::Max(MaxJumpCount, 2) : 1;
}

void ACompanionCharacterBase::HandleSmashInput()
{
	PerformSmash();
}
