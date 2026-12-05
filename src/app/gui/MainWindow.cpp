// Finestra principale: lista dispositivi, invio, ricezione, bacheca.

#include "app/gui/MainWindow.h"
#include "app/gui/BoardWindow.h"
#include "app/gui/HistoryWindow.h"
#include "app/gui/PinPromptWindow.h"
#include "app/gui/PriorityContactsWindow.h"
#include "app/gui/SettingsWindow.h"
#include "app/gui/ShareLinkWindow.h"
#include "app/gui/TextInputWindow.h"
#include "app/gui/TextReceivedWindow.h"


MainWindow::MainWindow(DeviceInfo* info, AppSettings* settings)
	:
	BWindow(BRect(100, 100, 590, 480), "LocalSend",
		B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fInfo(info),
	fSettings(settings),
	fFilePanel(nullptr),
	fSink(settings->destDir)
{
	fSink.EnsureDir();
	fHistory.Load();
	fFavorites.Load();
	fPriority.Load();
	fBoardSeen.Load();

	// Header.
	fHeader = new HeaderView();
	fHeader->SetDeviceName(info->alias.c_str());
	fHeader->SetFingerprint(info->fingerprint.c_str());
	fHeader->SetStatus(B_TRANSLATE("Ready to receive"), true, false);

	// Lista dispositivi con scroll.
	fDeviceList = new DeviceListView();
	fDeviceList->SetInvocationMessage(new BMessage(kMsgDeviceInvoked));
	BScrollView* scroll = new BScrollView("scroll", fDeviceList,
		0, false, true, B_NO_BORDER);

	// Barra di progresso (nascosta finche' non c'e' un trasferimento).
	fProgressBar = new BStatusBar("progress");
	fProgressBar->SetBarHeight(10);
	fProgressBar->SetMaxValue(1.0);
	fProgressBar->Hide();

	// Barra dei menu: le azioni globali vivono qui, non piu' come file di
	// pulsanti sotto la lista ("la lista e' l'interfaccia").
	BMenuBar* menuBar = new BMenuBar("menubar");

	BMenu* sendMenu = new BMenu(B_TRANSLATE("Send"));
	sendMenu->AddItem(new BMenuItem(B_TRANSLATE("Send file…"),
		new BMessage(kMsgSendFile)));
	sendMenu->AddItem(new BMenuItem(B_TRANSLATE("Send text…"),
		new BMessage(kMsgSendText)));
	sendMenu->AddItem(new BMenuItem(B_TRANSLATE("Send to circle…"),
		new BMessage(kMsgSendToCircle)));
	sendMenu->AddSeparatorItem();
	sendMenu->AddItem(new BMenuItem(B_TRANSLATE("Share via link…"),
		new BMessage(kMsgShareLink)));
	menuBar->AddItem(sendMenu);

	BMenu* netMenu = new BMenu(B_TRANSLATE("Network"));
	netMenu->AddItem(new BMenuItem(B_TRANSLATE("Refresh"),
		new BMessage(kMsgRefreshDevices)));
	netMenu->AddSeparatorItem();
	netMenu->AddItem(new BMenuItem(B_TRANSLATE("Add or remove favorite"),
		new BMessage(kMsgToggleFavorite)));
	menuBar->AddItem(netMenu);

	BMenu* toolsMenu = new BMenu(B_TRANSLATE("Tools"));
	toolsMenu->AddItem(new BMenuItem(B_TRANSLATE("History"),
		new BMessage(kMsgShowHistory)));
	toolsMenu->AddItem(new BMenuItem(B_TRANSLATE("Board"),
		new BMessage(kMsgShowBoard)));
	menuBar->AddItem(toolsMenu);

	BMenu* setMenu = new BMenu(B_TRANSLATE("Settings"));
	setMenu->AddItem(new BMenuItem(B_TRANSLATE("Settings…"),
		new BMessage(kMsgShowSettings)));
	setMenu->AddSeparatorItem();
	setMenu->AddItem(new BMenuItem(B_TRANSLATE("About"),
		new BMessage(kMsgAbout)));
	menuBar->AddItem(setMenu);

	sendMenu->SetTargetForItems(this);
	netMenu->SetTargetForItems(this);
	toolsMenu->SetTargetForItems(this);
	setMenu->SetTargetForItems(this);

	// Barra di stato in basso: dispositivi in rete (sinistra) + IP locale
	// (destra), in carattere piccolo e attenuato.
	fStatusLeft = new BStringView("stleft", "");
	fStatusRight = new BStringView("stright", _LocalIpv4().String());
	BFont smallFont(be_plain_font);
	smallFont.SetSize(be_plain_font->Size() - 1);
	rgb_color muted = tint_color(ui_color(B_PANEL_TEXT_COLOR), 0.6);
	fStatusLeft->SetFont(&smallFont);
	fStatusRight->SetFont(&smallFont);
	fStatusLeft->SetHighColor(muted);
	fStatusRight->SetHighColor(muted);
	fStatusRight->SetAlignment(B_ALIGN_RIGHT);

	// Banda tratteggiata "trascina qui" sotto la lista.
	DropZoneView* dropZone = new DropZoneView();

	// Layout: menu bar -> header -> lista/progresso -> drop-zone -> stato.
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(menuBar)
		.Add(fHeader)
		.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(scroll, 1.0)
			.Add(fProgressBar)
		.End()
		.AddGroup(B_HORIZONTAL, 0)
			.SetInsets(B_USE_WINDOW_INSETS, 0, B_USE_WINDOW_INSETS,
				B_USE_HALF_ITEM_SPACING)
			.Add(dropZone)
		.End()
		.Add(new BSeparatorView(B_HORIZONTAL))
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS, B_USE_HALF_ITEM_SPACING,
				B_USE_WINDOW_INSETS, B_USE_HALF_ITEM_SPACING)
			.Add(fStatusLeft)
			.AddGlue()
			.Add(fStatusRight)
		.End()
	.End();

	_UpdateDeviceCount();

	SetSizeLimits(380, B_SIZE_UNLIMITED, 300, B_SIZE_UNLIMITED);
	CenterOnScreen();

	// Pruning periodico per il TTL "last-seen": ogni kDevicePruneIntervalSeconds
	// la window riceve kMsgPruneDevices e rimuove i peer scaduti.
	BMessage prune(kMsgPruneDevices);
	fPruneRunner = new BMessageRunner(BMessenger(this), &prune,
		(bigtime_t)kDevicePruneIntervalSeconds * 1000000LL);

	// Sonda periodica dei peer noti via HTTP (piu' frequente del TTL): li
	// tiene vivi quando il multicast in ingresso non arriva.
	BMessage probe(kMsgProbePeers);
	fProbeRunner = new BMessageRunner(BMessenger(this), &probe,
		(bigtime_t)kPeerProbeIntervalSeconds * 1000000LL);

	// Una scansione della sottorete poco dopo l'avvio, per i dispositivi
	// il cui multicast non arriva.
	BMessage scan(kMsgScanSubnet);
	BMessageRunner::StartSending(BMessenger(this), &scan, kScanStartDelay, 1);
}


MainWindow::~MainWindow()
{
	stop_watching(this); // node monitor della bacheca
	delete fPruneRunner;
	delete fProbeRunner;
	StopServer();
	delete fFilePanel;
}


void
MainWindow::SetStatus(const char* text)
{
	if (LockLooper()) {
		fHeader->SetStatus(text, false, false);
		UnlockLooper();
	}
}


// IPv4 della LAN via "trucco" del socket UDP connesso al gruppo multicast:
// il kernel sceglie l'IP sorgente giusto senza getifaddrs (assente su Haiku).
BString
MainWindow::_LocalIpv4()
{
	BString host;
	int probe = socket(AF_INET, SOCK_DGRAM, 0);
	if (probe >= 0) {
		sockaddr_in dest{};
		dest.sin_family = AF_INET;
		dest.sin_addr.s_addr = inet_addr(kMulticastGroup);
		dest.sin_port = htons(kDefaultPort);
		if (connect(probe, (sockaddr*)&dest, sizeof(dest)) == 0) {
			sockaddr_in local{};
			socklen_t len = sizeof(local);
			if (getsockname(probe, (sockaddr*)&local, &len) == 0
					&& local.sin_addr.s_addr != 0) {
				char buf[INET_ADDRSTRLEN] = {0};
				if (inet_ntop(AF_INET, &local.sin_addr, buf,
						sizeof(buf)) != nullptr)
					host = buf;
			}
		}
		close(probe);
	}
	return host;
}


// Aggiorna il conteggio "N dispositivi in rete" nella barra di stato.
void
MainWindow::_UpdateDeviceCount()
{
	if (fStatusLeft == nullptr)
		return;
	int32 n = fDeviceList->CountItems();
	char buf[64];
	snprintf(buf, sizeof(buf),
		n == 1 ? B_TRANSLATE("%d device on network")
			: B_TRANSLATE("%d devices on network"), (int)n);
	fStatusLeft->SetText(buf);
}


