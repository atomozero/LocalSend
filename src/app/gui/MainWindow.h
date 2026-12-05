#ifndef _LOCALSEND_GUI_MAIN_WINDOW_H
#define _LOCALSEND_GUI_MAIN_WINDOW_H

#include "app/gui/GuiStorage.h"
#include "app/gui/GuiDevices.h"
#include "app/gui/DeviceViews.h"
#include "app/gui/DropZoneView.h"

// --- MainWindow ------------------------------------------------------------

class MainWindow : public BWindow {
public:
	MainWindow(DeviceInfo* info, AppSettings* settings);
	virtual ~MainWindow();

	virtual void MessageReceived(BMessage* msg);
	virtual bool QuitRequested();

	void StartServer(void* sslCtx);
	void StopServer();

	void AddDevice(const DiscoveredDevice& dev);
	void HandleIncoming(IncomingRequest* req);
	void SetStatus(const char* text);
	void AddPendingFiles(const std::vector<std::string>& paths);
	// Pubblica file in bacheca: avvia il download server se fermo,
	// altrimenti accoda (dedupe per path) e notifica il cambio.
	void AddToBoard(const std::vector<std::string>& paths);

	// Esegue un comando di scripting (kMsgScript, preparato da
	// LocalSendApp) e risponde con un B_REPLY.
	void HandleScript(BMessage* msg);

	// Permette al prossimo QuitRequested di chiudere davvero (saltando
	// il pattern hide-on-close usato quando il replicant Deskbar e' presente).
	void SetAllowQuit(bool v) { fAllowQuit = v; }

private:
	void SendToSelected();
	void SendPendingOrBrowse();
	void SendText(const std::string& host, int port,
		const std::string& text);
	void SendFiles(const std::string& host, int port,
		const std::vector<std::string>& paths);
	void SendToCircle(const std::vector<std::string>& paths);
	// showLinkUi: con true (Share via link) mostra la finestra QR e copia
	// il link negli appunti; con false (drop in bacheca) parte in silenzio.
	void StartDownloadServer(const std::vector<std::string>& files,
		bool showLinkUi = true);
	void StopDownloadServer();
	// Handler della bacheca (thread dei server). prepare-download e
	// download sono registrati sia sul download server (porta 53318,
	// HTTP, browser e peer Haiku) sia sul server principale (porta del
	// protocollo), cosi' il flag "download" annunciato vale per la porta
	// annunciata.
	HttpServerResponse _BoardIndexPage(const HttpRequest& req);
	HttpServerResponse _BoardPrepareDownload(const HttpRequest& req);
	HttpServerResponse _BoardDownload(const HttpRequest& req);
	// Serve i byte del file di bacheca con questo id stabile.
	HttpServerResponse _ServeSharedFile(int id);
	// Filtro "bacheca solo ai preferiti" per le route del download server
	// (thread server): fingerprint in query o IP di un preferito online.
	bool _BoardAccessAllowed(const HttpRequest& req);
	// Esito d'accesso alle route del download server come codice HTTP:
	// 0 = ammesso, 401 = PIN richiesto/errato, 403 = rifiutato. Il PIN (se
	// impostato) e' una via d'accesso ALTERNATIVA all'identita', cosi' i peer
	// gia' autorizzati (auto-sync bacheca) non lo devono conoscere.
	int _BoardGate(const HttpRequest& req);
	// Manda lo snapshot completo (mia bacheca + bacheche remote) alla
	// BoardWindow, se aperta (UI-thread).
	void _PushBoardData();
	// Dopo ogni mutazione della bacheca (UI-thread): bump di fBoardRev
	// e notifica all'app (annuncio multicast + replicant iscritti).
	void _BoardChanged();
	// Riallinea il node monitor ai file in bacheca (UI-thread).
	void _WatchBoardFiles();
	// Un file in bacheca e' stato rinominato, spostato o cancellato
	// (messaggio B_NODE_MONITOR, UI-thread).
	void _BoardNodeChanged(BMessage* msg);
	// Posta all'app il conteggio peer online / preferiti online (UI-thread).
	void _PostPeerStats();
	// Manda lo snapshot dei contatti prioritari alla finestra di gestione,
	// se aperta (UI-thread).
	void _PushPriorityData();
	// Rimuove peer non sentiti da kDeviceTimeoutSeconds (UI-thread).
	void PruneStaleDevices();
	// Snapshot thread-safe del nostro DeviceInfo come JSON. Serve ai lettori
	// off-thread (route del server, register-back): l'alias e' una
	// std::string mutata sul looper (kMsgSettingsSave), leggerla dal thread
	// del server senza lock sarebbe una data race. boardRev/download restano
	// senza lock di proposito (word-sized, torn read benigno).
	std::string _MyInfoJson();

	DeviceInfo* fInfo;
	std::mutex fInfoMtx; // protegge l'alias di fInfo (lettori off-thread)
	AppSettings* fSettings;

	HeaderView* fHeader;
	BStatusBar* fProgressBar;
	BListView* fDeviceList;
	BFilePanel* fFilePanel;

	// Barra di stato in basso: conteggio dispositivi + IP locale.
	BStringView* fStatusLeft = nullptr;
	BStringView* fStatusRight = nullptr;
	void _UpdateDeviceCount();
	BString _LocalIpv4();

