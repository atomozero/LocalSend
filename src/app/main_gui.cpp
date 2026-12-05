// localsend-gui: applicazione grafica nativa Haiku per LocalSend.
// Combina sender, receiver e discovery in un'unica finestra. Il codice
// vive in src/app/gui/: qui c'e' solo l'avvio.

#include "app/gui/LocalSendApp.h"


// --- main ------------------------------------------------------------------

int
main(int argc, char** argv)
{
	// Un peer o un browser che chiude a meta' trasferimento non deve
	// terminare l'app: send() su un socket chiuso torna errore invece di
	// sollevare SIGPIPE.
	signal(SIGPIPE, SIG_IGN);

	bool startHidden = false;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--background") == 0)
			startHidden = true;
	}
	LocalSendApp app;
	app.SetStartHidden(startHidden);
	app.Run();
	return 0;
}