void
MainWindow::StartServer(void* sslCtx)
{
	fStopping = false;
	fServer.EnableTls(sslCtx);

	// Il server serve le connessioni in parallelo: lo stato della
	// ricezione (sessione, contatori, anti-flood) e' protetto da
	// fRecvMtx, che pero' non resta mai preso durante l'arrivo dei byte o
	// l'attesa della conferma dell'utente.

	// Route: prepare-upload.
	fServer.Route("POST", kApiPrepareUpload, [this](const HttpRequest& req) {
		{
			std::lock_guard<std::mutex> lock(fRecvMtx);
			// Anti-flood: troppe prepare-upload ravvicinate -> 429.
			time_t now = time(nullptr);
			if (now - fPrepWindowStart >= kPrepareRateWindowSeconds) {
				fPrepWindowStart = now;
				fPrepCount = 0;
			}
			if (++fPrepCount > kPrepareRateMax)
				return HttpServerResponse::Empty(429);
		}

		// Verifica PIN se configurato.
		if (!fSettings->pin.empty()) {
			std::string pin = req.Query("pin");
			if (pin != fSettings->pin)
				return HttpServerResponse::Empty(401);
		}

		IncomingPrepareUpload in;
		try {
			in = ParsePrepareUploadRequest(req.body);
		} catch (...) {
			return HttpServerResponse::Empty(400);
		}

		// Il mittente entra nella lista dei dispositivi anche se non lo
		// sentiamo via multicast.
		_AddInboundDevice(in.sender, req.clientHost);

		// Messaggio di testo: il testo e' gia' nel preview, non c'e' niente
		// da trasferire ne' da salvare. Lo mostriamo e rispondiamo 204,
		// come l'app ufficiale.
		std::string message;
		if (MessageOf(in.files, &message)) {
			BMessage tmsg(kMsgTextReceived);
			tmsg.AddString("text", message.c_str());
			tmsg.AddString("sender", in.sender.alias.c_str());
			PostMessage(&tmsg);
			_PostHistory(false, in.files.front().fileName, in.sender.alias,
				static_cast<long long>(message.size()));
			return HttpServerResponse::Empty(204);
		}

		// Una sessione alla volta: con un trasferimento in corso o un'altra
		// richiesta in attesa di conferma si risponde subito 409, invece di
		// aprire un secondo dialogo destinato comunque a fallire.
		{
			std::lock_guard<std::mutex> lock(fRecvMtx);
			if (fSession.IsActive() || fPrepareWaiting)
				return HttpServerResponse::Empty(409);
			fPrepareWaiting = true;
		}

		// Auto-accept: quickSave accetta tutto, i favoriti accettano
		// se il flag autoAcceptFavorites (Impostazioni > Sicurezza)
		// e' attivo. Cosi' l'utente puo' disabilitare il salta-dialog
		// per i preferiti senza dover rimuoverli dall'elenco.
		bool autoAccept = fSettings->quickSave;
		if (!autoAccept && fSettings->autoAcceptFavorites
				&& fFavorites.Contains(in.sender.fingerprint))
			autoAccept = true;

		bool accepted = autoAccept || _AskAcceptance(in);

		std::lock_guard<std::mutex> lock(fRecvMtx);
		fPrepareWaiting = false;
		if (!accepted)
			return HttpServerResponse::Empty(403);

		PrepareOutcome out = fSession.Prepare(in,
			ReceiveSession::AcceptPolicy(), req.clientHost);
		switch (out.status) {
			case PrepareStatus::SessionBusy:
				return HttpServerResponse::Empty(409);
			case PrepareStatus::NothingAccepted:
				return HttpServerResponse::Empty(204);
			case PrepareStatus::Accepted:
				break;
		}

		// Inizializza il progresso: file e byte attesi.
		fRecvTotal = static_cast<int>(out.result.fileTokens.size());
		fRecvDone = 0;
		fRecvBytes = 0;
		fRecvTotalBytes = 0;
		for (const auto& f : in.files) {
			if (out.result.fileTokens.count(f.id))
				fRecvTotalBytes += f.size;
		}
		fRecvLastPct = -1;
		{
			BMessage prog(kMsgProgress);
			prog.AddFloat("value", 0.0f);
			BString label;
			label << "0/" << (int32)fRecvTotal;
			prog.AddString("label", label.String());
			PostMessage(&prog);
		}

		return HttpServerResponse::Json(200,
			BuildPrepareUploadResponse(out.result.sessionId,
				out.result.fileTokens).Dump());
	});

	// Route: upload. In streaming: i byte vanno dal socket al disco a
	// blocchi, cosi' un file di qualche GB non passa dalla memoria. Gli
	// upload della stessa sessione arrivano in parallelo.
	fServer.RouteStream("POST", kApiUpload,
		[this](const HttpRequest& req, const BodyReader& read) {
		std::string sessionId = req.Query("sessionId");
		std::string fileId = req.Query("fileId");
		std::string token = req.Query("token");

		FileMetadata meta;
		DeviceInfo sender;
		{
			std::lock_guard<std::mutex> lock(fRecvMtx);
			// 400 parametri mancanti, 409 altra sessione in corso, 403
			// token/IP non validi o file gia' in arrivo (protocollo v2.2).
			int check = fSession.UploadStatus(sessionId, fileId, token,
				req.clientHost);
			if (check != 0)
				return HttpServerResponse::Empty(check);
			const FileMetadata* m = fSession.File(fileId);
			if (m == nullptr)
				return HttpServerResponse::Empty(403);
			meta = *m;
			sender = fSession.Sender();
			fSession.BeginUpload(fileId);
		}

		// Progresso complessivo della sessione (tutti gli upload paralleli),
		// inviato alla finestra solo quando cambia la percentuale.
		BodyReader counted = [this, &read](char* buf, size_t len) {
			long long n = read(buf, len);
			if (n > 0)
				_RecvProgress(n);
			return n;
		};

		// Integrita' (sha256 -> 422), data originale e attributi BFS sono
		// gestiti da ReceiveUpload.
		UploadOutcome up = ReceiveUpload(fSink, meta, sender,
			req.contentLength, counted);

		std::lock_guard<std::mutex> lock(fRecvMtx);
		if (up.status != 200) {
			fSession.AbortUpload(sessionId, fileId);
			fprintf(stderr, "upload di %s non salvato: %s\n",
				meta.fileName.c_str(), up.error.c_str());
			return HttpServerResponse::Empty(up.status);
		}
		if (!fSession.MarkReceived(sessionId, fileId)) {
			// Sessione annullata dal mittente mentre il file arrivava: il
			// file e' integro e resta, ma non conta per la sessione.
			return HttpServerResponse::Empty(200);
		}
		fRecvDone++;
		bool complete = fSession.IsComplete();
		if (complete)
			fSession.Reset();

		{
			BMessage prog(kMsgProgress);
			prog.AddFloat("value", fRecvTotal > 0
				? (float)fRecvDone / (float)fRecvTotal : 1.0f);
			BString label;
			label << (int32)fRecvDone << "/" << (int32)fRecvTotal;
			prog.AddString("label", label.String());
			PostMessage(&prog);
		}

		// I messaggi di testo non arrivano qui (204 al prepare-upload):
		// anche un .txt e' un file come gli altri. La cronologia dei file
		// ricevuti viene dalla query sugli attributi BFS (HistoryWindow).
		BMessage msg(kMsgFileReceived);
		msg.AddString("name", meta.fileName.c_str());
		msg.AddString("path", up.path.c_str());
		msg.AddInt64("size", static_cast<int64>(up.bytes));
		msg.AddBool("complete", complete);
		PostMessage(&msg);

		return HttpServerResponse::Empty(200);
	});

	// Route: cancel.
	fServer.Route("POST", kApiCancel, [this](const HttpRequest& req) {
		std::lock_guard<std::mutex> lock(fRecvMtx);
		fSession.Cancel(req.Query("sessionId"));
		return HttpServerResponse::Empty(200);
	});

	// Route: info (GET). Ritorna il nostro DeviceInfo.
	auto infoHandler = [this](const HttpRequest&) {
		return HttpServerResponse::Json(200, _MyInfoJson());
	};
	fServer.Route("GET", kApiInfo, infoHandler);
	fServer.Route("GET", "/api/localsend/v1/info", infoHandler);

	// Download API della bacheca anche sulla porta del protocollo: il flag
	// "download" del nostro DeviceInfo e' annunciato insieme a questa
	// porta. A bacheca spenta rispondono 403.
	fServer.Route("POST", kApiPrepareDownload,
		[this](const HttpRequest& req) {
		return _BoardPrepareDownload(req);
	});
	fServer.Route("GET", kApiDownload, [this](const HttpRequest& req) {
		return _BoardDownload(req);
	});

	// Route: register (POST). Fondamentale per la scoperta bidirezionale:
	// molti client (Android, Windows recenti) non annunciano periodicamente
	// via multicast — dopo aver sentito UN nostro annuncio ci contattano
	// direttamente qui col loro DeviceInfo. Il body contiene i loro dati,
	// l'IP lo prendiamo dal socket (req.clientHost). Se non lo aggiungiamo
	// da qui il peer resta invisibile nella nostra lista, pur potendo
	// mandarci file lui.
	fServer.Route("POST", kApiRegister, [this](const HttpRequest& req) {
		try {
			JsonValue msg = JsonValue::Parse(req.body);
			if (msg.Has("alias") && msg.Has("fingerprint"))
				_AddInboundDevice(DeviceInfo::FromJson(msg), req.clientHost);
		} catch (...) {
			// Body non-JSON: rispondiamo comunque con le nostre info.
		}
		return HttpServerResponse::Json(200, _MyInfoJson());
	});

	if (!fServer.Start(fInfo->port)) {
		BAlert* alert = new BAlert("Errore",
			B_TRANSLATE("Cannot open port (already in use?)"),
			"OK", NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go();
		return;
	}

	fServerThread = std::thread([this]() { fServer.Run(); });
}


void
MainWindow::StopServer()
{
	// Chi aspetta una conferma rinuncia, poi il server chiude le
	// connessioni e aspetta i suoi thread.
	fStopping = true;
	fServer.Stop();
	if (fServerThread.joinable())
		fServerThread.join();
}


void
MainWindow::AddDevice(const DiscoveredDevice& dev)
{
	// Chiamato dal thread del MulticastAnnouncer per ogni peer sentito
	// (annuncio o reply). Se gia' presente aggiorniamo solo lastSeen
	// per evitare che il pruning per TTL lo espella; se nuovo postiamo
	// il messaggio alla UI per crearne l'item nella BListView.
	DiscoveredDevice copy = dev;
	copy.lastSeen = time(nullptr);

	bool isNew = true;
	bool boardChanged = false;
	{
		std::lock_guard<std::mutex> lock(fDevicesMtx);
		for (auto& d : fDevices) {
			if (d.fingerprint == copy.fingerprint) {
				d.lastSeen = copy.lastSeen;
				// Host puo' cambiare (DHCP): tienilo aggiornato.
				d.host = copy.host;
				d.port = copy.port;
				if (d.boardRev != copy.boardRev) {
					d.boardRev = copy.boardRev;
					boardChanged = true;
				}
				isNew = false;
				break;
			}
		}
		if (isNew) {
			fDevices.push_back(copy);
			boardChanged = copy.boardRev > 0;
		}
	}

	// Bacheca del peer cambiata (o peer nuovo con bacheca attiva): la
	// window fara' il fetch della lista sul proprio thread.
	if (boardChanged) {
		BMessage bm(kMsgPeerBoardChanged);
		bm.AddString("alias", copy.alias.c_str());
		bm.AddString("host", copy.host.c_str());
		bm.AddString("fingerprint", copy.fingerprint.c_str());
		bm.AddInt32("rev", copy.boardRev);
		PostMessage(&bm);
	}

	if (!isNew)
		return;

	BMessage msg(kMsgDeviceFound);
	msg.AddString("alias", copy.alias.c_str());
	msg.AddString("type", copy.deviceType.c_str());
	msg.AddString("model", copy.deviceModel.c_str());
	msg.AddString("ip", copy.host.c_str());
	msg.AddString("fingerprint", copy.fingerprint.c_str());
	msg.AddBool("haiku", copy.isHaiku);
	PostMessage(&msg);

	// Registrazione reciproca: appena scopriamo un peer, gli POSTiamo il
	// nostro DeviceInfo su /api/localsend/v2/register. Cosi' anche i client
	// che ascoltano soltanto (mai un annuncio multicast) ci vedono subito
	// nella loro lista, senza aspettare l'inversione di flusso. Fire &
	// forget in un thread detached: la POST puo' bloccare qualche secondo
	// su TLS handshake e non deve congelare la UI.
	std::string host = copy.host;
	int port = copy.port;
	std::string myInfo = _MyInfoJson();
	std::thread([host, port, myInfo]() {
		SocketHttpClient client;
		client.EnableTls();
		client.Post(host, port, kApiRegister,
			"application/json", myInfo);
	}).detach();
}


void
MainWindow::PruneStaleDevices()
{
	// Esegue il TTL: rimuove dalla lista interna e dalla BListView i peer
	// non sentiti da kDeviceTimeoutSeconds. Eseguito dal looper della
	// window (post kMsgPruneDevices da MessageRunner), quindi UI-thread.
	time_t cutoff = time(nullptr) - kDeviceTimeoutSeconds;
	std::vector<std::string> dropped;
	{
		std::lock_guard<std::mutex> lock(fDevicesMtx);
		for (auto it = fDevices.begin(); it != fDevices.end();) {
			if (it->lastSeen != 0 && it->lastSeen < cutoff) {
				dropped.push_back(it->fingerprint);
				it = fDevices.erase(it);
			} else {
				++it;
			}
		}
	}
	if (dropped.empty())
		return;

	// Rimuovi gli item corrispondenti dalla BListView (chiave: fingerprint).
	for (const auto& fp : dropped) {
		for (int32 i = fDeviceList->CountItems() - 1; i >= 0; i--) {
			DeviceListItem* item
				= dynamic_cast<DeviceListItem*>(fDeviceList->ItemAt(i));
			if (item != nullptr && item->FingerprintId() == fp.c_str()) {
				fDeviceList->RemoveItem(i);
				delete item;
				break;
			}
		}
	}
	_PostPeerStats();
	_UpdateDeviceCount();
}


std::string
MainWindow::_MyInfoJson()
{
	std::lock_guard<std::mutex> lock(fInfoMtx);
	return fInfo->ToJson().Dump();
}


void
MainWindow::HandleScript(BMessage* msg)
{
	int32 verb = msg->GetInt32("verb", 0);
	BString property = msg->GetString("property", "");
	BMessage reply(B_REPLY);
	status_t result = B_OK;

	std::vector<std::string> paths;
	const char* str;
	for (int32 i = 0; msg->FindString("path", i, &str) == B_OK; i++)
		paths.push_back(str);

	// Dispositivo indicato per indice o per nome (alias o fingerprint).
	const DiscoveredDevice* device = nullptr;
	int32 index;
	if (msg->FindInt32("index", &index) == B_OK) {
		if (index >= 0 && index < (int32)fDevices.size())
			device = &fDevices[index];
	} else if (msg->FindString("name", &str) == B_OK) {
		for (const auto& d : fDevices) {
			if (d.alias == str || d.fingerprint == str) {
				device = &d;
				break;
			}
		}
	}

	if (property == "Alias" && verb == B_GET_PROPERTY) {
		reply.AddString("result", fSettings->alias.c_str());
	} else if (property == "Alias" && verb == B_SET_PROPERTY) {
		if (msg->FindString("data", &str) != B_OK || *str == '\0') {
			result = B_BAD_VALUE;
		} else {
			fSettings->alias = str;
			fSettings->Save(SettingsPath(kSettingsFile));
			// Stesso percorso delle Impostazioni: titolo, header, faro.
			PostMessage(kMsgSettingsSave);
		}
	} else if (property == "Device" && verb == B_COUNT_PROPERTIES) {
		reply.AddInt32("result", (int32)fDevices.size());
	} else if (property == "Device" && verb == B_GET_PROPERTY) {
		if (device == nullptr) {
			result = B_BAD_INDEX;
		} else {
			BString desc;
			desc << device->alias.c_str() << " (" << device->host.c_str()
				<< ":" << (int32)device->port << ")";
			reply.AddString("result", desc);
			reply.AddString("alias", device->alias.c_str());
			reply.AddString("host", device->host.c_str());
			reply.AddInt32("port", device->port);
			reply.AddString("fingerprint", device->fingerprint.c_str());
		}
	} else if (property == "Device" && verb == B_EXECUTE_PROPERTY) {
		if (device == nullptr)
			result = B_BAD_INDEX;
		else if (msg->FindString("text", &str) == B_OK && *str != '\0')
			SendText(device->host, device->port, str);
		else if (!paths.empty())
			SendFiles(device->host, device->port, paths);
		else
			result = B_BAD_VALUE;
	} else if (property == "Board" && verb == B_COUNT_PROPERTIES) {
		std::lock_guard<std::mutex> lock(fSharedMtx);
		reply.AddInt32("result", (int32)fSharedFiles.size());
	} else if (property == "Board" && verb == B_EXECUTE_PROPERTY) {
		if (paths.empty())
			result = B_BAD_VALUE;
		else
			AddToBoard(paths);
	} else {
		result = B_BAD_SCRIPT_SYNTAX;
	}

	reply.AddInt32("error", result);
	if (result != B_OK)
		reply.AddString("message", strerror(result));
	msg->SendReply(&reply);
}


bool
MainWindow::_AskAcceptance(const IncomingPrepareUpload& in)
{
	auto req = std::make_shared<IncomingRequest>();
	req->data = in;
	BMessage msg(kMsgIncoming);
	msg.AddPointer("request", new std::shared_ptr<IncomingRequest>(req));
	if (PostMessage(&msg) != B_OK)
		return false;

	// Attesa a passi brevi: se l'app si chiude nel frattempo si rinuncia
	// (rifiuto), cosi' StopServer non resta appeso a un dialogo.
	std::unique_lock<std::mutex> lock(req->mtx);
	while (!req->answered) {
		if (fStopping)
			return false;
		req->cv.wait_for(lock, std::chrono::milliseconds(250));
	}
	return req->accepted;
}


void
MainWindow::_AddInboundDevice(const DeviceInfo& sender,
	const std::string& host)
{
	if (sender.fingerprint.empty() || host.empty()
			|| sender.fingerprint == fInfo->fingerprint)
		return;
	DiscoveredDevice dev;
	dev.alias = sender.alias;
	dev.fingerprint = sender.fingerprint;
	dev.host = host;
	dev.port = sender.port > 0 ? sender.port : kDefaultPort;
	dev.deviceType = sender.deviceType.empty()
		? std::string("unknown") : sender.deviceType;
	dev.deviceModel = sender.deviceModel;
	dev.boardRev = sender.boardRev;
	dev.isHaiku = sender.app == kAppId || sender.deviceModel == "Haiku";
	AddDevice(dev);
}


void
MainWindow::_ScanSubnet()
{
	if (fScanning.exchange(true))
		return; // gia' in corso
	in_addr_t local = LocalLanAddress();
	if (local == 0) {
		fScanning = false;
		return;
	}
	uint32 base = ntohl(local) & 0xFFFFFF00u;
	uint32 self = ntohl(local);
	std::string myInfo = _MyInfoJson();
	std::string myFp = fInfo->fingerprint;
	BMessenger msgr(this);

	// Il thread non tocca la finestra (puo' sopravviverle): comunica solo
	// via messenger, che fallisce senza danni a finestra chiusa.
	std::thread([base, self, myInfo, myFp, msgr]() {
		std::atomic<int> next{1};
		auto worker = [&]() {
			for (int i = next++; i < 255; i = next++) {
				uint32 ip = base | static_cast<uint32>(i);
				if (ip == self)
					continue;
				in_addr addr;
				addr.s_addr = htonl(ip);
				std::string host = inet_ntoa(addr);
				SocketHttpClient client;
				client.EnableTls();
				client.SetTimeout(kScanTimeoutMs);
				HttpResponse r = client.Post(host, kDefaultPort,
					kApiRegister, "application/json", myInfo);
				if (!r.IsOk())
					continue;
				try {
					DeviceInfo info = DeviceInfo::FromJson(
						JsonValue::Parse(r.body));
					if (info.fingerprint.empty() || info.fingerprint == myFp)
						continue;
					BMessage m = PeerHeardMessage(info, host, kDefaultPort);
					if (msgr.IsValid())
						msgr.SendMessage(&m);
				} catch (...) {
				}
			}
		};
		std::vector<std::thread> workers;
		for (int t = 0; t < kScanConcurrency; t++)
			workers.emplace_back(worker);
		for (auto& w : workers)
			w.join();
		// Fine: la finestra azzera fScanning sul proprio thread.
		BMessage done(kMsgScanSubnet);
		done.AddBool("done", true);
		if (msgr.IsValid())
			msgr.SendMessage(&done);
	}).detach();
}


void
MainWindow::_RecvProgress(long long n)
{
	long long total = fRecvTotalBytes;
	if (total <= 0)
		return;
	long long done = (fRecvBytes += n);
	int pct = static_cast<int>(done * 100 / total);
	if (pct > 100)
		pct = 100;
	if (fRecvLastPct.exchange(pct) == pct)
		return; // stessa percentuale: niente messaggio
	BMessage prog(kMsgProgress);
	prog.AddFloat("value", pct / 100.0f);
	BString label;
	label << pct << "%";
	prog.AddString("label", label.String());
	PostMessage(&prog);
}


void
MainWindow::_PostHistory(bool sent, const std::string& name,
	const std::string& peer, long long size)
{
	BMessage msg(kMsgAddHistory);
	msg.AddBool("sent", sent);
	msg.AddString("name", name.c_str());
	msg.AddString("peer", peer.c_str());
	msg.AddInt64("size", static_cast<int64>(size));
	PostMessage(&msg);
}


void
MainWindow::HandleIncoming(IncomingRequest* req)
{
	BString text(B_TRANSLATE("From: "));
	text << req->data.sender.alias.c_str() << "\n\n";

	long long totalSize = 0;
	for (const auto& f : req->data.files) {
		text << "  \xE2\x80\xA2 " << f.fileName.c_str();
		if (f.size >= 1024 * 1024)
			text << " (" << (int)(f.size / (1024 * 1024)) << " MB)";
		else
			text << " (" << (int)(f.size / 1024) << " KB)";
		text << "\n";
		totalSize += f.size;
	}

	if (req->data.files.size() > 1) {
		text << "\nTotale: ";
		if (totalSize >= 1024 * 1024)
			text << (int)(totalSize / (1024 * 1024)) << " MB";
		else
			text << (int)(totalSize / 1024) << " KB";
	}

	BAlert* alert = new BAlert(B_TRANSLATE("Incoming transfer"),
		text.String(), B_TRANSLATE("Accept"), B_TRANSLATE("Reject"), NULL,
		B_WIDTH_AS_USUAL, B_INFO_ALERT);
	alert->SetShortcut(1, B_ESCAPE);
	int32 result = alert->Go();

	std::lock_guard<std::mutex> lock(req->mtx);
	req->accepted = (result == 0);
	req->answered = true;
	req->cv.notify_one();
}


void
MainWindow::MessageReceived(BMessage* msg)
{
	// Drag & drop dal Tracker: stessa logica di kMsgFileSelected.
	if (msg->WasDropped()) {
		entry_ref ref;
		if (msg->FindRef("refs", &ref) == B_OK) {
			std::vector<std::string> paths;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
				BPath path(&ref);
				if (path.InitCheck() == B_OK)
					paths.push_back(path.Path());
			}
			if (!paths.empty()) {
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				// Bersaglio: la riga SOTTO il punto di rilascio se il drop e'
				// su un dispositivo, altrimenti quello selezionato.
				int32 target = fDeviceList->CurrentSelection();
				BPoint drop;
				if (msg->FindPoint("_drop_point_", &drop) == B_OK) {
					int32 idx = fDeviceList->IndexOf(
						fDeviceList->ConvertFromScreen(drop));
					if (idx >= 0) {
						target = idx;
						fDeviceList->Select(idx); // feedback visivo
					}
				}
				if (target < 0 || target >= (int32)fDevices.size()) {
					BAlert* alert = new BAlert("LocalSend",
						B_TRANSLATE("Drop the files on a device, or select "
							"one first."), B_TRANSLATE("OK"),
						NULL, NULL, B_WIDTH_AS_USUAL,
						B_INFO_ALERT);
					alert->Go();
				} else {
					auto& dev = fDevices[target];
					SendFiles(dev.host, dev.port, paths);
				}
			}
			return;
		}
	}

	switch (msg->what) {
		case kMsgSendFile:
		case kMsgDeviceInvoked:
			SendToSelected();
			break;

		case kMsgPeerHeard:
		{
			// Peer sentito dal faro (inoltrato dall'app): ricostruisci il
			// device ed elabora la scoperta sul looper della window.
			DiscoveredDevice dev;
			const char* s = nullptr;
			if (msg->FindString("alias", &s) == B_OK) dev.alias = s;
			if (msg->FindString("host", &s) == B_OK) dev.host = s;
			if (msg->FindString("deviceType", &s) == B_OK) dev.deviceType = s;
			if (msg->FindString("deviceModel", &s) == B_OK) dev.deviceModel = s;
			if (msg->FindString("fingerprint", &s) == B_OK)
				dev.fingerprint = s;
			int32 port = kDefaultPort;
			msg->FindInt32("port", &port);
			dev.port = port;
			int32 rev = 0;
			msg->FindInt32("boardRev", &rev);
			dev.boardRev = rev;
			bool haiku = false;
			msg->FindBool("haiku", &haiku);
			dev.isHaiku = haiku;
			if (!dev.fingerprint.empty())
				AddDevice(dev);
			break;
		}

		case kMsgPruneDevices:
			PruneStaleDevices();
			break;

		case kMsgProbePeers:
		{
			// Snapshot dei peer noti (host/porta) sotto lock.
			struct Probe { std::string host; int port; };
			std::vector<Probe> peers;
			{
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				for (const auto& d : fDevices)
					peers.push_back({d.host, d.port});
			}
			if (peers.empty())
				break;
			// Thread detached: GET /info a ciascun peer; se risponde,
			// rinfrescalo via kMsgPeerHeard (il percorso di scoperta
			// esistente, elaborato sul looper). Il BMessenger diventa
			// invalido se la window muore -> SendMessage fallisce senza
			// crash. Cosi' i peer restano vivi anche senza multicast in
			// ingresso, finche' il loro server HTTP e' raggiungibile.
			BMessenger msgr(this);
			std::thread([msgr, peers]() {
				for (const auto& p : peers) {
					SocketHttpClient client;
					client.EnableTls();
					HttpResponse r = client.Get(p.host, p.port, kApiInfo);
					if (!r.IsOk())
						continue;
					try {
						DeviceInfo info = DeviceInfo::FromJson(
							JsonValue::Parse(r.body));
						if (info.fingerprint.empty())
							continue;
						BMessage m = PeerHeardMessage(info, p.host, p.port);
						if (msgr.IsValid())
							msgr.SendMessage(&m);
					} catch (...) {
					}
				}
			}).detach();
			break;
		}

		case kMsgRefreshDevices:
			// Inoltra all'app: l'announcer e' di sua proprieta'. In piu'
			// la scansione HTTP trova chi non arriva via multicast.
			be_app->PostMessage(kMsgTriggerBurst);
			_ScanSubnet();
			break;

		case kMsgScanSubnet:
			if (msg->GetBool("done", false))
				fScanning = false;
			else
				_ScanSubnet();
			break;

		case kMsgFileSelected:
		{
			entry_ref ref;
			std::vector<std::string> paths;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
				BPath path(&ref);
				if (path.InitCheck() == B_OK)
					paths.push_back(path.Path());
			}
			if (!paths.empty()) {
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				int32 sel = fDeviceList->CurrentSelection();
				if (sel >= 0 && sel < (int32)fDevices.size()) {
					auto& dev = fDevices[sel];
					SendFiles(dev.host, dev.port, paths);
				}
			}
			break;
		}

		case kMsgDropOnDevice:
		{
			// File lasciati su una riga specifica (dalla DeviceListView):
			// invia al dispositivo di quell'indice.
			int32 idx = -1;
			msg->FindInt32("deviceIndex", &idx);
			entry_ref ref;
			std::vector<std::string> paths;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
				BPath path(&ref);
				if (path.InitCheck() == B_OK)
					paths.push_back(path.Path());
			}
			if (!paths.empty()) {
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				if (idx >= 0 && idx < (int32)fDevices.size()) {
					auto& dev = fDevices[idx];
					SendFiles(dev.host, dev.port, paths);
				}
			}
			break;
		}

		case kMsgIncoming:
		{
			// Il messaggio porta una shared_ptr allocata da _AskAcceptance:
			// la richiesta resta valida anche se il thread del server ha
			// gia' rinunciato ad aspettare.
			std::shared_ptr<IncomingRequest>* req = nullptr;
			msg->FindPointer("request", (void**)&req);
			if (req != nullptr) {
				HandleIncoming(req->get());
				delete req;
			}
			break;
		}

		case kMsgClearHistory:
			fHistory.Clear();
			break;

		case kMsgScript:
			HandleScript(msg);
			break;

		case kMsgAddHistory:
		{
			const char* name = nullptr;
			const char* peer = nullptr;
			bool sent = false;
			int64 size = 0;
			msg->FindString("name", &name);
			msg->FindString("peer", &peer);
			msg->FindBool("sent", &sent);
			msg->FindInt64("size", &size);
			fHistory.Add(sent, name ? name : "", peer ? peer : "?", size);
			break;
		}

		case kMsgFileReceived:
		{
			const char* name = nullptr;
			msg->FindString("name", &name);
			if (name) {
				BString status(B_TRANSLATE("Received: "));
				status << name;
				fHeader->SetStatus(status.String(), true, false);

				BNotification notif(B_INFORMATION_NOTIFICATION);
				notif.SetGroup("LocalSend");
				notif.SetTitle(B_TRANSLATE("File received"));
				notif.SetContent(name);
				notif.Send();

				// Nascondi la barra se la ricezione e' completa.
				bool complete = false;
				msg->FindBool("complete", &complete);
				if (complete && !fProgressBar->IsHidden())
					fProgressBar->Hide();
			}
			break;
		}

		case kMsgDeviceFound:
		{
			const char* alias = nullptr;
			const char* type = nullptr;
			const char* model = nullptr;
			const char* ip = nullptr;
			const char* fp = nullptr;
			msg->FindString("alias", &alias);
			msg->FindString("type", &type);
			msg->FindString("model", &model);
			msg->FindString("ip", &ip);
			msg->FindString("fingerprint", &fp);
			if (alias) {
				bool fav = fp ? fFavorites.Contains(fp) : false;
				bool prio = fp ? fPriority.Contains(fp) : false;
				bool haiku = false;
				msg->FindBool("haiku", &haiku);
				fDeviceList->AddItem(new DeviceListItem(
					alias, type ? type : "", model ? model : "",
					ip ? ip : "", fp ? fp : "", fav, prio, haiku));
				_PostPeerStats();
				_UpdateDeviceCount();
			}
			break;
		}

		case kMsgShareLink:
		{
			if (fDownloadActive) {
				StopDownloadServer();
				fHeader->SetStatus(B_TRANSLATE("Ready to receive"), true, false);
			} else {
				// Apri il file picker per scegliere i file da condividere.
				if (!fFilePanel) {
					fFilePanel = new BFilePanel(B_OPEN_PANEL,
						new BMessenger(this), NULL, B_FILE_NODE,
						true, new BMessage(kMsgShareLink));
					fFilePanel->SetButtonLabel(B_DEFAULT_BUTTON,
						B_TRANSLATE("Share via link…"));
					fFilePanel->Window()->SetTitle(
						B_TRANSLATE("Choose files to send"));
				} else {
					fFilePanel->SetMessage(
						new BMessage(kMsgShareLink));
				}
				// Controlla se ci sono refs (dal file picker).
				entry_ref ref;
				if (msg->FindRef("refs", &ref) == B_OK) {
					std::vector<std::string> paths;
					for (int i = 0;
						msg->FindRef("refs", i, &ref) == B_OK;
						i++) {
						BPath path(&ref);
						if (path.InitCheck() == B_OK)
							paths.push_back(path.Path());
					}
					if (!paths.empty())
						StartDownloadServer(paths);
				} else {
					fFilePanel->Show();
				}
			}
			break;
		}

		case kMsgStopShare:
			StopDownloadServer();
			fHeader->SetStatus(B_TRANSLATE("Ready to receive"), true, false);
			break;

		case kMsgAbout:
		{
			BAlert* alert = new BAlert("About LocalSend",
				"LocalSend for Haiku v1.6.0\n\n"
				"Native LocalSend v2.2 client.\n"
				"Share files over LAN with any device.\n\n"
				"by atomozero\n"
				"https://github.com/atomozero/LocalSend\n\n"
				"This software may contain\n"
				"traces of peanuts and LLM.\n\n"
				"MIT License",
				B_TRANSLATE("OK"), NULL, NULL,
				B_WIDTH_AS_USUAL, B_INFO_ALERT);
			alert->Go();
			break;
		}

		case kMsgToggleFavorite:
		{
			// Scope interno: _PostPeerStats riprende fDevicesMtx, il lock
			// deve essere gia' rilasciato quando la chiamiamo.
			{
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				int32 sel = fDeviceList->CurrentSelection();
				if (sel >= 0 && sel < (int32)fDevices.size()) {
					auto& dev = fDevices[sel];
					DeviceListItem* item = dynamic_cast<DeviceListItem*>(
						fDeviceList->ItemAt(sel));
					if (item) {
						if (fFavorites.Contains(dev.fingerprint)) {
							fFavorites.Remove(dev.fingerprint);
							item->SetFavorite(false);
						} else {
							fFavorites.Add(dev.fingerprint);
							item->SetFavorite(true);
						}
						fDeviceList->InvalidateItem(sel);
					}
				}
			}
			_PostPeerStats();
			break;
		}

		case kMsgTogglePriority:
		{
			// Marca/smarca il dispositivo selezionato come contatto
			// prioritario, catturandone l'alias come "profilo".
			std::lock_guard<std::mutex> lock(fDevicesMtx);
			int32 sel = fDeviceList->CurrentSelection();
			if (sel >= 0 && sel < (int32)fDevices.size()) {
				auto& dev = fDevices[sel];
				DeviceListItem* item = dynamic_cast<DeviceListItem*>(
					fDeviceList->ItemAt(sel));
				if (item && !dev.fingerprint.empty()) {
					if (fPriority.Contains(dev.fingerprint)) {
						fPriority.Remove(dev.fingerprint);
						item->SetPriority(false);
					} else {
						fPriority.Add(dev.fingerprint, dev.alias);
						item->SetPriority(true);
					}
					fDeviceList->InvalidateItem(sel);
					_PushPriorityData();
				}
			}
			break;
		}

		case kMsgManagePriority:
		{
			if (fPriorityWinMsgr.IsValid()) {
				fPriorityWinMsgr.SendMessage(kMsgManagePriority);
			} else {
				PriorityContactsWindow* pw
					= new PriorityContactsWindow(BMessenger(this));
				fPriorityWinMsgr = BMessenger(pw);
				pw->Show();
				_PushPriorityData();
			}
			break;
		}

		case kMsgPriorityRemove:
		{
			// Dalla finestra di gestione: rimuovi un contatto per fingerprint.
			const char* fp = nullptr;
			msg->FindString("fingerprint", &fp);
			if (fp && *fp) {
				fPriority.Remove(fp);
				// Aggiorna il marcatore se il dispositivo e' in lista.
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				for (int32 i = 0; i < fDeviceList->CountItems(); i++) {
					DeviceListItem* it = dynamic_cast<DeviceListItem*>(
						fDeviceList->ItemAt(i));
					if (it && it->FingerprintId() == fp) {
						it->SetPriority(false);
						fDeviceList->InvalidateItem(i);
						break;
					}
				}
			}
			_PushPriorityData();
			break;
		}

		case kMsgProgress:
		{
			float value = 0;
			const char* label = nullptr;
			msg->FindFloat("value", &value);
			msg->FindString("label", &label);
			if (fProgressBar->IsHidden())
				fProgressBar->Show();
			fProgressBar->Reset();
			fProgressBar->SetMaxValue(1.0);
			fProgressBar->SetTo(value);
			if (label)
				fProgressBar->SetTrailingText(label);
			break;
		}

		case kMsgSendDone:
		{
			// "quiet": esito intermedio di un invio alla cerchia. Registra
			// solo la cronologia; status e barra li chiude kMsgCircleDone.
			bool quiet = false;
			msg->FindBool("quiet", &quiet);

			const char* status = nullptr;
			const char* checkSent = nullptr;
			msg->FindString("status", &status);
			bool ok = (msg->FindString("sent_file", &checkSent) == B_OK);
			if (!quiet) {
				if (status)
					fHeader->SetStatus(status, ok, !ok);
				if (!fProgressBar->IsHidden())
					fProgressBar->Hide();
			}

			// Cronologia: registra ogni file inviato.
			const char* peer = nullptr;
			int64 totalSize = 0;
			msg->FindString("peer", &peer);
			msg->FindInt64("total_size", &totalSize);
			const char* sentFile = nullptr;
			for (int i = 0;
				msg->FindString("sent_file", i, &sentFile) == B_OK;
				i++) {
				fHistory.Add(true, sentFile,
					peer ? peer : "?", totalSize);
			}
			break;
		}

		case kMsgSendToCircle:
		{
			// Dal file panel: refs presenti, invia subito.
			entry_ref ref;
			if (msg->FindRef("refs", &ref) == B_OK) {
				std::vector<std::string> paths;
				for (int i = 0;
					msg->FindRef("refs", i, &ref) == B_OK; i++) {
					BPath path(&ref);
					if (path.InitCheck() == B_OK)
						paths.push_back(path.Path());
				}
				if (!paths.empty())
					SendToCircle(paths);
				break;
			}

			// File pendenti (da CLI o drag&drop): usali subito.
			if (!fPendingPaths.empty()) {
				std::vector<std::string> paths = fPendingPaths;
				fPendingPaths.clear();
				SendToCircle(paths);
				break;
			}

			// Altrimenti scegli i file: il panel riposta kMsgSendToCircle.
			if (!fFilePanel) {
				fFilePanel = new BFilePanel(B_OPEN_PANEL,
					new BMessenger(this), NULL, B_FILE_NODE,
					true, new BMessage(kMsgSendToCircle));
				fFilePanel->Window()->SetTitle(B_TRANSLATE("Choose files to send"));
			} else {
				fFilePanel->SetMessage(
					new BMessage(kMsgSendToCircle));
			}
			fFilePanel->SetButtonLabel(B_DEFAULT_BUTTON,
				B_TRANSLATE("Send to circle…"));
			fFilePanel->Show();
			break;
		}

		case kMsgAddToBoard:
		{
			// Dall'app (drop sul replicant): pubblica i refs in bacheca.
			entry_ref ref;
			std::vector<std::string> paths;
			for (int i = 0; msg->FindRef("refs", i, &ref) == B_OK; i++) {
				BPath path(&ref);
				if (path.InitCheck() == B_OK)
					paths.push_back(path.Path());
			}
			if (!paths.empty())
				AddToBoard(paths);
			break;
		}

		case kMsgBoardRemove:
		{
			// Dalla BoardWindow: togli un singolo file dalla bacheca.
			const char* path = nullptr;
			msg->FindString("path", &path);
			if (!path)
				break;
			bool removed = false;
			{
				std::lock_guard<std::mutex> lock(fSharedMtx);
				for (auto it = fSharedFiles.begin();
						it != fSharedFiles.end(); ++it) {
					if (it->path == path) {
						fSharedFiles.erase(it);
						removed = true;
						break;
					}
				}
			}
			if (removed)
				_BoardChanged();
			break;
		}

		case kMsgShowBoard:
		{
			if (fBoardWinMsgr.IsValid()) {
				// Gia' aperta: portala in primo piano.
				fBoardWinMsgr.SendMessage(kMsgShowBoard);
			} else {
				BoardWindow* bw = new BoardWindow(BMessenger(this));
				fBoardWinMsgr = BMessenger(bw);
				bw->Show();
				_PushBoardData();
			}
			break;
		}

		case kMsgBoardPickFiles:
		{
			// "Aggiungi file..." dalla BoardWindow: il panel riposta
			// kMsgAddToBoard con i refs scelti.
			if (!fFilePanel) {
				fFilePanel = new BFilePanel(B_OPEN_PANEL,
					new BMessenger(this), NULL, B_FILE_NODE,
					true, new BMessage(kMsgAddToBoard));
				fFilePanel->Window()->SetTitle(B_TRANSLATE("Choose files to send"));
			} else {
				fFilePanel->SetMessage(new BMessage(kMsgAddToBoard));
			}
			fFilePanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Add files…"));
			fFilePanel->Show();
			break;
		}

		case kMsgPeerBoardChanged:
		{
			const char* alias = nullptr;
			const char* host = nullptr;
			const char* fp = nullptr;
			int32 rev = 0;
			msg->FindString("alias", &alias);
			msg->FindString("host", &host);
			msg->FindString("fingerprint", &fp);
			msg->FindInt32("rev", &rev);
			if (!fp)
				break;

			if (rev <= 0) {
				// Bacheca chiusa/svuotata dal peer.
				fRemoteBoards.erase(fp);
				_PushBoardData();
				break;
			}

			// Fetch della lista in un thread: prepare-download (HTTP
			// plain, porta 53318). Il fingerprint in query serve al
			// filtro "solo preferiti" del peer.
			std::string a = alias ? alias : "";
			std::string h = host ? host : "";
			std::string f = fp;
			std::string myFp = fInfo->fingerprint;
			std::thread([this, a, h, f, rev, myFp]() {
				SocketHttpClient http;
				std::string path = std::string(kApiPrepareDownload)
					+ "?fingerprint=" + UrlEncode(myFp);
				HttpResponse resp = http.Post(h, kDownloadPort, path,
					"application/json", "");

				BMessage out(kMsgRemoteBoardFetched);
				out.AddString("alias", a.c_str());
				out.AddString("host", h.c_str());
				out.AddString("fingerprint", f.c_str());
				out.AddInt32("rev", rev);
				bool ok = resp.IsOk();
				if (ok) {
					try {
						JsonValue root = JsonValue::Parse(resp.body);
						if (root.Has("files")) {
							for (const auto& kv
									: root.At("files").Items()) {
								FileMetadata fm
									= FileMetadata::FromJson(kv.second);
								std::string id = fm.id.empty()
									? kv.first : fm.id;
								out.AddString("fid", id.c_str());
								out.AddString("fname",
									fm.fileName.c_str());
								out.AddString("ftype",
									fm.fileType.c_str());
								out.AddInt64("fsize", fm.size);
							}
						}
					} catch (...) {
						ok = false;
					}
				}
				out.AddBool("ok", ok);
				PostMessage(&out);
			}).detach();
			break;
		}

		case kMsgRemoteBoardFetched:
		{
			bool ok = false;
			msg->FindBool("ok", &ok);
			const char* fp = nullptr;
			const char* alias = nullptr;
			const char* host = nullptr;
			int32 rev = 0;
			msg->FindString("fingerprint", &fp);
			msg->FindString("alias", &alias);
			msg->FindString("host", &host);
			msg->FindInt32("rev", &rev);
			if (!fp)
				break;

			if (!ok) {
				// Fetch fallito (server del peer non ancora su?):
				// azzera la rev nota cosi' il prossimo annuncio
				// periodico (max 5 s) fa scattare un nuovo tentativo.
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				for (auto& d : fDevices) {
					if (d.fingerprint == fp) {
						d.boardRev = -1;
						break;
					}
				}
				break;
			}

			RemoteBoard& rb = fRemoteBoards[fp];
			rb.alias = alias ? alias : "?";
			rb.host = host ? host : "";
			rb.fingerprint = fp;
			rb.rev = rev;
			// Chiavi dello snapshot precedente: la lista del peer e'
			// cumulativa e viene rifatta a ogni bump di rev, quindi la
			// notifica deve scattare solo sui file che prima non c'erano.
			std::set<std::string> prevKeys;
			for (const auto& f : rb.files)
				prevKeys.insert(BoardSeenKey(fp, f.id, f.fileName, f.size));
			rb.files.clear();
			for (int32 i = 0; ; i++) {
				const char* id = nullptr;
				if (msg->FindString("fid", i, &id) != B_OK)
					break;
				RemoteBoardFile rf;
				rf.id = id;
				const char* nm = nullptr;
				if (msg->FindString("fname", i, &nm) == B_OK && nm)
					rf.fileName = nm;
				const char* ty = nullptr;
				if (msg->FindString("ftype", i, &ty) == B_OK && ty)
					rf.fileType = ty;
				int64 sz = 0;
				msg->FindInt64("fsize", i, &sz);
				rf.size = sz;
				rb.files.push_back(rf);
			}
			_PushBoardData();

			int fresh = 0;
			for (const auto& f : rb.files) {
				if (prevKeys.count(BoardSeenKey(fp, f.id, f.fileName,
						f.size)) == 0)
					fresh++;
			}
			if (fresh > 0) {
				char buf[128];
				snprintf(buf, sizeof(buf), B_TRANSLATE("%d files on the board"),
					(int)rb.files.size());
				BNotification notif(B_INFORMATION_NOTIFICATION);
				notif.SetGroup("LocalSend");
				notif.SetTitle(rb.alias.c_str());
				notif.SetContent(buf);
				notif.Send();
			}

			// Auto-download dalla cerchia: solo i file non ancora visti.
			// Preferiti E contatti prioritari: sono due liste distinte ma
			// entrambe esprimono fiducia nel peer, e la visibilita' della
			// bacheca ha gia' una modalita' dedicata ai prioritari
			// (kBoardPriority). Limitare l'auto-download ai soli preferiti
			// era un'asimmetria: un peer prioritario poteva vedere la
			// bacheca ma non sincronizzarla.
			if (fSettings->autoDownloadBoard
					&& (fFavorites.Contains(fp) || fPriority.Contains(fp))) {
				for (const auto& rf : rb.files) {
					std::string key = BoardSeenKey(fp, rf.id,
						rf.fileName, rf.size);
					if (fBoardSeen.Contains(key)
							|| fBoardInFlight.count(key) > 0)
						continue;
					fBoardInFlight.insert(key);
					BMessage dl(kMsgBoardDownload);
					dl.AddString("host", rb.host.c_str());
					dl.AddString("alias", rb.alias.c_str());
					dl.AddString("fingerprint", fp);
					dl.AddString("fileId", rf.id.c_str());
					dl.AddString("fileName", rf.fileName.c_str());
					dl.AddInt64("size", rf.size);
					PostMessage(&dl);
				}
			}
			break;
		}

		case kMsgBoardDownload:
		{
			const char* host = nullptr;
			const char* alias = nullptr;
			const char* fp = nullptr;
			const char* fileId = nullptr;
			const char* fileName = nullptr;
			int64 size = 0;
			msg->FindString("host", &host);
			msg->FindString("alias", &alias);
			msg->FindString("fingerprint", &fp);
			msg->FindString("fileId", &fileId);
			msg->FindString("fileName", &fileName);
			msg->FindInt64("size", &size);
			if (!host || !fileId)
				break;

			// Destinazione custom (drag negoziato su una cartella di
			// Tracker) e apertura post-download (menu "Scarica e apri").
			const char* destDirIn = nullptr;
			const char* destNameIn = nullptr;
			bool openAfter = false;
			msg->FindString("destdir", &destDirIn);
			msg->FindString("destname", &destNameIn);
			msg->FindBool("open", &openAfter);

			std::string h = host;
			std::string a = alias ? alias : "?";
			std::string f = fp ? fp : "";
			std::string id = fileId;
			std::string name = (destNameIn && *destNameIn)
				? destNameIn
				: ((fileName && *fileName) ? fileName : fileId);
			std::string destDir = (destDirIn && *destDirIn)
				? destDirIn : fSettings->destDir;
			std::string myFp = fInfo->fingerprint;
			// La chiave del registro usa il nome ORIGINALE del peer:
			// deve restare stabile anche se il drop rinomina il file.
			std::string seenKey = BoardSeenKey(f, id,
				(fileName && *fileName) ? fileName : fileId, size);

			std::thread([this, h, a, f, id, name, size, destDir, myFp,
					seenKey, openAfter]() {
				SocketHttpClient http;
				std::string path = std::string(kApiDownload)
					+ "?sessionId=board&fileId=" + UrlEncode(id)
					+ "&fingerprint=" + UrlEncode(myFp);
				// Evita di sovrascrivere: suffisso numerico.
				std::string finalName = name;
				std::string full = destDir + "/" + finalName;
				for (int n = 2; access(full.c_str(), F_OK) == 0; n++) {
					finalName = name + " (" + std::to_string(n) + ")";
					full = destDir + "/" + finalName;
				}
				// Download scritto su disco a blocchi (niente copia in
				// memoria); su errore GetToFile cancella il file parziale.
				HttpResponse resp = http.GetToFile(h, kDownloadPort, path,
					full);
				bool ok = resp.IsOk();
				if (ok) {
					// Tipo MIME dal contenuto, poi gli stessi attributi
					// LocalSend:* dei file ricevuti via upload: anche questi
					// compaiono nella cronologia (query BFS).
					update_mime_info(full.c_str(), false, true, false);
					ReceivedFileInfo info;
					info.senderAlias = a;
					info.senderFingerprint = f;
					ApplyReceivedInfo(full, info);
				}

				BMessage done(kMsgBoardDownloadDone);
				done.AddBool("ok", ok);
				done.AddString("name", finalName.c_str());
				done.AddString("alias", a.c_str());
				done.AddInt64("size", size);
				done.AddString("seenkey", seenKey.c_str());
				done.AddString("path", full.c_str());
				done.AddBool("open", openAfter);
				PostMessage(&done);
			}).detach();
			break;
		}

		case kMsgBoardDownloadDone:
		{
			bool ok = false;
			msg->FindBool("ok", &ok);
			const char* name = nullptr;
			const char* alias = nullptr;
			const char* seenKey = nullptr;
			int64 size = 0;
			msg->FindString("name", &name);
			msg->FindString("alias", &alias);
			msg->FindString("seenkey", &seenKey);
			msg->FindInt64("size", &size);

			// Esito noto: il file non e' piu' in volo. Anche in caso di
			// errore, cosi' un annuncio successivo puo' ritentare.
			if (seenKey)
				fBoardInFlight.erase(seenKey);

			if (ok && name) {
				if (seenKey)
					fBoardSeen.Add(seenKey);
				// Cronologia: il file ha gli attributi LocalSend:*, la
				// trova la query di HistoryWindow.

				BString status(B_TRANSLATE("Received: "));
				status << name;
				fHeader->SetStatus(status.String(), true, false);

				BNotification notif(B_INFORMATION_NOTIFICATION);
				notif.SetGroup("LocalSend");
				notif.SetTitle(B_TRANSLATE("File received"));
				notif.SetContent(name);
				notif.Send();

				// "Scarica e apri": lancia il file appena salvato con
				// l'applicazione preferita del suo tipo.
				bool openAfter = false;
				msg->FindBool("open", &openAfter);
				const char* fullPath = nullptr;
				msg->FindString("path", &fullPath);
				if (openAfter && fullPath) {
					entry_ref ref;
					if (get_ref_for_path(fullPath, &ref) == B_OK)
						be_roster->Launch(&ref);
				}
			} else if (name) {
				BNotification notif(B_ERROR_NOTIFICATION);
				notif.SetGroup("LocalSend");
				notif.SetTitle(name);
				notif.SetContent(B_TRANSLATE("Send failed"));
				notif.Send();
			}
			break;
		}

		case kMsgCircleDone:
		{
			int32 ok = 0;
			int32 total = 0;
			msg->FindInt32("ok", &ok);
			msg->FindInt32("total", &total);

			char buf[160];
			if (ok == total)
				snprintf(buf, sizeof(buf), B_TRANSLATE("Sent to %d devices"), (int)ok);
			else
				snprintf(buf, sizeof(buf), B_TRANSLATE("Sent to %d of %d devices"),
					(int)ok, (int)total);
			fHeader->SetStatus(buf, ok > 0, ok == 0);
			if (!fProgressBar->IsHidden())
				fProgressBar->Hide();

			BNotification notif(ok == total
				? B_INFORMATION_NOTIFICATION : B_ERROR_NOTIFICATION);
			notif.SetGroup("LocalSend");
			notif.SetTitle("LocalSend");
			notif.SetContent(buf);
			notif.Send();
			break;
		}

		case kMsgSendText:
		{
			int32 sel = fDeviceList->CurrentSelection();
			if (sel < 0) {
				BAlert* alert = new BAlert("LocalSend",
					B_TRANSLATE("Select a device from the list."), B_TRANSLATE("OK"),
					NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
				alert->Go();
			} else {
				TextInputWindow* tw = new TextInputWindow(this);
				tw->Show();
			}
			break;
		}

		case kMsgTextReady:
		{
			const char* text = nullptr;
			msg->FindString("text", &text);
			if (text) {
				std::lock_guard<std::mutex> lock(fDevicesMtx);
				int32 sel = fDeviceList->CurrentSelection();
				if (sel >= 0 && sel < (int32)fDevices.size()) {
					auto& dev = fDevices[sel];
					SendText(dev.host, dev.port, text);
				}
			}
			break;
		}

		case kMsgTextReceived:
		{
			const char* text = nullptr;
			const char* sender = nullptr;
			msg->FindString("text", &text);
			msg->FindString("sender", &sender);
			if (text) {
				BString title(B_TRANSLATE("Message received"));
				if (sender)
					title << " - " << sender;

				fHeader->SetStatus(title.String(), true, false);

				// Finestra dedicata (non modale) con quattro azioni:
				// Salva su file, Apri nell'editor, Copia, Chiudi.
				TextReceivedWindow* w = new TextReceivedWindow(title, text);
				w->Show();

				BNotification notif(B_INFORMATION_NOTIFICATION);
				notif.SetGroup("LocalSend");
				notif.SetTitle(B_TRANSLATE("Message received"));
				notif.SetContent(text);
				notif.Send();

				if (!fProgressBar->IsHidden())
					fProgressBar->Hide();
			}
			break;
		}

		case kMsgShowHistory:
		{
			HistoryWindow* hw = new HistoryWindow(fHistory, BMessenger(this),
				this);
			hw->Show();
			break;
		}

		case kMsgShowSettings:
		{
			// Istanza unica: se e' gia' aperta, la riattiva; il messenger
			// diventa invalido da solo quando l'utente la chiude.
			if (fSettingsWinMsgr.IsValid()) {
				fSettingsWinMsgr.SendMessage(kMsgShowSettings);
			} else {
				SettingsWindow* sw = new SettingsWindow(fSettings, this);
				fSettingsWinMsgr = BMessenger(sw);
				sw->Show();
			}
			break;
		}

		case kMsgSettingsSave:
		{
			// Applica le impostazioni modificate.

			// Nome dispositivo. La scrittura dell'alias e' sotto lock: i
			// lettori off-thread (route del server) usano _MyInfoJson().
			{
				std::lock_guard<std::mutex> lock(fInfoMtx);
				fInfo->alias = fSettings->alias;
			}
			fHeader->SetDeviceName(fSettings->alias.c_str());
			SetTitle(BString("LocalSend - ")
				<< fSettings->alias.c_str());
			// Propaga il nuovo nome al faro multicast (che ha la sua copia):
			// senza questo continuerebbe ad annunciare il nome vecchio.
			{
				BMessage idm(kMsgIdentityChanged);
				idm.AddString("alias", fSettings->alias.c_str());
				be_app->PostMessage(&idm);
			}

			// Cartella di destinazione.
			fSink.SetDir(fSettings->destDir);
			fSink.EnsureDir();

			// Porta: richiede riavvio.
			if (fSettings->port != fInfo->port) {
				fInfo->port = fSettings->port;
				BAlert* alert = new BAlert("LocalSend",
					B_TRANSLATE("Port change will take effect after restart."),
					B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_INFO_ALERT);
				alert->Go();
			}

			// PIN e quickSave: letti direttamente da fSettings
			// nelle route, nessuna azione extra.

			break;
		}

		case B_NODE_MONITOR:
			_BoardNodeChanged(msg);
			break;

		default:
			BWindow::MessageReceived(msg);
	}
}


