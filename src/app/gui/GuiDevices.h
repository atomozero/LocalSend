#ifndef _LOCALSEND_GUI_GUI_DEVICES_H
#define _LOCALSEND_GUI_GUI_DEVICES_H

#include "app/gui/GuiDefs.h"

// --- Dispositivo scoperto in LAN -------------------------------------------

struct DiscoveredDevice {
	std::string alias;
	std::string host;
	int port;
	std::string deviceType;
	// Piattaforma/OS del peer ("Windows", "Linux", "macOS", "iPhone",
	// "Haiku", ...): campo "deviceModel" del protocollo. Vuoto se assente.
	std::string deviceModel;
	std::string fingerprint;
	// Estensione Haiku: revisione della bacheca del peer (0 = nessuna).
	// Aggiornata a ogni annuncio; la Fase 3 la confronta con l'ultima
	// nota per capire quando rifare il fetch della lista.
	int boardRev = 0;
	// True se il peer gira la nostra app Haiku (badge a foglia in lista).
	bool isHaiku = false;
	// Ultima volta che ne abbiamo sentito parlare (annuncio o reply).
	// Aggiornato a ogni pacchetto multicast/unicast valido del peer; il
	// pruning periodico (kMsgPruneDevices) rimuove chi non si fa sentire
	// da kDeviceTimeoutSeconds.
	time_t lastSeen = 0;
};

// TTL: un peer non sentito da N secondi e' considerato offline.
// Tre tick di annuncio (3*5s) + un piccolo cuscinetto coprono jitter / pacchetti
// persi senza far sparire un peer ancora vivo.
static const int kDeviceTimeoutSeconds = 20;
// Ogni quanto sondare via HTTP i peer noti (< TTL, cosi' un peer vivo viene
// rinfrescato piu' volte prima di scadere).
static const int kPeerProbeIntervalSeconds = 7;
// Scansione della sottorete: quanti host sondati insieme e quanto aspettare
// ciascuno (connect e ogni lettura).
static const int kScanConcurrency = 32;
static const int kScanTimeoutMs = 1500;
// Prima scansione dopo l'avvio: il tempo di sentire gli annunci multicast.
static const bigtime_t kScanStartDelay = 6000000;


// Messaggio kMsgPeerHeard per un peer che ha risposto via HTTP (sonda,
// scansione). Porta sempre boardRev: omessa, AddDevice la leggerebbe come
// "bacheca svuotata".
inline BMessage
PeerHeardMessage(const DeviceInfo& info, const std::string& host, int port)
{
	BMessage m(kMsgPeerHeard);
	m.AddString("alias", info.alias.c_str());
	m.AddString("host", host.c_str());
	m.AddInt32("port", port);
	m.AddString("deviceType", info.deviceType.c_str());
	m.AddString("deviceModel", info.deviceModel.c_str());
	m.AddString("fingerprint", info.fingerprint.c_str());
	m.AddInt32("boardRev", info.boardRev);
	m.AddBool("haiku", info.app == kAppId || info.deviceModel == "Haiku");
	return m;
}


// IP locale dell'interfaccia LAN (quella su cui passa il multicast), in
// network order; 0 se non c'e' rete. Un socket UDP "connesso" non invia
// nulla: serve solo a far scegliere al kernel la rotta.
inline in_addr_t
LocalLanAddress()
{
	int probe = socket(AF_INET, SOCK_DGRAM, 0);
	if (probe < 0)
		return 0;
	sockaddr_in dest{};
	dest.sin_family = AF_INET;
	dest.sin_addr.s_addr = inet_addr(kMulticastGroup);
	dest.sin_port = htons(kDefaultPort);
	in_addr_t result = 0;
	if (connect(probe, (sockaddr*)&dest, sizeof(dest)) == 0) {
		sockaddr_in local{};
		socklen_t len = sizeof(local);
		if (getsockname(probe, (sockaddr*)&local, &len) == 0)
			result = local.sin_addr.s_addr;
	}
	close(probe);
	return result;
}
// Anti-flood del prepare-upload: al massimo N richieste per finestra di
// M secondi, oltre le quali si risponde 429 Too Many Requests. Soglia larga:
// un uso legittimo non arriva mai a tante prepare-upload cosi' ravvicinate.
static const int kPrepareRateWindowSeconds = 10;
static const int kPrepareRateMax = 15;
// Cadenza del pruning periodico.
static const int kDevicePruneIntervalSeconds = 5;


// --- Richiesta in arrivo (dal server thread alla GUI) ----------------------

struct IncomingRequest {
	IncomingPrepareUpload data;
	bool accepted = false;
	bool answered = false;
	std::mutex mtx;
	std::condition_variable cv;
};

#endif // _LOCALSEND_GUI_GUI_DEVICES_H
