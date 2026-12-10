#if WITH_DEV_AUTOMATION_TESTS

#include "mechanic_testing/CompanionCharacterBase.h"
#include "mechanic_testing/CompanionCheckpoint.h"
#include "mechanic_testing/CompanionCharacterMovementComponent.h"
#include "mechanic_testing/CompanionGameMode.h"
#include "mechanic_testing/CompanionGameInstance.h"
#include "mechanic_testing/CompanionPlayableCharacter.h"
#include "mechanic_testing/CompanionJumpNavLink.h"
#include "mechanic_testing/CompanionSwitchPlayerController.h"
#include "mechanic_testing/BreakableActor.h"
#include "AIController.h"
#include "AI/NavigationSystemConfig.h"
#include "CollisionQueryParams.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/EngineVersionComparison.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavLinkCustomComponent.h"
#include "TimerManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace CompanionWallRunTests
{
	struct FTestWorld
	{
		UWorld* World;
		APlayerController* Player;
		ACompanionCharacterBase* Character;
		UCompanionCharacterMovementComponent* Movement;
		bool bFirstStep = true;

		explicit FTestWorld(float WallSide = 1.0f)
		{
			const UWorld::InitializationValues Values = UWorld::InitializationValues()
				.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			AddBox(FVector(0.0, 0.0, -50.0), FVector(5000.0, 5000.0, 50.0));
			if (WallSide != 0.0f)
			{
				AddBox(FVector(0.0, WallSide * 75.0, 1000.0), FVector(5000.0, 10.0, 1000.0));
			}
			Character = World->SpawnActor<ACompanionCharacterBase>(FVector(0.0, 0.0, 500.0), FRotator::ZeroRotator);
			Player = World->SpawnActor<APlayerController>();
			Player->Possess(Character);
			Movement = CastChecked<UCompanionCharacterMovementComponent>(Character->GetCharacterMovement());
			Character->ConfigureAgileAbilities(true);
			Movement->SetMovementMode(MOVE_Falling);
			Movement->Velocity = FVector(600.0, 0.0, 0.0);
		}

		~FTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		UBoxComponent* AddBox(const FVector& Location, const FVector& Extent, AActor* ExistingActor = nullptr, ECollisionChannel ObjectType = ECC_WorldStatic)
		{
			AActor* Actor = ExistingActor ? ExistingActor : World->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
			if (Actor->GetRootComponent()) Box->SetupAttachment(Actor->GetRootComponent());
			else Actor->SetRootComponent(Box);
			Box->InitBoxExtent(Extent);
			Box->SetWorldLocation(Location);
			Box->SetMobility(ObjectType == ECC_WorldStatic ? EComponentMobility::Static : EComponentMobility::Movable);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionObjectType(ObjectType);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Box->RegisterComponent();
			return Box;
		}

		void Step(bool bMove = true, float DeltaTime = 1.0f / 60.0f)
		{
			if (bMove)
			{
				Character->AddMovementInput(FVector::ForwardVector, 1.0f);
			}
			const FVector Input = Character->GetPendingMovementInputVector();
			// Advance movement directly; repeated world ticks in one engine frame are deduplicated.
			Movement->TickComponent(DeltaTime, LEVELTICK_All, &Movement->PrimaryComponentTick);
			if (bFirstStep && bMove && Movement->bCanWallRun && !Movement->IsWallRunning() && Cast<APlayerController>(Character->GetController()))
			{
				FHitResult RightHit;
				FHitResult LeftHit;
				const FVector Start = Character->GetActorLocation();
				const float Reach = Character->GetCapsuleComponent()->GetScaledCapsuleRadius() + Movement->WallDetectionDistance;
				const FCollisionQueryParams Query(SCENE_QUERY_STAT(WallRunTest), false, Character);
				const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
				const bool bRight = World->LineTraceSingleByObjectType(RightHit, Start, Start + FVector::RightVector * Reach, Objects, Query);
				const bool bLeft = World->LineTraceSingleByObjectType(LeftHit, Start, Start - FVector::RightVector * Reach, Objects, Query);
				UE_LOG(LogTemp, Display, TEXT("WallRun fixture: local=%d mode=%d input=%s accel=%s velocity=%s position=%s right=%d left=%d"),
					Character->IsLocallyControlled(), static_cast<int32>(Movement->MovementMode), *Input.ToString(),
					*Movement->GetCurrentAcceleration().ToString(), *Movement->Velocity.ToString(), *Start.ToString(), bRight, bLeft);
			}
			bFirstStep = false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunEligibilityTest,
	"MechanicTesting.WallRun.Eligibility", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunEligibilityTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	{
		FTestWorld TestWorld;
		const float NearGroundHeight = TestWorld.Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 10.0f;
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, NearGroundHeight));
		TestWorld.Step();
		TestTrue(TEXT("Wall run can start only ten centimeters above the floor"), TestWorld.Movement->IsWallRunning());
	}
	{
		FTestWorld TestWorld;
		UBoxComponent* Trigger = TestWorld.AddBox(FVector(0.0, 35.0, 1000.0), FVector(5000.0, 5.0, 1000.0), nullptr, ECC_WorldDynamic);
		Trigger->SetCollisionResponseToAllChannels(ECR_Overlap);
		TestWorld.Step();
		TestTrue(TEXT("An overlap trigger between the player and wall does not hide the wall"), TestWorld.Movement->IsWallRunning());
		TestTrue(TEXT("Wall detection preserves the trigger's overlap response"), Trigger->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Overlap);
	}
	for (float Side : {1.0f, -1.0f})
	{
		FTestWorld TestWorld(Side);
		TestWorld.Step();
		TestTrue(TEXT("Agile character can run on either side wall"), TestWorld.Movement->IsWallRunning());
		TestEqual(TEXT("Agile keeps two jumps"), TestWorld.Character->JumpMaxCount, 2);
		TestEqual(TEXT("Gravity setting is restored after wall-run simulation"), TestWorld.Movement->GravityScale, 1.0f);
		TestWorld.Step(false);
		TestFalse(TEXT("Releasing movement ends the wall run"), TestWorld.Movement->IsWallRunning());
		TestWorld.Step();
		TestFalse(TEXT("Cannot restart in the same airborne period"), TestWorld.Movement->IsWallRunning());
	}
	{
		FTestWorld TestWorld;
		TestWorld.Character->ConfigureAgileAbilities(false);
		TestWorld.Step();
		TestFalse(TEXT("Strong character cannot wall run"), TestWorld.Movement->IsWallRunning());
		TestEqual(TEXT("Strong character keeps a normal jump"), TestWorld.Character->JumpMaxCount, 1);
	}
	{
		FTestWorld TestWorld;
		TestWorld.World->SpawnActor<AAIController>()->Possess(TestWorld.Character);
		TestWorld.Character->AddMovementInput(FVector::ForwardVector, 1.0f, true);
		TestWorld.Step();
		TestFalse(TEXT("AI companion cannot start wall running"), TestWorld.Movement->IsWallRunning());
	}
	{
		FTestWorld TestWorld(0.0f);
		TestWorld.Step();
		TestFalse(TEXT("No wall means no wall run"), TestWorld.Movement->IsWallRunning());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunAnimationStateTest,
	"MechanicTesting.WallRun.AnimationState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunAnimationStateTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (float Side : {1.0f, -1.0f})
	{
		for (float Travel : {1.0f, -1.0f})
		{
			FTestWorld TestWorld(Side);
			TestFalse(TEXT("Idle movement does not expose a stale wall side"), TestWorld.Movement->IsWallOnRight());
			// Camera/actor facing must not reverse the animation's travel-relative side.
			TestWorld.Character->SetActorRotation(FRotator(0.0, 90.0, 0.0));
			TestWorld.Movement->Velocity = FVector::ForwardVector * (600.0f * Travel);
			TestWorld.Character->AddMovementInput(FVector::ForwardVector, Travel);
			TestWorld.Step(false);
			TestTrue(TEXT("Animation state reports an active wall run"), TestWorld.Movement->IsWallRunning());
			TestEqual(TEXT("Animation side follows the wall and direction of travel"), TestWorld.Movement->IsWallOnRight(), Side * Travel > 0.0f);
			TestWorld.Movement->SetWallRunEnabled(false);
			TestFalse(TEXT("Disabling the ability clears the animation state"), TestWorld.Movement->IsWallRunning());
			TestFalse(TEXT("Disabling the ability clears the animation side"), TestWorld.Movement->IsWallOnRight());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunExitTest,
	"MechanicTesting.WallRun.JumpAndPossession", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunExitTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	{
		FTestWorld TestWorld;
		TestWorld.Character->Jump();
		TestWorld.Step();
		TestTrue(TEXT("Entered wall run before jump-off"), TestWorld.Movement->IsWallRunning());
		TestWorld.Character->Jump();
		TestTrue(TEXT("Holding the initial jump does not immediately jump off"), TestWorld.Movement->IsWallRunning());
		TestWorld.Character->StopJumping();
		TestWorld.Character->Jump();
		TestFalse(TEXT("Jump exits wall running"), TestWorld.Movement->IsWallRunning());
		TestTrue(TEXT("Jump pushes away from right-hand wall"), TestWorld.Movement->Velocity.Y < 0.0);
		TestTrue(TEXT("Jump has upward velocity"), TestWorld.Movement->Velocity.Z > 0.0);
		const FVector JumpVelocity = TestWorld.Movement->Velocity;
		TestWorld.Character->Jump();
		TestTrue(TEXT("Held jump does not retrigger"), TestWorld.Movement->Velocity.Equals(JumpVelocity));
	}
	{
		FTestWorld TestWorld;
		TestWorld.Step();
		TestTrue(TEXT("Entered wall run before possession change"), TestWorld.Movement->IsWallRunning());
		TestWorld.Player->UnPossess();
		TestFalse(TEXT("Switching away immediately ends wall run"), TestWorld.Movement->IsWallRunning());
		TestEqual(TEXT("Switching retains normal gravity"), TestWorld.Movement->GravityScale, 1.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunChainTest,
	"MechanicTesting.WallRun.OpposingWallChain", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunChainTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (ECollisionChannel WallType : {ECC_WorldStatic, ECC_WorldDynamic})
	{
		for (float InitialSide : {1.0f, -1.0f})
		{
			FTestWorld TestWorld(0.0f);
			// Also cover a diagonal launch too steep for velocity-relative side traces.
			if (InitialSide < 0.0f) TestWorld.Movement->WallJumpAwaySpeed = 1000.0f;
			// Both corridor faces belong to one actor: actor-based exclusion would fail.
			UBoxComponent* FirstWall = TestWorld.AddBox(FVector(0.0, InitialSide * 75.0, 5000.0), FVector(30000.0, 10.0, 5000.0), nullptr, WallType);
			TestWorld.AddBox(FVector(0.0, -InitialSide * 275.0, 5000.0), FVector(30000.0, 10.0, 5000.0), FirstWall->GetOwner(), WallType);
			TestWorld.Step();
			if (!TestTrue(TEXT("Initial wall run starts"), TestWorld.Movement->IsWallRunning())) return false;
			for (int32 Transfer = 0; Transfer < 12; ++Transfer)
			{
				const bool bPreviousRight = TestWorld.Movement->IsWallOnRight();
				// Spend most of the run allowance before each jump to exercise its refresh.
				for (int32 Frame = 0; Frame < 60; ++Frame) TestWorld.Step();
				if (!TestTrue(TEXT("Each catch grants a fresh run duration"), TestWorld.Movement->IsWallRunning())) return false;
				const double BeforeX = TestWorld.Character->GetActorLocation().X;
				TestWorld.Character->StopJumping();
				TestWorld.Character->Jump();
				TestFalse(TEXT("Jump leaves the current wall"), TestWorld.Movement->IsWallRunning());
				TestTrue(TEXT("Vertical boost is set, not accumulated"), FMath::IsNearlyEqual(TestWorld.Movement->Velocity.Z, static_cast<double>(TestWorld.Movement->WallJumpUpSpeed)));
				TestWorld.Step();
				TestFalse(TEXT("Cannot immediately reattach to the departure wall"), TestWorld.Movement->IsWallRunning());
				TestTrue(TEXT("Forward launch momentum survives falling physics"), TestWorld.Movement->Velocity.X >= TestWorld.Movement->WallRunSpeed - 1.0f);
				TestTrue(TEXT("Sideways launch momentum survives falling physics"), FMath::Abs(TestWorld.Movement->Velocity.Y) >= TestWorld.Movement->WallJumpAwaySpeed - 1.0f);
				for (int32 Frame = 0; Frame < 75 && !TestWorld.Movement->IsWallRunning(); ++Frame) TestWorld.Step();
				if (!TestTrue(TEXT("Opposite wall is caught without landing"), TestWorld.Movement->IsWallRunning())) return false;
				TestTrue(TEXT("The wall side alternates on every catch"), TestWorld.Movement->IsWallOnRight() != bPreviousRight);
				TestTrue(TEXT("Transfer continues forward down the corridor"), TestWorld.Character->GetActorLocation().X > BeforeX);
				TestTrue(TEXT("Chain stays airborne"), TestWorld.Movement->IsFalling());
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunTransferExitTest,
	"MechanicTesting.WallRun.TransferExits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunTransferExitTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (int32 Exit = 0; Exit < 5; ++Exit)
	{
		FTestWorld TestWorld;
		TestWorld.Step();
		TestTrue(TEXT("Jump begins a transfer"), TestWorld.Movement->JumpOffWall());
		if (Exit == 0)
		{
			// Stay within reach of the departure wall beyond the transfer window.
			TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 1500.0));
			TestWorld.Movement->Velocity = FVector(650.0, 0.0, 0.0);
			for (int32 Frame = 0; Frame < 80; ++Frame) TestWorld.Step();
			TestFalse(TEXT("A missing opposite wall does not refresh the old wall"), TestWorld.Movement->IsWallRunning());
		}
		else if (Exit == 1) TestWorld.Step(false);
		else if (Exit == 2)
		{
			TestWorld.Movement->SetWallRunEnabled(false);
			TestWorld.Movement->SetWallRunEnabled(true);
		}
		else if (Exit == 3)
		{
			TestWorld.Player->UnPossess();
		}
		else TestWorld.Movement->StopWallRun();
		// Put an opposing face within reach without landing. A cancelled/expired
		// transfer must not leave a latent permission to restart wall running.
		TestWorld.AddBox(FVector(0.0, -75.0, 1000.0), FVector(5000.0, 10.0, 1000.0));
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 500.0));
		TestWorld.Movement->Velocity = FVector(650.0, 0.0, 0.0);
		TestWorld.Step();
		TestFalse(FString::Printf(TEXT("Expired or cancelled transfer cannot catch another wall (exit %d)"), Exit), TestWorld.Movement->IsWallRunning());
		// Possess restarts ACharacter and restores its default movement mode. Do
		// that only for the landing reset, after checking the unpossessed transfer.
		if (Exit == 3) TestWorld.Player->Possess(TestWorld.Character);
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->SetMovementMode(MOVE_Falling);
		TestWorld.Movement->Velocity = FVector(650.0, 0.0, 0.0);
		TestWorld.Step();
		TestTrue(FString::Printf(TEXT("Landing resets eligibility after a cancelled transfer (exit %d)"), Exit), TestWorld.Movement->IsWallRunning());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunDurationTest,
	"MechanicTesting.WallRun.DurationAndLanding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunDurationTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld;
	TestWorld.Movement->MaxWallRunDuration = 0.1f;
	TestWorld.Step();
	TestTrue(TEXT("Entered limited wall run"), TestWorld.Movement->IsWallRunning());
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		TestWorld.Step();
	}
	TestFalse(TEXT("Wall run expires while still alongside the wall"), TestWorld.Movement->IsWallRunning());
	TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 150.0));
	TestWorld.Movement->Velocity = FVector(0.0, 0.0, -200.0);
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		TestWorld.Step(false);
	}
	TestTrue(TEXT("Native falling physics lands normally"), TestWorld.Movement->IsMovingOnGround());
	TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 500.0));
	TestWorld.Movement->SetMovementMode(MOVE_Falling);
	TestWorld.Movement->Velocity = FVector(600.0, 0.0, 0.0);
	TestWorld.Step();
	TestTrue(TEXT("Landing allows a new wall run"), TestWorld.Movement->IsWallRunning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionPairSetupTest,
	"MechanicTesting.Companions.PairAndSwitching", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionPairSetupTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
	TestWorld.Player->UnPossess();
	AddExpectedMessage(TEXT("Companion setup needs two characters."), ELogVerbosity::Warning);
	ACompanionSwitchPlayerController* CompanionController = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	CompanionController->Possess(TestWorld.Character);
	CompanionController->InitializeCompanions();
	ACompanionGameMode* Mode = TestWorld.World->SpawnActor<ACompanionGameMode>();
	// Test spawning/roles without requiring the mannequin or animation assets.
	Mode->StrongCompanionClass = ACompanionCharacterBase::StaticClass();
	if (!TestTrue(TEXT("GameMode creates the missing companion"), Mode->SetupCompanionPair(CompanionController))) return false;
	ACompanionCharacterBase* StrongPawn = Mode->StrongCompanion;
	TestEqual(TEXT("Agile starts controlled"), CompanionController->GetControlledCompanion(), static_cast<ACharacter*>(TestWorld.Character));
	TestEqual(TEXT("Agile has two jumps"), TestWorld.Character->JumpMaxCount, 2);
	TestEqual(TEXT("Strong has one jump"), StrongPawn->JumpMaxCount, 1);
	TestTrue(TEXT("Only strong can smash"), StrongPawn->CanPerformSmash());
	TestFalse(TEXT("Agile cannot smash"), TestWorld.Character->CanPerformSmash());
	TestTrue(TEXT("Agile wall running enabled"), TestWorld.Movement->bCanWallRun);
	TestFalse(TEXT("Strong wall running disabled"), CastChecked<UCompanionCharacterMovementComponent>(StrongPawn->GetCharacterMovement())->bCanWallRun);
	for (int32 SwitchIndex = 0; SwitchIndex < 20; ++SwitchIndex)
	{
		CompanionController->SwitchControlledCharacter();
		TestEqual(TEXT("Repeated switching selects the other pawn"), CompanionController->GetControlledCompanion(),
			static_cast<ACharacter*>(SwitchIndex % 2 == 0 ? StrongPawn : TestWorld.Character));
		TestNotNull(TEXT("Inactive companion has AI"), Cast<AAIController>(CompanionController->GetFollowerCompanion()->GetController()));
		int32 AIControllerCount = 0;
		for (TActorIterator<AAIController> It(TestWorld.World); It; ++It) ++AIControllerCount;
		TestEqual(TEXT("Switching does not accumulate unused AI controllers"), AIControllerCount, 1);
	}
	TestTrue(TEXT("Setup can run repeatedly"), Mode->SetupCompanionPair(CompanionController));
	TestEqual(TEXT("Existing strong companion is reused"), Mode->StrongCompanion.Get(), StrongPawn);
	int32 CharacterCount = 0;
	for (TActorIterator<ACharacter> It(TestWorld.World); It; ++It) ++CharacterCount;
	TestEqual(TEXT("Exactly two characters, no duplicate spawns"), CharacterCount, 2);
	AddExpectedMessage(TEXT("Companion setup requires two different valid characters."), ELogVerbosity::Warning);
	CompanionController->SetCompanionPair(TestWorld.Character, TestWorld.Character);
	TestEqual(TEXT("Invalid pair does not replace the working pair"), CompanionController->GetFollowerCompanion(), static_cast<ACharacter*>(StrongPawn));

	// Keep the smash sweep clear of the floor in this smaller base-character fixture.
	StrongPawn->SetActorLocation(StrongPawn->GetActorLocation() + FVector::UpVector * 20.0);
	ABreakableActor* Breakable = TestWorld.World->SpawnActor<ABreakableActor>(StrongPawn->GetActorLocation() + FVector(100.0, 0.0, 0.0), FRotator::ZeroRotator);
	UStaticMeshComponent* BreakableMesh = Breakable->FindComponentByClass<UStaticMeshComponent>();
	// A primitive collider avoids waiting for asynchronous static-mesh compilation.
	UBoxComponent* HitBox = NewObject<UBoxComponent>(Breakable);
	HitBox->SetupAttachment(Breakable->GetRootComponent());
	HitBox->InitBoxExtent(FVector(50.0));
	HitBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	HitBox->SetCollisionObjectType(ECC_WorldDynamic);
	HitBox->SetCollisionResponseToAllChannels(ECR_Block);
	HitBox->RegisterComponent();
	TestTrue(TEXT("Test breakable has physics collision"), HitBox->IsPhysicsStateCreated());
	TestFalse(TEXT("Agile cannot trigger a smash"), TestWorld.Character->PerformSmash());
	TestFalse(TEXT("Agile leaves the breakable intact"), Breakable->IsBroken());
	TestTrue(TEXT("Strong smashes a nearby breakable"), StrongPawn->PerformSmash());
	TestTrue(TEXT("Breakable applies its broken state"), Breakable->IsBroken());
	TestFalse(TEXT("Broken mesh is hidden"), BreakableMesh->IsVisible());
	TestEqual(TEXT("Broken mesh collision is disabled"), BreakableMesh->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionFallRespawnTest,
	"MechanicTesting.Companions.FallRespawn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionFallRespawnTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.World->GetWorldSettings()->NotifyBeginPlay();
	TestWorld.Player->UnPossess();
	AddExpectedMessage(TEXT("Companion setup needs two characters."), ELogVerbosity::Warning);
	ACompanionSwitchPlayerController* Controller = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	Controller->Possess(TestWorld.Character);
	ACompanionGameMode* Mode = TestWorld.World->SpawnActor<ACompanionGameMode>();
	Mode->StrongCompanionClass = ACompanionCharacterBase::StaticClass();
	if (!TestTrue(TEXT("Companion pair is ready"), Mode->SetupCompanionPair(Controller))) return false;

	for (ACompanionCharacterBase* Character : {TestWorld.Character, Mode->StrongCompanion.Get()})
	{
		const FVector SpawnLocation = Character->GetActorLocation();
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		Character->SetActorLocation(SpawnLocation - FVector::UpVector * 3000.0);
		Movement->SetMovementMode(MOVE_Falling);
		Movement->Velocity = FVector(100.0, 0.0, -1000.0);
		Character->FellOutOfWorld(*GetDefault<UDamageType>());
		APawn* PossessedPawn = Controller->GetPawn();
		TestEqual(TEXT("Player still possesses the character that fell"), PossessedPawn, static_cast<APawn*>(Character));
		TestTrue(TEXT("Character returns to its own spawn"), Character->GetActorLocation().Equals(SpawnLocation, 5.0));
		TestTrue(TEXT("Fall velocity is cleared"), Movement->Velocity.IsNearlyZero());
		Controller->SwitchControlledCharacter();
	}

	const FVector TriggerLocation(1000.0, 0.0, 120.0);
	ACompanionCheckpoint* Checkpoint = TestWorld.World->SpawnActor<ACompanionCheckpoint>(TriggerLocation, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The checkpoint can be placed"), Checkpoint)) return false;
	ACompanionCharacterBase* StrongPawn = Mode->StrongCompanion;
	const FVector StrongStart = StrongPawn->GetActorLocation();
	StrongPawn->SetActorLocation(TriggerLocation);
	StrongPawn->FellOutOfWorld(*GetDefault<UDamageType>());
	TestTrue(TEXT("The AI follower cannot activate a checkpoint"), StrongPawn->GetActorLocation().Equals(StrongStart, 5.0));

	TestWorld.Character->SetActorLocation(TriggerLocation);
	const FVector MarkerLocation = Checkpoint->FindComponentByClass<UArrowComponent>()->GetComponentLocation();
	for (ACompanionCharacterBase* Character : {TestWorld.Character, StrongPawn})
	{
		const FVector Expected = MarkerLocation + FVector::UpVector * Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Character->SetActorLocation(FVector(0.0, 0.0, -3000.0));
		Character->FellOutOfWorld(*GetDefault<UDamageType>());
		TestTrue(TEXT("Either companion respawns at the activated checkpoint"), Character->GetActorLocation().Equals(Expected, 5.0));
		Character->SetActorLocation(FVector(-1000.0, 0.0, 500.0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionPairNoFloorTest,
	"MechanicTesting.Companions.NoFloor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionPairNoFloorTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.Character->SetActorLocation(FVector(10000.0, 0.0, 90.0));
	TestWorld.Player->UnPossess();
	AddExpectedMessage(TEXT("Companion setup needs two characters."), ELogVerbosity::Warning);
	ACompanionSwitchPlayerController* CompanionController = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	CompanionController->Possess(TestWorld.Character);
	CompanionController->InitializeCompanions();
	ACompanionGameMode* Mode = TestWorld.World->SpawnActor<ACompanionGameMode>();
	Mode->StrongCompanionClass = ACompanionCharacterBase::StaticClass();
	AddExpectedMessage(TEXT("Could not spawn Strong:"), ELogVerbosity::Warning);
	TestWorld.Movement->SetWallRunEnabled(false);
	TestFalse(TEXT("No floor causes a safe spawn failure"), Mode->SetupCompanionPair(CompanionController));
	TestNull(TEXT("No companion spawned over empty space"), Mode->StrongCompanion.Get());
	TestTrue(TEXT("A failed companion spawn does not disable Agile's wall running"), TestWorld.Movement->bCanWallRun);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionFollowerMovementTest,
	"MechanicTesting.Companions.FollowerMovement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionFollowerMovementTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (bool bAgile : {true, false})
	{
		FTestWorld TestWorld(0.0f);
		TestWorld.Character->ConfigureAgileAbilities(bAgile);
		TestWorld.World->SpawnActor<AAIController>()->Possess(TestWorld.Character);
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->Velocity = FVector::ZeroVector;
#if UE_VERSION_OLDER_THAN(5, 5, 0)
		TestTrue(TEXT("AI path following uses acceleration"), TestWorld.Movement->UseAccelerationForPathFollowing());
#else
		TestTrue(TEXT("AI path following uses acceleration"), TestWorld.Movement->GetNavMovementProperties()->bUseAccelerationForPaths);
#endif
		TestWorld.Movement->RequestPathMove(FVector::ForwardVector);
		TestWorld.Step(false);
		TestFalse(TEXT("AI movement supplies acceleration for the animation"), TestWorld.Movement->GetCurrentAcceleration().IsNearlyZero());
		TestTrue(TEXT("AI movement produces forward velocity"), TestWorld.Movement->Velocity.X > 0.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionAirborneFollowTest,
	"MechanicTesting.Companions.AirborneFollowing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionAirborneFollowTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.Player->UnPossess();
	ACompanionSwitchPlayerController* CompanionController = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	CompanionController->Possess(TestWorld.Character);
	ACompanionCharacterBase* Follower = TestWorld.World->SpawnActor<ACompanionCharacterBase>(
		FVector(-1000.0, 0.0, 90.0), FRotator::ZeroRotator);
	CompanionController->SetCompanionPair(TestWorld.Character, Follower);
	FVector Ground;
	TestTrue(TEXT("Ground is found while leader is airborne"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));
	TestTrue(TEXT("Follow location is the floor, not the airborne capsule"), FMath::IsNearlyZero(Ground.Z));
	UBoxComponent* Trigger = TestWorld.AddBox(FVector(0.0, 0.0, 200.0), FVector(500.0, 500.0, 20.0), nullptr, ECC_WorldDynamic);
	Trigger->SetCollisionResponseToAllChannels(ECR_Overlap);
	TestTrue(TEXT("A trigger above the ground does not hide the follower's floor target"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));
	TestTrue(TEXT("Trigger detection still finds the real floor"), FMath::IsNearlyZero(Ground.Z));
	Trigger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TestWorld.Character->SetActorLocation(FVector(400.0, 0.0, 900.0));
	TestTrue(TEXT("Ground tracking continues as the airborne leader moves"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));
	TestTrue(TEXT("Ground target follows horizontal position"), FMath::IsNearlyEqual(Ground.X, 400.0));
	TestWorld.AddBox(FVector(400.0, 0.0, 250.0), FVector(100.0, 100.0, 50.0));
	TestTrue(TEXT("Nearest platform beneath the leader is found"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));
	TestTrue(TEXT("Platform top is used rather than the floor below it"), FMath::IsNearlyEqual(Ground.Z, 300.0));
	TestWorld.Character->SetActorLocation(FVector(400.0, 0.0, 3000.0));
	TestFalse(TEXT("Ground search is bounded"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));

	// Seed a previously validated target: this fixture deliberately has no baked NavMesh.
	ATargetPoint* Target = TestWorld.World->SpawnActor<ATargetPoint>(FVector(400.0, 0.0, 300.0), FRotator::ZeroRotator);
	CompanionController->GroundFollowTarget = Target;
	CompanionController->GroundTargetLeader = TestWorld.Character;
	CompanionController->bHasGroundFollowTarget = true;
	AAIController* FollowerAI = CastChecked<AAIController>(Follower->GetController());
	Follower->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UPathFollowingComponent* PathFollowing = FollowerAI->GetPathFollowingComponent();
	const FNavPathSharedPtr Path = MakeShared<FNavigationPath, ESPMode::ThreadSafe>(
		TArray<FVector>{Follower->GetActorLocation(), Target->GetActorLocation()});
	FAIMoveRequest Request(Target);
	Request.SetAcceptanceRadius(250.0f);
	const FAIRequestID MoveId = FollowerAI->RequestMove(Request, Path);
	TestWorld.Character->SetActorLocation(FVector(400.0, 0.0, 900.0));
	for (int32 Refresh = 0; Refresh < 4; ++Refresh) CompanionController->Tick(0.3f);
	TestTrue(TEXT("No navigation projection retains the last valid target"), Target->GetActorLocation().Equals(FVector(400.0, 0.0, 300.0)));
	TestTrue(TEXT("Follow refresh preserves the active request"), PathFollowing->GetCurrentRequestId() == MoveId);
	TestTrue(TEXT("Follower remains moving while leader is airborne"), FollowerAI->GetMoveStatus() == EPathFollowingStatus::Moving);

	TestWorld.Character->SetActorLocation(FVector(10000.0, 0.0, 900.0));
	TestFalse(TEXT("A jump over empty space has no ground hit"), CompanionController->FindGroundBelowLeader(TestWorld.Character, Follower, Ground));
	CompanionController->Tick(0.3f);
	TestTrue(TEXT("No ground hit retains the last valid target"), Target->GetActorLocation().Equals(FVector(400.0, 0.0, 300.0)));
	Follower->SetActorLocation(Target->GetActorLocation() + FVector(0.0, 100.0,
		Follower->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 100.0));
	CompanionController->Tick(0.3f);
	TestTrue(TEXT("Being close on a lower platform does not stop the follow request"), FollowerAI->GetMoveStatus() == EPathFollowingStatus::Moving);
	TestFalse(TEXT("Native path reach checks also reject a different-height platform"), PathFollowing->HasReached(Request));
	PathFollowing->PauseMove(MoveId);
	Follower->SetActorLocation(Target->GetActorLocation() + FVector(0.0, 100.0, Follower->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
	CompanionController->Tick(0.3f);
	TestTrue(TEXT("Follow refresh preserves paused traversal even near the target"), FollowerAI->GetMoveStatus() == EPathFollowingStatus::Paused);
	PathFollowing->ResumeMove(MoveId);
	CompanionController->Tick(0.3f);
	TestTrue(TEXT("Stopping distance uses the ground target, not the airborne leader"), FollowerAI->GetMoveStatus() == EPathFollowingStatus::Idle);
	CompanionController->SwitchControlledCharacter();
	TestFalse(TEXT("Switching clears the previous leader's cached target"), CompanionController->bHasGroundFollowTarget);
	TestTrue(TEXT("Ground tracking now belongs to the newly controlled character"), CompanionController->GroundTargetLeader.Get() == Follower);
	CompanionController->EndPlay(EEndPlayReason::Destroyed);
	CompanionController->Destroy();
	TestTrue(TEXT("The transient follow target is cleaned up with the controller"), Target->IsActorBeingDestroyed());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionJumpPlanTest,
	"MechanicTesting.Companions.JumpLinkPlanning", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionJumpPlanTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.Movement->SetMovementMode(MOVE_Walking);
	TestWorld.Movement->JumpZVelocity = 700.0f;
	TestWorld.Movement->MaxWalkSpeed = 500.0f;
	TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
	TestWorld.AddBox(FVector(500.0, 0.0, 50.0), FVector(200.0, 300.0, 50.0));
	ACompanionJumpNavLink* Link = TestWorld.World->SpawnActor<ACompanionJumpNavLink>();
	TestTrue(TEXT("Native link is smart and relevant"), Link->bSmartLinkIsRelevant);
	TestEqual(TEXT("No simple link can bypass jump execution"), Link->PointLinks.Num(), 0);
	FVector Start;
	FVector End;
	ENavLinkDirection::Type Direction;
	Link->GetSmartLinkComp()->GetLinkData(Start, End, Direction);
	TestTrue(TEXT("Native start widget configures the smart link"), Start.Equals(Link->StartPoint));
	TestTrue(TEXT("Native end widget configures the smart link"), End.Equals(Link->EndPoint));
	TestTrue(TEXT("Both directions are enabled by default"), Direction == ENavLinkDirection::BothWays);
	FVector Velocity;
	FVector Landing;
	FString Reason;
	for (bool bAgile : {true, false})
	{
		TestWorld.Character->ConfigureAgileAbilities(bAgile);
		float SecondJumpTime = -1.0f;
		TestTrue(TEXT("A reachable upward jump is planned for either role"), Link->BuildJumpPlan(TestWorld.Character, FVector(500.0, 0.0, 100.0), Velocity, Landing, Reason, &SecondJumpTime));
		TestTrue(TEXT("A normal reachable jump does not spend a second jump"), SecondJumpTime < 0.0f);
		TestTrue(TEXT("The normal vertical jump speed is respected"), FMath::IsNearlyEqual(Velocity.Z, 700.0));
		TestTrue(TEXT("The normal horizontal speed limit is respected"), Velocity.Size2D() <= 500.0);
	}
	TestWorld.Character->SetActorLocation(FVector(500.0, 0.0, 190.0));
	TestTrue(TEXT("The same link can plan the return drop"), Link->BuildJumpPlan(TestWorld.Character, FVector::ZeroVector, Velocity, Landing, Reason));
	TestTrue(TEXT("A downward route has no launch impulse"), Velocity.IsNearlyZero());
	TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
	TestWorld.AddBox(FVector(1000.0, 0.0, 350.0), FVector(150.0, 300.0, 50.0));
	TestFalse(TEXT("An unreachable height is rejected"), Link->BuildJumpPlan(TestWorld.Character, FVector(1000.0, 0.0, 400.0), Velocity, Landing, Reason));
	TestFalse(TEXT("An unreachable horizontal distance is rejected"), Link->BuildJumpPlan(TestWorld.Character, FVector(4000.0, 0.0, 0.0), Velocity, Landing, Reason));
	TestFalse(TEXT("Missing landing ground is rejected"), Link->BuildJumpPlan(TestWorld.Character, FVector(10000.0, 0.0, 0.0), Velocity, Landing, Reason));
	TestWorld.AddBox(FVector(250.0, 0.0, 250.0), FVector(20.0, 300.0, 250.0));
	TestFalse(TEXT("A wall blocking the full capsule arc is rejected"), Link->BuildJumpPlan(TestWorld.Character, FVector(500.0, 0.0, 100.0), Velocity, Landing, Reason));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionJumpTraversalTest,
	"MechanicTesting.Companions.JumpLinkTraversal", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionJumpTraversalTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	TestWorld.AddBox(FVector(500.0, 0.0, 50.0), FVector(200.0, 300.0, 50.0));
	TestWorld.Player->UnPossess();
	AAIController* AI = TestWorld.World->SpawnActor<AAIController>();
	AI->Possess(TestWorld.Character);
	TestWorld.Movement->JumpZVelocity = 700.0f;
	TestWorld.Movement->MaxWalkSpeed = 500.0f;
	TestWorld.Movement->AirControl = 0.35f;
	TestWorld.Movement->bOrientRotationToMovement = true;
	TestWorld.Movement->bUseControllerDesiredRotation = true;
	TestWorld.Character->bUseControllerRotationYaw = true;
	ACompanionJumpNavLink* Link = TestWorld.World->SpawnActor<ACompanionJumpNavLink>();
	Link->DispatchBeginPlay();
	const auto StartJump = [&](bool bReturn = false)
	{
		const FVector Destination = bReturn ? FVector::ZeroVector : FVector(500.0, 0.0, 100.0);
		TestWorld.Character->SetActorLocation(bReturn ? FVector(500.0, 0.0, 190.0) : FVector(0.0, 0.0, 90.0));
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->Velocity = FVector::ZeroVector;
		if (AI->GetPawn() != TestWorld.Character) AI->Possess(TestWorld.Character);
		// Start facing away and give the controller a conflicting focus. The link
		// must own yaw during the traversal without permanently changing settings.
		TestWorld.Character->SetActorRotation(FRotator(0.0, bReturn ? 0.0 : 180.0, 0.0));
		AI->SetFocalPoint(bReturn ? FVector(2000.0, 0.0, 100.0) : FVector(-2000.0, 0.0, 0.0), EAIFocusPriority::Gameplay);
		FAIMoveRequest Request(Destination);
		Request.SetAcceptanceRadius(50.0f);
		AI->RequestMove(Request, MakeShared<FNavigationPath, ESPMode::ThreadSafe>(
			TArray<FVector>{TestWorld.Movement->GetActorFeetLocation(), Destination}));
		// Exercise the actual component-to-proxy callback without a baked NavMesh.
		Link->GetSmartLinkComp()->OnLinkMoveStarted(AI->GetPathFollowingComponent(), Destination);
	};
	StartJump();
	TestTrue(TEXT("Jump faces forward before takeoff even when initially facing away"), TestWorld.Character->GetActorForwardVector().X > 0.99);
	TestTrue(TEXT("Smart-link callback starts traversal"), Link->Traversals.Contains(TestWorld.Character));
	TestTrue(TEXT("Path following is paused during the jump"), AI->GetMoveStatus() == EPathFollowingStatus::Paused);
	for (int32 Step = 0; Step < 240 && !Link->Traversals.IsEmpty(); ++Step)
	{
		AI->UpdateControlRotation(1.0f / 60.0f, true);
		TestWorld.Step(false);
		Link->Tick(1.0f / 60.0f);
		TestTrue(TEXT("Jump stays aligned despite a conflicting AI focus"), TestWorld.Character->GetActorForwardVector().X > 0.99);
	}
	TestTrue(TEXT("Landing completes traversal"), Link->Traversals.IsEmpty());
	TestTrue(TEXT("Character reaches the upper landing"), FVector::Dist(TestWorld.Movement->GetActorFeetLocation(), FVector(500.0, 0.0, 100.0)) <= Link->LandingTolerance);
	TestTrue(TEXT("Normal air control is restored after landing"), FMath::IsNearlyEqual(TestWorld.Movement->AirControl, 0.35f));
	TestTrue(TEXT("Landing restores movement orientation"), TestWorld.Movement->bOrientRotationToMovement);
	TestTrue(TEXT("Landing restores controller desired rotation"), TestWorld.Movement->bUseControllerDesiredRotation);
	TestTrue(TEXT("Landing restores controller yaw"), TestWorld.Character->bUseControllerRotationYaw);
	TestTrue(TEXT("Path following is no longer paused"), AI->GetMoveStatus() != EPathFollowingStatus::Paused);
	Link->GetSmartLinkComp()->OnLinkMoveStarted(AI->GetPathFollowingComponent(), FVector(500.0, 0.0, 100.0));
	TestTrue(TEXT("Repeating the completed link does not start a second jump"), Link->Traversals.IsEmpty());
	TestWorld.Step(false);
	TestTrue(TEXT("No jump is queued after arrival"), TestWorld.Movement->IsMovingOnGround());
	StartJump(true);
	TestTrue(TEXT("Drop faces the reverse direction before stepping off"), TestWorld.Character->GetActorForwardVector().X < -0.99);
	TestTrue(TEXT("The reverse route still starts after arrival"), Link->Traversals.Contains(TestWorld.Character));
	for (int32 Step = 0; Step < 240 && !Link->Traversals.IsEmpty(); ++Step)
	{
		AI->UpdateControlRotation(1.0f / 60.0f, true);
		TestWorld.Step(false);
		Link->Tick(1.0f / 60.0f);
		TestTrue(TEXT("Dropping never adds upward velocity"), TestWorld.Movement->Velocity.Z <= KINDA_SMALL_NUMBER);
		TestTrue(TEXT("Drop stays aligned despite a conflicting AI focus"), TestWorld.Character->GetActorForwardVector().X < -0.99);
	}
	TestTrue(TEXT("Return drop completes traversal"), Link->Traversals.IsEmpty());
	TestTrue(TEXT("Return drop reaches the lower landing"), TestWorld.Movement->GetActorFeetLocation().Size() <= Link->LandingTolerance);
	Link->GetSmartLinkComp()->OnLinkMoveStarted(AI->GetPathFollowingComponent(), FVector::ZeroVector);
	TestTrue(TEXT("Repeating the completed drop does not launch again"), Link->Traversals.IsEmpty());
	StartJump();
	AI->UnPossess();
	TestWorld.Player->Possess(TestWorld.Character);
	Link->Tick(1.0f / 60.0f);
	TestTrue(TEXT("Changing possession cancels link ownership"), Link->Traversals.IsEmpty());
	TestTrue(TEXT("Player regains normal air control"), FMath::IsNearlyEqual(TestWorld.Movement->AirControl, 0.35f));
	TestTrue(TEXT("Possession change restores movement orientation"), TestWorld.Movement->bOrientRotationToMovement);
	TestTrue(TEXT("Possession change restores controller yaw"), TestWorld.Character->bUseControllerRotationYaw);
	TestEqual(TEXT("Player possession is not disturbed"), TestWorld.Character->GetController(), static_cast<AController*>(TestWorld.Player));
	TestWorld.Player->UnPossess();
	StartJump();
	AddExpectedMessage(TEXT("the traversal timed out"), ELogVerbosity::Warning);
	Link->Tick(Link->TraversalTimeout + 1.0f);
	TestTrue(TEXT("Timeout clears traversal"), Link->Traversals.IsEmpty());
	TestTrue(TEXT("Timeout aborts the AI move"), AI->GetMoveStatus() == EPathFollowingStatus::Idle);
	TestTrue(TEXT("Timeout restores movement settings"), FMath::IsNearlyEqual(TestWorld.Movement->AirControl, 0.35f));
	TestTrue(TEXT("Timeout restores controller desired rotation"), TestWorld.Movement->bUseControllerDesiredRotation);
	StartJump();
	Link->EndPlay(EEndPlayReason::Destroyed);
	TestTrue(TEXT("Removing the link clears traversal"), Link->Traversals.IsEmpty());
	TestTrue(TEXT("Removing the link restores movement settings"), FMath::IsNearlyEqual(TestWorld.Movement->AirControl, 0.35f));
	TestTrue(TEXT("Removing the link restores movement orientation"), TestWorld.Movement->bOrientRotationToMovement);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionDoubleJumpTest,
	"MechanicTesting.Companions.AgileDoubleJump", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionDoubleJumpTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (float StepTime : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f})
	{
		FTestWorld TestWorld(0.0f);
		AWorldSettings* Settings = TestWorld.World->GetWorldSettings();
		Settings->bGlobalGravitySet = true;
		Settings->GlobalGravityZ = -1200.0f;
		Settings->WorldGravityZ = -1200.0f;
		TestWorld.Player->UnPossess();
		AAIController* AI = TestWorld.World->SpawnActor<AAIController>();
		AI->Possess(TestWorld.Character);
		TestWorld.Movement->JumpZVelocity = 700.0f;
		TestWorld.Movement->MaxWalkSpeed = 500.0f;
		TestWorld.Movement->AirControl = 0.35f;
		TestWorld.Movement->FallingLateralFriction = 0.15f;
		TestWorld.Movement->BrakingDecelerationFalling = 50.0f;
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->Velocity = FVector::ZeroVector;
		TestWorld.AddBox(FVector(450.0, 0.0, 160.0), FVector(160.0, 300.0, 160.0));
		ACompanionJumpNavLink* Link = TestWorld.World->SpawnActor<ACompanionJumpNavLink>();
		Link->DispatchBeginPlay();
		const FVector Destination(450.0, 0.0, 320.0);
		FVector Velocity;
		FVector Landing;
		FString Reason;
		float BoostTime = -1.0f;
		TestWorld.Character->ConfigureAgileAbilities(false);
		TestFalse(TEXT("Strong cannot reach a platform requiring a second jump"), Link->BuildJumpPlan(TestWorld.Character, Destination, Velocity, Landing, Reason, &BoostTime));
		TestWorld.Character->ConfigureAgileAbilities(true);
		if (!TestTrue(TEXT("Agile plans a reachable double jump at gravity -1200"), Link->BuildJumpPlan(TestWorld.Character, Destination, Velocity, Landing, Reason, &BoostTime)))
		{
			AddError(Reason);
			return false;
		}
		TestTrue(TEXT("The second jump is delayed until airborne"), BoostTime > 0.0f);
		TestTrue(TEXT("Double jump keeps normal vertical jump strength"), FMath::IsNearlyEqual(Velocity.Z, 700.0));
		TestTrue(TEXT("Double jump respects horizontal speed"), Velocity.Size2D() <= 500.0f);
		FAIMoveRequest Request(Destination);
		Request.SetAcceptanceRadius(20.0f);
		AI->RequestMove(Request, MakeShared<FNavigationPath, ESPMode::ThreadSafe>(
			TArray<FVector>{TestWorld.Movement->GetActorFeetLocation(), Destination}));
		TestWorld.Character->SetActorRotation(FRotator(0.0, 180.0, 0.0));
		Link->GetSmartLinkComp()->OnLinkMoveStarted(AI->GetPathFollowingComponent(), Destination);
		if (!TestTrue(TEXT("Double-jump traversal starts"), Link->Traversals.Contains(TestWorld.Character))) return false;
		TestTrue(TEXT("Double jump faces its launch direction"), TestWorld.Character->GetActorForwardVector().X > 0.99);
		bool bSawSecondJump = false;
		int32 MaxJumpCountSeen = 0;
		for (int32 Step = 0; Step < 240 && !Link->Traversals.IsEmpty(); ++Step)
		{
			TestWorld.Step(false, StepTime);
			Link->Tick(StepTime);
			TestTrue(TEXT("Double jump keeps facing its travel direction"), TestWorld.Character->GetActorForwardVector().X > 0.99);
			MaxJumpCountSeen = FMath::Max(MaxJumpCountSeen, TestWorld.Character->JumpCurrentCount);
			if (const ACompanionJumpNavLink::FTraversal* State = Link->Traversals.Find(TestWorld.Character))
			{
				bSawSecondJump |= State->bSecondJumpUsed;
			}
		}
		TestTrue(TEXT("A second jump was actually performed"), bSawSecondJump);
		TestEqual(TEXT("Only two jumps are consumed"), MaxJumpCountSeen, 2);
		TestTrue(TEXT("Double jump finishes without a stuck traversal"), Link->Traversals.IsEmpty());
		TestTrue(TEXT("Agile lands on the upper platform"), TestWorld.Movement->IsMovingOnGround()
			&& FVector::Dist(TestWorld.Movement->GetActorFeetLocation(), Destination) <= Link->LandingTolerance);
		TestTrue(TEXT("Air control is restored"), FMath::IsNearlyEqual(TestWorld.Movement->AirControl, 0.35f));
		TestTrue(TEXT("Falling friction is restored"), FMath::IsNearlyEqual(TestWorld.Movement->FallingLateralFriction, 0.15f));
		TestTrue(TEXT("Falling braking is restored"), FMath::IsNearlyEqual(TestWorld.Movement->BrakingDecelerationFalling, 50.0f));
		TestTrue(TEXT("Path following resumes"), AI->GetMoveStatus() != EPathFollowingStatus::Paused);
		// Restore the starting state, and check a low ceiling rejects both possible arcs.
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->Velocity = FVector::ZeroVector;
		TestWorld.AddBox(FVector(3000.0, 0.0, 160.0), FVector(160.0, 300.0, 160.0));
		TestFalse(TEXT("A double jump still rejects excessive horizontal distance"), Link->BuildJumpPlan(TestWorld.Character, FVector(3000.0, 0.0, 320.0), Velocity, Landing, Reason, &BoostTime));
		TestWorld.AddBox(FVector(0.0, 0.0, 240.0), FVector(250.0, 300.0, 10.0));
		TestFalse(TEXT("Double jump cannot bypass a blocking ceiling"), Link->BuildJumpPlan(TestWorld.Character, Destination, Velocity, Landing, Reason, &BoostTime));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionJumpAttemptTest,
	"MechanicTesting.Companions.AttemptUnreachableJumps", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionJumpAttemptTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	AddExpectedMessage(TEXT("above this character's available jump height"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	for (bool bAgile : {false, true})
	{
		FTestWorld TestWorld(0.0f);
		TestWorld.Player->UnPossess();
		AAIController* AI = TestWorld.World->SpawnActor<AAIController>();
		AI->Possess(TestWorld.Character);
		TestWorld.Character->ConfigureAgileAbilities(bAgile);
		TestWorld.Movement->JumpZVelocity = 700.0f;
		TestWorld.Movement->MaxWalkSpeed = 500.0f;
		TestWorld.Character->SetActorLocation(FVector(0.0, 0.0, 90.0));
		TestWorld.Movement->SetMovementMode(MOVE_Walking);
		TestWorld.Movement->Velocity = FVector::ZeroVector;
		TestWorld.AddBox(FVector(500.0, 0.0, 350.0), FVector(150.0, 300.0, 350.0));
		const FVector Destination(500.0, 0.0, 700.0);
		ACompanionJumpNavLink* Link = TestWorld.World->SpawnActor<ACompanionJumpNavLink>();
		Link->DispatchBeginPlay();
		const auto RequestJump = [&]()
		{
			FAIMoveRequest Request(Destination);
			Request.SetAcceptanceRadius(20.0f);
			AI->RequestMove(Request, MakeShared<FNavigationPath, ESPMode::ThreadSafe>(
				TArray<FVector>{TestWorld.Movement->GetActorFeetLocation(), Destination}));
			Link->GetSmartLinkComp()->OnLinkMoveStarted(AI->GetPathFollowingComponent(), Destination);
		};
		Link->bAttemptUnreachableJumps = false;
		RequestJump();
		TestFalse(TEXT("Strict mode can still reject the impossible jump"), Link->Traversals.Contains(TestWorld.Character));
		Link->bAttemptUnreachableJumps = true;
		RequestJump();
		if (!TestTrue(TEXT("Attempt mode launches even when no valid trajectory exists"), Link->Traversals.Contains(TestWorld.Character))) return false;
		TestEqual(TEXT("Agile schedules another jump; Strong does not"), Link->Traversals[TestWorld.Character].SecondJumpTime > 0.0f, bAgile);
		TestWorld.Step(false);
		TestTrue(TEXT("The attempted jump actually leaves the ground"), TestWorld.Movement->IsFalling() && TestWorld.Movement->Velocity.Z > 0.0);
		TestTrue(TEXT("Attempts keep the normal horizontal speed cap"), TestWorld.Movement->Velocity.Size2D() <= 501.0f);
		// Taking control before a scheduled second jump must cancel link ownership.
		AI->UnPossess();
		TestWorld.Player->Possess(TestWorld.Character);
		Link->Tick(1.0f);
		TestTrue(TEXT("Switching characters cancels the attempt"), Link->Traversals.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionLevelIntegrationTest,
	"MechanicTesting.Integration.GameplayLevels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionLevelIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	// The main maps use a Blueprint GameInstance for level transitions. The
	// module must supply companion defaults without relying on our old instance.
	const FString PackageName = TEXT("/Game/Tests/CompanionStartup_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const UWorld::InitializationValues StartupValues = UWorld::InitializationValues()
		.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false).CreateFXSystem(false);
	UWorld* StartupWorld = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, CreatePackage(*PackageName),
		true, ERHIFeatureLevel::Num, &StartupValues);
	if (!TestNotNull(TEXT("A project gameplay world initializes"), StartupWorld)) return false;
	TestEqual(TEXT("Project worlds select the companion GameMode without requiring a custom GameInstance"),
		StartupWorld->GetWorldSettings()->DefaultGameMode.Get(), ACompanionGameMode::StaticClass());
	StartupWorld->DestroyWorld(false);

	FTestWorld TestWorld(0.0f);
	UCompanionGameInstance* Instance = NewObject<UCompanionGameInstance>();
	TestWorld.World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
	for (const TCHAR* MapName : {TEXT("/Game/ThirdPerson/Lvl_ThirdPerson"), TEXT("/Game/ThirdPerson/LVL_level2"),
		TEXT("/Game/ThirdPerson/Lvl_ConstructionBlockout"), TEXT("/Game/ConstructionLevel/Lvl_ConstructionBlockout"),
		TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap"), TEXT("/Game/BlockingStarterPack/Maps/Blocking_ExempleMap"),
		TEXT("/Game/BlockingStarterPack/Maps/Demonstration1"), TEXT("/Game/BlockingStarterPack/Maps/Demonstration2"),
		TEXT("/Game/BlockingStarterPack/Maps/Overview"), TEXT("/Game/BlockingStarterPack/Maps/Props_AssetMap"),
		TEXT("/Game/NewArea/Lvl_NewlyAdded"), TEXT("/Game/ThirdPerson/UEDPIE_0_Lvl_ThirdPerson"),
		TEXT("/Game/ThirdPerson/UEDPIE_3_LVL_level2"), TEXT("/Game/ConstructionLevel/UEDPIE_1_Lvl_ConstructionBlockout")})
	{
		const FURL URL(nullptr, MapName, TRAVEL_Absolute);
		AGameModeBase* SelectedMode = Instance->CreateGameModeForURL(URL, TestWorld.World);
		TestNotNull(TEXT("Each gameplay level resolves a GameMode"), SelectedMode);
		if (!SelectedMode) return false;
		TestTrue(TEXT("Every project map overrides a legacy GameMode with the complete setup"), SelectedMode->IsA<ACompanionGameMode>());
		TestEqual(TEXT("Every project map uses the native playable character"), SelectedMode->DefaultPawnClass.Get(), ACompanionPlayableCharacter::StaticClass());
		TestEqual(TEXT("Every project map uses the companion switching controller"), SelectedMode->PlayerControllerClass.Get(), ACompanionSwitchPlayerController::StaticClass());
		SelectedMode->Destroy();
	}
	AGameModeBase* EngineMode = Instance->CreateGameModeForURL(
		FURL(nullptr, TEXT("/Engine/Maps/Entry"), TRAVEL_Absolute), TestWorld.World);
	if (!TestNotNull(TEXT("Engine utility worlds retain a GameMode"), EngineMode)) return false;
	TestEqual(TEXT("Project selection does not leak into Engine utility worlds"), EngineMode->GetClass(), AGameModeBase::StaticClass());
	EngineMode->Destroy();
	ACompanionPlayableCharacter* Defaults = GetMutableDefault<ACompanionPlayableCharacter>();
	TestTrue(TEXT("Native player always has the custom movement component"), Defaults->GetCharacterMovement()->IsA<UCompanionCharacterMovementComponent>());

	ACompanionGameMode* Mode = TestWorld.World->SpawnActor<ACompanionGameMode>();
	TestWorld.Character->AutoPossessPlayer = EAutoReceiveInput::Player0;
	const FTransform OriginalPawnTransform = TestWorld.Character->GetActorTransform();
	Mode->PreparePlacedPlayerPawns();
	TestTrue(TEXT("A legacy placed player cannot steal auto-possession"), TestWorld.Character->AutoPossessPlayer == EAutoReceiveInput::Disabled);
	TestTrue(TEXT("Preparing players preserves authored transforms and visibility"), TestWorld.Character->GetActorTransform().Equals(OriginalPawnTransform) && !TestWorld.Character->IsHidden());

	UBoxComponent* AuthoredFloor = TestWorld.AddBox(FVector(10000.0, 0.0, -50.0), FVector(150.0, 150.0, 50.0), nullptr, ECC_WorldDynamic);
	const FTransform OriginalFloorTransform = AuthoredFloor->GetComponentTransform();
	const FName OriginalProfile = AuthoredFloor->GetCollisionProfileName();
	TestWorld.World->GetWorldSettings()->SetNavigationSystemConfigOverride(NewObject<UNullNavSysConfig>(TestWorld.World));
	ANavMeshBoundsVolume* Bounds = Mode->EnsureNavigationBounds();
	if (!TestNotNull(TEXT("A level without authored coverage receives runtime bounds"), Bounds)) return false;
	TestTrue(TEXT("Generated bounds are transient"), Bounds->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Runtime bounds cover authored floor geometry"), Bounds->GetComponentsBoundingBox(true).IsInside(AuthoredFloor->Bounds.GetBox()));
	TestEqual(TEXT("Existing navigation bounds are reused"), Mode->EnsureNavigationBounds(), Bounds);
	TestTrue(TEXT("Navigation setup preserves physical transforms and collision"), AuthoredFloor->GetComponentTransform().Equals(OriginalFloorTransform)
		&& AuthoredFloor->GetCollisionProfileName() == OriginalProfile);
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(TestWorld.World);
	if (!TestNotNull(TEXT("The navigation system is available"), Navigation)) return false;
	Navigation->Tick(1.0f / 60.0f);
	ANavigationData* Data = Navigation->GetDefaultNavDataInstance(FNavigationSystem::Create);
	if (!TestNotNull(TEXT("Runtime coverage creates navigation data"), Data)) return false;
	Data->RebuildAll();
	Data->EnsureBuildCompletion();
	FNavLocation Projected;
	TestTrue(TEXT("The generated NavMesh has a walkable floor"), Navigation->ProjectPointToNavigation(FVector(1000.0, 0.0, 0.0), Projected, FVector(100.0, 100.0, 200.0)));

	// A small starting platform has no floor at the old four 250-cm offsets.
	TestWorld.Character->SetActorLocation(FVector(10000.0, 0.0, 90.0));
	TestWorld.Player->UnPossess();
	ACompanionSwitchPlayerController* Controller = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	Controller->Possess(TestWorld.Character);
	Mode->StrongCompanionClass = ACompanionCharacterBase::StaticClass();
	TestTrue(TEXT("The companion pair can spawn on a small Blueprint-style platform"), Mode->SetupCompanionPair(Controller));
	TestTrue(TEXT("Agile's wall-run ability is enabled after level setup"), TestWorld.Movement->bCanWallRun);
	TestTrue(TEXT("Spawning also preserves the authored floor"), AuthoredFloor->GetComponentTransform().Equals(OriginalFloorTransform));

	// Exercise the real AI MoveTo route on the generated NavMesh, not a synthetic
	// path or a directly requested movement vector.
	ACharacter* Follower = Controller->GetFollowerCompanion();
	if (!TestNotNull(TEXT("The level has an AI follower"), Follower)) return false;
	TestWorld.Character->SetActorLocation(FVector(1000.0, 0.0, 90.0));
	TestWorld.Movement->SetMovementMode(MOVE_Walking);
	Follower->SetActorLocation(FVector(0.0, 0.0, 90.0));
	UCharacterMovementComponent* FollowerMovement = Follower->GetCharacterMovement();
	FollowerMovement->SetMovementMode(MOVE_Walking);
	FollowerMovement->Velocity = FVector::ZeroVector;
	AAIController* FollowerAI = Cast<AAIController>(Follower->GetController());
	if (!TestNotNull(TEXT("The follower receives an AI controller"), FollowerAI)) return false;
	Controller->Tick(0.3f);
	TestTrue(TEXT("The shared level setup issues AI MoveTo on the generated route"), FollowerAI->GetMoveStatus() == EPathFollowingStatus::Moving);
	UPathFollowingComponent* Following = FollowerAI->GetPathFollowingComponent();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Following->TickComponent(1.0f / 60.0f, LEVELTICK_All, &Following->PrimaryComponentTick);
		FollowerMovement->TickComponent(1.0f / 60.0f, LEVELTICK_All, &FollowerMovement->PrimaryComponentTick);
	}
	TestTrue(TEXT("AI MoveTo actually moves the companion toward the player"), Follower->GetActorLocation().X > 100.0);
	TestTrue(TEXT("The follower reaches the player's vicinity"), FVector::Dist2D(Follower->GetActorLocation(), TestWorld.Character->GetActorLocation()) < 400.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionWallRunWorldGeometryTest,
	"MechanicTesting.WallRun.BlueprintGeometry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionWallRunWorldGeometryTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	for (bool bPhysicsWall : {false, true})
	{
		FTestWorld TestWorld(0.0f);
		UBoxComponent* Wall = TestWorld.AddBox(FVector(0.0, 75.0, 1000.0), FVector(5000.0, 10.0, 1000.0), nullptr, ECC_WorldDynamic);
		Wall->SetSimulatePhysics(bPhysicsWall);
		TestWorld.Step();
		TestEqual(TEXT("Stationary Blueprint walls are supported while physics bodies are excluded"), TestWorld.Movement->IsWallRunning(), !bPhysicsWall);
		TestTrue(TEXT("Detection does not change the authored wall object type"), Wall->GetCollisionObjectType() == ECC_WorldDynamic);
	}

	const UCompanionCharacterMovementComponent* PlayableMovement = CastChecked<UCompanionCharacterMovementComponent>(
		GetDefault<ACompanionPlayableCharacter>()->GetCharacterMovement());
	for (const TCHAR* MeshName : {TEXT("SM_DisplayPanels_400x200"), TEXT("SM_DisplayPanels_400x209"),
		TEXT("SM_DisplayPanels_400x210"), TEXT("SM_DisplayPanels_400x2100")})
	{
		TestTrue(FString::Printf(TEXT("Numbered wall-run panel %s is eligible"), MeshName), PlayableMovement->IsWallRunSurfaceMeshName(MeshName));
	}
	for (const TCHAR* MeshName : {TEXT("SM_DisplayPanels_400x20"), TEXT("SM_DisplayPanels_400x100"), TEXT("SM_DisplayPanels_400x210_Trim")})
	{
		TestFalse(FString::Printf(TEXT("Other mesh %s is ineligible"), MeshName), PlayableMovement->IsWallRunSurfaceMeshName(MeshName));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionTemporarySizeTest,
	"MechanicTesting.Companions.TemporarySize", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionTemporarySizeTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	ACompanionCharacterBase* Agile = TestWorld.Character;
	ACompanionCharacterBase* Strong = TestWorld.World->SpawnActor<ACompanionCharacterBase>(
		FVector(500.0, 0.0, 500.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The strong companion spawns"), Strong)) return false;
	Strong->ConfigureAgileAbilities(false);
	// Non-default sizes must be restored exactly, rather than reset to (1,1,1).
	Agile->SetActorScale3D(FVector(0.8));
	Strong->SetActorScale3D(FVector(1.2));
	const FVector AgileFeet = Agile->GetCharacterMovement()->GetActorFeetLocation();
	const FVector StrongFeet = Strong->GetCharacterMovement()->GetActorFeetLocation();
	FTimerManager& Timers = TestWorld.World->GetTimerManager();
	TGuardValue<uint64> RestoreFrameCounter(GFrameCounter, GFrameCounter);
	const auto AdvanceTimers = [&](float Seconds)
	{
		++GFrameCounter;
		Timers.Tick(Seconds);
	};
	AdvanceTimers(0.0f);
	Agile->ApplyTemporarySize(0.5f);
	Strong->ApplyTemporarySize(2.0f);
	TestTrue(TEXT("Agile immediately shrinks"), Agile->GetActorScale3D().Equals(FVector(0.4)));
	TestTrue(TEXT("Strong immediately grows"), Strong->GetActorScale3D().Equals(FVector(2.4)));
	TestTrue(TEXT("Shrinking keeps Agile's feet in place"), Agile->GetCharacterMovement()->GetActorFeetLocation().Equals(AgileFeet));
	TestTrue(TEXT("Growing keeps Strong's feet in place"), Strong->GetCharacterMovement()->GetActorFeetLocation().Equals(StrongFeet));
	AdvanceTimers(10.0f);
	Agile->ApplyTemporarySize(0.5f);
	Strong->ApplyTemporarySize(2.0f);
	TestTrue(TEXT("Repeat use does not compound shrinking"), Agile->GetActorScale3D().Equals(FVector(0.4)));
	TestTrue(TEXT("Repeat use does not compound growing"), Strong->GetActorScale3D().Equals(FVector(2.4)));
	// Possession changes must not cancel either character's restoration timer.
	TestWorld.Player->Possess(Strong);
	AdvanceTimers(10.1f);
	TestTrue(TEXT("Agile stays small past the original expiry"), Agile->GetActorScale3D().Equals(FVector(0.4)));
	TestTrue(TEXT("Strong stays large past the original expiry"), Strong->GetActorScale3D().Equals(FVector(2.4)));
	AdvanceTimers(10.0f);
	TestTrue(TEXT("Agile restores its original scale after the refreshed 20 seconds"), Agile->GetActorScale3D().Equals(FVector(0.8)));
	TestTrue(TEXT("Strong restores its original scale after the refreshed 20 seconds"), Strong->GetActorScale3D().Equals(FVector(1.2)));
	TestTrue(TEXT("Agile's feet remain in place after restoring"), Agile->GetCharacterMovement()->GetActorFeetLocation().Equals(AgileFeet));
	TestTrue(TEXT("Strong's feet remain in place after restoring"), Strong->GetCharacterMovement()->GetActorFeetLocation().Equals(StrongFeet));
	Agile->ApplyTemporarySize(0.0f);
	Strong->ApplyTemporarySize(2.0f, 0.0f);
	TestTrue(TEXT("Invalid sizes leave Agile unchanged"), Agile->GetActorScale3D().Equals(FVector(0.8)));
	TestTrue(TEXT("Invalid durations leave Strong unchanged"), Strong->GetActorScale3D().Equals(FVector(1.2)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompanionTerminalSizeTest,
	"MechanicTesting.Companions.TerminalSizeInteraction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCompanionTerminalSizeTest::RunTest(const FString& Parameters)
{
	using namespace CompanionWallRunTests;
	FTestWorld TestWorld(0.0f);
	UClass* TerminalClass = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprints/BP_Terminal.BP_Terminal_C"));
	UClass* GrowTerminalClass = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprints/BP_GrowTerminal.BP_GrowTerminal_C"));
	if (!TestNotNull(TEXT("BP_Terminal loads"), TerminalClass)
		|| !TestNotNull(TEXT("BP_GrowTerminal loads"), GrowTerminalClass)) return false;
	AActor* Terminal = TestWorld.World->SpawnActor<AActor>(TerminalClass);
	if (!TestNotNull(TEXT("BP_Terminal spawns"), Terminal)) return false;
	const FBoolProperty* OrdinaryGate = FindFProperty<FBoolProperty>(TerminalClass, TEXT("canInteract"));
	if (!TestNotNull(TEXT("BP_Terminal has an interaction gate"), OrdinaryGate)) return false;
	ACompanionSwitchPlayerController* Controller = TestWorld.World->SpawnActor<ACompanionSwitchPlayerController>();
	ACompanionCharacterBase* Strong = TestWorld.World->SpawnActor<ACompanionCharacterBase>(
		FVector(2000.0, 0.0, 500.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The companion spawns"), Strong) || !TestNotNull(TEXT("The controller spawns"), Controller)) return false;
	ACompanionCharacterBase* Agile = TestWorld.Character;
	Controller->SetCompanionPair(Agile, Strong);
	Agile->GetCapsuleComponent()->SetGenerateOverlapEvents(true);
	Strong->GetCapsuleComponent()->SetGenerateOverlapEvents(true);

	const auto PlaceInteractionBox = [](UBoxComponent& Box, const ACharacter& Character)
	{
		Box.SetMobility(EComponentMobility::Movable);
		Box.SetWorldScale3D(FVector::OneVector);
		Box.SetBoxExtent(FVector(100.0));
		Box.SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box.SetCollisionObjectType(ECC_WorldDynamic);
		Box.SetCollisionResponseToAllChannels(ECR_Ignore);
		Box.SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		Box.SetGenerateOverlapEvents(true);
		Box.SetWorldLocation(Character.GetActorLocation());
	};
	UBoxComponent* OrdinaryBox = Terminal->FindComponentByClass<UBoxComponent>();
	if (!TestNotNull(TEXT("BP_Terminal has an interaction box"), OrdinaryBox)) return false;
	PlaceInteractionBox(*OrdinaryBox, *Agile);
	if (!TestTrue(TEXT("Agile overlaps BP_Terminal"), OrdinaryBox->IsOverlappingComponent(Agile->GetCapsuleComponent()))) return false;
	OrdinaryGate->SetPropertyValue_InContainer(Terminal, true);
	TestFalse(TEXT("An ordinary BP_Terminal cannot activate ScalX even when interactable"), Controller->TryInteractWithTerminal());
	Terminal->Tags.Add(TEXT("ScalXTerminal"));
	TestFalse(TEXT("A legacy tag cannot make BP_Terminal activate ScalX"), Controller->TryInteractWithTerminal());
	Terminal->Tags.Remove(TEXT("ScalXTerminal"));
#if WITH_EDITOR
	Terminal->SetActorLabel(TEXT("BP_growterminal"));
	TestFalse(TEXT("An Outliner label cannot make BP_Terminal activate ScalX"), Controller->TryInteractWithTerminal());
#endif
	TestTrue(TEXT("An ordinary terminal leaves both characters at normal size"),
		TestWorld.Character->GetActorScale3D().Equals(FVector::OneVector)
		&& Strong->GetActorScale3D().Equals(FVector::OneVector));

	AActor* FirstGrowTerminal = TestWorld.World->SpawnActor<AActor>(GrowTerminalClass,
		FVector(3500.0, 0.0, 500.0), FRotator::ZeroRotator);
	AActor* SecondGrowTerminal = TestWorld.World->SpawnActor<AActor>(GrowTerminalClass,
		FVector(4500.0, 0.0, 500.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The first BP_GrowTerminal spawns"), FirstGrowTerminal)
		|| !TestNotNull(TEXT("The second BP_GrowTerminal spawns"), SecondGrowTerminal)) return false;
	UBoxComponent* FirstGrowBox = FirstGrowTerminal->FindComponentByClass<UBoxComponent>();
	UBoxComponent* SecondGrowBox = SecondGrowTerminal->FindComponentByClass<UBoxComponent>();
	UStaticMeshComponent* FirstGrowMesh = FirstGrowTerminal->FindComponentByClass<UStaticMeshComponent>();
	UStaticMeshComponent* SecondGrowMesh = SecondGrowTerminal->FindComponentByClass<UStaticMeshComponent>();
	if (!TestNotNull(TEXT("The first BP_GrowTerminal has an interaction box"), FirstGrowBox)
		|| !TestNotNull(TEXT("The second BP_GrowTerminal has an interaction box"), SecondGrowBox)
		|| !TestNotNull(TEXT("The first BP_GrowTerminal has a mesh"), FirstGrowMesh)
		|| !TestNotNull(TEXT("The second BP_GrowTerminal has a mesh"), SecondGrowMesh)) return false;
	const auto PlaceGrowTerminal = [&PlaceInteractionBox](UBoxComponent& Box, UStaticMeshComponent& Mesh, const ACharacter& Character)
	{
		Mesh.SetMobility(EComponentMobility::Movable);
		Mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		const FVector MeshCenter = Character.GetActorLocation() + FVector(0.0, 80.0, 0.0);
		Mesh.AddWorldOffset(MeshCenter - Mesh.Bounds.Origin);
		PlaceInteractionBox(Box, Character);
	};
	const FBoolProperty* Gate = FindFProperty<FBoolProperty>(GrowTerminalClass, TEXT("canInteract"));
	if (!TestNotNull(TEXT("BP_GrowTerminal has an interaction gate"), Gate)) return false;
	PlaceGrowTerminal(*FirstGrowBox, *FirstGrowMesh, *Agile);
	TestTrue(TEXT("Agile can use the grow terminal she overlaps"), Controller->TryInteractWithTerminal());
	TestTrue(TEXT("Terminal interaction shrinks Agile"), Agile->GetActorScale3D().Equals(FVector(0.5)));
	TestTrue(TEXT("Agile's interaction leaves Strong unchanged"), Strong->GetActorScale3D().Equals(FVector::OneVector));
	Agile->RestoreOriginalSize();

	Controller->SwitchControlledCharacter();
	Gate->SetPropertyValue_InContainer(FirstGrowTerminal, true);
	TestFalse(TEXT("Strong cannot use Agile's terminal through its stale gate"), Controller->TryInteractWithTerminal());
	TestTrue(TEXT("The stale gate leaves both characters at normal size"),
		Agile->GetActorScale3D().Equals(FVector::OneVector) && Strong->GetActorScale3D().Equals(FVector::OneVector));
	FirstGrowBox->SetBoxExtent(FVector(2200.0, 100.0, 100.0));
	if (!TestTrue(TEXT("The oversized grow terminal box reaches Strong"),
		FirstGrowBox->IsOverlappingComponent(Strong->GetCapsuleComponent()))) return false;
	TestFalse(TEXT("A distant character cannot activate ScalX inside an oversized interaction box"), Controller->TryInteractWithTerminal());
	TestTrue(TEXT("Neither character resizes when Strong is far from the terminal mesh"),
		Agile->GetActorScale3D().Equals(FVector::OneVector) && Strong->GetActorScale3D().Equals(FVector::OneVector));
	FirstGrowBox->SetBoxExtent(FVector(100.0));

	Controller->SwitchControlledCharacter();
	PlaceGrowTerminal(*SecondGrowBox, *SecondGrowMesh, *Strong);
	if (!TestTrue(TEXT("Strong already overlaps another terminal before possession"),
		SecondGrowBox->IsOverlappingComponent(Strong->GetCapsuleComponent()))) return false;
	Gate->SetPropertyValue_InContainer(SecondGrowTerminal, false);
	Controller->SwitchControlledCharacter();
	TestTrue(TEXT("Strong can use his own terminal after switching inside the box"), Controller->TryInteractWithTerminal());
	TestTrue(TEXT("Strong's interaction grows only Strong to 125% scale"), Strong->GetActorScale3D().Equals(FVector(1.25))
		&& Agile->GetActorScale3D().Equals(FVector::OneVector));
	Controller->SwitchControlledCharacter();
	TestTrue(TEXT("Agile can activate her ability while Strong's is already active"), Controller->TryInteractWithTerminal());
	Strong->RestoreOriginalSize();
	TestTrue(TEXT("Restoring Strong leaves Agile's independent effect active"), Strong->GetActorScale3D().Equals(FVector::OneVector)
		&& Agile->GetActorScale3D().Equals(FVector(0.5)));
	return true;
}
#endif