bool
MainWindow::QuitRequested()
{
	// Se l'utente ha installato il replicant Deskbar, la chiusura della
	// finestra non termina l'app: nascondiamo la finestra e lasciamo
	// vivi l'announcer multicast e il server di ricezione, cosi' il
	// dispositivo continua ad essere visibile sulla LAN. Per uscire
	// davvero serve "Quit" dal menu destro del replicant (kMsgQuitFromTray)
	// o rimuovere prima il replicant dalle impostazioni.
	if (!fAllowQuit && LocalSend::IsDeskbarItemInstalled()) {
		Hide();
		return false;
	}

	StopDownloadServer();
	StopServer();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
MainWindow::SendToSelected()
{
	int32 sel = fDeviceList->CurrentSelection();
	if (sel < 0) {
		BAlert* alert = new BAlert("LocalSend",
			B_TRANSLATE("Select a device from the list."),
			"OK", NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
		alert->Go();
		return;
	}

	// Se ci sono file pendenti (da CLI o drag&drop), inviali subito.
	if (!fPendingPaths.empty()) {
		std::lock_guard<std::mutex> lock(fDevicesMtx);
		if (sel >= 0 && sel < (int32)fDevices.size()) {
			auto& dev = fDevices[sel];
			SendFiles(dev.host, dev.port, fPendingPaths);
			fPendingPaths.clear();
			return;
		}
	}

	SendPendingOrBrowse();
}


void
MainWindow::SendPendingOrBrowse()
{
	if (!fFilePanel) {
		fFilePanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
			NULL, B_FILE_NODE, true, new BMessage(kMsgFileSelected));
		fFilePanel->Window()->SetTitle(B_TRANSLATE("Choose files to send"));
	} else {
		// Il panel e' condiviso con Share-link e cerchia: ripristina
		// messaggio ed etichetta di questo flusso.
		fFilePanel->SetMessage(new BMessage(kMsgFileSelected));
	}
	fFilePanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Send file…"));
	fFilePanel->Show();
}


void
MainWindow::AddPendingFiles(const std::vector<std::string>& paths)
{
	for (const auto& p : paths)
		fPendingPaths.push_back(p);

	// Aggiorna lo stato per mostrare che ci sono file pronti.
	BString status;
	status << fPendingPaths.size();
	if (fPendingPaths.size() == 1)
		status << " file ready";
	else
		status << " files ready";
	fHeader->SetStatus(status.String(), true, false);
}


void
MainWindow::SendText(const std::string& host, int port,
	const std::string& text)
{
	fHeader->SetStatus(B_TRANSLATE("Sending…"));

	std::thread([this, host, port, text]() {
		// Scrivi il testo in un file temporaneo.
		std::string tmpPath = "/tmp/localsend_text_msg.txt";
		FILE* f = fopen(tmpPath.c_str(), "w");
		if (!f)
			return;
		fwrite(text.data(), 1, text.size(), f);
		fclose(f);

		FileMetadata m;
		m.id = "text-1";
		// L'app ufficiale usa il testo stesso come fileName.
		std::string shortName = text.substr(0,
			text.size() > 64 ? 64 : text.size());
		// Rimuovi newline dal nome.
		for (char& c : shortName) {
			if (c == '\n' || c == '\r')
				c = ' ';
		}
		m.fileName = shortName;
		m.size = static_cast<long long>(text.size());
		m.fileType = "text/plain";
		// Testo nel preview solo entro il limite dei messaggi: oltre,
		// viaggia come file .txt normale (come l'app ufficiale).
		if (static_cast<long long>(text.size()) <= kMaxMessageBytes)
			m.preview = text;
		m.localPath = tmpPath;

		std::vector<FileMetadata> files;
		files.push_back(m);

		SocketHttpClient http;
		http.EnableTls();
		UploadSession session(http, *fInfo);
		SendReport report = SendWithPinRetry(session, host, port, files,
			host.c_str());

		remove(tmpPath.c_str());

		BMessage msg(kMsgSendDone);
		if (report.AllSent()) {
			msg.AddString("status", B_TRANSLATE(" files sent successfully"));
			msg.AddString("sent_file", "message.txt");
		} else {
			msg.AddString("status", B_TRANSLATE("Send failed"));
		}
		msg.AddInt64("total_size", (int64)text.size());
		msg.AddString("peer", host.c_str());
		PostMessage(&msg);
	}).detach();
}


void
MainWindow::SendFiles(const std::string& host, int port,
	const std::vector<std::string>& paths)
{
	fHeader->SetStatus(B_TRANSLATE("Sending…"));

	std::thread([this, host, port, paths]() {
		std::vector<FileMetadata> files;
		for (size_t i = 0; i < paths.size(); i++) {
			FileMetadata m;
			std::string id = "file-" + std::to_string(i + 1);
			if (BuildFileMetadata(paths[i], id, m))
				files.push_back(m);
		}
		if (files.empty())
			return;

		// Progresso: mostra la barra a 0%.
		{
			BMessage prog(kMsgProgress);
			prog.AddFloat("value", 0.0f);
			prog.AddString("label", "0%");
			PostMessage(&prog);
		}

		SocketHttpClient http;
		http.EnableTls();
		UploadSession session(http, *fInfo);
		SendReport report = SendWithPinRetry(session, host, port, files,
			host.c_str(),
			[this](long long sent, long long total) {
				if (total <= 0)
					return;
				BMessage prog(kMsgProgress);
				float pct = (float)sent / (float)total;
				prog.AddFloat("value", pct);
				BString label;
				label << (int)(pct * 100) << "%";
				prog.AddString("label", label.String());
				PostMessage(&prog);
			});

		BMessage msg(kMsgSendDone);
		if (report.AllSent()) {
			BString s;
			s << files.size() << B_TRANSLATE(" files sent successfully");
			msg.AddString("status", s.String());
		} else {
			msg.AddString("status", B_TRANSLATE("Send failed"));
		}
		// Passa i file inviati per la cronologia.
		for (const auto& fo : report.files) {
			if (fo.status == FileOutcome::Status::Sent) {
				msg.AddString("sent_file", fo.fileName.c_str());
			}
		}
		// Passa il totale dei byte e il peer.
		long long totalSent = 0;
		for (const auto& f : files)
			totalSent += f.size;
		msg.AddInt64("total_size", totalSent);
		msg.AddString("peer", host.c_str());
		PostMessage(&msg);
	}).detach();
}


void
MainWindow::SendToCircle(const std::vector<std::string>& paths)
{
	if (paths.empty())
		return;

	// Destinatari: i preferiti attualmente online. Copiati sotto lock,
	// il thread di invio lavora sulla fotografia (un peer che sparisce
	// durante il giro fallisce il suo invio, non il giro intero).
	struct Target {
		std::string alias;
		std::string host;
		int port;
	};
	std::vector<Target> targets;
	{
		std::lock_guard<std::mutex> lock(fDevicesMtx);
		for (const auto& d : fDevices) {
			if (fFavorites.Contains(d.fingerprint))
				targets.push_back({d.alias, d.host, d.port});
		}
	}

	if (targets.empty()) {
		BAlert* alert = new BAlert("LocalSend",
			B_TRANSLATE("No favorites online right now."), B_TRANSLATE("OK"),
			NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
		alert->Go();
		return;
	}

	fHeader->SetStatus(B_TRANSLATE("Sending…"));

	// Un solo thread, invii sequenziali: una UploadSession per destinatario.
	std::thread([this, targets, paths]() {
		std::vector<FileMetadata> files;
		for (size_t i = 0; i < paths.size(); i++) {
			FileMetadata m;
			std::string id = "file-" + std::to_string(i + 1);
			if (BuildFileMetadata(paths[i], id, m))
				files.push_back(m);
		}
		if (files.empty())
			return;

		long long totalSize = 0;
		for (const auto& f : files)
			totalSize += f.size;

		int okCount = 0;
		int n = (int)targets.size();
		for (int t = 0; t < n; t++) {
			const Target& tgt = targets[t];
			{
				BMessage prog(kMsgProgress);
				prog.AddFloat("value", (float)t / (float)n);
				BString label;
				label << tgt.alias.c_str()
					<< " (" << t + 1 << "/" << n << ")";
				prog.AddString("label", label.String());
				PostMessage(&prog);
			}

			SocketHttpClient http;
			http.EnableTls();
			UploadSession session(http, *fInfo);
			SendReport report = SendWithPinRetry(session, tgt.host,
				tgt.port, files, tgt.alias.c_str(),
				[this, t, n](long long sent, long long total) {
					if (total <= 0)
						return;
					// Barra unica per tutto il giro: il
					// destinatario t occupa la fetta [t/n, (t+1)/n).
					BMessage prog(kMsgProgress);
					float frac = (float)sent / (float)total;
					prog.AddFloat("value",
						((float)t + frac) / (float)n);
					BString label;
					label << t + 1 << "/" << n << " - "
						<< (int)(frac * 100) << "%";
					prog.AddString("label", label.String());
					PostMessage(&prog);
				});

			if (report.AllSent())
				okCount++;

			// Cronologia per-destinatario: kMsgSendDone "quiet" registra
			// i file inviati senza toccare status/barra (chiude tutto
			// kMsgCircleDone a fine giro).
			BMessage done(kMsgSendDone);
			done.AddBool("quiet", true);
			for (const auto& fo : report.files) {
				if (fo.status == FileOutcome::Status::Sent)
					done.AddString("sent_file", fo.fileName.c_str());
			}
			done.AddInt64("total_size", totalSize);
			done.AddString("peer", tgt.alias.c_str());
			PostMessage(&done);
		}

		BMessage end(kMsgCircleDone);
		end.AddInt32("ok", okCount);
		end.AddInt32("total", n);
		PostMessage(&end);
	}).detach();
}


void
MainWindow::StartDownloadServer(const std::vector<std::string>& files,
	bool showLinkUi)
{
	if (fDownloadActive)
		StopDownloadServer();

	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		fSharedFiles.clear();
		for (const auto& p : files)
			fSharedFiles.push_back({fNextSharedId++, p});
	}

	// Pagina HTML per i browser (link e QR) e download dei suoi link.
	fDownloadServer.Route("GET", "/", [this](const HttpRequest& req) {
		return _BoardIndexPage(req);
	});
	fDownloadServer.Route("GET", "/download", [this](const HttpRequest& req) {
		int gate = _BoardGate(req);
		if (gate != 0)
			return HttpServerResponse::Empty(gate);
		return _ServeSharedFile(atoi(req.Query("id").c_str()));
	});

	// Info + download API del protocollo. Le stesse route di
	// prepare-download/download sono servite anche dal server principale
	// (porta del protocollo, HTTPS), vedi StartServer.
	fDownloadServer.Route("GET", kApiInfo, [this](const HttpRequest&) {
		return HttpServerResponse::Json(200, _MyInfoJson());
	});
	fDownloadServer.Route("POST", kApiPrepareDownload,
		[this](const HttpRequest& req) {
		return _BoardPrepareDownload(req);
	});
	fDownloadServer.Route("GET", kApiDownload, [this](const HttpRequest& req) {
		return _BoardDownload(req);
	});

	if (!fDownloadServer.Start(kDownloadPort)) {
		BAlert* alert = new BAlert("LocalSend",
			B_TRANSLATE("Cannot open port (already in use?)"), B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go();
		return;
	}

	fDownloadActive = true;
	fDownloadThread = std::thread([this]() { fDownloadServer.Run(); });

	if (!showLinkUi) {
		// Avvio silenzioso (drop in bacheca): niente finestra QR ne' link
		// negli appunti. Status essenziale; badge del replicant e peer
		// vengono avvisati da _BoardChanged.
		int count;
		{
			std::lock_guard<std::mutex> lock(fSharedMtx);
			count = (int)fSharedFiles.size();
		}
		char buf[64];
		snprintf(buf, sizeof(buf), B_TRANSLATE("%d files on the board"), count);
		fHeader->SetStatus(buf, true, false);
		_BoardChanged();
		return;
	}

	// Costruisci il link con l'IPv4 dell'interfaccia LAN: gli hostname
	// (gethostname) non si risolvono sulla LAN da telefoni/altri PC,
	// il QR scansionato punterebbe a un nome inesistente. Trucco: un
	// socket UDP "connesso" (senza inviare) al gruppo multicast
	// LocalSend fa scegliere al kernel l'IP sorgente giusto per la
	// LAN, senza dipendenze da getifaddrs (assente su Haiku). Fallback
	// al hostname solo se il trucco fallisce.
	BString host;
	{
		int probe = socket(AF_INET, SOCK_DGRAM, 0);
		if (probe >= 0) {
			sockaddr_in dest{};
			dest.sin_family = AF_INET;
			dest.sin_addr.s_addr = inet_addr(kMulticastGroup);
			dest.sin_port = htons(kDefaultPort);
			if (connect(probe, (sockaddr*)&dest, sizeof(dest)) == 0) {
				sockaddr_in local{};
				socklen_t len = sizeof(local);
				if (getsockname(probe, (sockaddr*)&local, &len) == 0
						&& local.sin_addr.s_addr != 0) {
					char buf[INET_ADDRSTRLEN] = {0};
					if (inet_ntop(AF_INET, &local.sin_addr, buf,
							sizeof(buf)) != nullptr) {
						host = buf;
					}
				}
			}
			close(probe);
		}
	}
	if (host.IsEmpty()) {
		char hostname[256] = {};
		gethostname(hostname, sizeof(hostname));
		host = hostname;
	}

	BString url;
	url << "http://" << host << ":" << kDownloadPort;

	BString status;
	char buf[256];
	snprintf(buf, sizeof(buf), B_TRANSLATE("Link active on port %d. Open in browser:"), kDownloadPort);
	status << buf;
	fHeader->SetStatus(status.String(), true, false);

	// Copia il link negli appunti.
	if (be_clipboard->Lock()) {
		be_clipboard->Clear();
		BMessage* clip = be_clipboard->Data();
		clip->AddData("text/plain", B_MIME_TYPE,
			url.String(), url.Length());
		be_clipboard->Commit();
		be_clipboard->Unlock();
	}

	// Finestra dedicata (non modale): QR del link (scan da mobile),
	// URL selezionabile, Stop condivisione + Chiudi. Il link e' gia'
	// negli appunti (l'alert precedente lo diceva; ora ce lo tiene
	// senza notifica ridondante).
	ShareLinkWindow* w = new ShareLinkWindow(status, url,
		BMessenger(this));
	w->Show();

	_BoardChanged();
}


void
MainWindow::StopDownloadServer()
{
	if (!fDownloadActive)
		return;
	fDownloadServer.Stop();
	if (fDownloadThread.joinable())
		fDownloadThread.join();
	fDownloadActive = false;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		fSharedFiles.clear();
	}
	_BoardChanged();
}


void
MainWindow::AddToBoard(const std::vector<std::string>& paths)
{
	if (paths.empty())
		return;

	// Server fermo: primo drop, avvia la bacheca con questi file, in
	// silenzio (niente finestra QR: quella e' del flusso Share-via-link).
	// StartDownloadServer chiama gia' _BoardChanged a fine avvio.
	if (!fDownloadActive) {
		StartDownloadServer(paths, false);
		return;
	}

	// Server attivo: accoda i nuovi path (dedupe) e notifica il cambio.
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (const auto& p : paths) {
			bool dup = false;
			for (const auto& s : fSharedFiles) {
				if (s.path == p) {
					dup = true;
					break;
				}
			}
			if (!dup) {
				fSharedFiles.push_back({fNextSharedId++, p});
				changed = true;
			}
		}
	}
	if (changed)
		_BoardChanged();
}


