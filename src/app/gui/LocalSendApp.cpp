// Applicazione: identita', faro multicast, replicant e scripting.

#include "app/gui/LocalSendApp.h"


// --- Scripting (hey) ----------------------------------------------------------
//
//   hey LocalSend get Alias
//   hey LocalSend set Alias to "Ufficio"
//   hey LocalSend count Device
//   hey LocalSend get Device 0            (o Device "Nome")
//   hey LocalSend do Device "Nome" with path=/boot/home/foto.png
//   hey LocalSend do Device 0 with text="ciao"
//   hey LocalSend count Board
//   hey LocalSend do Board with path=/boot/home/doc.pdf

static const char* kScriptSuite = "suite/vnd.LocalSend-app";

static property_info kScriptProperties[] = {
	{ "Alias", { B_GET_PROPERTY, B_SET_PROPERTY, 0 },
		{ B_DIRECT_SPECIFIER, 0 },
		"Nome con cui questo dispositivo si annuncia.", 0,
		{ B_STRING_TYPE }, {}, {} },
	{ "Device", { B_COUNT_PROPERTIES, 0 },
		{ B_DIRECT_SPECIFIER, 0 },
		"Numero di dispositivi trovati in rete.", 0, { B_INT32_TYPE }, {}, {} },
	{ "Device", { B_GET_PROPERTY, 0 },
		{ B_INDEX_SPECIFIER, B_NAME_SPECIFIER, 0 },
		"Descrizione di un dispositivo (alias, host, porta, fingerprint).",
		0, { B_STRING_TYPE }, {}, {} },
	{ "Device", { B_EXECUTE_PROPERTY, 0 },
		{ B_INDEX_SPECIFIER, B_NAME_SPECIFIER, 0 },
		"Invia al dispositivo i file nei campi \"path\" (o \"refs\"), "
		"oppure il messaggio nel campo \"text\".", 0, {}, {}, {} },
	{ "Board", { B_COUNT_PROPERTIES, 0 },
		{ B_DIRECT_SPECIFIER, 0 },
		"Numero di file in bacheca.", 0, { B_INT32_TYPE }, {}, {} },
	{ "Board", { B_EXECUTE_PROPERTY, 0 },
		{ B_DIRECT_SPECIFIER, 0 },
		"Pubblica in bacheca i file nei campi \"path\" (o \"refs\").", 0,
		{}, {}, {} },
	{ NULL, {}, {}, NULL, 0, {}, {}, {} }
};


LocalSendApp::LocalSendApp()
	:
	BApplication("application/x-vnd.LocalSend"),
	fAnnouncer(nullptr),
	fWindow(nullptr)
{
	// Migrazione dalla 1.5.3 e precedenti: i file di stato stavano nella
	// cartella corrente, ora in ~/config/settings/LocalSend.
	static const char* kLegacy[][2] = {
		{"localsend_settings", kSettingsFile},
		{"localsend_history", kHistoryFile},
		{"localsend_favorites", kFavoritesFile},
		{"localsend_priority", kPriorityFile},
		{"localsend_board_seen", kBoardSeenFile},
	};
	for (const auto& entry : kLegacy)
		MigrateLegacyFile(entry[0], entry[1]);

	// Primo avvio (nessun file settings): assegna un nome a tema Haiku/BeOS
	// e persistilo subito, cosi' resta stabile ai riavvii successivi.
	if (!fSettings.Load(SettingsPath(kSettingsFile))) {
		fSettings.alias = GenerateRandomAlias();
		fSettings.Save(SettingsPath(kSettingsFile));
	}
	// Il vecchio default relativo "./ricevuti" (mai cambiato dall'utente)
	// dipendeva dalla CWD: al boot/Deskbar i file finivano in posti
	// imprevedibili. Spostalo sulla cartella Downloads standard della home.
	if (fSettings.destDir == "./ricevuti")
		fSettings.destDir = "Downloads";
	// Rendi assoluto qualunque percorso relativo, risolvendolo contro la HOME
	// (non la CWD), e persistilo cosi' Impostazioni mostra dove vanno i file.
	if (!fSettings.destDir.empty() && fSettings.destDir[0] != '/') {
		std::string rel = fSettings.destDir;
		if (rel.rfind("./", 0) == 0)
			rel = rel.substr(2);
		BPath home;
		if (find_directory(B_USER_DIRECTORY, &home) == B_OK
				&& home.Path() != NULL) {
			fSettings.destDir = std::string(home.Path()) + "/" + rel;
			fSettings.Save(SettingsPath(kSettingsFile));
		}
	}
	// Identita' TLS persistente: il fingerprint resta lo stesso tra un
	// avvio e l'altro, cosi' preferiti e contatti prioritari degli altri
	// peer continuano a riconoscerci.
	fTls = LoadOrCreateTls(SettingsPath(kTlsKeyFile),
		SettingsPath(kTlsCertFile), "localsend");
	// Lo stesso certificato fa da certificato client (mTLS) verso i peer.
	SocketHttpClient::SetClientIdentity(fTls.ctx);

	fInfo.alias = fSettings.alias;
	fInfo.port = fSettings.port;
	fInfo.fingerprint = fTls.fingerprint;
	fInfo.protocol = "https";
}


