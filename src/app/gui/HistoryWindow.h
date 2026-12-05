#ifndef _LOCALSEND_GUI_HISTORY_WINDOW_H
#define _LOCALSEND_GUI_HISTORY_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- HistoryListItem -------------------------------------------------------

class HistoryListItem : public BListItem {
public:
	HistoryListItem(const HistoryEntry& entry)
		:
		BListItem(),
		fSent(entry.sent),
		fFileName(entry.fileName.c_str()),
		fPeer(entry.peer.c_str()),
		fDate(entry.date.c_str()),
		fSize(entry.size)
	{
	}

	virtual void DrawItem(BView* owner, BRect frame, bool)
	{
		rgb_color bg = IsSelected()
			? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR)
			: ui_color(B_LIST_BACKGROUND_COLOR);
		owner->SetHighColor(bg);
		owner->FillRect(frame);

		// Freccia colorata.
		float x = frame.left + 8;
		rgb_color arrow = fSent
			? (rgb_color){60, 160, 240, 255}
			: (rgb_color){80, 200, 100, 255};
		owner->SetHighColor(arrow);
		BFont arrowFont(be_bold_font);
		arrowFont.SetSize(14);
		owner->SetFont(&arrowFont);
		owner->DrawString(fSent ? "\xe2\x86\x91" : "\xe2\x86\x93",
			BPoint(x, frame.top + 18));

		float textX = x + 20;

		// Nome file (grassetto).
		rgb_color textColor = IsSelected()
			? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR)
			: ui_color(B_LIST_ITEM_TEXT_COLOR);
		owner->SetHighColor(textColor);
		BFont nameFont(be_bold_font);
		nameFont.SetSize(be_plain_font->Size());
		owner->SetFont(&nameFont);
		font_height fh;
		nameFont.GetHeight(&fh);
		owner->DrawString(fFileName.String(),
			BPoint(textX, frame.top + 4 + fh.ascent));

		// Dettagli: peer, dimensione, data.
		BFont detailFont(be_plain_font);
		detailFont.SetSize(be_plain_font->Size() - 1);
		owner->SetFont(&detailFont);
		rgb_color detailColor = IsSelected()
			? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR)
			: tint_color(ui_color(B_LIST_ITEM_TEXT_COLOR), 0.7);
		owner->SetHighColor(detailColor);

		BString detail;
		detail << fPeer << " \xe2\x80\xa2 ";
		if (fSize >= 1024 * 1024)
			detail << (int)(fSize / (1024 * 1024)) << " MB";
		else
			detail << (int)(fSize / 1024) << " KB";
		detail << " \xe2\x80\xa2 " << fDate;

		detailFont.GetHeight(&fh);
		owner->DrawString(detail.String(),
			BPoint(textX, frame.bottom - 4 - fh.descent));
	}

	virtual void Update(BView* owner, const BFont*)
	{
		SetHeight(40);
		SetWidth(owner->Bounds().Width());
	}

private:
	bool fSent;
	BString fFileName;
	BString fPeer;
	BString fDate;
	long long fSize;
};


// --- HistoryWindow ---------------------------------------------------------

// File ricevuti (upload o bacheca) dopo 'since': query BFS sull'attributo
// indicizzato LocalSend:sender, su ogni volume che supporta le query. Dal
// piu' recente, al massimo 'limit'.
inline std::vector<HistoryEntry>
ReceivedFilesQuery(time_t since, size_t limit)
{
	std::vector<std::pair<time_t, HistoryEntry>> found;
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (!volume.KnowsQuery())
			continue;
		BQuery query;
		query.SetVolume(&volume);
		BString predicate;
		predicate << "(" << kAttrSender << "==\"*\")";
		query.SetPredicate(predicate.String());
		if (query.Fetch() != B_OK)
			continue;
		entry_ref ref;
		while (query.GetNextRef(&ref) == B_OK) {
			BNode node(&ref);
			BEntry entry(&ref);
			if (node.InitCheck() != B_OK)
				continue;
			time_t received = 0;
			if (node.ReadAttr(kAttrReceived, B_TIME_TYPE, 0, &received,
					sizeof(received)) != sizeof(received)
					|| received <= since)
				continue;
			BString sender;
			node.ReadAttrString(kAttrSender, &sender);
			off_t size = 0;
			entry.GetSize(&size);
			BPath path(&ref);
			HistoryEntry e;
			e.sent = false;
			e.fileName = ref.name;
			e.peer = sender.String();
			e.date = HistoryDate(received);
			e.size = size;
			e.path = path.Path() != NULL ? path.Path() : "";
			found.push_back({received, e});
		}
	}
	std::sort(found.begin(), found.end(),
		[](const auto& x, const auto& y) { return x.first > y.first; });
	std::vector<HistoryEntry> out;
	for (size_t i = 0; i < found.size() && i < limit; i++)
		out.push_back(found[i].second);
	return out;
}


class HistoryWindow : public BWindow {
public:
	// 'history' e' una copia: la cronologia vera vive nella MainWindow
	// (suo thread); "Svuota" la chiede a 'target'.
	HistoryWindow(const TransferHistory& history, BMessenger target,
		BWindow* parent)
		:
		BWindow(BRect(120, 120, 530, 430), B_TRANSLATE("History"),
			B_TITLED_WINDOW,
			B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fTarget(target)
	{
		fList = new BListView("history");
		fList->SetInvocationMessage(new BMessage(kMsgHistoryOpen));
		BScrollView* scroll = new BScrollView("hscroll", fList,
			0, false, true, B_NO_BORDER);

		BButton* clearBtn = new BButton(B_TRANSLATE("Clear history"),
			new BMessage(kMsgClearHistory));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(scroll, 1.0)
			.AddGroup(B_HORIZONTAL)
				.Add(clearBtn)
				.AddGlue()
			.End()
		.End();

		PopulateList(history);
		CenterIn(parent->Frame());
	}

	virtual void MessageReceived(BMessage* msg)
	{
		switch (msg->what) {
			case kMsgClearHistory:
				fTarget.SendMessage(kMsgClearHistory);
				while (fList->CountItems() > 0)
					delete fList->RemoveItem((int32)0);
				fPaths.clear();
				break;
			case kMsgHistoryOpen:
			{
				// Doppio click su un file ricevuto: aprilo.
				int32 sel = fList->CurrentSelection();
				if (sel < 0 || sel >= (int32)fPaths.size()
						|| fPaths[sel].empty())
					break;
				entry_ref ref;
				if (get_ref_for_path(fPaths[sel].c_str(), &ref) == B_OK)
					be_roster->Launch(&ref);
				break;
			}
			default:
				BWindow::MessageReceived(msg);
		}
	}

private:
	void PopulateList(const TransferHistory& history)
	{
		// Voci salvate + file ricevuti dalla query, dal piu' recente.
		std::vector<HistoryEntry> all = history.entries;
		std::vector<HistoryEntry> received
			= ReceivedFilesQuery(history.clearedAt, 500);
		all.insert(all.end(), received.begin(), received.end());
		std::stable_sort(all.begin(), all.end(),
			[](const HistoryEntry& x, const HistoryEntry& y) {
				return x.date > y.date;
			});
		for (const auto& e : all) {
			fList->AddItem(new HistoryListItem(e));
			fPaths.push_back(e.path);
		}
	}

	BMessenger fTarget;
	BListView* fList;
	std::vector<std::string> fPaths; // per riga: file da aprire (o vuoto)
};

#endif // _LOCALSEND_GUI_HISTORY_WINDOW_H
