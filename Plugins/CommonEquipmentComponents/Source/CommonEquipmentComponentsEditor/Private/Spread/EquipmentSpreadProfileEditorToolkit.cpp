#include "Spread/EquipmentSpreadProfileEditorToolkit.h"

#include "Curves/CurveFloat.h"
#include "DetailsViewArgs.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Docking/WorkspaceItem.h"
#include "Framework/MultiBox/MultiBoxDefs.h"
#include "IDetailsView.h"
#include "Internationalization/Internationalization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "Spread/SEquipmentSpreadPreviewPanel.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "Toolkits/IToolkitHost.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "EquipmentSpreadProfileEditor"

const FName FEquipmentSpreadProfileEditorToolkit::ToolkitFName{ TEXT("EquipmentSpreadProfileEditor") };
const FName FEquipmentSpreadProfileEditorToolkit::AppIdentifier{ TEXT("EquipmentSpreadProfileEditorApp") };
const FName FEquipmentSpreadProfileEditorToolkit::DetailsTabId{ TEXT("EquipmentSpreadProfileEditor_Details") };
const FName FEquipmentSpreadProfileEditorToolkit::PreviewTabId{ TEXT("EquipmentSpreadProfileEditor_Preview") };
const FName FEquipmentSpreadProfileEditorToolkit::TogglePreviewToolbarEntryName{ TEXT("ToggleSpreadPreview") };

TSharedRef<FEquipmentSpreadProfileEditorToolkit> FEquipmentSpreadProfileEditorToolkit::OpenEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UEquipmentSpreadProfile* const Profile,
	const TOptional<EAssetOpenMethod> InOpenMethod)
{
	const TSharedRef<FEquipmentSpreadProfileEditorToolkit> Editor{ MakeShared<FEquipmentSpreadProfileEditorToolkit>() };
	Editor->InitProfileEditor(Mode, InitToolkitHost, Profile, InOpenMethod);
	return Editor;
}

FEquipmentSpreadProfileEditorToolkit::~FEquipmentSpreadProfileEditorToolkit()
{
	FCoreUObjectDelegates::OnObjectModified.Remove(ObjectModifiedHandle);
	FTSTicker::RemoveTicker(CurveRefreshHandle);
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
		ObjectPropertyChangedHandle.Reset();
	}
	DetailsView.Reset();
	PreviewPanel.Reset();
}

void FEquipmentSpreadProfileEditorToolkit::InitProfileEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UEquipmentSpreadProfile* const Profile,
	const TOptional<EAssetOpenMethod> InOpenMethod)
{
	SpreadProfile = Profile;
	if (Profile)
	{
		Profile->SetFlags(RF_Transactional);
	}

	FPropertyEditorModule& PropertyEditorModule{ FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")) };
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bUpdatesFromSelection = false;
	DetailsViewArgs.bLockable = false;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.ViewIdentifier = DetailsTabId;

	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView->SetIsPropertyEditingEnabledDelegate(
		FIsPropertyEditingEnabled::CreateSP(this, &FEquipmentSpreadProfileEditorToolkit::IsPropertyEditingEnabled));
	DetailsView->OnFinishedChangingProperties().AddSP(
		this, &FEquipmentSpreadProfileEditorToolkit::HandleFinishedChangingProperties);
	DetailsView->SetObject(Profile);

	PreviewPanel = SNew(SEquipmentSpreadPreviewPanel)
		.SpreadProfile(SpreadProfile);

	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(
		this, &FEquipmentSpreadProfileEditorToolkit::HandleObjectPropertyChanged);
	ObjectModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddSP(
		this, &FEquipmentSpreadProfileEditorToolkit::HandleObjectModified);

	const TSharedRef<FTabManager::FLayout> StandaloneDefaultLayout =
		FTabManager::NewLayout(TEXT("Standalone_EquipmentSpreadProfileEditor_Layout_v1"))
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Vertical)
			->Split
			(
				FTabManager::NewSplitter()
				->SetOrientation(Orient_Horizontal)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.38f)
					->AddTab(DetailsTabId, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.62f)
					->AddTab(PreviewTabId, ETabState::OpenedTab)
				)
			)
		);

	RegisterToolbar();

	constexpr bool bCreateDefaultStandaloneMenu{ true };
	constexpr bool bCreateDefaultToolbar{ true };
	InitAssetEditor(Mode, InitToolkitHost, AppIdentifier, StandaloneDefaultLayout,
		bCreateDefaultStandaloneMenu, bCreateDefaultToolbar, Profile, false, false, InOpenMethod);

	RegenerateMenusAndToolbars();
}

