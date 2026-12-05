#ifndef _LOCALSEND_GUI_DEVICE_VIEWS_H
#define _LOCALSEND_GUI_DEVICE_VIEWS_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- DeviceListItem: elemento personalizzato per la lista dispositivi ------

class DeviceListItem : public BListItem {
public:
	DeviceListItem(const char* name, const char* type, const char* model,
		const char* ip, const char* fingerprint, bool favorite = false,
		bool priority = false, bool haiku = false)
		:
		BListItem(),
		fName(name),
		fType(type),
		fModel(model != NULL ? model : ""),
		fIp(ip),
		fFingerprintId(fingerprint != NULL ? fingerprint : ""),
		fFavorite(favorite),
		fPriority(priority),
		fHaiku(haiku)
	{
	}

	void SetFavorite(bool fav) { fFavorite = fav; }
	void SetPriority(bool p) { fPriority = p; }
	const BString& FingerprintId() const { return fFingerprintId; }
	bool IsFavorite() const { return fFavorite; }
	bool IsPriority() const { return fPriority; }
	// La riga mostra le azioni inline quando e' sotto il mouse (impostato
	// dalla lista) o selezionata.
	void SetShowActions(bool s) { fShowActions = s; }

	// Rettangoli dei tre "pulsanti" inline (File… / Testo… / ★) dentro una
	// riga, da destra: [File…] [Testo…] [★]. Condivisi tra disegno e
	// hit-testing del click, cosi' restano allineati.
	static void ActionRects(BRect frame, BRect& fileR, BRect& textR,
		BRect& starR)
	{
		const float pad = 8, gap = 6, h = 22, starW = 24, btnW = 54;
		float top = frame.top + (frame.Height() - h) / 2;
		float bot = top + h;
		float x = frame.right - pad;
		starR.Set(x - starW, top, x, bot); x -= starW + gap;
		textR.Set(x - btnW, top, x, bot); x -= btnW + gap;
		fileR.Set(x - btnW, top, x, bot);
	}

	virtual void DrawItem(BView* owner, BRect frame, bool /*complete*/)
	{
		rgb_color bgColor;
		if (IsSelected())
			bgColor = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		else
			bgColor = ui_color(B_LIST_BACKGROUND_COLOR);

		owner->SetHighColor(bgColor);
		owner->FillRect(frame);

		// Icona del tipo di dispositivo.
		float iconSize = frame.Height() - 8;
		BRect iconRect(frame.left + 8, frame.top + 4,
			frame.left + 8 + iconSize, frame.bottom - 4);

		// Disegna un cerchio colorato come icona.
		rgb_color iconColor;
		if (fType == "mobile")
			iconColor = (rgb_color){80, 160, 240, 255};
		else if (fType == "desktop")
			iconColor = (rgb_color){100, 200, 120, 255};
		else
			iconColor = (rgb_color){180, 180, 180, 255};

		owner->SetHighColor(iconColor);
		float cx = iconRect.left + iconSize / 2;
		float cy = iconRect.top + iconSize / 2;
		float r = iconSize / 2 - 1;
		owner->FillEllipse(BPoint(cx, cy), r, r);

		// Lettera iniziale nel cerchio.
		owner->SetHighColor(255, 255, 255);
		BFont smallFont(be_bold_font);
		smallFont.SetSize(iconSize * 0.5);
		owner->SetFont(&smallFont);
		char initial[2] = {fName.String()[0], 0};
		float charWidth = owner->StringWidth(initial);
		font_height fh;
		smallFont.GetHeight(&fh);
		owner->DrawString(initial,
			BPoint(cx - charWidth / 2,
				cy + (fh.ascent - fh.descent) / 2));

		// Nome del dispositivo.
		float textLeft = iconRect.right + 10;

		if (IsSelected())
			owner->SetHighColor(ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR));
		else
			owner->SetHighColor(ui_color(B_LIST_ITEM_TEXT_COLOR));

		BFont nameFont(be_bold_font);
		nameFont.SetSize(be_plain_font->Size() + 1);
		owner->SetFont(&nameFont);
		nameFont.GetHeight(&fh);
		owner->DrawString(fName.String(),
			BPoint(textLeft, frame.top + 4 + fh.ascent));

		// Tipo e IP sotto il nome.
		BFont detailFont(be_plain_font);
		detailFont.SetSize(be_plain_font->Size() - 1);
		owner->SetFont(&detailFont);

