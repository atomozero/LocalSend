#ifndef _LOCALSEND_GUI_BOARD_WINDOW_H
#define _LOCALSEND_GUI_BOARD_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- BoardWindow -------------------------------------------------------------

inline BString
BoardSizeLabel(int64 size)
{
	BString s;
	if (size >= 1024 * 1024)
		s << (int32)(size / (1024 * 1024)) << " MB";
	else
		s << (int32)(size / 1024) << " KB";
	return s;
}


// Item della bacheca, locale o remoto: icona 32x32 + nome + sottotitolo
// (dimensione; per i remoti anche l'alias del peer). L'icona locale viene
// dal file vero (BNodeInfo), quella remota dal MIME type dei metadati.
// Un item remoto porta con se' tutto quello che serve per chiedere il
// download alla MainWindow (host, fileId, nome, dimensione).
class BoardFileItem : public BListItem {
public:
	// Bacheca locale: path pieno del file condiviso.
	BoardFileItem(const char* path, const char* name)
		:
		fLocal(true),
		fLocalPath(path),
		fName(name),
		fSize(0),
		fIcon(nullptr)
	{
		BEntry entry(path);
		off_t sz = 0;
		if (entry.GetSize(&sz) == B_OK)
			fSize = sz;
		fSubtitle = BoardSizeLabel(fSize);

		entry_ref ref;
		if (entry.GetRef(&ref) == B_OK) {
			BBitmap* bm = new BBitmap(BRect(0, 0, 31, 31), B_RGBA32);
			if (BNodeInfo::GetTrackerIcon(&ref, bm,
					(icon_size)32) == B_OK) {
				fIcon = bm;
			} else
				delete bm;
		}
	}

	// Bacheca remota: metadati dal prepare-download del peer.
	BoardFileItem(const char* host, const char* alias,
		const char* fingerprint, const char* fileId,
		const char* fileName, const char* fileType, int64 size)
		:
		fLocal(false),
		fHost(host),
		fAlias(alias),
		fFingerprint(fingerprint),
		fFileId(fileId),
		fName(fileName),
		fFileType(fileType),
		fSize(size),
		fIcon(_MimeIcon(fileType))
	{
		fSubtitle << fAlias << " \xe2\x80\x94 " << BoardSizeLabel(size);
	}

	virtual ~BoardFileItem()
	{
		delete fIcon;
	}

	bool IsLocal() const { return fLocal; }
	const BString& LocalPath() const { return fLocalPath; }
	const char* Name() const { return fName.String(); }
	const BString& FileType() const { return fFileType; }
	const BBitmap* Icon() const { return fIcon; }

	void FillRequest(BMessage* req) const
	{
		req->AddString("host", fHost);
		req->AddString("alias", fAlias);
		req->AddString("fingerprint", fFingerprint);
		req->AddString("fileId", fFileId);
		req->AddString("fileName", fName);
		req->AddInt64("size", fSize);
	}

	virtual void Update(BView* owner, const BFont* font)
	{
		BListItem::Update(owner, font);
		// Icona 32px + margini: due righe di testo ci stanno comode.
		if (Height() < 40)
			SetHeight(40);
	}

	virtual void DrawItem(BView* owner, BRect frame, bool /*complete*/)
	{
		rgb_color bg = IsSelected()
			? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR)
			: ui_color(B_LIST_BACKGROUND_COLOR);
		owner->SetHighColor(bg);
		owner->SetLowColor(bg);
		owner->FillRect(frame);

		if (fIcon) {
			owner->SetDrawingMode(B_OP_ALPHA);
			owner->DrawBitmap(fIcon, BPoint(frame.left + 5,
				frame.top + (frame.Height() - 31) / 2));
			owner->SetDrawingMode(B_OP_COPY);
		}

		rgb_color text = IsSelected()
			? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR)
			: ui_color(B_LIST_ITEM_TEXT_COLOR);

		float x = frame.left + 5 + 32 + 7;
		BFont font;
		owner->GetFont(&font);
		font_height fh;
		font.GetHeight(&fh);

		owner->SetHighColor(text);
		owner->DrawString(fName.String(),
			BPoint(x, frame.top + 4 + fh.ascent));

		// Sottotitolo: font ridotto e colore attenuato verso lo sfondo.
		BFont small(font);
		small.SetSize(font.Size() * 0.85f);
		owner->SetFont(&small);
		font_height sfh;
		small.GetHeight(&sfh);
		owner->SetHighColor(mix_color(text, bg, 110));
		owner->DrawString(fSubtitle.String(), BPoint(x,
			frame.top + 4 + fh.ascent + fh.descent + 2 + sfh.ascent));
		owner->SetFont(&font);
	}

