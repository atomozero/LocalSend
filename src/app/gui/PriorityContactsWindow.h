#ifndef _LOCALSEND_GUI_PRIORITY_CONTACTS_WINDOW_H
#define _LOCALSEND_GUI_PRIORITY_CONTACTS_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- PriorityContactsWindow --------------------------------------------------

// Item della lista contatti prioritari: alias + fingerprint (identita' TLS).
// Porta il fingerprint per la rimozione.
class PriorityItem : public BStringItem {
public:
	PriorityItem(const BString& label, const char* fingerprint)
		:
		BStringItem(label.String()),
		fFingerprint(fingerprint)
	{
	}
	const BString& Fingerprint() const { return fFingerprint; }
private:
	BString fFingerprint;
};


// Gestione della cerchia ristretta che vede la bacheca. Non tocca i registri
// della MainWindow: riceve lo snapshot via kMsgPriorityChanged e rimanda la
// rimozione via kMsgPriorityRemove.
class PriorityContactsWindow : public BWindow {
public:
	PriorityContactsWindow(BMessenger target)
		:
		BWindow(BRect(180, 180, 560, 520),
			B_TRANSLATE("Priority contacts"), B_TITLED_WINDOW,
			B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fTarget(target)
	{
		BStringView* hint = new BStringView("hint",
			B_TRANSLATE("These devices can see your board when visibility "
				"is set to \"Priority contacts only\"."));
		hint->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

		fList = new BListView("priority");
		BScrollView* scroll = new BScrollView("pscroll", fList,
			0, false, true, B_FANCY_BORDER);

		fRemoveBtn = new BButton(B_TRANSLATE("Remove"),
			new BMessage(kMsgPriorityRemove));
		BButton* closeBtn = new BButton(B_TRANSLATE("Close"),
			new BMessage(B_QUIT_REQUESTED));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(hint)
			.Add(scroll, 1.0)
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(fRemoveBtn)
				.AddGlue()
				.Add(closeBtn)
			.End()
		.End();

		SetSizeLimits(300, B_SIZE_UNLIMITED, 240, B_SIZE_UNLIMITED);
	}

	virtual void MessageReceived(BMessage* msg)
	{
		switch (msg->what) {
			case kMsgManagePriority:
				Activate(true);
				break;

			case kMsgPriorityChanged:
				_Rebuild(msg);
				break;

			case kMsgPriorityRemove:
			{
				PriorityItem* item = dynamic_cast<PriorityItem*>(
					fList->ItemAt(fList->CurrentSelection()));
				if (item != nullptr) {
					BMessage req(kMsgPriorityRemove);
					req.AddString("fingerprint", item->Fingerprint());
					fTarget.SendMessage(&req);
				}
				break;
			}

			default:
				BWindow::MessageReceived(msg);
		}
	}

private:
	void _Rebuild(BMessage* msg)
	{
		while (fList->CountItems() > 0)
			delete fList->RemoveItem((int32)0);

		for (int32 i = 0; ; i++) {
			const char* fp = nullptr;
			if (msg->FindString("fp", i, &fp) != B_OK)
				break;
			const char* alias = nullptr;
			msg->FindString("alias", i, &alias);
			BString label;
			BString shortFp(fp);
			if (shortFp.Length() > 16)
				shortFp.Truncate(16).Append("\xe2\x80\xa6");
			label << (alias && *alias ? alias : B_TRANSLATE("Unknown"))
				<< "  \xc2\xb7  " << shortFp;
			fList->AddItem(new PriorityItem(label, fp ? fp : ""));
		}
		if (fList->CountItems() == 0)
			fList->AddItem(new BStringItem(
				B_TRANSLATE("No priority contacts yet")));
	}

	BMessenger fTarget;
	BListView* fList;
	BButton* fRemoveBtn;
};

#endif // _LOCALSEND_GUI_PRIORITY_CONTACTS_WINDOW_H
