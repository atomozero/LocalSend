#ifndef _LOCALSEND_GUI_TEXT_INPUT_WINDOW_H
#define _LOCALSEND_GUI_TEXT_INPUT_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"

// --- TextInputWindow -------------------------------------------------------

class TextInputWindow : public BWindow {
public:
	TextInputWindow(BWindow* target)
		:
		BWindow(BRect(150, 150, 530, 350), B_TRANSLATE("Send text…"),
			B_TITLED_WINDOW,
			B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
				| B_CLOSE_ON_ESCAPE),
		fTarget(target)
	{
		BStringView* label = new BStringView("hint", B_TRANSLATE("Type the message to send:"));

		fTextView = new BTextView("text");
		fTextView->SetStylable(false);
		fTextView->MakeEditable(true);
		fTextView->SetWordWrap(true);
		BScrollView* scroll = new BScrollView("tscroll", fTextView,
			0, false, true, B_FANCY_BORDER);

		BButton* sendBtn = new BButton(B_TRANSLATE("Send file…"),
			new BMessage(kMsgTextReady));
		BButton* cancelBtn = new BButton(B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(label)
			.Add(scroll, 1.0)
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancelBtn)
				.Add(sendBtn)
			.End()
		.End();

		fTextView->MakeFocus(true);
		CenterIn(target->Frame());
	}

	virtual void MessageReceived(BMessage* msg)
	{
		switch (msg->what) {
			case kMsgTextReady:
			{
				const char* text = fTextView->Text();
				if (text && text[0] != '\0') {
					BMessage fwd(kMsgTextReady);
					fwd.AddString("text", text);
					fTarget->PostMessage(&fwd);
				}
				PostMessage(B_QUIT_REQUESTED);
				break;
			}
			default:
				BWindow::MessageReceived(msg);
		}
	}

private:
	BWindow* fTarget;
	BTextView* fTextView;
};

#endif // _LOCALSEND_GUI_TEXT_INPUT_WINDOW_H
