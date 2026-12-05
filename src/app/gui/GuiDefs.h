// Definizioni comuni della GUI di LocalSend: include, contesto di
// traduzione e codici dei messaggi scambiati tra finestre, app e thread.

#ifndef _LOCALSEND_GUI_GUI_DEFS_H
#define _LOCALSEND_GUI_GUI_DEFS_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <Application.h>
#include <PropertyInfo.h>
#include <Alert.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Entry.h>
#include <Mime.h>
#include <NodeInfo.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Clipboard.h>
#include <File.h>
#include <FindDirectory.h>
#include <IconUtils.h>
#include <Resources.h>
#include <Roster.h>
#include <ControlLook.h>
#include <FilePanel.h>
#include <Font.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <LocaleRoster.h>
#include <ListView.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <MenuField.h>
#include <Notification.h>
#include <PopUpMenu.h>
#include <Path.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <Query.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <NetworkNotifications.h>
#include <Region.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <Shape.h>
#include <StatusBar.h>
#include <StringItem.h>
#include <TabView.h>
#include <StringView.h>
#include <TextView.h>
#include <View.h>
#include <Window.h>

#include <OS.h>

#include <csignal>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <condition_variable>

#include <qrencode.h>

#include "app/DeskbarItem.h"
#include "app/SettingsPaths.h"
#include "replicant/DesktopReplicant.h"
#include "net/MulticastAnnouncer.h"
#include "net/TlsContext.h"
#include "net/haiku/SocketHttpClient.h"
#include "net/haiku/SocketHttpServer.h"
#include "protocol/Constants.h"
#include "protocol/Fingerprint.h"
#include "protocol/Models.h"
#include "client/FileSource.h"
#include "client/UploadSession.h"

// Contesto del Locale Kit: raggruppa le stringhe di questo file nel catalogo.
// Deve precedere il primo B_TRANSLATE. La lingua segue le preferenze di
// sistema (Preferenze > Locale); niente selettore in-app.
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LocalSend"
#include "server/FileSink.h"
#include "server/ReceiveSession.h"
#include "server/UploadReceiver.h"

using namespace LocalSend;

// Codici messaggio.
enum {
	kMsgSendFile		= 'SEND',
	kMsgFileSelected	= 'FSEL',
	kMsgIncoming		= 'INCM',
	kMsgAddHistory		= 'HADD',	// server -> window: voce di cronologia
	kMsgFileReceived	= 'FRCV',
	kMsgDeviceFound		= 'DSCV',
	kMsgSendDone		= 'SDNE',
	kMsgProgress		= 'PROG',
	kMsgDeviceInvoked	= 'DINV',
	kMsgDropOnDevice	= 'DROP',	// lista -> window: file lasciati su una riga
	kMsgShowSettings	= 'SETT',
	kMsgSettingsSave	= 'SSAV',
	kMsgBrowseDir		= 'BRWD',
	kMsgDirSelected		= 'DSEL',
	kMsgShowHistory		= 'HIST',
	kMsgClearHistory	= 'HCLR',	// HistoryWindow -> window: svuota
	kMsgHistoryOpen		= 'HOPN',	// interno a HistoryWindow
	kMsgSendText		= 'STXT',
	kMsgTextReady		= 'TXRD',
	kMsgTextReceived	= 'TXRC',
	kMsgToggleFavorite	= 'TFAV',
	// Contatti prioritari: cerchia ristretta che puo' vedere la bacheca
	// (lista dedicata, separata dai preferiti). Toggle dal menu contestuale
	// della lista dispositivi; gestione dalla finestra dedicata.
	kMsgTogglePriority	= 'TPRI',
	kMsgManagePriority	= 'MPRI',	// apri la finestra di gestione
	kMsgPriorityRemove	= 'PRMV',	// finestra -> window: rimuovi un contatto
	kMsgPriorityChanged	= 'PCHG',	// window -> finestra: lista aggiornata
	kMsgPendingFiles	= 'PEND',
	kMsgShareLink		= 'SLNK',
	kMsgStopShare		= 'SSHR',
	kMsgAbout			= 'ABOU',
	kMsgToggleDeskbar	= 'TDBR',
	// Inviato dal replicant Deskbar (voce di menu destro "Quit"): chiede
	// l'uscita vera, bypassando l'hide-on-close.
	kMsgQuitFromTray	= 'QFTR',
	// Tick periodico del BMessageRunner: rimuove i peer non sentiti
	// da troppo tempo (TTL "last-seen").
	kMsgPruneDevices	= 'PRUN',
	// Sonda periodica dei peer noti via HTTP GET /info: li tiene vivi anche
	// quando il multicast in ingresso non arriva (reti che non lo inoltrano).
	kMsgProbePeers		= 'PROB',
	// Pulsante Refresh nella UI: forza un annuncio extra cosi' i peer
	// rispondono in unicast e la lista si rinfresca subito.
	kMsgRefreshDevices	= 'RFSH',
	kMsgScanSubnet		= 'SCAN',	// scansione HTTP della sottorete /24
	// Inviato da MainWindow a LocalSendApp per chiedere all'announcer
	// di sparare un burst (l'announcer e' di proprieta' dell'app).
	kMsgTriggerBurst	= 'BURS',
	// Pulsanti del dialog "Testo ricevuto".
	kMsgTxRxCopy		= 'TXCP',
	kMsgTxRxOpen		= 'TXOP',
	kMsgTxRxSave		= 'TXSV',
	kMsgTxRxSaveTo		= 'TXST',