private:
	// Icona vettoriale dal MIME database: tipo esatto, poi supertipo,
	// poi il generico application/octet-stream.
	static BBitmap* _MimeIcon(const char* type)
	{
		auto tryType = [](const char* t) -> BBitmap* {
			if (t == nullptr || *t == '\0')
				return nullptr;
			BMimeType mt(t);
			uint8* data = nullptr;
			size_t size = 0;
			if (mt.GetIcon(&data, &size) != B_OK || data == nullptr)
				return nullptr;
			BBitmap* bm = new BBitmap(BRect(0, 0, 31, 31), B_RGBA32);
			if (BIconUtils::GetVectorIcon(data, size, bm) != B_OK) {
				delete bm;
				free(data);
				return nullptr;
			}
			free(data);
			return bm;
		};

		BBitmap* bm = tryType(type);
		if (bm == nullptr && type != nullptr && *type != '\0') {
			BMimeType mt(type);
			BMimeType super;
			if (mt.GetSupertype(&super) == B_OK)
				bm = tryType(super.Type());
		}
		if (bm == nullptr)
			bm = tryType("application/octet-stream");
		return bm;
	}

	bool fLocal;
	BString fLocalPath;   // solo locale
	BString fHost;        // solo remoto
	BString fAlias;
	BString fFingerprint;
	BString fFileId;
	BString fName;
	BString fFileType;
	BString fSubtitle;
	int64 fSize;
	BBitmap* fIcon;
};


// Lista "La mia bacheca": i file si trascinano fuori come veri entry_ref
// (Tracker li copia da solo); tasto destro per Apri / Rimuovi.
class MyBoardListView : public BListView {
public:
	MyBoardListView()
		:
		BListView("myboard")
	{
	}

	virtual bool InitiateDrag(BPoint, int32 index, bool)
	{
		BoardFileItem* item
			= dynamic_cast<BoardFileItem*>(ItemAt(index));
		if (item == nullptr || item->LocalPath().IsEmpty())
			return false;
		entry_ref ref;
		if (get_ref_for_path(item->LocalPath().String(), &ref) != B_OK)
			return false;

		BMessage drag(B_SIMPLE_DATA);
		drag.AddRef("refs", &ref);
		drag.AddString("be:clip_name", item->Name());
		if (item->Icon() != nullptr) {
			DragMessage(&drag, new BBitmap(*item->Icon()),
				B_OP_ALPHA, BPoint(16, 16));
		} else
			DragMessage(&drag, ItemFrame(index));
		return true;
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage* msg = Window() ? Window()->CurrentMessage() : nullptr;
		int32 buttons = 0;
		if (msg != nullptr)
			msg->FindInt32("buttons", &buttons);
		if (buttons & B_SECONDARY_MOUSE_BUTTON) {
			int32 index = IndexOf(where);
			if (index >= 0
				&& dynamic_cast<BoardFileItem*>(ItemAt(index))) {
				Select(index);
				BPopUpMenu* menu = new BPopUpMenu("board-ctx",
					false, false);
				menu->SetAsyncAutoDestruct(true);
				menu->AddItem(new BMenuItem(B_TRANSLATE("Open"),
					new BMessage(kMsgBoardOpenLocal)));
				menu->AddItem(new BMenuItem(B_TRANSLATE("Remove from board"),
					new BMessage(kMsgBoardRemove)));
				menu->SetTargetForItems(BMessenger(Window()));
				menu->Go(ConvertToScreen(where), true, true, true);
			}
			return;
		}
		BListView::MouseDown(where);
	}
};


// Lista "Dalla cerchia": drag negoziato (B_COPY_TARGET) — trascini il file
// su una cartella di Tracker, Tracker risponde con la destinazione e il
// download parte direttamente li'. Tasto destro: Scarica / Scarica e apri.
class RemoteBoardListView : public BListView {
public:
	RemoteBoardListView()
		:
		BListView("remoteboard")
	{
	}

	virtual bool InitiateDrag(BPoint, int32 index, bool)
	{
		BoardFileItem* item
			= dynamic_cast<BoardFileItem*>(ItemAt(index));
		if (item == nullptr || item->IsLocal())
			return false;

		// Ricorda cosa stiamo trascinando: la risposta B_COPY_TARGET
		// di Tracker non riporta i nostri campi (un drag alla volta).
		fPending = BMessage(kMsgBoardDownload);
		item->FillRequest(&fPending);

		BMessage drag(B_SIMPLE_DATA);
		drag.AddInt32("be:actions", B_COPY_TARGET);
		drag.AddString("be:types", B_FILE_MIME_TYPE);
		if (item->FileType().Length() > 0)
			drag.AddString("be:filetypes", item->FileType());
		drag.AddString("be:clip_name", item->Name());
		if (item->Icon() != nullptr) {
			DragMessage(&drag, new BBitmap(*item->Icon()),
				B_OP_ALPHA, BPoint(16, 16));
		} else
			DragMessage(&drag, ItemFrame(index));
		return true;
	}