HttpServerResponse
MainWindow::_BoardIndexPage(const HttpRequest& req)
{
	int gate = _BoardGate(req);
	if (gate != 0)
		return HttpServerResponse::Empty(gate);

	std::string alias;
	{
		std::lock_guard<std::mutex> lock(fInfoMtx);
		alias = HtmlEscape(fInfo->alias);
	}
	BString html;
	html << "<!DOCTYPE html><html><head>"
		"<meta charset=\"utf-8\">"
		"<meta name=\"viewport\" content=\"width=device-width\">"
		"<title>LocalSend - " << alias.c_str() << "</title>"
		"<style>"
		"body{font-family:sans-serif;max-width:600px;margin:40px auto;"
		"padding:0 20px;background:#f5f5f5}"
		"h1{color:#3c8cdc}"
		"a{display:block;padding:12px 16px;margin:8px 0;"
		"background:#fff;border-radius:8px;color:#333;"
		"text-decoration:none;box-shadow:0 1px 3px rgba(0,0,0,.1)}"
		"a:hover{background:#e8f0fe}"
		".size{color:#888;font-size:0.9em}"
		"</style></head><body>"
		"<h1>LocalSend</h1>"
		"<p>" << alias.c_str() << "</p>";
	std::lock_guard<std::mutex> lock(fSharedMtx);
	for (const auto& f : fSharedFiles) {
		std::string name = f.path;
		size_t slash = name.find_last_of('/');
		if (slash != std::string::npos)
			name = name.substr(slash + 1);
		struct stat st;
		long long sz = stat(f.path.c_str(), &st) == 0 ? st.st_size : 0;
		// Nome con escape: un file chiamato "<script>..." resta testo.
		html << "<a href=\"/download?id=" << (int32)f.id << "\">"
			<< HtmlEscape(name).c_str();
		if (sz >= 1024 * 1024) {
			html << " <span class=\"size\">(" << (int)(sz / (1024 * 1024))
				<< " MB)</span>";
		} else {
			html << " <span class=\"size\">(" << (int)(sz / 1024)
				<< " KB)</span>";
		}
		html << "</a>";
	}
	html << "</body></html>";
	return HttpServerResponse{200, "text/html; charset=utf-8",
		html.String(), "", ""};
}


