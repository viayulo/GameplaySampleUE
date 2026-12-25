#include "RangeHitMessage.h"

#include "AsyncMessage.h"
#include "AsyncMessageBindingOptions.h"
#include "AsyncMessageHandle.h"
#include "AsyncMessageId.h"
#include "AsyncMessageSystemBase.h"
#include "AsyncMessageWorldSubsystem.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/Pawn.h"
#include "NativeGameplayTags.h"
#include "StructUtils/StructView.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RangeHitMessage)

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HitConfirmed, "Message.Range.HitConfirmed");

	struct FRangeHitSubscription final : FEquipmentHitSubscription
	{
		TWeakPtr<FAsyncMessageSystemBase> System;
		FAsyncMessageHandle Handle;

		virtual ~FRangeHitSubscription() override
		{
			if (auto Messages{ System.Pin() }; Messages && Handle.IsValid()) Messages->UnbindListener(Handle);
		}
	};
}

void FRangeHitMessage::Publish(APawn& Shooter, const bool bCritical)
{
	if (!Shooter.IsLocallyControlled()) return;
	if (const auto Messages{ UAsyncMessageWorldSubsystem::GetSharedMessageSystem(Shooter.GetWorld()) })
	{
		const FRangeHitMessage Payload{ &Shooter, bCritical };
		Messages->QueueMessageForBroadcast(FAsyncMessageId{ HitConfirmed.GetTag() }, FConstStructView::Make(Payload));
	}
}

TUniquePtr<FEquipmentHitSubscription> FRangeHitMessage::Listen(const APawn& Shooter,
	const FGameplayTag Channel, FOnEquipmentHitConfirmed Callback)
{
	const auto Messages{ UAsyncMessageWorldSubsystem::GetSharedMessageSystem(Shooter.GetWorld()) };
	if (!Messages || !Shooter.IsLocallyControlled() || !Channel.IsValid()) return nullptr;

	auto Subscription{ MakeUnique<FRangeHitSubscription>() };
	Subscription->System = Messages;
	Subscription->Handle = Messages->BindListener(FAsyncMessageId{ Channel },
		[Owner = TWeakObjectPtr<const APawn>{ &Shooter }, Notify = MoveTemp(Callback)](const FAsyncMessage& Message)
		{
			const auto* Hit{ Message.GetPayloadView().GetPtr<FRangeHitMessage>() };
			// The world bus is shared by all local players, including split-screen.
			if (Hit && Owner.IsValid() && Owner.Get() == Hit->Shooter && Owner->IsLocallyControlled())
			{
				Notify.ExecuteIfBound(Hit->bCritical);
			}
		}, FAsyncMessageBindingOptions{ TG_PostUpdateWork });
	return Subscription;
}