	// Server in background.
	SocketHttpServer fServer;
	ReceiveSession fSession;
	FileSink fSink;
	std::thread fServerThread;

	// Stato della ricezione, condiviso dai thread del server (una
	// connessione per thread): sessione, contatori, anti-flood.
	std::mutex fRecvMtx;
	bool fPrepareWaiting = false; // un prepare-upload attende la conferma
	int fRecvTotal = 0;
	int fRecvDone = 0;
	time_t fPrepWindowStart = 0;
	int fPrepCount = 0;
	// Progresso in byte della sessione, aggiornato senza lock dagli
	// upload paralleli.
	std::atomic<long long> fRecvBytes{0};
	std::atomic<long long> fRecvTotalBytes{0};
	std::atomic<int> fRecvLastPct{-1};
	// True mentre i server si fermano: chi attende una conferma rinuncia.
	std::atomic<bool> fStopping{false};

	// Chiede all'utente se accettare (dialogo sul thread della finestra) e
	// aspetta la risposta. Chiamato dai thread del server.
	bool _AskAcceptance(const IncomingPrepareUpload& in);
	// Somma n byte al progresso della sessione (thread del server).
	void _RecvProgress(long long n);
	// Chi ci contatta (prepare-upload, register) entra nella lista dei
	// dispositivi con l'IP da cui arriva, come nell'app ufficiale: anche
	// se il suo multicast non ci raggiunge (thread del server).
	void _AddInboundDevice(const DeviceInfo& sender, const std::string& host);
	// Sonda con una register ogni host della /24 locale: trova i
	// dispositivi il cui multicast non arriva (es. Windows che lo invia
	// sull'adattatore virtuale di Hyper-V/WSL). In background.
	void _ScanSubnet();
	std::atomic<bool> fScanning{false};
	// Aggiunge una voce alla cronologia passando dal thread della finestra
	// (chiamabile da qualunque thread).
	void _PostHistory(bool sent, const std::string& name,
		const std::string& peer, long long size);

	// Cronologia e preferiti.
	TransferHistory fHistory;
	Favorites fFavorites;
	PriorityContacts fPriority;

	// File in attesa (da argomento CLI o drag&drop prima della selezione).
	std::vector<std::string> fPendingPaths;

	// Download API (L5): server HTTP plain per condivisione via browser.
	// Da Fase 0 e' la "bacheca": fSharedFiles muta a runtime (AddToBoard)
	// mentre il thread del server la legge, quindi va protetta da mutex.
	SocketHttpServer fDownloadServer;
	std::thread fDownloadThread;
	std::mutex fSharedMtx;
	// File in bacheca. L'id e' assegnato alla pubblicazione e non cambia
	// (fileId "file-<id>"): togliere un file non rinumera gli altri, cosi'
	// un peer non scarica mai un file diverso da quello che ha scelto.
	// Parte da un valore legato all'orologio per non riusare gli id di
	// un avvio precedente.
	struct SharedFile {
		int id;
		std::string path;
	};
	std::vector<SharedFile> fSharedFiles;
	int fNextSharedId = static_cast<int>(time(nullptr) % 1000000) * 1000;
	// Node monitor sui file in bacheca: nodo -> path attuale. Se un file
	// viene rinominato o spostato la bacheca segue il nuovo path; se viene
	// cancellato o messo nel Cestino esce dalla bacheca. Solo UI-thread.
	std::map<node_ref, std::string> fBoardNodes;
	// Letto anche dai thread dei server (handler della bacheca).
	std::atomic<bool> fDownloadActive{false};
	int fBoardRev = 0; // revisione bacheca, annunciata via multicast

	// Bacheche remote (Fase 3): per fingerprint, solo UI-thread.
	std::map<std::string, RemoteBoard> fRemoteBoards;
	// Registro dei file gia' scaricati in auto-download.
	BoardSeen fBoardSeen;
	// Auto-download in corso, per chiave BoardSeenKey. fBoardSeen viene
	// scritto solo a trasferimento concluso: senza questo registro un
	// refetch mentre un file grosso e' ancora in volo ne posterebbe un
	// secondo download, salvato con suffisso " (2)". Solo UI-thread.
	std::set<std::string> fBoardInFlight;
	// Finestra Bacheca, se aperta (invalida quando l'utente la chiude).
	BMessenger fBoardWinMsgr;
	// Finestra di gestione contatti prioritari, se aperta.
	BMessenger fPriorityWinMsgr;
	// Finestra Impostazioni, se aperta (singola istanza: invalida alla chiusura).
	BMessenger fSettingsWinMsgr;

	// Dispositivi scoperti.
	std::mutex fDevicesMtx;
	std::vector<DiscoveredDevice> fDevices;

	// True quando l'app sta uscendo davvero (es. da "Quit" del replicant):
	// QuitRequested deve chiudere invece di nascondere la finestra.
	bool fAllowQuit = false;

	// Timer periodico: posta kMsgPruneDevices ogni kDevicePruneIntervalSeconds.
	BMessageRunner* fPruneRunner = nullptr;
	BMessageRunner* fProbeRunner = nullptr; // sonda HTTP periodica dei peer
};

#endif // _LOCALSEND_GUI_MAIN_WINDOW_H
