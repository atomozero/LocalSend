// Annuncio e scoperta multicast UDP per LocalSend v2.2 (L2).

#include "net/MulticastAnnouncer.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "protocol/Constants.h"
#include "protocol/Json.h"

namespace LocalSend {

// Intervallo tra annunci (secondi).
static const int kAnnounceInterval = 5;


MulticastAnnouncer::MulticastAnnouncer(const DeviceInfo& info)
	:
	fInfo(info),
	fFd(-1),
	fRunning(false),
	fReconnect(false)
{
}


MulticastAnnouncer::~MulticastAnnouncer()
{
	Stop();
}


bool
MulticastAnnouncer::Start()
{
	// Avvia sempre il thread: se la rete non e' ancora pronta (es. al boot,
	// prima del DHCP) il socket verra' aperto piu' tardi, ritentando.
	fRunning = true;
	fThread = std::thread(&MulticastAnnouncer::Run, this);
	return true;
}


bool
MulticastAnnouncer::_OpenSocket()
{
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0)
		return false;

	int yes = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

	// Bind su porta del protocollo per ricevere annunci degli altri.
	sockaddr_in bindAddr{};
	bindAddr.sin_family = AF_INET;
	bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
	bindAddr.sin_port = htons(kDefaultPort);
	if (bind(fd, (sockaddr*)&bindAddr, sizeof(bindAddr)) < 0) {
		close(fd);
		return false;
	}

	// IP dell'interfaccia LAN: un socket UDP "connesso" al gruppo multicast
	// fa scegliere al kernel l'IP sorgente giusto, senza getifaddrs (assente
	// su Haiku). Serve per agganciare il JOIN e l'invio all'interfaccia
	// giusta: con INADDR_ANY, Haiku puo' agganciare l'interfaccia sbagliata
	// e NON ricevere alcun annuncio (si scopre solo via HTTP /register).
	in_addr_t ifAddr = htonl(INADDR_ANY);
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
						&& local.sin_addr.s_addr != 0)
					ifAddr = local.sin_addr.s_addr;
			}
			close(probe);
		}
	}

	// Entra nel gruppo multicast sull'interfaccia LAN.
	ip_mreq mreq{};
	mreq.imr_multiaddr.s_addr = inet_addr(kMulticastGroup);
	mreq.imr_interface.s_addr = ifAddr;
	if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
			&mreq, sizeof(mreq)) < 0) {
		// Rete non pronta (nessuna interfaccia/rotta): ritenta piu' tardi.
		close(fd);
		return false;
	}

	// Invia gli annunci sull'interfaccia LAN (non su quella di default).
	in_addr mif{};
	mif.s_addr = ifAddr;
	setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &mif, sizeof(mif));

	// TTL = 1: solo LAN locale.
	unsigned char ttl = 1;
	setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));

	std::lock_guard<std::mutex> lock(fFdMtx);
	fFd = fd;
	return true;
}


void
MulticastAnnouncer::_ReopenSocket()
{
	{
		std::lock_guard<std::mutex> lock(fFdMtx);
		if (fFd >= 0) {
			close(fFd);
			fFd = -1;
		}
	}
	while (fRunning && !_OpenSocket())
		usleep(2000000);
}


void
MulticastAnnouncer::Reconnect()
{
	fReconnect = true;
}


void
MulticastAnnouncer::Stop()
{
	if (!fRunning)
		return;
	fRunning = false;
	{
		// Sotto lock: il thread potrebbe star riaprendo il socket.
		std::lock_guard<std::mutex> lock(fFdMtx);
		if (fFd >= 0) {
			// Chiude il socket per sbloccare select().
			shutdown(fFd, SHUT_RDWR);
		}
	}
	if (fThread.joinable())
		fThread.join();
	if (fFd >= 0) {
		close(fFd);
		fFd = -1;
	}
}


void
MulticastAnnouncer::TriggerBurst()
{
	// Annuncio extra fuori dal tick periodico: i peer gia' attivi
	// rispondono in unicast in pochi ms, quindi la lista si popola
	// senza attendere kAnnounceInterval. Safe da thread esterni:
	// sendto e' atomico a livello kernel; fFd e' stabile tra Start/Stop.
	std::lock_guard<std::mutex> lock(fFdMtx);
	if (!fRunning || fFd < 0)
		return;
	sockaddr_in groupAddr{};
	groupAddr.sin_family = AF_INET;
	groupAddr.sin_addr.s_addr = inet_addr(kMulticastGroup);
	groupAddr.sin_port = htons(kDefaultPort);
	std::string annMsg = _AnnounceJson(true);
	sendto(fFd, annMsg.data(), annMsg.size(), 0,
		(sockaddr*)&groupAddr, sizeof(groupAddr));
}


void
MulticastAnnouncer::SetBoard(int boardRev, bool downloadActive)
{
	std::lock_guard<std::mutex> lock(fInfoMtx);
	fInfo.boardRev = boardRev;
	fInfo.download = downloadActive;
}


void
MulticastAnnouncer::SetAlias(const std::string& alias)
{
	std::lock_guard<std::mutex> lock(fInfoMtx);
	fInfo.alias = alias;
}


std::string
MulticastAnnouncer::_AnnounceJson(bool announce)
{
	std::lock_guard<std::mutex> lock(fInfoMtx);
	JsonValue v = fInfo.ToJson();
	v["announce"] = announce;
	return v.Dump();
}