LocalSendApp::~LocalSendApp()
{
	delete fAnnouncer;
	FreeTlsIdentity(fTls);
}


bool
LocalSendApp::QuitRequested()
{
	// Ferma il faro PRIMA che la finestra venga distrutta: il thread
	// dell'announcer invoca una callback che tocca fWindow, quindi va
	// spento (join) mentre la window e' ancora viva, per evitare la
	// dereferenziazione di un puntatore penzolante in chiusura.
	stop_watching_network(this);
	if (fAnnouncer != nullptr)
		fAnnouncer->Stop();
	return BApplication::QuitRequested();
}


void
LocalSendApp::ReadyToRun()
{
	if (!fTls.ctx) {
		BAlert* alert = new BAlert("Errore",
			B_TRANSLATE("Cannot create TLS certificate."),
			B_TRANSLATE("Quit"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go();
		PostMessage(B_QUIT_REQUESTED);
		return;
	}

	fWindow = new MainWindow(&fInfo, &fSettings);
	fWindowMsgr = BMessenger(fWindow);
	fWindow->StartServer(fTls.ctx);
	// In modalita' --background partiamo con la finestra nascosta:
	// solo l'icona del replicant e' visibile, il server di ricezione
	// e' attivo, l'utente apre la GUI cliccando il replicant.
	if (fStartHidden)
		fWindow->Hide();
	fWindow->Show();

	fAnnouncer = new MulticastAnnouncer(fInfo);
	// Callback dal thread dell'announcer: impacchetta il peer e lo INOLTRA
	// alla window via BMessenger, invece di chiamarla direttamente col
	// puntatore raw. Cosi', se la window e' stata distrutta in chiusura,
	// la SendMessage fallisce senza crash invece di dereferenziare memoria
	// liberata. AddDevice gira quindi sul looper della window.
	fAnnouncer->SetPeerHeardCallback(
		[this](const MulticastAnnouncer::Peer& p) {
			if (!fWindowMsgr.IsValid())
				return;
			BMessage m(kMsgPeerHeard);
			m.AddString("alias", p.alias.c_str());
			m.AddString("host", p.host.c_str());
			m.AddInt32("port", p.port);
			m.AddString("deviceType", p.deviceType.c_str());
			m.AddString("deviceModel", p.deviceModel.c_str());
			m.AddString("fingerprint", p.fingerprint.c_str());
			m.AddInt32("boardRev", p.boardRev);
			m.AddBool("haiku", p.isHaiku);
			fWindowMsgr.SendMessage(&m);
		});
	fAnnouncer->Start();

	// Cambi di rete (interfaccia aggiunta/rimossa, nuovo indirizzo, cavo o
	// Wi-Fi ricollegati): arrivano come B_NETWORK_MONITOR, vedi
	// MessageReceived. Senza, dopo un cambio di rete il socket multicast
	// poteva restare agganciato all'interfaccia vecchia.
	start_watching_network(B_WATCH_NETWORK_INTERFACE_CHANGES
		| B_WATCH_NETWORK_LINK_CHANGES, this);

	// Ripristino del replicant Deskbar: la Deskbar non sempre rigenera lo
	// shelf al reboot, quindi se l'utente l'aveva installato (flag in
	// settings) e ora manca, lo reinstalliamo silenziosamente. Errori
	// non bloccanti: solo log su stderr.
	if (fSettings.deskbarItem && !LocalSend::IsDeskbarItemInstalled()) {
		status_t err = LocalSend::InstallDeskbarItem();
		if (err != B_OK) {
			fprintf(stderr, "[deskbar] auto-restore fallito: %s (%ld)\n",
				strerror(err), (long)err);
		}
	}
}


void
LocalSendApp::ArgvReceived(int32 argc, char** argv)
{
	std::vector<std::string> paths;
	for (int32 i = 1; i < argc; i++) {
		// Ignora le opzioni (iniziano con --).
		if (argv[i][0] == '-' && argv[i][1] == '-')
			continue;
		paths.push_back(argv[i]);
	}
	if (!paths.empty() && fWindow) {
		if (fWindow->LockLooper()) {
			fWindow->AddPendingFiles(paths);
			fWindow->UnlockLooper();
		}
	}
}


void
LocalSendApp::_BroadcastState()
{
	BMessage upd(kMsgBoardUpdate);
	upd.AddInt32("rev", fBoardRev);
	upd.AddInt32("count", fBoardCount);
	upd.AddBool("active", fBoardActive);
	upd.AddInt32("peers", fPeersOnline);
	upd.AddInt32("favonline", fFavsOnline);

	// Chi non risponde piu' (es. Tracker riavviato senza ripristinare il
	// replicant) esce dalla lista: nessun retry, si re-iscrivera' da solo.
	for (auto it = fSubscribers.begin(); it != fSubscribers.end();) {
		if (it->SendMessage(&upd) != B_OK)
			it = fSubscribers.erase(it);
		else
			++it;
	}
}


BHandler*
LocalSendApp::ResolveSpecifier(BMessage* msg, int32 index,
	BMessage* specifier, int32 what, const char* property)
{
	BPropertyInfo info(kScriptProperties);
	if (info.FindMatch(msg, index, specifier, what, property) >= 0)
		return this;
	return BApplication::ResolveSpecifier(msg, index, specifier, what,
		property);
}


status_t
LocalSendApp::GetSupportedSuites(BMessage* data)
{
	data->AddString("suites", kScriptSuite);
	BPropertyInfo info(kScriptProperties);
	data->AddFlat("messages", &info);
	return BApplication::GetSupportedSuites(data);
}


bool
LocalSendApp::_HandleScripting(BMessage* msg)
{
	int32 index;
	BMessage specifier;
	int32 form;
	const char* property;
	if (msg->GetCurrentSpecifier(&index, &specifier, &form, &property)
			!= B_OK)
		return false;
	BPropertyInfo info(kScriptProperties);
	if (info.FindMatch(msg, index, &specifier, form, property) < 0)
		return false;

	// Richiesta in forma semplice: la finestra non deve rifare il parsing
	// degli specifier.
	BMessage request(kMsgScript);
	request.AddInt32("verb", static_cast<int32>(msg->what));
	request.AddString("property", property);
	int32 targetIndex;
	const char* targetName;
	if (form == B_INDEX_SPECIFIER
			&& specifier.FindInt32("index", &targetIndex) == B_OK)
		request.AddInt32("index", targetIndex);
	else if (form == B_NAME_SPECIFIER
			&& specifier.FindString("name", &targetName) == B_OK)
		request.AddString("name", targetName);
	const char* str;
	if (msg->FindString("data", &str) == B_OK)
		request.AddString("data", str);
	if (msg->FindString("text", &str) == B_OK)
		request.AddString("text", str);
	for (int32 i = 0; msg->FindString("path", i, &str) == B_OK; i++)
		request.AddString("path", str);
	entry_ref ref;
	for (int32 i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
		BPath path(&ref);
		if (path.InitCheck() == B_OK)
			request.AddString("path", path.Path());
	}

	// Timeout: se la finestra e' occupata (es. un BAlert modale) la
	// richiesta fallisce invece di bloccare l'app.
	BMessage reply(B_REPLY);
	if (fWindowMsgr.SendMessage(&request, &reply, 3000000, 3000000)
			!= B_OK) {
		reply.MakeEmpty();
		reply.what = B_REPLY;
		reply.AddInt32("error", B_TIMED_OUT);
	}
	msg->SendReply(&reply);
	return true;
}


void
LocalSendApp::MessageReceived(BMessage* msg)
{
	switch (msg->what) {
		case B_GET_PROPERTY:
		case B_SET_PROPERTY:
		case B_COUNT_PROPERTIES:
		case B_EXECUTE_PROPERTY:
			if (_HandleScripting(msg))
				return;
			BApplication::MessageReceived(msg);
			return;

		case kMsgReplicantSubscribe:
		{
			BMessenger target;
			if (msg->FindMessenger("target", &target) != B_OK)
				return;
			bool present = false;
			for (const auto& m : fSubscribers) {
				if (m == target) {
					present = true;
					break;
				}
			}
			if (!present)
				fSubscribers.push_back(target);
			// Il nuovo iscritto riceve subito lo stato corrente.
			_BroadcastState();
			return;
		}

		case kMsgReplicantUnsubscribe:
		{
			BMessenger target;
			if (msg->FindMessenger("target", &target) != B_OK)
				return;
			for (auto it = fSubscribers.begin();
					it != fSubscribers.end(); ++it) {
				if (*it == target) {
					fSubscribers.erase(it);
					break;
				}
			}
			return;
		}

		case kMsgBoardChanged:
		{
			// Dalla MainWindow: bacheca cambiata. Aggiorna l'annuncio
			// multicast (boardRev + download) e avvisa subito LAN e
			// replicant iscritti.
			int32 rev = 0;
			int32 count = 0;
			bool active = false;
			msg->FindInt32("rev", &rev);
			msg->FindInt32("count", &count);
			msg->FindBool("active", &active);
			fBoardRev = rev;
			fBoardCount = count;
			fBoardActive = active;
			fInfo.boardRev = (int)rev;
			fInfo.download = active;
			if (fAnnouncer != nullptr) {
				fAnnouncer->SetBoard((int)rev, active);
				fAnnouncer->TriggerBurst();
			}
			_BroadcastState();
			return;
		}

		case B_NETWORK_MONITOR:
		{
			// Rete cambiata: riapri il socket multicast sull'interfaccia
			// attuale e riannunciati; la finestra risonda via HTTP i peer
			// noti, cosi' la lista si riallinea subito.
			if (fAnnouncer != nullptr)
				fAnnouncer->Reconnect();
			fWindowMsgr.SendMessage(kMsgProbePeers);
			fWindowMsgr.SendMessage(kMsgScanSubnet);
			return;
		}

		case kMsgPeerStats:
		{
			msg->FindInt32("online", &fPeersOnline);
			msg->FindInt32("favonline", &fFavsOnline);
			_BroadcastState();
			return;
		}

		case kMsgIdentityChanged:
		{
			// Dalla MainWindow: il nome dispositivo e' cambiato. Aggiorna
			// la copia annunciata dal faro e ri-annuncia subito, cosi' i
			// peer vedono il nuovo nome senza aspettare il riavvio.
			const char* alias = nullptr;
			if (msg->FindString("alias", &alias) == B_OK && alias) {
				fInfo.alias = alias;
				if (fAnnouncer != nullptr) {
					fAnnouncer->SetAlias(alias);
					fAnnouncer->TriggerBurst();
				}
			}
			return;
		}


		case kMsgStopShare:
		{
			// Dal menu del replicant desktop: ferma/svuota la bacheca.
			// Inoltrato alla window, che possiede il download server.
			if (fWindow != nullptr)
				fWindow->PostMessage(kMsgStopShare);
			return;
		}

		case kMsgReplicantDrop:
		{
			// Drop di file sul replicant. Default: pubblica in bacheca;
			// con "circle" true (Shift al drop) invia subito alla cerchia.
			if (fWindow == nullptr)
				return;
			bool circle = false;
			msg->FindBool("circle", &circle);
			BMessage fwd(circle ? kMsgSendToCircle : kMsgAddToBoard);
			entry_ref ref;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++)
				fwd.AddRef("refs", &ref);
			fWindow->PostMessage(&fwd);
			return;
		}

		case kMsgOpenBoard:
		{
			// Click sul replicant desktop: GUI in primo piano + Bacheca.
			if (fWindow != nullptr && fWindow->LockLooper()) {
				if (fWindow->IsHidden())
					fWindow->Show();
				fWindow->Activate(true);
				fWindow->UnlockLooper();
				fWindow->PostMessage(kMsgShowBoard);
			}
			if (fAnnouncer != nullptr)
				fAnnouncer->TriggerBurst();
			return;
		}

		case B_SILENT_RELAUNCH:
		{
			// Click sul replicant Deskbar (o riavvio singolo): se la
			// finestra esiste, riportala visibile e in primo piano.
			if (fWindow != nullptr && fWindow->LockLooper()) {
				if (fWindow->IsHidden())
					fWindow->Show();
				fWindow->Activate(true);
				fWindow->UnlockLooper();
			}
			// Riportare a video la finestra dopo background e' anche
			// un buon momento per ri-scoprire chi c'e' in rete: gli
			// announce periodici da 5s sembrano eterni in questo caso.
			if (fAnnouncer != nullptr)
				fAnnouncer->TriggerBurst();
			return;
		}

		case kMsgTriggerBurst:
		{
			// Pulsante Refresh nella UI: l'announcer fa scattare un
			// annuncio extra, i peer attivi rispondono in unicast e
			// la lista si popola in pochi ms.
			if (fAnnouncer != nullptr)
				fAnnouncer->TriggerBurst();
			return;
		}

		case kMsgQuitFromTray:
		{
			// "Quit" dal menu destro del replicant: aggira l'hide-on-close
			// abilitando la chiusura vera della finestra, poi termina l'app.
			if (fWindow != nullptr && fWindow->LockLooper()) {
				fWindow->SetAllowQuit(true);
				fWindow->UnlockLooper();
			}
			PostMessage(B_QUIT_REQUESTED);
			return;
		}
	}
	BApplication::MessageReceived(msg);
}


void
LocalSendApp::RefsReceived(BMessage* msg)
{
	std::vector<std::string> paths;
	entry_ref ref;
	for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
		BPath path(&ref);
		if (path.InitCheck() == B_OK)
			paths.push_back(path.Path());
	}
	if (!paths.empty() && fWindow) {
		if (fWindow->LockLooper()) {
			fWindow->AddPendingFiles(paths);
			fWindow->UnlockLooper();
		}
	}
}