	// Fase 1 "cerchia": invio in sequenza a tutti i preferiti online.
	// kMsgSendToCircle avvia il flusso (pulsante/file panel), kMsgCircleDone
	// arriva dal thread di invio con l'esito aggregato (ok/total).
	kMsgSendToCircle	= 'SCRC',
	kMsgCircleDone		= 'CDNE',

	// Fase 0 "bacheca": canale app <-> replicant e propagazione dei
	// cambiamenti. I replicant (Deskbar/desktop) si iscrivono con BSUB
	// passando il proprio BMessenger e ricevono BUPD a ogni cambiamento
	// di bacheca o peer; BDRP e' il drop di file sul replicant (refs +
	// bool "circle"), BOPN chiede di aprire la GUI/bacheca.
	kMsgReplicantSubscribe	= 'BSUB',	// replicant -> app
	kMsgReplicantUnsubscribe = 'BUNS',	// replicant -> app
	kMsgBoardUpdate			= 'BUPD',	// app -> replicant iscritti
	kMsgReplicantDrop		= 'BDRP',	// replicant -> app
	kMsgOpenBoard			= 'BOPN',	// replicant -> app
	kMsgBoardChanged		= 'BRDC',	// window -> app (rev/active/count)
	kMsgPeerStats			= 'PSTA',	// window -> app (peer online)
	kMsgIdentityChanged		= 'IDCH',	// window -> app (alias cambiato)
	kMsgScript				= 'SCRP',	// app -> window: comando di scripting
	kMsgPeerHeard			= 'PHRD',	// app -> window (peer sentito dal faro)
	kMsgAddToBoard			= 'BADD',	// app -> window (refs da pubblicare)

	// Fase 3 "bacheca remota": lato osservatore. Quando un peer annuncia un
	// boardRev diverso dall'ultimo noto la window fa il fetch della lista
	// (prepare-download, thread separato) e aggiorna la finestra Bacheca.
	kMsgShowBoard			= 'SBRD',	// apri/attiva la finestra Bacheca
	kMsgPeerBoardChanged	= 'PBCH',	// announcer -> window (rev cambiata)
	kMsgRemoteBoardFetched	= 'RBFE',	// thread fetch -> window (lista o errore)
	kMsgBoardDownload		= 'BDLD',	// BoardWindow/auto -> window (scarica file)
	kMsgBoardDownloadDone	= 'BDLE',	// thread download -> window (esito)
	kMsgBoardDataChanged	= 'BDCH',	// window -> BoardWindow (snapshot)
	kMsgBoardPickFiles		= 'BPIK',	// BoardWindow -> window (file panel)
	kMsgBoardDownloadAll	= 'BDLA',	// interno a BoardWindow
	kMsgBoardOpenLocal		= 'BOPL',	// interno a BoardWindow (apri file)
	kMsgBoardRemove			= 'BRMV',	// BoardWindow -> window (togli file)
	kMsgBoardDownloadOpen	= 'BDLO'	// interno a BoardWindow (scarica+apri)
};

#endif // _LOCALSEND_GUI_GUI_DEFS_H