void FEquipmentSpreadProfileEditorToolkit::RegisterToolbar()
{
	UToolMenus* const ToolMenus{ UToolMenus::Get() };
	if (!ToolMenus)
	{
		return;
	}

	RegisterDefaultToolBar();

	FName ParentName;
	const FName ToolbarName{ GetToolMenuToolbarName(ParentName) };
	if (ToolMenus->IsMenuRegistered(ToolbarName))
	{
		return;
	}

	UToolMenu* const Menu{ ToolMenus->RegisterMenu(ToolbarName, ParentName, EMultiBoxType::SlimHorizontalToolBar) };
	FToolMenuSection& Section{ Menu->FindOrAddSection(TEXT("Asset")) };
	Section.AddDynamicEntry(TEXT("SpreadPreviewToggle"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
	{
		const UAssetEditorToolkitMenuContext* const MenuContext{ InSection.FindContext<UAssetEditorToolkitMenuContext>() };
		const TSharedPtr<FAssetEditorToolkit> BaseToolkit{ MenuContext ? MenuContext->Toolkit.Pin() : nullptr };
		if (!BaseToolkit.IsValid() || BaseToolkit->GetToolkitFName() != ToolkitFName)
		{
			return;
		}

		const TWeakPtr<FEquipmentSpreadProfileEditorToolkit> WeakToolkit{
			StaticCastSharedPtr<FEquipmentSpreadProfileEditorToolkit>(BaseToolkit) };

		const FUIAction Action{
			FExecuteAction::CreateLambda([WeakToolkit]()
			{
				if (const TSharedPtr<FEquipmentSpreadProfileEditorToolkit> Toolkit{ WeakToolkit.Pin() })
				{
					Toolkit->TogglePreviewTab();
				}
			}),
			FCanExecuteAction{},
			FIsActionChecked::CreateLambda([WeakToolkit]() -> bool
			{
				const TSharedPtr<FEquipmentSpreadProfileEditorToolkit> Toolkit{ WeakToolkit.Pin() };
				return Toolkit.IsValid() && Toolkit->IsPreviewTabOpen();
			})
		};

		InSection.AddEntry(FToolMenuEntry::InitToolBarButton(
			TogglePreviewToolbarEntryName,
			Action,
			LOCTEXT("ToolbarPreviewLabel", "Spread Preview"),
			LOCTEXT("ToolbarPreviewTooltip", "Open, focus, or close the Spread Preview tab."),
			FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports") },
			EUserInterfaceActionType::ToggleButton));
	}));
}

void FEquipmentSpreadProfileEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu_SpreadProfileEditor", "Equipment Spread Profile Editor"));

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(DetailsTabId,
		FOnSpawnTab::CreateSP(this, &FEquipmentSpreadProfileEditorToolkit::SpawnTab_Details))
		.SetDisplayName(LOCTEXT("DetailsTab", "Details"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Details") })
		.SetReadOnlyBehavior(ETabReadOnlyBehavior::Custom);

	InTabManager->RegisterTabSpawner(PreviewTabId,
		FOnSpawnTab::CreateSP(this, &FEquipmentSpreadProfileEditorToolkit::SpawnTab_Preview))
		.SetDisplayName(LOCTEXT("PreviewTab", "Spread Preview"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports") })
		.SetReadOnlyBehavior(ETabReadOnlyBehavior::Custom);
}

void FEquipmentSpreadProfileEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(PreviewTabId);
}

FName FEquipmentSpreadProfileEditorToolkit::GetToolkitFName() const
{
	return ToolkitFName;
}

FText FEquipmentSpreadProfileEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("AppLabel", "Equipment Spread Profile Editor");
}

FString FEquipmentSpreadProfileEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("EquipmentSpreadProfile ");
}

FLinearColor FEquipmentSpreadProfileEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor{ 0.82f, 0.55f, 0.18f, 0.5f };
}

void FEquipmentSpreadProfileEditorToolkit::SetupReadOnlyMenuProfiles(FReadOnlyAssetEditorCustomization& OutReadOnlyCustomization)
{
	OutReadOnlyCustomization.ToolbarPermissionList.AddAllowListItem(GetReadOnlyMenuProfileName(), TogglePreviewToolbarEntryName);
}

void FEquipmentSpreadProfileEditorToolkit::RefreshPreview()
{
	if (PreviewPanel.IsValid())
	{
		PreviewPanel->RefreshSimulation();
	}
}

void FEquipmentSpreadProfileEditorToolkit::TogglePreviewTab()
{
	if (!TabManager.IsValid())
	{
		return;
	}

	if (const TSharedPtr<SDockTab> ExistingTab{ TabManager->FindExistingLiveTab(PreviewTabId) })
	{
		if (ExistingTab->IsForeground())
		{
			ExistingTab->RequestCloseTab();
		}
		else
		{
			TabManager->TryInvokeTab(PreviewTabId);
		}
		return;
	}

	TabManager->TryInvokeTab(PreviewTabId);
}

bool FEquipmentSpreadProfileEditorToolkit::IsPreviewTabOpen() const
{
	return TabManager.IsValid() && TabManager->FindExistingLiveTab(PreviewTabId).IsValid();
}

void FEquipmentSpreadProfileEditorToolkit::PostUndo(const bool bSuccess)
{
	if (bSuccess)
	{
		RefreshPreview();
	}
}

void FEquipmentSpreadProfileEditorToolkit::PostRedo(const bool bSuccess)
{
	if (bSuccess)
	{
		RefreshPreview();
	}
}

TSharedRef<SDockTab> FEquipmentSpreadProfileEditorToolkit::SpawnTab_Details(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "Details"))
		[
			DetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FEquipmentSpreadProfileEditorToolkit::SpawnTab_Preview(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("PreviewTabLabel", "Spread Preview"))
		[
			PreviewPanel.ToSharedRef()
		];
}

bool FEquipmentSpreadProfileEditorToolkit::IsPropertyEditingEnabled() const
{
	return GetOpenMethod() == EAssetOpenMethod::Edit;
}

bool FEquipmentSpreadProfileEditorToolkit::ReferencesCurveObject(const UObject* const Candidate) const
{
	const UEquipmentSpreadProfile* const Profile{ SpreadProfile.Get() };
	if (!Profile || !Candidate || !Candidate->IsA<UCurveFloat>())
	{
		return false;
	}

	return Profile->SpreadByShot.ExternalCurve == Candidate
		|| Profile->RecoveryProgress.ExternalCurve == Candidate;
}

void FEquipmentSpreadProfileEditorToolkit::HandleFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent)
{
	RefreshPreview();
}

void FEquipmentSpreadProfileEditorToolkit::HandleObjectPropertyChanged(
	UObject* const ObjectBeingModified, FPropertyChangedEvent& PropertyChangedEvent)
{
	if (ObjectBeingModified && ObjectBeingModified == SpreadProfile.Get())
	{
		RefreshPreview();
	}
	else
	{
		HandleObjectModified(ObjectBeingModified);
	}
}

void FEquipmentSpreadProfileEditorToolkit::HandleObjectModified(UObject* const Object)
{
	// Rich curve key deletion calls Modify before changing the keys and can skip PostEditChangeProperty.
	// Coalesce both notifications and read the curve after the editor has finished the edit.
	if (!CurveRefreshHandle.IsValid() && ReferencesCurveObject(Object))
	{
		CurveRefreshHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &FEquipmentSpreadProfileEditorToolkit::RefreshAfterCurveEdit));
	}
}

bool FEquipmentSpreadProfileEditorToolkit::RefreshAfterCurveEdit(float)
{
	CurveRefreshHandle.Reset();
	RefreshPreview();
	return false;
}

#undef LOCTEXT_NAMESPACE