// prepare-download (download API del protocollo): info del dispositivo +
// sessionId + mappa fileId -> metadati. E' l'endpoint che i peer Haiku e i
// client ufficiali usano per sfogliare la bacheca. Accesso via identita' o
// ?pin= (gate -> 401 se il PIN e' richiesto/errato). La sessionId e'
// stabile ("board"): un client che rinfresca e rimanda il suo ?sessionId=
// ottiene la stessa sessione, cioe' il resume del protocollo. I fileId
// ("file-<id>") sono stabili: togliere un file non rinumera gli altri.
HttpServerResponse
MainWindow::_BoardPrepareDownload(const HttpRequest& req)
{
	if (!fDownloadActive)
		return HttpServerResponse::Empty(403); // bacheca spenta
	int gate = _BoardGate(req);
	if (gate != 0)
		return HttpServerResponse::Empty(gate);
	JsonValue root = JsonValue::Object();
	root["info"] = JsonValue::Parse(_MyInfoJson());
	root["sessionId"] = "board";
	JsonValue filesJson = JsonValue::Object();
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (const auto& f : fSharedFiles) {
			FileMetadata m;
			std::string id = "file-" + std::to_string(f.id);
			if (BuildFileMetadata(f.path, id, m))
				filesJson[id] = m.ToJson();
		}
	}
	root["files"] = filesJson;
	return HttpServerResponse::Json(200, root.Dump());
}