	virtual void MessageReceived(BMessage* msg)
	{
		if (msg->what == B_COPY_TARGET) {
			// Risposta di Tracker al drag negoziato: directory (e nome)
			// di destinazione. Completa la richiesta e passala alla
			// BoardWindow, che la inoltra alla MainWindow.
			entry_ref dirRef;
			if (msg->FindRef("directory", &dirRef) == B_OK
					&& fPending.HasString("host")) {
				BPath dir(&dirRef);
				const char* name = nullptr;
				msg->FindString("name", &name);
				BMessage req(fPending);
				if (dir.InitCheck() == B_OK)
					req.AddString("destdir", dir.Path());
				if (name != nullptr)
					req.AddString("destname", name);
				Window()->PostMessage(&req);
			}
			return;
		}
		BListView::MessageReceived(msg);
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage* msg = Window() ? Window()->CurrentMessage() : nullptr;
		int32 buttons = 0;
		if (msg != nullptr)
			msg->FindInt32("buttons", &buttons);
		if (buttons & B_SECONDARY_MOUSE_BUTTON) {
			int32 index = IndexOf(where);
			BoardFileItem* item
				= dynamic_cast<BoardFileItem*>(ItemAt(index));
			if (item != nullptr && !item->IsLocal()) {
				Select(index);
				BPopUpMenu* menu = new BPopUpMenu("board-ctx",
					false, false);
				menu->SetAsyncAutoDestruct(true);
				menu->AddItem(new BMenuItem(B_TRANSLATE("Download"),
					new BMessage(kMsgBoardDownload)));
				menu->AddItem(new BMenuItem(B_TRANSLATE("Download and open"),
					new BMessage(kMsgBoardDownloadOpen)));
				menu->SetTargetForItems(BMessenger(Window()));
				menu->Go(ConvertToScreen(where), true, true, true);
			}
			return;
		}
		BListView::MouseDown(where);
	}

private:
	BMessage fPending;
};


