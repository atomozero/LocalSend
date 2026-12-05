#ifndef _LOCALSEND_GUI_DROP_ZONE_VIEW_H
#define _LOCALSEND_GUI_DROP_ZONE_VIEW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- DropZoneView ----------------------------------------------------------
// Banda tratteggiata sotto la lista: invita a trascinare i file. Un drop qui
// invia al dispositivo selezionato (in alternativa i file si possono lasciare
// direttamente su una riga, gestito dalla DeviceListView).
class DropZoneView : public BView {
public:
	DropZoneView()
		:
		BView("dropzone", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetExplicitMinSize(BSize(B_SIZE_UNSET, 46));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 60));
	}

	virtual void Draw(BRect)
	{
		BRect b = Bounds();
		b.InsetBy(3, 3);
		// Bordo tratteggiato arrotondato.
		static const pattern kDash = { { 0xf0, 0xf0, 0x0f, 0x0f,
			0xf0, 0xf0, 0x0f, 0x0f } };
		SetLowColor(ViewColor());
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		StrokeRoundRect(b, 8, 8, kDash);
		// Testo d'invito centrato, attenuato.
		SetHighColor(tint_color(ui_color(B_PANEL_TEXT_COLOR), 0.55));
		BFont f(be_plain_font);
		SetFont(&f);
		const char* hint = B_TRANSLATE(
			"Drag files here, or straight onto a device");
		float w = StringWidth(hint);
		font_height fh;
		f.GetHeight(&fh);
		DrawString(hint, BPoint(b.left + (b.Width() - w) / 2,
			b.top + (b.Height() + fh.ascent - fh.descent) / 2));
	}

	virtual void MessageReceived(BMessage* msg)
	{
		// Drop sulla banda: invia al dispositivo selezionato riusando il
		// percorso di kMsgFileSelected della finestra.
		if (msg->WasDropped() && msg->HasRef("refs")) {
			BMessage fwd(kMsgFileSelected);
			entry_ref ref;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++)
				fwd.AddRef("refs", &ref);
			if (Window() != nullptr)
				Window()->PostMessage(&fwd);
			return;
		}
		BView::MessageReceived(msg);
	}
};

#endif // _LOCALSEND_GUI_DROP_ZONE_VIEW_H