// download (download API del protocollo): fileId "file-<id>".
HttpServerResponse
MainWindow::_BoardDownload(const HttpRequest& req)
{
	if (!fDownloadActive)
		return HttpServerResponse::Empty(403);
	int gate = _BoardGate(req);
	if (gate != 0)
		return HttpServerResponse::Empty(gate);
	if (req.Query("sessionId") != "board")
		return HttpServerResponse::Empty(403);
	std::string fileId = req.Query("fileId");
	int id = -1;
	if (fileId.rfind("file-", 0) == 0)
		id = atoi(fileId.c_str() + 5);
	return _ServeSharedFile(id);
}


HttpServerResponse
MainWindow::_ServeSharedFile(int id)
{
	// Copia il path sotto lock: il server invia poi il file dal disco a
	// blocchi, fuori dal lock e senza caricarlo in memoria.
	std::string path;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (const auto& f : fSharedFiles) {
			if (f.id == id) {
				path = f.path;
				break;
			}
		}
	}
	if (path.empty())
		return HttpServerResponse::Empty(404);

	// Nome file per il Content-Disposition.
	std::string name = path;
	size_t slash = name.find_last_of('/');
	if (slash != std::string::npos)
		name = name.substr(slash + 1);

	return HttpServerResponse::File(path, "application/octet-stream",
		AttachmentHeader(name));
}