		rgb_color detailColor;
		if (IsSelected())
			detailColor = ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR);
		else
			detailColor = tint_color(ui_color(B_LIST_ITEM_TEXT_COLOR), 0.7);
		owner->SetHighColor(detailColor);

		// Riga di dettaglio: OS/piattaforma (se noto) · tipo · IP.
		BString detail;
		if (fModel.Length() > 0)
			detail << fModel << " \xc2\xb7 " << fType << " \xc2\xb7 " << fIp;
		else
			detail << fType << " \xc2\xb7 " << fIp;
		detailFont.GetHeight(&fh);
		owner->DrawString(detail.String(),
			BPoint(textLeft, frame.bottom - 4 - fh.descent));

		// Riga selezionata o sotto il mouse: le azioni (File… / Testo… / ★)
		// vivono sulla riga stessa. Altrimenti mostra i marcatori passivi.
		if (fShowActions || IsSelected()) {
			_DrawActions(owner, frame);
		} else {
			// Stella preferito.
			if (fFavorite) {
				owner->SetHighColor((rgb_color){240, 200, 40, 255});
				BFont starFont(be_bold_font);
				starFont.SetSize(14);
				owner->SetFont(&starFont);
				owner->DrawString("\xe2\x98\x85",
					BPoint(frame.right - 20, frame.top + 18));
			}

			// Pallino "contatto prioritario" (viola), a sinistra della
			// stella cosi' i due marcatori non si sovrappongono.
			if (fPriority) {
				owner->SetHighColor((rgb_color){150, 90, 220, 255});
				owner->FillEllipse(BRect(frame.right - 36, frame.top + 8,
					frame.right - 28, frame.top + 16));
			}

			// Badge a foglia se il peer gira la nostra app Haiku.
			if (fHaiku) {
				owner->PushState();
				_DrawLeaf(owner, BRect(frame.right - 21,
					frame.bottom - 20, frame.right - 9,
					frame.bottom - 6));
				owner->PopState();
			}
		}
	}

	virtual void Update(BView* owner, const BFont* /*font*/)
	{
		// Altezza fissa per ogni elemento.
		SetHeight(48);
		SetWidth(owner->Bounds().Width());
	}

	const BString& Name() const { return fName; }

private:
	BString fName;
	BString fType;
	BString fModel; // piattaforma/OS del peer (vuoto se sconosciuto)
	BString fIp;
	// Fingerprint del peer: chiave usata per ritrovare l'item da rimuovere
	// quando il pruning per TTL espelle un dispositivo offline.
	BString fFingerprintId;
	bool fFavorite;
	bool fPriority;
	bool fHaiku;
	bool fShowActions = false; // riga sotto il mouse (azioni inline visibili)

	// Disegna i pulsanti inline sulla riga: File… / Testo… / ★ (toggle
	// preferito). Sfondo chiaro cosi' restano leggibili anche sulla riga
	// selezionata (blu).
	void _DrawActions(BView* owner, BRect frame)
	{
		BRect fileR, textR, starR;
		ActionRects(frame, fileR, textR, starR);
		owner->PushState();
		_DrawButton(owner, fileR, B_TRANSLATE("File…"));
		_DrawButton(owner, textR, B_TRANSLATE("Text…"));

		// Stella toggle: gialla se preferito, grigia altrimenti.
		BFont sf(be_bold_font);
		sf.SetSize(16);
		owner->SetFont(&sf);
		owner->SetHighColor(fFavorite ? (rgb_color){240, 200, 40, 255}
			: (rgb_color){170, 170, 170, 255});
		const char* star = "\xe2\x98\x85";
		float sw = owner->StringWidth(star);
		font_height sfh;
		sf.GetHeight(&sfh);
		owner->DrawString(star, BPoint(starR.left + (starR.Width() - sw) / 2,
			starR.top + (starR.Height() + sfh.ascent - sfh.descent) / 2));
		owner->PopState();
	}

	static void _DrawButton(BView* owner, BRect r, const char* label)
	{
		owner->SetHighColor((rgb_color){255, 255, 255, 255});
		owner->FillRoundRect(r, 4, 4);
		owner->SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		owner->StrokeRoundRect(r, 4, 4);
		owner->SetHighColor((rgb_color){50, 50, 50, 255});
		BFont f(be_plain_font);
		f.SetSize(be_plain_font->Size() - 1);
		owner->SetFont(&f);
		font_height fh;
		f.GetHeight(&fh);
		float lw = owner->StringWidth(label);
		owner->DrawString(label, BPoint(r.left + (r.Width() - lw) / 2,
			r.top + (r.Height() + fh.ascent - fh.descent) / 2));
	}

	// Disegna una piccola foglia (logo Haiku) dentro box: due curve di Bezier
	// che formano il profilo, riempimento verde Haiku, nervatura centrale.
	// Vettoriale: nitida a qualunque dimensione, nessuna dipendenza da font.
	static void _DrawLeaf(BView* owner, BRect box)
	{
		float w = box.Width();
		float h = box.Height();
		BPoint tip(box.right, box.top);      // punta in alto a destra
		BPoint base(box.left, box.bottom);   // base in basso a sinistra

		BShape leaf;
		leaf.MoveTo(tip);
		// Lato superiore: si gonfia verso l'alto-sinistra.
		BPoint up[3] = {
			BPoint(box.left + w * 0.15, box.top),
			BPoint(box.left, box.top + h * 0.35),
			base
		};
		leaf.BezierTo(up);
		// Lato inferiore: si gonfia verso il basso-destra, torna alla punta.
		BPoint down[3] = {
			BPoint(box.right - w * 0.15, box.bottom),
			BPoint(box.right, box.bottom - h * 0.35),
			tip
		};
		leaf.BezierTo(down);
		leaf.Close();

		owner->SetHighColor(106, 190, 69, 255); // verde foglia Haiku
		owner->FillShape(&leaf);

		// Nervatura centrale, dalla base alla punta.
		owner->SetHighColor(60, 130, 45, 255);
		owner->SetPenSize(1);
		owner->StrokeLine(base, tip);
	}
};