void
MulticastAnnouncer::Run()
{
	// Apri il socket, ritentando finche' la rete non e' pronta: all'avvio al
	// boot l'interfaccia/rotta puo' non esistere ancora. Senza questo l'app
	// resterebbe muta (nessun annuncio, nessuna scoperta) per tutta la
	// sessione.
	while (fRunning && !_OpenSocket())
		usleep(2000000);
	if (!fRunning)
		return;

	sockaddr_in groupAddr{};
	groupAddr.sin_family = AF_INET;
	groupAddr.sin_addr.s_addr = inet_addr(kMulticastGroup);
	groupAddr.sin_port = htons(kDefaultPort);

	// Il fingerprint non cambia mai dopo Start: copia locale, letta senza
	// lock nel loop. Il resto dell'annuncio invece va ricomposto a ogni
	// invio: SetBoard puo' cambiarlo a runtime.
	std::string selfFingerprint;
	{
		std::lock_guard<std::mutex> lock(fInfoMtx);
		selfFingerprint = fInfo.fingerprint;
	}

	// Annuncio iniziale immediato + timer per i successivi.
	{
		std::string annMsg = _AnnounceJson(true);
		sendto(fFd, annMsg.data(), annMsg.size(), 0,
			(sockaddr*)&groupAddr, sizeof(groupAddr));
	}
	time_t lastAnnounce = time(nullptr);

	while (fRunning) {
		// Timeout breve: l'annuncio periodico NON dipende dall'assenza di
		// traffico ma da un timer indipendente (sotto). Cosi' su una LAN
		// affollata continuiamo comunque ad annunciarci, e i peer che ci
		// registrano IN RISPOSTA (es. lo smartphone, che annuncia di rado)
		// restano vivi invece di essere potati per TTL.
		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(fFd, &readSet);

		timeval tv{};
		tv.tv_sec = 1;
		tv.tv_usec = 0;

		int ready = select(fFd + 1, &readSet, nullptr, nullptr, &tv);

		if (!fRunning)
			break;

		// Rete cambiata: socket nuovo sull'interfaccia attuale e annuncio
		// immediato, cosi' i peer ci rivedono senza aspettare il timer.
		if (fReconnect.exchange(false)) {
			_ReopenSocket();
			if (!fRunning)
				break;
			std::string annMsg = _AnnounceJson(true);
			sendto(fFd, annMsg.data(), annMsg.size(), 0,
				(sockaddr*)&groupAddr, sizeof(groupAddr));
			lastAnnounce = time(nullptr);
			continue;
		}

		// Drena TUTTI i pacchetti in coda, non solo il primo: piu' peer
		// possono annunciarsi/rispondere quasi insieme (es. le repliche al
		// nostro annuncio). Con MSG_DONTWAIT il ciclo esce a coda vuota.
		while (ready > 0 && FD_ISSET(fFd, &readSet)) {
			char buf[2048];
			sockaddr_in from{};
			socklen_t fromLen = sizeof(from);
			ssize_t n = recvfrom(fFd, buf, sizeof(buf) - 1, MSG_DONTWAIT,
				(sockaddr*)&from, &fromLen);
			if (n <= 0)
				break;
			buf[n] = 0;

			try {
				JsonValue msg = JsonValue::Parse(std::string(buf, n));
				// Ignora i propri annunci.
				if (msg.Has("fingerprint")
					&& msg.At("fingerprint").AsString()
						== selfFingerprint) {
					continue;
				}

				// Notifica al consumatore (UI): peer sentito (annuncio o
				// reply). Tutti i campi sono opzionali tranne fingerprint.
				if (fPeerCb && msg.Has("alias")
						&& msg.Has("fingerprint")) {
					Peer p;
					p.alias = msg.At("alias").AsString();
					p.fingerprint = msg.At("fingerprint").AsString();
					p.host = inet_ntoa(from.sin_addr);
					p.port = msg.Has("port")
						? static_cast<int>(msg.At("port").AsInt(kDefaultPort))
						: kDefaultPort;
					p.deviceType = msg.Has("deviceType")
						? msg.At("deviceType").AsString()
						: std::string("unknown");
					if (msg.Has("boardRev")) {
						p.boardRev = static_cast<int>(
							msg.At("boardRev").AsInt(0));
					}
					// Riconoscimento Haiku: marcatore "app" (certezza) o,
					// come ripiego, deviceModel "Haiku".
					std::string app = msg.Has("app")
						? msg.At("app").AsString() : std::string();
					std::string model = msg.Has("deviceModel")
						? msg.At("deviceModel").AsString() : std::string();
					p.deviceModel = model;
					p.isHaiku = (app == kAppId) || (model == "Haiku");
					fPeerCb(p);
				}

				// Se e' un annuncio (announce=true), rispondi con
				// announce=false in unicast.
				if (msg.Has("announce")
					&& msg.At("announce").AsBool(false)) {
					std::string replyMsg = _AnnounceJson(false);
					sendto(fFd, replyMsg.data(), replyMsg.size(), 0,
						(sockaddr*)&from, sizeof(from));
				}
			} catch (...) {
				// JSON non valido: ignora.
			}
		}

		// Annuncio periodico su timer indipendente dal traffico: garantisce
		// che ci annunciamo ogni kAnnounceInterval anche a LAN affollata.
		time_t now = time(nullptr);
		if (now - lastAnnounce >= kAnnounceInterval) {
			std::string annMsg = _AnnounceJson(true);
			sendto(fFd, annMsg.data(), annMsg.size(), 0,
				(sockaddr*)&groupAddr, sizeof(groupAddr));
			lastAnnounce = now;
		}
	}
}

} // namespace LocalSend