void
MainWindow::_BoardChanged()
{
	int count;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		count = (int)fSharedFiles.size();
	}
	fBoardRev++;
	_WatchBoardFiles();

	BMessage m(kMsgBoardChanged);
	m.AddInt32("rev", fBoardRev);
	m.AddBool("active", fDownloadActive);
	m.AddInt32("count", count);
	be_app->PostMessage(&m);

	_PushBoardData();
}


void
MainWindow::_WatchBoardFiles()
{
	// Il node monitor della finestra serve solo alla bacheca: si riparte
	// da zero e si osserva ogni file attualmente pubblicato.
	stop_watching(this);
	fBoardNodes.clear();

	std::vector<std::string> paths;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (const auto& f : fSharedFiles)
			paths.push_back(f.path);
	}
	for (const auto& p : paths) {
		BEntry entry(p.c_str());
		node_ref nref;
		if (entry.GetNodeRef(&nref) != B_OK)
			continue;
		if (watch_node(&nref, B_WATCH_NAME, this) == B_OK)
			fBoardNodes[nref] = p;
	}
}


void
MainWindow::_BoardNodeChanged(BMessage* msg)
{
	int32 opcode;
	int32 device;
	int64 node;
	if (msg->FindInt32("opcode", &opcode) != B_OK
			|| msg->FindInt32("device", &device) != B_OK
			|| msg->FindInt64("node", &node) != B_OK)
		return;
	auto it = fBoardNodes.find(node_ref(device, node));
	if (it == fBoardNodes.end())
		return;
	std::string oldPath = it->second;

	// Nuovo path: vuoto = il file esce dalla bacheca.
	std::string newPath;
	if (opcode == B_ENTRY_MOVED) {
		int64 toDir;
		const char* name;
		if (msg->FindInt64("to directory", &toDir) == B_OK
				&& msg->FindString("name", &name) == B_OK) {
			entry_ref ref(device, toDir, name);
			BPath moved(&ref);
			if (moved.InitCheck() == B_OK) {
				std::string movedPath = moved.Path();
				BPath trash;
				BVolume volume(device);
				bool inTrash = false;
				if (find_directory(B_TRASH_DIRECTORY, &trash, false,
						&volume) == B_OK) {
					std::string trashDir = std::string(trash.Path()) + "/";
					inTrash = movedPath.compare(0, trashDir.size(),
						trashDir) == 0;
				}
				if (!inTrash)
					newPath = movedPath;
			}
		}
	} else if (opcode == B_ENTRY_REMOVED) {
		// Molte app salvano scrivendo un file nuovo e rinominandolo sopra
		// il vecchio: il nodo osservato sparisce ma il path esiste ancora.
		// In quel caso il file resta in bacheca: basta osservare il nodo
		// nuovo.
		if (BEntry(oldPath.c_str()).Exists()) {
			_WatchBoardFiles();
			return;
		}
	} else {
		return;
	}

	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (auto s = fSharedFiles.begin(); s != fSharedFiles.end(); ++s) {
			if (s->path != oldPath)
				continue;
			if (newPath.empty())
				fSharedFiles.erase(s);
			else
				s->path = newPath; // stesso id: per i peer e' lo stesso file
			changed = true;
			break;
		}
	}
	if (changed)
		_BoardChanged(); // ricostruisce anche fBoardNodes
}


