#ifndef _LOCALSEND_GUI_GUI_STORAGE_H
#define _LOCALSEND_GUI_GUI_STORAGE_H

#include "app/gui/GuiDefs.h"

// --- Impostazioni persistenti ----------------------------------------------

// I file di stato sono BMessage appiattiti (Flatten/Unflatten), il formato
// delle impostazioni delle app Haiku. Le versioni fino alla 1.5.3 usavano
// file di testo: chi non trova un BMessage legge il testo, e il primo
// salvataggio lo converte.

// Legge un BMessage appiattito; false se il file manca o non e' un BMessage.
inline bool
LoadMessageFile(const std::string& path, BMessage* msg)
{
	BFile file(path.c_str(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return false;
	return msg->Unflatten(&file) == B_OK;
}


// Scrive un BMessage appiattito in modo atomico (file temporaneo + rename).
inline void
SaveMessageFile(const std::string& path, const BMessage& msg)
{
	std::string tmp = path + ".tmp";
	{
		BFile file(tmp.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
		if (file.InitCheck() != B_OK || msg.Flatten(&file) != B_OK) {
			remove(tmp.c_str());
			return;
		}
		file.Sync();
	}
	if (rename(tmp.c_str(), path.c_str()) != 0)
		remove(tmp.c_str());
}


// Chi puo' vedere e scaricare dalla bacheca (porta 53318).
enum BoardVisibility {
	kBoardEveryone = 0,		// chiunque sulla LAN (comportamento storico)
	kBoardFavorites = 1,	// solo i preferiti (la cerchia)
	kBoardPriority = 2		// solo i contatti prioritari (lista dedicata)
};

struct AppSettings {
	std::string alias = "Haiku Box";
	// Relativo -> risolto contro la home (vedi migrazione all'avvio):
	// "Downloads" e' la cartella standard della home Haiku.
	std::string destDir = "Downloads";
	int port = 53317;
	std::string pin;
	bool quickSave = false;
	bool https = true;
	// True quando l'utente ha installato il replicant nella Deskbar.
	// Persistito perche' la Deskbar non sempre rigenera lo shelf al boot:
	// se il flag e' true e il replicant manca all'avvio dell'app, lo
	// re-installiamo noi.
	bool deskbarItem = false;
	// Se true, i trasferimenti dai fingerprint nei preferiti non aprono
	// il dialog di conferma: passano al ricevente immediatamente e
	// arriva solo la notifica di sistema. Default true per continuita'
	// col comportamento storico (era hard-coded).
	bool autoAcceptFavorites = true;
	// Se true, i file nuovi in bacheca sui preferiti vengono scaricati
	// da soli (con registro dei gia' scaricati). Default off: opt-in.
	bool autoDownloadBoard = false;
	// Chi puo' vedere/scaricare dalla bacheca (porta 53318): tutti, i
	// preferiti, o i soli contatti prioritari. Default: tutti (storico).
	// Il filtro guarda il fingerprint in query o l'IP di un peer noto
	// online; un estraneo riceve 403.
	int boardVisibility = kBoardEveryone;

	// Ritorna true se il file esisteva: il chiamante distingue il primo
	// avvio (nessun settings) per generare un alias casuale una volta sola.
	bool Load(const std::string& path)
	{
		BMessage msg;
		if (!LoadMessageFile(path, &msg))
			return _LoadText(path);
		BString str;
		if (msg.FindString("alias", &str) == B_OK) alias = str.String();
		if (msg.FindString("destDir", &str) == B_OK) destDir = str.String();
		if (msg.FindString("pin", &str) == B_OK) pin = str.String();
		int32 value;
		if (msg.FindInt32("port", &value) == B_OK) port = value;
		if (msg.FindInt32("boardVisibility", &value) == B_OK)
			boardVisibility = value;
		msg.FindBool("quickSave", &quickSave);
		msg.FindBool("https", &https);
		msg.FindBool("deskbarItem", &deskbarItem);
		msg.FindBool("autoAcceptFavorites", &autoAcceptFavorites);
		msg.FindBool("autoDownloadBoard", &autoDownloadBoard);
		return true;
	}

	void Save(const std::string& path) const
	{
		BMessage msg;
		msg.AddString("alias", alias.c_str());
		msg.AddString("destDir", destDir.c_str());
		msg.AddInt32("port", port);
		msg.AddString("pin", pin.c_str());
		msg.AddBool("quickSave", quickSave);
		msg.AddBool("https", https);
		msg.AddBool("deskbarItem", deskbarItem);
		msg.AddBool("autoAcceptFavorites", autoAcceptFavorites);
		msg.AddBool("autoDownloadBoard", autoDownloadBoard);
		msg.AddInt32("boardVisibility", boardVisibility);
		SaveMessageFile(path, msg);
	}

private:
	// Formato testo "chiave=valore" della 1.5.3 e precedenti.
	bool _LoadText(const std::string& path)
	{
		FILE* f = fopen(path.c_str(), "r");
		if (!f)
			return false;
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			std::string l(line);
			size_t eq = l.find('=');
			if (eq == std::string::npos)
				continue;
			std::string key = l.substr(0, eq);
			std::string val = l.substr(eq + 1);
			while (!val.empty()
				&& (val.back() == '\n' || val.back() == '\r'))
				val.pop_back();
			if (key == "alias") alias = val;
			else if (key == "destDir") destDir = val;
			else if (key == "port") port = atoi(val.c_str());
			else if (key == "pin") pin = val;
			else if (key == "quickSave") quickSave = (val == "1");
			else if (key == "https") https = (val == "1");
			else if (key == "deskbarItem") deskbarItem = (val == "1");
			else if (key == "autoAcceptFavorites")
				autoAcceptFavorites = (val == "1");
			else if (key == "autoDownloadBoard")
				autoDownloadBoard = (val == "1");
			else if (key == "boardVisibility")
				boardVisibility = atoi(val.c_str());
			else if (key == "boardFavoritesOnly") {
				// Migrazione dalla vecchia chiave booleana.
				if (val == "1" && boardVisibility == kBoardEveryone)
					boardVisibility = kBoardFavorites;
			}
			// "language": chiave storica ignorata (ora la lingua segue
			// le preferenze di sistema tramite il Locale Kit).
		}
		fclose(f);
		return true;
	}
};

// File di stato in ~/config/settings/LocalSend (vedi SettingsPaths.h). Le
// versioni fino alla 1.5.3 li scrivevano nella cartella corrente con il
// prefisso "localsend_": LocalSendApp li migra al primo avvio.
static const char* const kSettingsFile = "settings";
static const char* const kHistoryFile = "history";
static const int kMaxHistoryEntries = 30;


// Nome del dispositivo generato al primo avvio: un aggettivo + un nome che
// strizza l'occhio a Haiku/BeOS. E' l'alias che gli altri vedono in rete;
// l'utente puo' sempre cambiarlo dalle Impostazioni.
inline std::string
GenerateRandomAlias()
{
	static const char* kAdjectives[] = {
		"Blue", "Yellow", "Swift", "Cosmic", "Retro", "Turbo", "Pixel",
		"Amber", "Silent", "Vivid", "Nimble", "Electric", "Mellow",
		"Snappy", "Groovy"
	};
	static const char* kNouns[] = {
		"Haiku", "BeBox", "Deskbar", "Tracker", "Replicant", "Leaf",
		"Pulse", "NetPositive", "Dano", "Zeta", "GeekPort", "BFS",
		"WebPositive", "StyledEdit", "Gobe", "Bootman", "Sen", "Koan"
	};
	const int nAdj = sizeof(kAdjectives) / sizeof(kAdjectives[0]);
	const int nNoun = sizeof(kNouns) / sizeof(kNouns[0]);

	// Seed da system_time (microsecondi dall'avvio): niente rand() globale
	// da riseminare, basta e avanza per la scelta di due indici.
	bigtime_t t = system_time();
	unsigned r = (unsigned)(t ^ (t >> 21) ^ (t << 7));
	std::string alias = kAdjectives[r % nAdj];
	alias += " ";
	alias += kNouns[(r / nAdj) % nNoun];
	return alias;
}


// --- Cronologia trasferimenti ----------------------------------------------

struct HistoryEntry {
	bool sent;            // true = inviato, false = ricevuto
	std::string fileName;
	std::string peer;     // alias del dispositivo
	std::string date;     // YYYY-MM-DD HH:MM
	long long size;
	std::string path;     // file su disco (solo voci dalla query BFS)
};


// Data della cronologia ("YYYY-MM-DD HH:MM", ora locale): ordinabile come
// stringa.
inline std::string
HistoryDate(time_t when)
{
	struct tm t;
	localtime_r(&when, &t);
	char buf[64];
	snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d",
		t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
	return buf;
}

struct TransferHistory {
	// Voci salvate: invii, messaggi di testo e le ricezioni registrate
	// fino alla 1.5.3. I file ricevuti dalla 1.6 in poi vengono invece
	// dalla query sugli attributi LocalSend:* (ReceivedFilesQuery).
	std::vector<HistoryEntry> entries;
	time_t clearedAt = 0; // ricezioni da mostrare: solo dopo questo istante

	void Add(bool sent, const std::string& fileName,
		const std::string& peer, long long size)
	{
		HistoryEntry e;
		e.sent = sent;
		e.fileName = fileName;
		e.peer = peer;
		e.size = size;
		e.date = HistoryDate(time(nullptr));
		entries.push_back(e);
		if ((int)entries.size() > kMaxHistoryEntries)
			entries.erase(entries.begin());
		Save();
	}

	// Svuota la cronologia. I file ricevuti (trovati con la query BFS)
	// non perdono i loro attributi: si ricorda solo da quando ripartire.
	void Clear()
	{
		entries.clear();
		clearedAt = time(nullptr);
		Save();
	}

	void Load()
	{
		BMessage msg;
		if (!LoadMessageFile(SettingsPath(kHistoryFile), &msg)) {
			_LoadText();
			return;
		}
		clearedAt = static_cast<time_t>(msg.GetInt64("clearedAt", 0));
		HistoryEntry e;
		const char* str;
		for (int32 i = 0; msg.FindString("name", i, &str) == B_OK; i++) {
			e.fileName = str;
			e.sent = msg.GetBool("sent", i, false);
			e.date = msg.GetString("date", i, "");
			e.peer = msg.GetString("peer", i, "");
			e.size = msg.GetInt64("size", i, 0);
			entries.push_back(e);
		}
	}

	void Save() const
	{
		BMessage msg;
		msg.AddInt64("clearedAt", static_cast<int64>(clearedAt));
		for (const auto& e : entries) {
			msg.AddString("name", e.fileName.c_str());
			msg.AddBool("sent", e.sent);
			msg.AddString("date", e.date.c_str());
			msg.AddString("peer", e.peer.c_str());
			msg.AddInt64("size", e.size);
		}
		SaveMessageFile(SettingsPath(kHistoryFile), msg);
	}

private:
	// Formato testo della 1.5.3 e precedenti (righe separate da TAB).
	void _LoadText()
	{
		FILE* f = fopen(SettingsPath(kHistoryFile).c_str(), "r");
		if (!f)
			return;
		char line[1024];
		while (fgets(line, sizeof(line), f)) {
			std::string l(line);
			while (!l.empty() && (l.back() == '\n' || l.back() == '\r'))
				l.pop_back();
			// Formato: S|R<TAB>date<TAB>peer<TAB>size<TAB>fileName
			HistoryEntry e;
			size_t p1 = l.find('\t');
			if (p1 == std::string::npos) continue;
			e.sent = (l[0] == 'S');
			size_t p2 = l.find('\t', p1 + 1);
			if (p2 == std::string::npos) continue;
			e.date = l.substr(p1 + 1, p2 - p1 - 1);
			size_t p3 = l.find('\t', p2 + 1);
			if (p3 == std::string::npos) continue;
			e.peer = l.substr(p2 + 1, p3 - p2 - 1);
			size_t p4 = l.find('\t', p3 + 1);
			if (p4 == std::string::npos) continue;
			e.size = atoll(l.c_str() + p3 + 1);
			e.fileName = l.substr(p4 + 1);
			entries.push_back(e);
		}
		fclose(f);
	}
};


// --- Preferiti (dispositivi salvati) ----------------------------------------

static const char* const kFavoritesFile = "favorites";

struct Favorites {
	// Fingerprint dei dispositivi preferiti.
	std::vector<std::string> fingerprints;

	bool Contains(const std::string& fp) const
	{
		for (const auto& f : fingerprints) {
			if (f == fp)
				return true;
		}
		return false;
	}

	void Add(const std::string& fp)
	{
		if (!Contains(fp)) {
			fingerprints.push_back(fp);
			Save();
		}
	}

	void Remove(const std::string& fp)
	{
		for (auto it = fingerprints.begin();
			it != fingerprints.end(); ++it) {
			if (*it == fp) {
				fingerprints.erase(it);
				Save();
				return;
			}
		}
	}

	void Load()
	{
		BMessage msg;
		if (!LoadMessageFile(SettingsPath(kFavoritesFile), &msg)) {
			_LoadText();
			return;
		}
		const char* fp;
		for (int32 i = 0; msg.FindString("fingerprint", i, &fp) == B_OK; i++)
			fingerprints.push_back(fp);
	}

	void Save() const
	{
		BMessage msg;
		for (const auto& fp : fingerprints)
			msg.AddString("fingerprint", fp.c_str());
		SaveMessageFile(SettingsPath(kFavoritesFile), msg);
	}

private:
	// Formato testo della 1.5.3 e precedenti (un fingerprint per riga).
	void _LoadText()
	{
		FILE* f = fopen(SettingsPath(kFavoritesFile).c_str(), "r");
		if (!f)
			return;
		char line[256];
		while (fgets(line, sizeof(line), f)) {
			std::string l(line);
			while (!l.empty()
				&& (l.back() == '\n' || l.back() == '\r'))
				l.pop_back();
			if (!l.empty())
				fingerprints.push_back(l);
		}
		fclose(f);
	}
};


// --- Contatti prioritari -----------------------------------------------------

static const char* const kPriorityFile = "priority";

// Cerchia ristretta e "profilata" che puo' vedere la bacheca quando la
// visibilita' e' impostata su "solo contatti prioritari". Lista dedicata,
// indipendente dai preferiti: qui l'identita' e' il fingerprint TLS (stabile
// e crittografico), l'alias e' il nome con cui il contatto e' stato aggiunto.
struct PriorityContact {
	std::string fingerprint;
	std::string alias;
};

struct PriorityContacts {
	std::vector<PriorityContact> contacts;

	bool Contains(const std::string& fp) const
	{
		for (const auto& c : contacts) {
			if (c.fingerprint == fp)
				return true;
		}
		return false;
	}

	// Aggiunge (o aggiorna l'alias di) un contatto identificato dal
	// fingerprint. L'alias e' il "profilo" leggibile mostrato all'utente.
	void Add(const std::string& fp, const std::string& alias)
	{
		if (fp.empty())
			return;
		for (auto& c : contacts) {
			if (c.fingerprint == fp) {
				if (!alias.empty() && c.alias != alias) {
					c.alias = alias;
					Save();
				}
				return;
			}
		}
		contacts.push_back({fp, alias});
		Save();
	}

	void Remove(const std::string& fp)
	{
		for (auto it = contacts.begin(); it != contacts.end(); ++it) {
			if (it->fingerprint == fp) {
				contacts.erase(it);
				Save();
				return;
			}
		}
	}

	void Load()
	{
		BMessage msg;
		if (!LoadMessageFile(SettingsPath(kPriorityFile), &msg)) {
			_LoadText();
			return;
		}
		const char* fp;
		for (int32 i = 0; msg.FindString("fingerprint", i, &fp) == B_OK;
				i++) {
			PriorityContact c;
			c.fingerprint = fp;
			c.alias = msg.GetString("alias", i, "");
			contacts.push_back(c);
		}
	}

	void Save() const
	{
		BMessage msg;
		for (const auto& c : contacts) {
			msg.AddString("fingerprint", c.fingerprint.c_str());
			msg.AddString("alias", c.alias.c_str());
		}
		SaveMessageFile(SettingsPath(kPriorityFile), msg);
	}

private:
	// Formato testo della 1.5.3 e precedenti (fingerprint<TAB>alias).
	void _LoadText()
	{
		FILE* f = fopen(SettingsPath(kPriorityFile).c_str(), "r");
		if (!f)
			return;
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			std::string l(line);
			while (!l.empty()
				&& (l.back() == '\n' || l.back() == '\r'))
				l.pop_back();
			if (l.empty())
				continue;
			// Formato: fingerprint<TAB>alias. Alias opzionale.
			size_t tab = l.find('\t');
			PriorityContact c;
			if (tab == std::string::npos) {
				c.fingerprint = l;
			} else {
				c.fingerprint = l.substr(0, tab);
				c.alias = l.substr(tab + 1);
			}
			if (!c.fingerprint.empty())
				contacts.push_back(c);
		}
		fclose(f);
	}
};


// --- Registro bacheca: file gia' scaricati -----------------------------------

static const char* const kBoardSeenFile = "board_seen";

// Ricorda quali file di bacheca remota sono gia' stati scaricati
// (auto-download): il boardRev del peer cresce a ogni aggiunta e la lista
// e' cumulativa, senza registro riscaricheremmo tutto a ogni bump.
struct BoardSeen {
	std::set<std::string> keys;

	bool Contains(const std::string& k) const { return keys.count(k) > 0; }

	void Add(const std::string& k)
	{
		if (keys.insert(k).second)
			Save();
	}

	void Load()
	{
		BMessage msg;
		if (!LoadMessageFile(SettingsPath(kBoardSeenFile), &msg)) {
			_LoadText();
			return;
		}
		const char* key;
		for (int32 i = 0; msg.FindString("key", i, &key) == B_OK; i++)
			keys.insert(key);
	}

	void Save() const
	{
		BMessage msg;
		for (const auto& k : keys)
			msg.AddString("key", k.c_str());
		SaveMessageFile(SettingsPath(kBoardSeenFile), msg);
	}

private:
	// Formato testo della 1.5.3 e precedenti (una chiave per riga).
	void _LoadText()
	{
		FILE* f = fopen(SettingsPath(kBoardSeenFile).c_str(), "r");
		if (!f)
			return;
		char line[512];
		while (fgets(line, sizeof(line), f)) {
			std::string l(line);
			while (!l.empty()
				&& (l.back() == '\n' || l.back() == '\r'))
				l.pop_back();
			if (!l.empty())
				keys.insert(l);
		}
		fclose(f);
	}
};

// Chiave del registro: identifica un file di bacheca di un peer in modo
// stabile tra un fetch e l'altro (id + nome + dimensione).
inline std::string
BoardSeenKey(const std::string& fingerprint, const std::string& fileId,
	const std::string& fileName, long long size)
{
	return fingerprint + "\t" + fileId + "|" + fileName + "|"
		+ std::to_string(size);
}


// --- Bacheca remota (lato osservatore) ---------------------------------------

struct RemoteBoardFile {
	std::string id;       // fileId del peer ("file-N")
	std::string fileName;
	std::string fileType; // MIME: icona in BoardWindow e drag negoziato
	long long size = 0;
};

// Snapshot della bacheca di un peer, aggiornato al cambio di boardRev.
// Toccato SOLO dal thread della MainWindow: i thread di fetch consegnano
// i dati via kMsgRemoteBoardFetched.
struct RemoteBoard {
	std::string alias;
	std::string host;
	std::string fingerprint;
	int rev = 0;
	std::vector<RemoteBoardFile> files;
};

#endif // _LOCALSEND_GUI_GUI_STORAGE_H