// Finestra Bacheca: sopra i file pubblicati da questo dispositivo, sotto
// quelli in bacheca sui peer della LAN. Nessun accesso alle strutture della
// MainWindow: riceve snapshot completi via kMsgBoardDataChanged e le rimanda
// le azioni (aggiungi/svuota/scarica) via BMessenger.
class BoardWindow : public BWindow {
public:
	BoardWindow(BMessenger target)
		:
		BWindow(BRect(160, 160, 600, 600), B_TRANSLATE("Board"), B_TITLED_WINDOW,
			B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fTarget(target)
	{
		auto MakeLabel = [](const char* text) {
			BStringView* sv = new BStringView("", text);
			sv->SetFont(be_bold_font);
			return sv;
		};

		fMyList = new MyBoardListView();
		// Doppio click su un file locale = aprilo.
		fMyList->SetInvocationMessage(new BMessage(kMsgBoardOpenLocal));
		BScrollView* myScroll = new BScrollView("myscroll", fMyList,
			0, false, true, B_FANCY_BORDER);

		fRemoteList = new RemoteBoardListView();
		// Doppio click su un file remoto = scaricalo.
		fRemoteList->SetInvocationMessage(
			new BMessage(kMsgBoardDownload));
		BScrollView* remScroll = new BScrollView("remscroll", fRemoteList,
			0, false, true, B_FANCY_BORDER);

		BButton* addBtn = new BButton(B_TRANSLATE("Add files…"),
			new BMessage(kMsgBoardPickFiles));
		BButton* clearBtn = new BButton(B_TRANSLATE("Clear board"),
			new BMessage(kMsgStopShare));
		BButton* dlAllBtn = new BButton(B_TRANSLATE("Download all"),
			new BMessage(kMsgBoardDownloadAll));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(MakeLabel(B_TRANSLATE("My board")))
			.Add(myScroll, 1.0)
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(addBtn)
				.Add(clearBtn)
				.AddGlue()
			.End()
			.AddStrut(B_USE_ITEM_SPACING)
			.Add(MakeLabel(B_TRANSLATE("From the circle")))
			.Add(remScroll, 1.0)
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(dlAllBtn)
				.AddGlue()
			.End()
		.End();

		SetSizeLimits(340, B_SIZE_UNLIMITED, 320, B_SIZE_UNLIMITED);
	}

	virtual void MessageReceived(BMessage* msg)
	{
		switch (msg->what) {
			case kMsgShowBoard:
				// Gia' aperta: portala solo in primo piano.
				Activate(true);
				break;

			case kMsgBoardDataChanged:
				_Rebuild(msg);
				break;

			case kMsgBoardDownload:
			{
				// Richiesta gia' completa (drag negoziato): inoltrala.
				if (msg->HasString("host")) {
					fTarget.SendMessage(msg);
					break;
				}
				// Invocazione (doppio click / menu) della lista remota.
				int32 sel = fRemoteList->CurrentSelection();
				BoardFileItem* item = dynamic_cast<BoardFileItem*>(
					fRemoteList->ItemAt(sel));
				if (item && !item->IsLocal())
					_RequestDownload(item, false);
				break;
			}

			case kMsgBoardDownloadOpen:
			{
				int32 sel = fRemoteList->CurrentSelection();
				BoardFileItem* item = dynamic_cast<BoardFileItem*>(
					fRemoteList->ItemAt(sel));
				if (item && !item->IsLocal())
					_RequestDownload(item, true);
				break;
			}

			case kMsgBoardDownloadAll:
			{
				for (int32 i = 0; i < fRemoteList->CountItems(); i++) {
					BoardFileItem* item = dynamic_cast<BoardFileItem*>(
						fRemoteList->ItemAt(i));
					if (item && !item->IsLocal())
						_RequestDownload(item, false);
				}
				break;
			}

			case kMsgBoardOpenLocal:
			{
				// Doppio click / "Apri" sulla lista locale.
				int32 sel = fMyList->CurrentSelection();
				BoardFileItem* item = dynamic_cast<BoardFileItem*>(
					fMyList->ItemAt(sel));
				if (item && !item->LocalPath().IsEmpty()) {
					entry_ref ref;
					if (get_ref_for_path(item->LocalPath().String(),
							&ref) == B_OK)
						be_roster->Launch(&ref);
				}
				break;
			}

			case kMsgBoardRemove:
			{
				int32 sel = fMyList->CurrentSelection();
				BoardFileItem* item = dynamic_cast<BoardFileItem*>(
					fMyList->ItemAt(sel));
				if (item && !item->LocalPath().IsEmpty()) {
					BMessage req(kMsgBoardRemove);
					req.AddString("path", item->LocalPath());
					fTarget.SendMessage(&req);
				}
				break;
			}

			case kMsgBoardPickFiles:
			case kMsgStopShare:
				// Azioni sulla bacheca locale: le esegue la MainWindow.
				fTarget.SendMessage(msg->what);
				break;

			default:
				BWindow::MessageReceived(msg);
		}
	}

private:
	void _RequestDownload(BoardFileItem* item, bool openAfter)
	{
		BMessage req(kMsgBoardDownload);
		item->FillRequest(&req);
		if (openAfter)
			req.AddBool("open", true);
		fTarget.SendMessage(&req);
	}

	void _Rebuild(BMessage* msg)
	{
		while (fMyList->CountItems() > 0)
			delete fMyList->RemoveItem((int32)0);
		while (fRemoteList->CountItems() > 0)
			delete fRemoteList->RemoveItem((int32)0);

		for (int32 i = 0; ; i++) {
			const char* name = nullptr;
			if (msg->FindString("my", i, &name) != B_OK)
				break;
			const char* path = nullptr;
			msg->FindString("mypath", i, &path);
			fMyList->AddItem(new BoardFileItem(path ? path : "",
				name ? name : "?"));
		}
		if (fMyList->CountItems() == 0)
			fMyList->AddItem(new BStringItem(B_TRANSLATE("Board is empty")));

		for (int32 i = 0; ; i++) {
			const char* fname = nullptr;
			if (msg->FindString("rname", i, &fname) != B_OK)
				break;
			const char* alias = nullptr;
			const char* host = nullptr;
			const char* fp = nullptr;
			const char* id = nullptr;
			const char* type = nullptr;
			msg->FindString("ralias", i, &alias);
			msg->FindString("rhost", i, &host);
			msg->FindString("rfp", i, &fp);
			msg->FindString("rid", i, &id);
			msg->FindString("rtype", i, &type);
			int64 sz = 0;
			msg->FindInt64("rsize", i, &sz);

			fRemoteList->AddItem(new BoardFileItem(
				host ? host : "", alias ? alias : "?",
				fp ? fp : "", id ? id : "",
				fname ? fname : "?", type ? type : "", sz));
		}
		if (fRemoteList->CountItems() == 0)
			fRemoteList->AddItem(new BStringItem(B_TRANSLATE("Board is empty")));
	}

	BMessenger fTarget;
	BListView* fMyList;
	BListView* fRemoteList;
};

#endif // _LOCALSEND_GUI_BOARD_WINDOW_H