void
MainWindow::_PushBoardData()
{
	if (!fBoardWinMsgr.IsValid())
		return;

	BMessage data(kMsgBoardDataChanged);

	// La mia bacheca: nome (display) + path pieno (icona e drag-out).
	{
		std::lock_guard<std::mutex> lock(fSharedMtx);
		for (const auto& f : fSharedFiles) {
			const std::string& p = f.path;
			std::string name = p;
			size_t slash = name.find_last_of('/');
			if (slash != std::string::npos)
				name = name.substr(slash + 1);
			data.AddString("my", name.c_str());
			data.AddString("mypath", p.c_str());
		}
	}

	// Bacheche remote: array paralleli, un elemento per file.
	for (const auto& kv : fRemoteBoards) {
		const RemoteBoard& rb = kv.second;
		for (const auto& f : rb.files) {
			data.AddString("ralias", rb.alias.c_str());
			data.AddString("rhost", rb.host.c_str());
			data.AddString("rfp", rb.fingerprint.c_str());
			data.AddString("rid", f.id.c_str());
			data.AddString("rname", f.fileName.c_str());
			data.AddString("rtype", f.fileType.c_str());
			data.AddInt64("rsize", f.size);
		}
	}

	fBoardWinMsgr.SendMessage(&data);
}


bool
MainWindow::_BoardAccessAllowed(const HttpRequest& req)
{
	if (fSettings->boardVisibility == kBoardEveryone)
		return true;

	// Predicato "questo fingerprint e' ammesso?" secondo la modalita'.
	auto allowed = [this](const std::string& fp) {
		if (fp.empty())
			return false;
		if (fSettings->boardVisibility == kBoardPriority)
			return fPriority.Contains(fp);
		return fFavorites.Contains(fp); // kBoardFavorites
	};

	// Peer Haiku: manda il proprio fingerprint in query (estensione).
	if (allowed(req.Query("fingerprint")))
		return true;

	// Fallback (browser di un contatto ammesso): IP di un peer online noto.
	std::lock_guard<std::mutex> lock(fDevicesMtx);
	for (const auto& d : fDevices) {
		if (d.host == req.clientHost && allowed(d.fingerprint))
			return true;
	}
	return false;
}


int
MainWindow::_BoardGate(const HttpRequest& req)
{
	// Identita' (fingerprint/IP di un contatto) o, in alternativa, ?pin=.
	// Logica pura in DownloadAccessStatus, cosi' e' testabile senza rete.
	return DownloadAccessStatus(_BoardAccessAllowed(req), fSettings->pin,
		req.Query("pin"));
}


void
MainWindow::_PushPriorityData()
{
	if (!fPriorityWinMsgr.IsValid())
		return;
	BMessage data(kMsgPriorityChanged);
	for (const auto& c : fPriority.contacts) {
		data.AddString("fp", c.fingerprint.c_str());
		data.AddString("alias", c.alias.c_str());
	}
	fPriorityWinMsgr.SendMessage(&data);
}


void
MainWindow::_PostPeerStats()
{
	int32 online = 0;
	int32 favOnline = 0;
	{
		std::lock_guard<std::mutex> lock(fDevicesMtx);
		online = (int32)fDevices.size();
		for (const auto& d : fDevices) {
			if (fFavorites.Contains(d.fingerprint))
				favOnline++;
		}
	}
	BMessage m(kMsgPeerStats);
	m.AddInt32("online", online);
	m.AddInt32("favonline", favOnline);
	be_app->PostMessage(&m);
}
