#ifndef _LOCALSEND_GUI_LOCAL_SEND_APP_H
#define _LOCALSEND_GUI_LOCAL_SEND_APP_H

#include "app/gui/MainWindow.h"

class LocalSendApp : public BApplication {
public:
	LocalSendApp();
	virtual ~LocalSendApp();
	virtual void ReadyToRun();
	virtual void ArgvReceived(int32 argc, char** argv);
	virtual void RefsReceived(BMessage* msg);
	virtual void MessageReceived(BMessage* msg);
	virtual bool QuitRequested();
	virtual BHandler* ResolveSpecifier(BMessage* msg, int32 index,
		BMessage* specifier, int32 what, const char* property);
	virtual status_t GetSupportedSuites(BMessage* data);

	// Settato da main() prima di Run() quando l'app e' lanciata con
	// --background (es. dall'autostart al login): la finestra parte
	// nascosta, solo il replicant Deskbar e' visibile.
	void SetStartHidden(bool v) { fStartHidden = v; }

private:
	// Ritrasmette lo stato corrente (bacheca + peer) a tutti i replicant
	// iscritti; rimuove chi non e' piu' raggiungibile.
	void _BroadcastState();

	// Comando di scripting su una nostra proprieta': lo passa alla finestra
	// (che ha impostazioni, dispositivi e bacheca) e risponde al mittente.
	// False se il messaggio non e' per noi.
	bool _HandleScripting(BMessage* msg);

	AppSettings fSettings;
	DeviceInfo fInfo;
	TlsIdentity fTls;
	MulticastAnnouncer* fAnnouncer;
	MainWindow* fWindow;
	// Messenger verso la window: la callback dell'announcer (thread separato)
	// smista i peer di qui. A differenza del puntatore raw, una SendMessage a
	// un looper morto (window distrutta in chiusura) fallisce senza crash.
	BMessenger fWindowMsgr;
	bool fStartHidden = false;

	// Canale replicant (Fase 0): iscritti via kMsgReplicantSubscribe e
	// ultimo snapshot noto di bacheca/peer, inviato con kMsgBoardUpdate.
	std::vector<BMessenger> fSubscribers;
	int32 fBoardRev = 0;
	int32 fBoardCount = 0;
	bool fBoardActive = false;
	int32 fPeersOnline = 0;
	int32 fFavsOnline = 0;
};

#endif // _LOCALSEND_GUI_LOCAL_SEND_APP_H