// Lista dei dispositivi scoperti: aggiunge il menu contestuale (tasto destro)
// per marcare un peer come preferito o come contatto prioritario. Le voci
// agiscono sulla selezione corrente, come i pulsanti gia' esistenti.
class DeviceListView : public BListView {
public:
	DeviceListView()
		:
		BListView("devices")
	{
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage* msg = Window() ? Window()->CurrentMessage() : nullptr;
		int32 buttons = 0;
		if (msg != nullptr)
			msg->FindInt32("buttons", &buttons);
		if (buttons & B_SECONDARY_MOUSE_BUTTON) {
			int32 index = IndexOf(where);
			DeviceListItem* item
				= dynamic_cast<DeviceListItem*>(ItemAt(index));
			if (item != nullptr) {
				Select(index);
				BPopUpMenu* menu = new BPopUpMenu("device-ctx",
					false, false);
				menu->SetAsyncAutoDestruct(true);
				menu->AddItem(new BMenuItem(item->IsFavorite()
					? B_TRANSLATE("Remove from favorites")
					: B_TRANSLATE("Add to favorites"),
					new BMessage(kMsgToggleFavorite)));
				menu->AddItem(new BMenuItem(item->IsPriority()
					? B_TRANSLATE("Remove from priority contacts")
					: B_TRANSLATE("Add to priority contacts"),
					new BMessage(kMsgTogglePriority)));
				menu->SetTargetForItems(BMessenger(Window()));
				menu->Go(ConvertToScreen(where), true, true, true);
			}
			return;
		}

		// Click primario su un "pulsante" inline della riga sotto il cursore
		// (visibile perche' hover o selezionata): seleziona la riga e lancia
		// l'azione, riusando gli stessi messaggi dei menu.
		int32 index = IndexOf(where);
		if (index >= 0
				&& (index == fHoverIndex || index == CurrentSelection())) {
			BRect fileR, textR, starR;
			DeviceListItem::ActionRects(ItemFrame(index), fileR, textR,
				starR);
			uint32 what = 0;
			if (fileR.Contains(where))
				what = kMsgSendFile;
			else if (textR.Contains(where))
				what = kMsgSendText;
			else if (starR.Contains(where))
				what = kMsgToggleFavorite;
			if (what != 0) {
				Select(index);
				if (Window() != nullptr)
					Window()->PostMessage(what);
				return;
			}
		}
		BListView::MouseDown(where);
	}

	virtual void MessageReceived(BMessage* msg)
	{
		// File trascinati dal Tracker su una riga: risolvi il dispositivo dal
		// punto di rilascio (o dalla selezione) e inoltra alla finestra un
		// messaggio pulito con refs + indice, che poi invia i file.
		if (msg->WasDropped() && msg->HasRef("refs")) {
			int32 idx = IndexOf(ConvertFromScreen(msg->DropPoint()));
			if (idx < 0)
				idx = CurrentSelection();
			if (idx >= 0 && Window() != nullptr) {
				Select(idx);
				BMessage fwd(kMsgDropOnDevice);
				fwd.AddInt32("deviceIndex", idx);
				entry_ref ref;
				for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++)
					fwd.AddRef("refs", &ref);
				Window()->PostMessage(&fwd);
				return;
			}
		}
		BListView::MessageReceived(msg);
	}

	virtual void MouseMoved(BPoint where, uint32 transit,
		const BMessage* drag)
	{
		BListView::MouseMoved(where, transit, drag);
		int32 idx = (transit == B_EXITED_VIEW) ? -1 : IndexOf(where);
		if (idx != fHoverIndex) {
			_SetHover(fHoverIndex, false);
			fHoverIndex = idx;
			_SetHover(fHoverIndex, true);
		}
	}

