#ifndef _LOCALSEND_GUI_SETTINGS_WINDOW_H
#define _LOCALSEND_GUI_SETTINGS_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- SettingsWindow --------------------------------------------------------

class SettingsWindow : public BWindow {
public:
	SettingsWindow(AppSettings* settings, BWindow* target)
		:
		BWindow(BRect(120, 150, 620, 470), B_TRANSLATE("Settings"),
			B_TITLED_WINDOW,
			B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fSettings(settings),
		fTarget(target)
	{
		// Campi.
		fAliasField = new BTextControl(B_TRANSLATE("Device name:"),
			settings->alias.c_str(), NULL);
		fDestDirField = new BTextControl(B_TRANSLATE("Save folder:"),
			settings->destDir.c_str(), NULL);
		BButton* browseBtn = new BButton(B_TRANSLATE("Browse…"),
			new BMessage(kMsgBrowseDir));

		BString portStr;
		portStr << settings->port;
		fPortField = new BTextControl(B_TRANSLATE("Port:"), portStr.String(), NULL);

		fPinField = new BTextControl(B_TRANSLATE("PIN (empty = none):"),
			settings->pin.c_str(), NULL);
		fQuickSaveBox = new BCheckBox(B_TRANSLATE("Quick save (accept all)"), NULL);
		fQuickSaveBox->SetValue(settings->quickSave ? B_CONTROL_ON
			: B_CONTROL_OFF);
		fAutoAcceptFavBox = new BCheckBox(B_TRANSLATE("Auto-accept from favorites"),
			NULL);
		fAutoAcceptFavBox->SetValue(settings->autoAcceptFavorites
			? B_CONTROL_ON : B_CONTROL_OFF);
		fAutoDownloadBoardBox = new BCheckBox(
			B_TRANSLATE("Auto-download from favorites and priority contacts"),
			NULL);
		fAutoDownloadBoardBox->SetValue(settings->autoDownloadBoard
			? B_CONTROL_ON : B_CONTROL_OFF);
		// Visibilita' della bacheca: tutti / preferiti / contatti prioritari.
		fBoardVisMenu = new BPopUpMenu("boardvis");
		fBoardVisMenu->AddItem(new BMenuItem(B_TRANSLATE("Everyone"), NULL));
		fBoardVisMenu->AddItem(new BMenuItem(
			B_TRANSLATE("Favorites only"), NULL));
		fBoardVisMenu->AddItem(new BMenuItem(
			B_TRANSLATE("Priority contacts only"), NULL));
		{
			int v = settings->boardVisibility;
			if (v < 0 || v > 2)
				v = 0;
			fBoardVisMenu->ItemAt(v)->SetMarked(true);
		}
		fBoardVisField = new BMenuField(B_TRANSLATE("Board visible to:"),
			fBoardVisMenu);
		fManagePriorityBtn = new BButton(
			B_TRANSLATE("Manage priority contacts…"),
			new BMessage(kMsgManagePriority));

		// La lingua segue le preferenze di sistema (Locale Kit): nessun
		// selettore qui. Per cambiarla: Preferenze > Locale.

		// Pulsanti.
		BButton* saveBtn = new BButton(B_TRANSLATE("Save"),
			new BMessage(kMsgSettingsSave));
		BButton* cancelBtn = new BButton(B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));

		// Toggle Deskbar: etichetta scelta in base allo stato corrente.
		fDeskbarBtn = new BButton("deskbar",
			IsDeskbarItemInstalled()
				? B_TRANSLATE("Remove from Deskbar") : B_TRANSLATE("Add to Deskbar"),
			new BMessage(kMsgToggleDeskbar));

		// Ogni sezione e' una scheda del BTabView. Una pagina = BGroupView
		// verticale con inset di finestra; il nome diventa l'etichetta della
		// scheda.
		auto MakePage = [](const char* name) {
			BGroupView* v = new BGroupView(name, B_VERTICAL,
				B_USE_HALF_ITEM_SPACING);
			v->GroupLayout()->SetInsets(B_USE_WINDOW_INSETS);
			return v;
		};

		BGroupView* generalPage = MakePage(B_TRANSLATE("General"));
		BLayoutBuilder::Group<>(generalPage)
			.Add(fAliasField)
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(fDestDirField, 1.0)
				.Add(browseBtn, 0.0)
			.End()
			.AddGlue();

		BGroupView* networkPage = MakePage(B_TRANSLATE("Network"));
		BLayoutBuilder::Group<>(networkPage)
			.Add(fPortField)
			.Add(new BStringView("",
				B_TRANSLATE("Transfers are always encrypted (HTTPS).")))
			.AddGlue();

		BGroupView* receivePage = MakePage(B_TRANSLATE("Receiving"));
		BLayoutBuilder::Group<>(receivePage)
			.Add(fPinField)
			.Add(fQuickSaveBox)
			.Add(fAutoAcceptFavBox)
			.AddGlue();

		BGroupView* boardPage = MakePage(B_TRANSLATE("Board"));
		BLayoutBuilder::Group<>(boardPage)
			.Add(fBoardVisField)
			.Add(fAutoDownloadBoardBox)
			.AddGroup(B_HORIZONTAL)
				.Add(fManagePriorityBtn)
				.AddGlue()
			.End()
			.AddGlue();

		BGroupView* integrationPage = MakePage(B_TRANSLATE("Integration"));
		BLayoutBuilder::Group<>(integrationPage)
			.AddGroup(B_HORIZONTAL)
				.Add(fDeskbarBtn)
				.AddGlue()
			.End()
			// Replicant desktop: anteprima viva della drop-zone con la
			// maniglia BDragger. Trascinala sul desktop ("Show replicants"
			// attivo nella Deskbar).
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(new BStringView("", B_TRANSLATE(
					"Desktop replicant (drag to your desktop):")))
				.Add(NewLocalSendDropView(48))
				.AddGlue()
			.End()
			.AddGlue();

		BTabView* tabView = new BTabView("tabs", B_WIDTH_FROM_LABEL);
		tabView->AddTab(generalPage);
		tabView->AddTab(networkPage);
		tabView->AddTab(receivePage);
		tabView->AddTab(boardPage);
		tabView->AddTab(integrationPage);
		// La riga di tab e' piu' larga del contenuto delle pagine: senza un
		// minimo esplicito, B_AUTO_UPDATE_SIZE_LIMITS restringerebbe la
		// finestra al contenuto e taglierebbe le ultime tab.
		tabView->SetExplicitMinSize(BSize(480, B_SIZE_UNSET));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(tabView)
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancelBtn)
				.Add(saveBtn)
			.End()
		.End();

		fDirPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
			NULL, B_DIRECTORY_NODE, false, new BMessage(kMsgDirSelected));

		CenterIn(target->Frame());
	}

	virtual ~SettingsWindow()
	{
		delete fDirPanel;
	}

	virtual void MessageReceived(BMessage* msg)
	{
		switch (msg->what) {
			case kMsgShowSettings:
				// Finestra gia' aperta: portala in primo piano (istanza unica).
				Activate(true);
				break;

			case kMsgBrowseDir:
				fDirPanel->Show();
				break;

			case kMsgToggleDeskbar:
			{
				status_t err;
				if (IsDeskbarItemInstalled()) {
					err = RemoveDeskbarItem();
				} else {
					err = InstallDeskbarItem();
				}
				bool installed = IsDeskbarItemInstalled();
				fDeskbarBtn->SetLabel(installed
					? B_TRANSLATE("Remove from Deskbar")
					: B_TRANSLATE("Add to Deskbar"));
				// Persisti subito la scelta: la Deskbar non garantisce
				// la rigenerazione del replicant al boot, quindi al
				// prossimo avvio dell'app lo re-installeremo da soli
				// se questo flag e' true.
				if (fSettings->deskbarItem != installed) {
					fSettings->deskbarItem = installed;
					fSettings->Save(SettingsPath(kSettingsFile));
				}
				// Autostart al login agganciato al replicant: per essere
				// "tray app" davvero, l'app deve partire da sola al boot
				// (l'auto-restore del replicant agisce solo se l'app gira).
				// Errore non bloccante: solo log.
				status_t asErr = installed
					? EnableAutostart() : DisableAutostart();
				if (asErr != B_OK) {
					fprintf(stderr,
						"[autostart] toggle fallito: %s (%ld)\n",
						strerror(asErr), (long)asErr);
				}
				if (err != B_OK) {
					char buf[256];
					snprintf(buf, sizeof(buf),
						"Operazione Deskbar fallita: %s (%ld)",
						strerror(err), (long)err);
					BAlert* a = new BAlert("LocalSend", buf,
						B_TRANSLATE("OK"), NULL, NULL,
						B_WIDTH_AS_USUAL, B_WARNING_ALERT);
					a->Go();
				}
				break;
			}

			case kMsgDirSelected:
			{
				entry_ref ref;
				if (msg->FindRef("refs", &ref) == B_OK) {
					BPath path(&ref);
					if (path.InitCheck() == B_OK)
						fDestDirField->SetText(path.Path());
				}
				break;
			}

			case kMsgSettingsSave:
			{
				fSettings->alias = fAliasField->Text();
				fSettings->destDir = fDestDirField->Text();
				fSettings->port = atoi(fPortField->Text());
				if (fSettings->port <= 0 || fSettings->port > 65535)
					fSettings->port = 53317;
				fSettings->pin = fPinField->Text();
				fSettings->quickSave
					= (fQuickSaveBox->Value() == B_CONTROL_ON);
				fSettings->autoAcceptFavorites
					= (fAutoAcceptFavBox->Value() == B_CONTROL_ON);
				fSettings->autoDownloadBoard
					= (fAutoDownloadBoardBox->Value() == B_CONTROL_ON);
				{
					BMenuItem* vm = fBoardVisMenu->FindMarked();
					int idx = vm ? fBoardVisMenu->IndexOf(vm) : 0;
					if (idx < 0 || idx > 2)
						idx = 0;
					fSettings->boardVisibility = idx;
				}
				fSettings->Save(SettingsPath(kSettingsFile));

				// Notifica la finestra principale.
				fTarget->PostMessage(new BMessage(kMsgSettingsSave));

				PostMessage(B_QUIT_REQUESTED);
				break;
			}

			case kMsgManagePriority:
				// La finestra di gestione la possiede la MainWindow (ha i
				// registri e i dispositivi): inoltra e basta.
				fTarget->PostMessage(kMsgManagePriority);
				break;

			default:
				BWindow::MessageReceived(msg);
		}
	}

private:
	AppSettings* fSettings;
	BWindow* fTarget;

	BTextControl* fAliasField;
	BTextControl* fDestDirField;
	BTextControl* fPortField;
	BTextControl* fPinField;
	BCheckBox* fQuickSaveBox;
	BCheckBox* fAutoAcceptFavBox;
	BCheckBox* fAutoDownloadBoardBox;
	BPopUpMenu* fBoardVisMenu;
	BMenuField* fBoardVisField;
	BButton* fManagePriorityBtn;
	BFilePanel* fDirPanel;
	BButton* fDeskbarBtn;
};

#endif // _LOCALSEND_GUI_SETTINGS_WINDOW_H