private:
	void _SetHover(int32 idx, bool on)
	{
		DeviceListItem* it = dynamic_cast<DeviceListItem*>(ItemAt(idx));
		if (it != nullptr) {
			it->SetShowActions(on);
			InvalidateItem(idx);
		}
	}

	int32 fHoverIndex = -1;
};


// --- HeaderView: pannello superiore con nome e stato -----------------------

class HeaderView : public BView {
public:
	HeaderView()
		:
		BView("header", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fIconBitmap(nullptr)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetExplicitMinSize(BSize(350, 70));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 70));

		// Carica l'icona HVIF dall'eseguibile (risorsa BEOS:ICON).
		fIconBitmap = new BBitmap(BRect(0, 0, 31, 31), B_RGBA32);
		app_info info;
		if (be_app->GetAppInfo(&info) == B_OK) {
			BFile file(&info.ref, B_READ_ONLY);
			BResources res(&file);
			size_t size;
			const void* data = res.LoadResource('VICN', "BEOS:ICON",
				&size);
			if (data) {
				BIconUtils::GetVectorIcon(
					static_cast<const uint8*>(data),
					size, fIconBitmap);
			}
		}
	}

	virtual ~HeaderView()
	{
		delete fIconBitmap;
	}

	void SetDeviceName(const char* name) { fDeviceName = name; Invalidate(); }
	void SetStatus(const char* status, bool good = false, bool error = false)
	{
		fStatus = status;
		fStatusGood = good;
		fStatusError = error;
		Invalidate();
	}
	void SetFingerprint(const char* fp) { fFingerprint = fp; Invalidate(); }

	virtual void Draw(BRect /*updateRect*/)
	{
		BRect bounds = Bounds();

		// Sfondo con leggero gradiente.
		rgb_color top = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), 0.95);
		rgb_color bottom = ui_color(B_PANEL_BACKGROUND_COLOR);
		for (float y = bounds.top; y <= bounds.bottom; y++) {
			float t = (y - bounds.top) / (bounds.bottom - bounds.top);
			rgb_color c;
			c.red = (uint8)(top.red + t * (bottom.red - top.red));
			c.green = (uint8)(top.green + t * (bottom.green - top.green));
			c.blue = (uint8)(top.blue + t * (bottom.blue - top.blue));
			c.alpha = 255;
			SetHighColor(c);
			StrokeLine(BPoint(bounds.left, y), BPoint(bounds.right, y));
		}

		float x = 16;
		float y = 20;

		// Icona dell'app.
		float iconSize = 32;
		if (fIconBitmap) {
			SetDrawingMode(B_OP_ALPHA);
			DrawBitmap(fIconBitmap,
				BPoint(x, y + (36 - iconSize) / 2 - 4));
			SetDrawingMode(B_OP_COPY);
		}

		float textX = x + iconSize + 14;

		// Nome dispositivo (grande).
		SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
		BFont nameFont(be_bold_font);
		nameFont.SetSize(16);
		SetFont(&nameFont);
		font_height nfh;
		nameFont.GetHeight(&nfh);
		DrawString(fDeviceName.String(), BPoint(textX, y + nfh.ascent));

		// Stato (sotto il nome).
		rgb_color statusColor;
		if (fStatusGood) {
			statusColor = (rgb_color){60, 180, 100, 255};
		} else if (fStatusError) {
			statusColor = (rgb_color){220, 60, 60, 255};
		} else {
			statusColor = tint_color(
				ui_color(B_PANEL_TEXT_COLOR), 0.7);
		}
		SetHighColor(statusColor);
		BFont statusFont(be_plain_font);
		statusFont.SetSize(11);
		SetFont(&statusFont);
		font_height sfh;
		statusFont.GetHeight(&sfh);
		DrawString(fStatus.String(),
			BPoint(textX, y + nfh.ascent + sfh.ascent + 4));

		// Pallino di stato a destra (verde=pronto, rosso=errore, grigio=neutro):
		// stesso codice colore del testo di stato.
		SetHighColor(statusColor);
		float dotR = 5;
		float dotCx = bounds.right - 18;
		float dotCy = bounds.top + bounds.Height() / 2;
		FillEllipse(BPoint(dotCx, dotCy), dotR, dotR);

		// Linea di separazione in basso.
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), 1.15));
		StrokeLine(BPoint(bounds.left, bounds.bottom),
			BPoint(bounds.right, bounds.bottom));
	}

private:
	BString fDeviceName = "LocalSend";
	BString fStatus;
	BString fFingerprint;
	bool fStatusGood = false;
	bool fStatusError = false;
	BBitmap* fIconBitmap;
};

#endif // _LOCALSEND_GUI_DEVICE_VIEWS_H
